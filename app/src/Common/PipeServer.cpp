// SPDX-License-Identifier: MPL-2.0
#include "PipeServer.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>

#include <exception>
#include <format>
#include <optional>
#include <vector>

#include "Ids.h"
#include "Log.h"
#include "PipeAccess.h"
#include "PipeLines.h"
#include "Protocol.h"
#include "Strings.h"
#include "ThreadGuard.h"

#pragma comment(lib, "advapi32.lib")

namespace urnw {
namespace {

constexpr DWORD kBufferSize = 64 * 1024;

// The same refusal within this long is counted, not logged again.
constexpr std::chrono::seconds kRefusalLogInterval{60};

struct TokenHandle {
  HANDLE h = nullptr;
  ~TokenHandle() {
    if (h) ::CloseHandle(h);
  }
};

// One TOKEN_INFORMATION_CLASS read in full; empty when it could not be read.
std::vector<BYTE> TokenInformation(HANDLE token, TOKEN_INFORMATION_CLASS kind) {
  DWORD size = 0;
  ::GetTokenInformation(token, kind, nullptr, 0, &size);
  if (size == 0) return {};
  std::vector<BYTE> data(size);
  if (!::GetTokenInformation(token, kind, data.data(), size, &size)) return {};
  return data;
}

// Who holds `token`: its user, its Windows session, and whether it is
// LocalSystem, an elevated administrator or an interactive logon. A group
// counts only when it is enabled: an administrator's unelevated token holds
// Administrators for deny only. Nothing when any of it cannot be read.
std::optional<pipeaccess::ClientIdentity> IdentityOfToken(HANDLE token) {
  pipeaccess::ClientIdentity client;
  const std::vector<BYTE> user = TokenInformation(token, TokenUser);
  if (user.empty()) return std::nullopt;
  const PSID userSid = reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid;
  LPWSTR sidText = nullptr;
  if (!::ConvertSidToStringSidW(userSid, &sidText)) return std::nullopt;
  client.user_sid = Narrow(sidText);
  ::LocalFree(sidText);
  client.local_system = ::IsWellKnownSid(userSid, WinLocalSystemSid) != FALSE;

  DWORD session = 0;
  DWORD size = 0;
  if (!::GetTokenInformation(token, TokenSessionId, &session, sizeof(session), &size)) {
    return std::nullopt;
  }
  client.session_id = session;

  const std::vector<BYTE> groups = TokenInformation(token, TokenGroups);
  if (groups.empty()) return std::nullopt;
  const auto* list = reinterpret_cast<const TOKEN_GROUPS*>(groups.data());
  for (DWORD i = 0; i < list->GroupCount; ++i) {
    const SID_AND_ATTRIBUTES& group = list->Groups[i];
    if ((group.Attributes & SE_GROUP_ENABLED) == 0 ||
        (group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0) {
      continue;
    }
    if (::IsWellKnownSid(group.Sid, WinBuiltinAdministratorsSid)) client.administrator = true;
    if (::IsWellKnownSid(group.Sid, WinInteractiveSid)) client.interactive = true;
  }
  return client;
}

// The client as its process's token says, for the check when it connects,
// before it has sent anything (impersonation needs a read first). The process
// id can name another process by the time it is opened, so this only ever
// refuses early; the first request is judged on the client's own token
// (IdentityAsClient). Nothing when the process cannot be read.
std::optional<pipeaccess::ClientIdentity> IdentityOfProcess(HANDLE pipe) {
  ULONG pid = 0;
  if (!::GetNamedPipeClientProcessId(pipe, &pid) || pid == 0) return std::nullopt;
  const HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return std::nullopt;
  TokenHandle token;
  const BOOL opened = ::OpenProcessToken(process, TOKEN_QUERY, &token.h);
  ::CloseHandle(process);
  if (!opened) return std::nullopt;
  return IdentityOfToken(token.h);
}

// The client as the token the pipe carries for it says: the authoritative
// identity, read by acting as the client for as long as it takes to open its
// token. Only after data has been read from the pipe. A client that connected
// with anonymous impersonation has no token to open, and is nothing here.
std::optional<pipeaccess::ClientIdentity> IdentityAsClient(HANDLE pipe) {
  if (!::ImpersonateNamedPipeClient(pipe)) return std::nullopt;
  TokenHandle token;
  const BOOL opened =
      ::OpenThreadToken(::GetCurrentThread(), TOKEN_QUERY, /*OpenAsSelf=*/TRUE, &token.h);
  // Back to the service's own token before anything else; a thread left acting
  // as the client would answer every later request as it (as RunAsClient).
  if (!::RevertToSelf()) std::terminate();
  if (!opened) return std::nullopt;
  return IdentityOfToken(token.h);
}

}  // namespace

PipeServer::~PipeServer() { Stop(); }

bool PipeServer::Start(RequestHandler handler) {
  handler_ = std::move(handler);
  stopping_.store(false);
  stopEvent_ = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!stopEvent_) return false;
  // Guarded, not bare. This thread runs JSON parsing, the whole request handler
  // and therefore the entire tunnel control path; std::set_terminate is
  // per-thread on MSVC, so an exception escaping here used to reach the default
  // terminate handler — no log line, no crash revert, nothing (ThreadGuard.h).
  acceptThread_ = StartGuardedThread("pipe-accept", [this] { AcceptLoop(); });
  return true;
}

void PipeServer::Stop() {
  stopping_.store(true);
  if (stopEvent_) ::SetEvent(static_cast<HANDLE>(stopEvent_));
  {
    std::scoped_lock lock(writeMutex_);
    if (activePipe_) ::CancelIoEx(static_cast<HANDLE>(activePipe_), nullptr);
  }
  if (acceptThread_.joinable()) acceptThread_.join();
  if (stopEvent_) {
    ::CloseHandle(static_cast<HANDLE>(stopEvent_));
    stopEvent_ = nullptr;
  }
}

void PipeServer::AcceptLoop() {
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
          pipeaccess::kPipeSddl, SDDL_REVISION_1, &sa.lpSecurityDescriptor, nullptr)) {
    LogError("pipe: failed to build security descriptor: {}", ::GetLastError());
    return;
  }

  while (!stopping_.load()) {
    HANDLE pipe = ::CreateNamedPipeW(
        ids::kControlPipeName,
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1 /* single instance: one tray app at a time */, kBufferSize, kBufferSize,
        0, &sa);
    if (pipe == INVALID_HANDLE_VALUE) {
      LogError("pipe: CreateNamedPipe failed: {}", ::GetLastError());
      break;
    }

    // Overlapped connect so Stop() can break the wait via stopEvent_.
    OVERLAPPED ov{};
    ov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    BOOL connected = ::ConnectNamedPipe(pipe, &ov);
    DWORD err = ::GetLastError();
    if (!connected && err == ERROR_IO_PENDING) {
      HANDLE waits[2] = {ov.hEvent, static_cast<HANDLE>(stopEvent_)};
      DWORD w = ::WaitForMultipleObjects(2, waits, FALSE, INFINITE);
      if (w != WAIT_OBJECT_0) {
        ::CloseHandle(ov.hEvent);
        ::CloseHandle(pipe);
        break;  // stopping
      }
    } else if (!connected && err != ERROR_PIPE_CONNECTED) {
      ::CloseHandle(ov.hEvent);
      ::CloseHandle(pipe);
      // back off before retrying so a persistent ConnectNamedPipe error can't
      // spin the accept thread at 100% CPU; wake immediately if we're stopping
      ::WaitForSingleObject(static_cast<HANDLE>(stopEvent_), 100);
      continue;
    }
    ::CloseHandle(ov.hEvent);

    // A client its process shows to be refused is let go at once, so it cannot
    // hold the single instance against the app by connecting and sending
    // nothing. Judged without binding: the first request decides on the
    // client's own token.
    if (const std::optional<pipeaccess::ClientIdentity> early = IdentityOfProcess(pipe)) {
      const pipeaccess::Admission admission =
          admission_ ? admission_(*early, /*bind=*/false) : pipeaccess::Admission::Unidentified;
      if (!pipeaccess::Admitted(admission)) {
        NoteRefusal(early->session_id, admission, "at connect");
        ::DisconnectNamedPipe(pipe);
        ::CloseHandle(pipe);
        continue;
      }
    }

    {
      std::scoped_lock lock(writeMutex_);
      activePipe_ = pipe;
      admitted_ = false;
    }
    ServeConnection(pipe);
    {
      std::scoped_lock lock(writeMutex_);
      activePipe_ = nullptr;
      admitted_ = false;
    }
    ::DisconnectNamedPipe(pipe);
    ::CloseHandle(pipe);
  }

  ::LocalFree(sa.lpSecurityDescriptor);
}

void PipeServer::ServeConnection(void* pipeHandle) {
  HANDLE pipe = static_cast<HANDLE>(pipeHandle);
  // Decided at the client's first request, on its own token, and kept for the
  // connection: the pipe is single-instance, so no other client can change who
  // the controller is while this one is connected.
  std::optional<pipeaccess::Admission> admission;
  PipeLines lines(
      handler_,
      [&]() {
        if (!admission) {
          const std::optional<pipeaccess::ClientIdentity> client = IdentityAsClient(pipe);
          admission = client && admission_ ? admission_(*client, /*bind=*/true)
                                           : pipeaccess::Admission::Unidentified;
          if (pipeaccess::Admitted(*admission)) {
            std::scoped_lock lock(writeMutex_);
            admitted_ = true;
          } else {
            NoteRefusal(client ? client->session_id : 0, *admission, "at its first request");
          }
        }
        return *admission;
      },
      [](std::string_view what) {
        LogError("pipe: could not serialize a reply ({}); sending the minimal "
                 "error reply instead. The client gets an answer and this "
                 "connection stays up — the alternative was killing the "
                 "service.",
                 what);
      });
  char chunk[4096];
  OVERLAPPED ov{};
  ov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);

  while (!stopping_.load() && !lines.Closed()) {
    ::ResetEvent(ov.hEvent);
    DWORD read = 0;
    BOOL ok = ::ReadFile(pipe, chunk, sizeof(chunk), nullptr, &ov);
    if (!ok && ::GetLastError() != ERROR_IO_PENDING) break;
    if (!::GetOverlappedResult(pipe, &ov, &read, TRUE)) break;
    if (read == 0) continue;

    // The screen, the handler and the serialization (PipeLines.h), one reply
    // line per request; a refused request's reply is the last one written.
    for (const std::string& out : lines.Take(std::string_view(chunk, read))) {
      std::scoped_lock lock(writeMutex_);
      OVERLAPPED wov{};
      wov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
      DWORD written = 0;
      if (::WriteFile(pipe, out.data(), static_cast<DWORD>(out.size()), nullptr,
                      &wov) ||
          ::GetLastError() == ERROR_IO_PENDING) {
        ::GetOverlappedResult(pipe, &wov, &written, TRUE);
      }
      ::CloseHandle(wov.hEvent);
    }
  }
  ::CloseHandle(ov.hEvent);
}

void PipeServer::NoteRefusal(uint32_t session, pipeaccess::Admission admission,
                             const char* when) {
  const std::string key = std::format("{}|{}|{}", session, pipeaccess::ToString(admission), when);
  const auto now = std::chrono::steady_clock::now();
  if (key == lastRefusal_ && now - lastRefusalAt_ < kRefusalLogInterval) {
    ++refusalsNotLogged_;
    return;
  }
  LogWarn("pipe: refused a client {} ({}, session {}){}", when, pipeaccess::ToString(admission),
          session,
          refusalsNotLogged_ > 0
              ? std::format("; {} more refusals like the last were not logged", refusalsNotLogged_)
              : std::string());
  lastRefusal_ = key;
  lastRefusalAt_ = now;
  refusalsNotLogged_ = 0;
}

bool PipeServer::RunAsClient(const std::function<void()>& work) {
  HANDLE pipe = nullptr;
  {
    std::scoped_lock lock(writeMutex_);
    pipe = static_cast<HANDLE>(activePipe_);
  }
  if (pipe == nullptr) return false;
  if (!::ImpersonateNamedPipeClient(pipe)) {
    LogWarn("pipe: could not act as the client: {}", ::GetLastError());
    return false;
  }
  // Back to the service's own token on every way out of `work`, an exception
  // included. Should that fail, the thread would go on as the client, so the
  // process ends instead (its terminate handler reverts the routes).
  struct Revert {
    ~Revert() {
      if (!::RevertToSelf()) std::terminate();
    }
  } revert;
  work();
  return true;
}

void PipeServer::PushEvent(const nlohmann::json& event) {
  std::scoped_lock lock(writeMutex_);
  // Only to an admitted client: a status names the session and the machine's
  // egress, and a client that has not been judged yet, or was refused, gets
  // none of it.
  if (!activePipe_ || !admitted_) return;
  // Same exposure as the reply path above, on a worse thread. PushEvent is
  // called from the tunnel control path (ControlServer::PushState) while the
  // session lock is held, and the status it serializes carries SDK strings; a
  // throw from here would escape into TunnelController mid-transition. An event
  // is advisory — the app re-reads state on the next request — so a dropped one
  // is survivable in a way a dead service is not.
  std::string out;
  try {
    nlohmann::json e = event;
    e["type"] = proto::msg::kEvent;
    out = proto::DumpForWire(e) + "\n";
  } catch (const std::exception& e) {
    LogError("pipe: could not serialize an event ({}); dropping it. The app "
             "will pick the state up on its next request.",
             e.what());
    return;
  } catch (...) {
    LogError("pipe: could not serialize an event (non-std exception); dropping "
             "it");
    return;
  }
  OVERLAPPED ov{};
  ov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  DWORD written = 0;
  if (::WriteFile(static_cast<HANDLE>(activePipe_), out.data(),
                  static_cast<DWORD>(out.size()), nullptr, &ov) ||
      ::GetLastError() == ERROR_IO_PENDING) {
    ::GetOverlappedResult(static_cast<HANDLE>(activePipe_), &ov, &written, TRUE);
  }
  ::CloseHandle(ov.hEvent);
}

}  // namespace urnw
