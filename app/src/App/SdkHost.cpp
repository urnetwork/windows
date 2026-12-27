// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "SdkHost.h"

#include <urnetwork_sdk.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cwctype>
#include <fstream>
#include <future>
#include <limits>
#include <random>
#include <thread>
#include <unordered_map>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>

#include <nlohmann/json.hpp>

#include "ApiErrorKindSdk.h"
#include "AuthLogoutCause.h"
#include "BalanceGate.h"
#include "Config.h"
#include "BittensorWalletFlow.h"
#include "ConnectionRegionSheet.h"  // RegionDisplayName: the lookup the location rows name a country with
#include "Ids.h"
#include "Localization.h"
#include "Log.h"
#include "LogUpload.h"
#include "NetworkSpaceStartup.h"
#include "Paths.h"
#include "PeerLocation.h"
#include "RpcSessionBlob.h"
#include "SdkErrorId.h"
#include "SessionLimitNotice.h"  // a sign-in the account's session cap refused
#include "SignInCalls.h"  // a wallet challenge's failure, by its kind
#include "SolanaWalletPresentation.h"
#include "Strings.h"
#include "SystemProxy.h"
#include "Top200Claim.h"  // the claim follows the session's device
#include "VlessPresentation.h"
#include "WalletBridgeRoute.h"

namespace urnw {

namespace {
// The string claim `claim` of a JWT's payload, read WITHOUT verifying the token:
// the server verifies the signature; this only checks that the token the bridge
// handed back is the one this attempt asked for (its nonce).
std::optional<std::string> JwtClaimString(const std::string& jwt, const char* claim) {
  const auto first = jwt.find('.');
  if (first == std::string::npos) return std::nullopt;
  const auto second = jwt.find('.', first + 1);
  if (second == std::string::npos) return std::nullopt;
  // base64url -> base64 (RFC 7515: '-' '_' and no padding)
  std::string b64 = jwt.substr(first + 1, second - first - 1);
  for (auto& c : b64) {
    if (c == '-') c = '+';
    else if (c == '_') c = '/';
  }
  while (b64.size() % 4 != 0) b64.push_back('=');
  DWORD n = 0;
  if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64,
                            nullptr, &n, nullptr, nullptr) || n == 0) {
    return std::nullopt;
  }
  std::string payload(n, '\0');
  if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()), CRYPT_STRING_BASE64,
                            reinterpret_cast<BYTE*>(payload.data()), &n, nullptr, nullptr)) {
    return std::nullopt;
  }
  payload.resize(n);
  try {
    const auto j = nlohmann::json::parse(payload);
    if (!j.contains(claim) || !j[claim].is_string()) return std::nullopt;
    return j[claim].get<std::string>();
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

// What the verify step says about a code the server was asked to send; no
// error (an older server, or a sent code) reads sent.
VerifySendNotice VerifySendNoticeOf(std::optional<urnet::AuthVerifySendError> const& error) {
  if (!error) return VerifySendNoticeFor(false, std::string(), std::string(), 0);
  return VerifySendNoticeFor(false, error->code, error->message,
                             error->retry_after_seconds.value_or(0));
}

// A sign-in call that failed: offline, a timeout, a refusal by HTTP status, or
// an answer with no usable result (`what`). `error` keeps the call's own words
// for the log and the can't-reach check; refusalText is what a screen may show,
// by the sdk's one rule for a failed sign-in's words on every app
// (urnet::signInErrorText): nothing, so the screen shows its own line, never
// Go's words or a raw response body (owner 2026-12-08: "Fix now, through the
// SDK").
AuthResult SignInCallFailed(const std::optional<std::string>& err, const char* what) {
  AuthResult r{false, false, err ? *err : std::string(what)};
  r.apiFailed = true;
  r.refusalText = urnet::signInErrorText(r.error, std::string());
  // the sdk's kind of the call's own err, read here in its callback while the
  // bridge still knows it (ApiErrorKindSdk.h); none for the app's own `what`
  r.failure = apierror::FailureOf(err);
  // and why it failed, for the step's line: too many tries (the api's attempt
  // limit, a 429), no answer, busy; none for the app's own `what`
  r.signInFailureKind = urnet::signInFailureKindForError(err);
  return r;
}

// A sign-in route's refusal, `error` as sessionlimit::SignInErrorOf reads it
// (the session cap's token, else the server's message): the server's words in
// refusalText by the same rule, "" for a bare code or a token.
AuthResult SignInRefused(const std::string& error) {
  AuthResult r{false, false, error};
  r.apiFailed = true;
  if (!sessionlimit::SignInRefusalKey(error)) {
    r.refusalText = urnet::signInErrorText(std::string(), error);
  }
  return r;
}

// What the auth state relay carries for a failed sign-in, which the window
// shows on the step in view and again once a hidden window is back: the
// machine tokens as they are (the session cap's, the client limit's), else
// the words the step's own answer shows, "" for its own line. The two channels
// then show the same thing.
std::string RelayErrorOf(const AuthResult& r) {
  return sessionlimit::SignInRefusalKey(r.error) ? r.error : r.refusalText;
}
}  // namespace
namespace {

// Persisted RPC session, mirroring macOS RpcSessionStore. Lets the app reattach
// its DeviceRemote to a still-running service tunnel.
//
// The struct and both conversions live in Common/RpcSessionBlob.h — pure, so
// the service selftest pins the round trip, the missing-instance_id migration
// and the malformed cases. Only the two file handles are left here.
using RpcSession = rpcsession::Blob;

struct RpcSessionLoad {
  std::optional<RpcSession> record;
  std::string diagnostic = "missing";
  bool legacyPlaintext = false;
};

constexpr char kRpcSessionFileMagic[] = "URNETRPC1\n";
constexpr char kRpcSessionEntropy[] = "URnetwork Windows RPC session v1";
constexpr std::uint64_t kMaxRpcSessionFileBytes = 1024 * 1024;

std::mutex& RpcSessionFileMutex() {
  static std::mutex mutex;
  return mutex;
}

DATA_BLOB RpcSessionEntropy() {
  DATA_BLOB entropy{};
  entropy.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kRpcSessionEntropy));
  entropy.cbData = static_cast<DWORD>(sizeof(kRpcSessionEntropy) - 1);
  return entropy;
}

std::optional<std::string> ProtectRpcSession(std::string_view plaintext) {
  if (plaintext.size() > std::numeric_limits<DWORD>::max()) return std::nullopt;
  DATA_BLOB input{};
  input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plaintext.data()));
  input.cbData = static_cast<DWORD>(plaintext.size());
  DATA_BLOB output{};
  DATA_BLOB entropy = RpcSessionEntropy();
  if (!::CryptProtectData(&input, L"URnetwork RPC session", &entropy, nullptr,
                          nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    return std::nullopt;
  }
  std::string encrypted(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::LocalFree(output.pbData);
  return encrypted;
}

std::optional<std::string> UnprotectRpcSession(std::string_view encrypted) {
  if (encrypted.size() > std::numeric_limits<DWORD>::max()) return std::nullopt;
  DATA_BLOB input{};
  input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(encrypted.data()));
  input.cbData = static_cast<DWORD>(encrypted.size());
  DATA_BLOB output{};
  DATA_BLOB entropy = RpcSessionEntropy();
  if (!::CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    return std::nullopt;
  }
  std::string plaintext(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::SecureZeroMemory(output.pbData, output.cbData);
  ::LocalFree(output.pbData);
  return plaintext;
}

std::optional<std::string> ReadRpcSessionBytes() {
  const std::filesystem::path path = RpcSessionFile();
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return std::nullopt;
  LARGE_INTEGER size{};
  if (!::GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
      static_cast<std::uint64_t>(size.QuadPart) > kMaxRpcSessionFileBytes) {
    ::CloseHandle(file);
    return std::nullopt;
  }
  std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
  DWORD read = 0;
  const bool ok = ::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                             &read, nullptr) &&
                  read == bytes.size();
  ::CloseHandle(file);
  if (!ok) return std::nullopt;
  return bytes;
}

bool WriteRpcSessionBytes(std::string_view bytes) {
  if (bytes.empty() || bytes.size() > std::numeric_limits<DWORD>::max()) return false;
  const std::filesystem::path path = RpcSessionFile();
  std::filesystem::path temp = path;
  temp += L".tmp." + std::to_wstring(::GetCurrentProcessId());
  HANDLE file = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY,
                              nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool wrote = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                                 &written, nullptr) &&
                     written == bytes.size();
  const bool flushed = wrote && ::FlushFileBuffers(file);
  ::CloseHandle(file);
  if (!flushed || !::MoveFileExW(temp.c_str(), path.c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    ::DeleteFileW(temp.c_str());
    return false;
  }
  return true;
}

// URNETWORK_RPC_ONLY: ask the service for a session that stops before it would
// touch the machine's routes or DNS (spec P1).
//
// Parsed as an explicit allow-list of truthy values rather than "anything that
// is not falsy". The earlier version accepted anything unrecognised as ON, so
// `URNETWORK_RPC_ONLY=off`, `=no` and `=0 ` (trailing space) all turned the
// mode ON â€” a stray `setx` giving a client that silently refuses to connect.
// Unrecognised now means OFF *and says so*, because the failure of guessing
// wrong is a developer confused about why nothing connects.
// Reads an environment variable as a trimmed narrow string, empty when unset.
// Kept deliberately dumb: callers decide what an unset or unrecognised value
// means, because those two are not the same thing (see StartModeFromEnvironment,
// where guessing wrong leaves a developer wondering why nothing connects).
std::string EnvVar(const wchar_t* name) {
  constexpr DWORD kMax = 256;
  wchar_t buf[kMax] = {0};
  const DWORD n = ::GetEnvironmentVariableW(name, buf, kMax);
  // n == 0: unset. n >= kMax: longer than anything we accept; treat as unset
  // rather than silently truncating into a host name.
  if (n == 0 || n >= kMax) return {};
  std::wstring v(buf, n);
  const size_t first = v.find_first_not_of(L" \t\r\n");
  if (first == std::wstring::npos) return {};
  const size_t last = v.find_last_not_of(L" \t\r\n");
  return urnw::Narrow(v.substr(first, last - first + 1));
}

proto::StartMode StartModeFromEnvironment() {
  constexpr DWORD kMax = 64;
  wchar_t buf[kMax] = {0};
  const DWORD n = ::GetEnvironmentVariableW(L"URNETWORK_RPC_ONLY", buf, kMax);
  // n == 0: unset. n >= kMax: too long to be one of ours; treat as unset rather
  // than truncating into a comparison.
  if (n == 0 || n >= kMax) return proto::StartMode::Tunnel;

  std::wstring v(buf, n);
  const size_t first = v.find_first_not_of(L" \t\r\n");
  const size_t last = v.find_last_not_of(L" \t\r\n");
  v = (first == std::wstring::npos) ? L"" : v.substr(first, last - first + 1);
  std::transform(v.begin(), v.end(), v.begin(),
                 [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

  if (v == L"1" || v == L"true" || v == L"yes" || v == L"on")
    return proto::StartMode::RpcOnly;
  if (v.empty() || v == L"0" || v == L"false" || v == L"no" || v == L"off")
    return proto::StartMode::Tunnel;
  LogWarn("sdkhost: URNETWORK_RPC_ONLY is set to an unrecognised value; "
          "ignoring it and using the normal tunnel mode. Use 1/true/yes/on to "
          "enable rpc-only.");
  return proto::StartMode::Tunnel;
}

bool SaveRpcSession(const RpcSession& s) {
  std::scoped_lock lock(RpcSessionFileMutex());
  std::string plaintext = rpcsession::Serialize(s);
  auto encrypted = ProtectRpcSession(plaintext);
  ::SecureZeroMemory(plaintext.data(), plaintext.size());
  if (!encrypted) return false;
  std::string fileBytes(kRpcSessionFileMagic, sizeof(kRpcSessionFileMagic) - 1);
  fileBytes.append(*encrypted);
  const bool saved = WriteRpcSessionBytes(fileBytes);
  ::SecureZeroMemory(encrypted->data(), encrypted->size());
  return saved;
}

RpcSessionLoad LoadRpcSession() {
  std::scoped_lock lock(RpcSessionFileMutex());
  std::error_code existenceError;
  const bool exists = std::filesystem::exists(RpcSessionFile(), existenceError);
  auto bytes = ReadRpcSessionBytes();
  if (!bytes) {
    RpcSessionLoad result;
    if (exists || existenceError) result.diagnostic = "present-but-unreadable";
    return result;
  }

  const std::string_view all(*bytes);
  const std::string_view magic(kRpcSessionFileMagic,
                               sizeof(kRpcSessionFileMagic) - 1);
  std::string plaintext;
  RpcSessionLoad result;
  if (all.starts_with(magic)) {
    auto decrypted = UnprotectRpcSession(all.substr(magic.size()));
    ::SecureZeroMemory(bytes->data(), bytes->size());
    if (!decrypted) {
      result.diagnostic = "encrypted-but-unreadable";
      return result;
    }
    plaintext = std::move(*decrypted);
  } else {
    // Migration only. Old builds left the client private key in plaintext.
    // Parse it so diagnostics can identify it, but its version/session id make
    // it structurally non-adoptable; the caller removes it promptly.
    plaintext = std::move(*bytes);
    result.legacyPlaintext = true;
  }

  result.record = rpcsession::Parse(plaintext);
  if (!result.record) {
    result.diagnostic = "corrupt";
  } else if (result.legacyPlaintext) {
    result.diagnostic = "legacy-plaintext";
  } else if (!rpcsession::IsAdoptable(*result.record)) {
    result.diagnostic = "unsupported-or-incomplete";
  } else {
    result.diagnostic = rpcsession::ToString(result.record->state);
  }
  ::SecureZeroMemory(plaintext.data(), plaintext.size());
  return result;
}

void ClearRpcSession() {
  std::scoped_lock lock(RpcSessionFileMutex());
  std::error_code ec;
  std::filesystem::remove(RpcSessionFile(), ec);
}

// ---- a new account's saved sign-in (NewAccountSignIn.h, owner decision 10) --
// The record's plaintext, DPAPI-protected for this Windows user with its own
// entropy, after newaccount::kFileMagic, written whole through a temporary
// file as the RPC session's is. It holds a network token, never a phrase.
// SdkHost::newAccountMutex_ serializes every read and write.

constexpr char kNewAccountEntropy[] = "URnetwork Windows new account sign-in v1";
constexpr std::uint64_t kMaxNewAccountFileBytes = 64 * 1024;

DATA_BLOB NewAccountEntropy() {
  DATA_BLOB entropy{};
  entropy.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kNewAccountEntropy));
  entropy.cbData = static_cast<DWORD>(sizeof(kNewAccountEntropy) - 1);
  return entropy;
}

std::optional<newaccount::Record> ReadNewAccountFile() {
  const std::filesystem::path path = NewAccountSignInFile();
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return std::nullopt;
  LARGE_INTEGER size{};
  if (!::GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
      static_cast<std::uint64_t>(size.QuadPart) > kMaxNewAccountFileBytes) {
    ::CloseHandle(file);
    return std::nullopt;
  }
  std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
  DWORD read = 0;
  const bool ok = ::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read,
                             nullptr) &&
                  read == bytes.size();
  ::CloseHandle(file);
  if (!ok || !std::string_view(bytes).starts_with(newaccount::kFileMagic)) return std::nullopt;
  const std::string_view encrypted = std::string_view(bytes).substr(newaccount::kFileMagic.size());
  DATA_BLOB input{};
  input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(encrypted.data()));
  input.cbData = static_cast<DWORD>(encrypted.size());
  DATA_BLOB output{};
  DATA_BLOB entropy = NewAccountEntropy();
  if (!::CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    return std::nullopt;
  }
  std::string plaintext(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::SecureZeroMemory(output.pbData, output.cbData);
  ::LocalFree(output.pbData);
  auto record = newaccount::Parse(plaintext);
  ::SecureZeroMemory(plaintext.data(), plaintext.size());
  return record;
}

bool WriteNewAccountFile(const newaccount::Record& record) {
  std::string plaintext = newaccount::Serialize(record);
  if (plaintext.empty() || plaintext.size() > kMaxNewAccountFileBytes) return false;
  DATA_BLOB input{};
  input.pbData = reinterpret_cast<BYTE*>(plaintext.data());
  input.cbData = static_cast<DWORD>(plaintext.size());
  DATA_BLOB output{};
  DATA_BLOB entropy = NewAccountEntropy();
  const bool protectedOk =
      ::CryptProtectData(&input, L"URnetwork new account sign-in", &entropy, nullptr, nullptr,
                         CRYPTPROTECT_UI_FORBIDDEN, &output) != FALSE;
  ::SecureZeroMemory(plaintext.data(), plaintext.size());
  if (!protectedOk) return false;
  std::string bytes(newaccount::kFileMagic);
  bytes.append(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::LocalFree(output.pbData);

  const std::filesystem::path path = NewAccountSignInFile();
  std::filesystem::path temp = path;
  temp += L".tmp." + std::to_wstring(::GetCurrentProcessId());
  HANDLE file = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool wrote = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written,
                                 nullptr) &&
                     written == bytes.size();
  const bool flushed = wrote && ::FlushFileBuffers(file);
  ::CloseHandle(file);
  if (!flushed || !::MoveFileExW(temp.c_str(), path.c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    ::DeleteFileW(temp.c_str());
    return false;
  }
  return true;
}

void RemoveNewAccountFile() {
  std::error_code ec;
  std::filesystem::remove(NewAccountSignInFile(), ec);
}


// ---- the app's own preferences (D5) ----------------------------------------
//
// See Paths.h AppPrefsFile for why this is not the SDK LocalState. It reads and
// writes the WHOLE object rather than one key, because this file will acquire a
// second preference eventually and a writer that serialises only its own key
// silently deletes every other one. An unreadable or corrupt file is an empty
// object, never a throw: a preference is not worth taking the app down for.

// LoadAppPrefs / SaveAppPref moved to Common/Paths at the third
// preference site, as the note below prescribed.

// A service older than a verb answers it with "unknown request type"
// (ControlServer::Handle) and runs nothing of the kind the verb names.
bool IsUnknownRequestReply(const std::string& error) {
  return error.rfind("unknown request type", 0) == 0;
}

}  // namespace

SdkHost::~SdkHost() {
  // The feedback log request first: its steps take mutex_ and the pipe, and
  // one that runs is waited out; its old path's call, which touches nothing of
  // this host, is left past a short budget (FeedbackLogUpload.h), by the rule
  // the network country's read follows.
  feedbackLogUpload_.reset();
  // The network country's notifications, then its thread, ended above the
  // lock like the loops below. A report it is running is waited out: it pushes
  // over the pipe and must not run against a host being destroyed. A read the
  // WWAN service never answers is not, past a short budget, so that service
  // cannot hold up the exit (NetworkCountryWatch.h); the read uses nothing of
  // this host.
  networkCountryChanges_.reset();
  networkCountryWatch_.reset();
  // BEFORE mutex_, and joined rather than detached: the watchdog takes mutex_
  // (through the session worker it wakes), so stopping it from inside the lock
  // would deadlock, and letting it outlive this object would leave a thread
  // dialling a pipe on behalf of a destroyed host.
  StopServiceWatchdog();
  // The presentation worker takes mutex_ too (D4), so it is stopped under the
  // same rule: outside the lock, joined.
  StopPresentationWorker();
  // The stats publish worker reads the device and this host's state: stopped,
  // and a read in flight waited out, before any of it goes. The locations
  // opener the same.
  statsPublisher_.Stop();
  locationsOpener_.Stop();
  drawerSeedReader_.Stop();
  // A blocked count read in flight is a call into the sdk too.
  dnsBlockedCountReader_.Stop();
  // The live lookups' open or close takes mutex_.
  dnsLookupsOpener_.Stop();
  // So does the Hotspot proxy sheet's controller's.
  proxyDevicesOpener_.Stop();
  // A transport delay read in flight is a call into the sdk as well.
  transportDelayReader_.Stop();
  // So is a read of the stored sign-in, and of the stored settings.
  storedSignInReader_.Stop();
  storedSettingsReader_.Stop();
  // and the Advanced settings' listener, which rebuilds the profile, and the
  // Advanced panel's controller's and the earnings email row's controller's,
  // which tell the page; then the exit filter status's reader
  {
    std::optional<urnet::Sub> advanced;
    {
      std::scoped_lock lock(advancedSettingsMutex_);
      advanced.swap(advancedSub_);
    }
    std::optional<urnet::Sub> panel;
    {
      std::scoped_lock lock(advancedVcMutex_);
      panel.swap(advancedVcSub_);
      advancedVcHandler_ = nullptr;
    }
    std::optional<urnet::Sub> earningsEmail;
    {
      std::scoped_lock lock(earningsEmailMutex_);
      earningsEmail.swap(earningsEmailSub_);
      earningsEmailHandler_ = nullptr;
    }
  }
  exitFilterReader_.Stop();
  // So are the low data warning's decisions: the ones asked still run.
  lowDataDecider_.Stop();
  // The small files' jobs still posted run first (a preference a flow wrote
  // is saved): they read and write files and call into the sdk.
  fileWorker_.Stop();
  // So are a client limit read and a retry.
  clientLimitReader_.Stop();
  clientLimitRetrier_.Stop();
  clientLimitChangeRetrier_.Stop();
  // A network kick in flight is a call into the sdk this teardown closes.
  sdkNetworkKick_.Stop();
  // The user's writes still queued run, then the worker stops: each takes
  // mutex_, so above the lock.
  writer_.Stop();
  // A sign-out's tail in flight is waited out the same way.
  signOutWorker_.Stop();
  // Same rule, same reason: the rpc-sync watchdog takes mutex_ to look at the
  // device, so it is stopped and JOINED here, above the lock.
  StopSyncWatchdog();
  // And the provider-only statistics loop, which takes mutex_ to publish.
  StopProviderOnlyStats();
  // Drain the session-request slot. The worker is detached by design (see
  // RequestSession) and a request mid-flight at destruction has always been a
  // shutdown race the process exit wins; but the row-click settle added a
  // worker that deliberately SLEEPS on pendingCv_ for the settle window, and
  // that one can and must be told to get up now — it wakes, finds the slot
  // empty, and exits without ever touching the wider object.
  {
    std::scoped_lock lock(pendingMutex_);
    pending_ = SessionRequest{};
    pendingRequested_ = false;
    pendingCv_.notify_all();
  }
  std::scoped_lock lock(mutex_);
  Top200Claim::Shared().ClearDevice();
  subs_.clear();
  apiLogoutSub_.reset();
  apiAccountSignInSub_.reset();
}

std::string SdkHost::RandomLoopbackHostPort() {
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_int_distribution<int> dist(12000, 12100);
  return "127.0.0.1:" + std::to_string(dist(gen));
}

std::string SdkHost::DeviceDescription() {
  wchar_t name[MAX_COMPUTERNAME_LENGTH + 1];
  DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
  if (::GetComputerNameW(name, &n)) return Narrow(std::wstring(name, n));
  return "windows-desktop";
}

std::string SdkHost::DeviceSpec() {
#if defined(_M_ARM64)
  return "windows arm64";
#else
  return "windows amd64";
#endif
}

// The one-time re-keying of the official space from the key earlier builds
// bundled it under (NetworkSpaceStartup.h). Best-effort: the SDK answers false
// for "nothing to move" as well as for a destination it will not overwrite,
// and either way the launch goes on against the space BuildNetworkSpace writes.
static void MigrateLegacyNetworkSpace(const urnet::NetworkSpaceManager& manager,
                                      const netspace::Key& from, const netspace::Key& to) {
  urnet::NetworkSpaceKey fromKey;
  fromKey.host_name = from.hostName;
  fromKey.env_name = from.envName;
  urnet::NetworkSpaceKey toKey;
  toKey.host_name = to.hostName;
  toKey.env_name = to.envName;
  try {
    if (manager.migrateNetworkSpace(fromKey, toKey)) {
      LogInfo("sdkhost: re-keyed the network space '{}/{}' to the operator host "
              "'{}/{}'; its stored credentials and preferences carry over",
              from.hostName, from.envName, to.hostName, to.envName);
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: migrate network space '{}/{}' -> '{}/{}' failed: {}", from.hostName,
            from.envName, to.hostName, to.envName, e.what());
  }
}

urnet::NetworkSpace SdkHost::BuildNetworkSpace() {
  // Matches macOS DeviceManager.initializeNetworkSpace.
  //
  // URNETWORK_NETWORK_HOST points the client at a different backend, so that a
  // throwaway account on a test network can exercise the success paths. Until
  // this existed nothing in the client had ever seen a 200: every screen was
  // verified against layout, empty states and 401s only.
  //
  // Env name follows the same rule the SDK uses: "main" (the default) gives
  // api.<host>, anything else gives <env>-api.<host>.
  //
  // This is the programmatic form of the network selector P5 is building; when
  // that lands, both should end up driving setActiveNetworkSpace rather than
  // each carrying their own idea of how a space is assembled.
  const std::string hostOverride = EnvVar(L"URNETWORK_NETWORK_HOST");
  const netspace::BundledSpace bundled =
      netspace::ResolveBundledSpace(hostOverride, EnvVar(L"URNETWORK_NETWORK_ENV"));
  urnet::NetworkSpaceKey key;
  key.host_name = bundled.key.hostName;
  key.env_name = bundled.key.envName;

  if (!bundled.official) {
    LogWarn("sdkhost: NETWORK OVERRIDE - host={} env={}. "
            "This client is NOT talking to production.",
            bundled.key.hostName, bundled.key.envName);
  }

  // These values replace the stored ones whole, at every launch, so the
  // bundled space's own values go over what the space stores: the extender
  // settings, the private extender, the bootstrap DNS-over-HTTPS servers and
  // the VLESS server the user saved in it are not among them, and a write from
  // nothing dropped them all on every launch. No migration host and no url
  // overrides (NetworkSpaceStartup.h BundledSpaceValuesOver).
  const urnet::NetworkSpaceValues values = netspace::BundledSpaceValuesOver(
      StoredSpaceValuesLocked(key).value_or(urnet::NetworkSpaceValues{}));

  urnet::NetworkSpace space = spaceManager_->updateNetworkSpaceValues(key, values);

  // ---- THE SPACE THE USER LAST CHOSE, NOT THE ONE THIS BUILD DEFAULTS TO ----
  //
  // THE BUG THIS FIXES, in the order it happens:
  //
  //   1. This function used to END at the line above, so every launch derived
  //      api_/asyncLocalState_/localState_ from the COMPILED-IN host
  //      (ids::kNetworkSpaceHostName). The space manager persists an `active`
  //      key — ApplyNetworkServer calls setActiveNetworkSpace, and the on-disk
  //      .network_spaces file records it — and nothing here ever read it.
  //   2. A jwt is stored PER SPACE. On the beta line the user's credentials
  //      live under network_spaces/<their host>/main/.by; the default host's
  //      .by directory is empty.
  //   3. So Initialize() read an empty getByClientJwt(), set loggedIn_ = false,
  //      and TOOK THE LOGGED-OUT BRANCH: the resume bootstrap thread was never
  //      spawned. That is why the failing run logged NEITHER "session
  //      bootstrapped" NOR "session bootstrap failed on resume" — not a hang,
  //      not a lock, the thread never existed. Initialize() returned in 5.6 ms.
  //   4. The user then re-picked their server in the network sheet, which
  //      restored loggedIn_ from the right LocalState — and, before this
  //      change, still created no session (see ApplyNetworkServer). Signed in,
  //      no DeviceRemote, Connect a no-op.
  //
  // URNETWORK_NETWORK_HOST still wins: it is an explicit instruction for THIS
  // process, and honouring a stored preference over it would make the override
  // silently ineffective — the exact failure its own comment above warns about.
  //
  // Everything here is best-effort. A manager with no active space, a handle
  // this build cannot read, an entry for a host that no longer resolves: all of
  // them fall through to the default space rather than take the app down.
  if (hostOverride.empty()) {
    // NetworkSpaceKey's fields are std::optional<std::string> (an unset one is
    // omitted on the wire), so take the value out once for both the comparison
    // and the log rather than formatting an optional.
    const std::string defaultHost = key.host_name.value_or(std::string());
    try {
      urnet::NetworkSpace active = spaceManager_->getActiveNetworkSpace();
      const std::string activeHost = active ? active.getHostName() : std::string();
      if (!activeHost.empty() && activeHost != defaultHost) {
        LogInfo("sdkhost: restoring the network space this client was last "
                "pointed at: '{}' (the build default is '{}'). The stored "
                "credentials live in THAT space.",
                activeHost, defaultHost);
        return active;
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: could not read the active network space ({}); using the "
              "build default '{}'", e.what(), defaultHost);
    }
  }
  return space;
}

std::optional<urnet::NetworkSpaceValues> SdkHost::StoredSpaceValuesLocked(
    const urnet::NetworkSpaceKey& key) {
  if (!spaceManager_) return std::nullopt;
  try {
    // A handle of 0 is the sdk's nil: the manager has no space under this key.
    const urnet::NetworkSpace stored = spaceManager_->getNetworkSpace(key);
    if (!stored) return std::nullopt;
    // The space's own json is the only reading of its stored values the C ABI
    // offers (the getters return EFFECTIVE values).
    return vless::StoredValuesFor<urnet::NetworkSpaceKey, urnet::NetworkSpaceValues>(
        key, nlohmann::json::parse(stored.toJson()));
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read the stored values of network space '{}' failed: {}",
            key.host_name.value_or(std::string()), e.what());
  } catch (...) {
    LogWarn("sdkhost: read the stored values of network space '{}' failed",
            key.host_name.value_or(std::string()));
  }
  return std::nullopt;
}

namespace {
// The device type this app reports (sdk ClientInfo, server
// session/REVOKE-UI-FINAL.md §2).
constexpr const char* kClientDeviceType = "windows";
// The distribution it reports with it (sdk ClientDistribution*): one Windows
// build, which the MSI and the portable zip both carry, billed by Stripe.
constexpr const char* kClientDistribution = urnet::ClientDistributionWindows;
}  // namespace

void SdkHost::BindApiLocked() {
  // the no-device location list was opened on the Api this one replaces
  CloseApiLocationsLocked();
  // and so was the earnings email row's controller, which the page's next read
  // opens again on this one
  CloseEarningsEmail();
  // Every request, renewal and connect auth this Api makes carries it; the
  // sdk fills in its own version.
  api_->setClientInfo(urnet::newClientInfoWithDistribution(kClientDeviceType, appVersion_, kClientDistribution));
  // The device's zone and the user's languages ride on sign-up, sign-in and
  // auth-client (the sdk fills them into each request's args): the campaign
  // emails are placed in the reader's day and written in their language
  // (server controller/mail_context.go).
  api_->setMailLocale(LocalTimeZoneId(), DeviceLanguages());
  // The sdk drops the account's credential on a confirmed 401 against it, and
  // after a sign-out of this session from the Sessions page, and tells this
  // Api's logout listeners. The app then signs out the way it does when the
  // device's credential is rejected; without this it stayed signed in on a
  // credential the sdk no longer had. A sign-out already done ignores it. The
  // rejection's cause is read here, by the Api's handle, before the hop
  // (AuthLogoutCause.h). On an sdk thread: the handler marshals, and signs
  // out once for this report and the device's of the same rejection
  // (AppController, AuthLogoutNotice.h).
  apiLogoutSub_.reset();
  apiLogoutSub_.emplace(api_->addAuthLogoutListener([this, api = api_->handle()] {
    // a rejected network credential is dropped from the stored sign-in before
    // the listeners run: read it again before anyone is told (ReadStoredSignIn)
    ReadStoredSignIn();
    if (!loggedIn_.load(std::memory_order_acquire) || !onAuthInvalid_) return;
    onAuthInvalid_(authlogout::ApiCause(api));
  }));
  // When the device's client is not of the rejected sign-in's session (one
  // registered before sessions were tagged, say), the sdk drops only the
  // account's credential, keeps the client and signs nothing out: it tells
  // this Api's account sign-in listeners instead of its logout listeners, and
  // the main window says the account needs a sign-in again (AppController::
  // OnAccountSignInRequired, AuthLogoutNotice.h). The report's cause is read
  // here, by the Api's handle, before the hop (AuthLogoutCause.h
  // AccountSignInCause). On an sdk thread: the handler marshals. The sdk
  // keeps the notice across restarts and reports it again as this listener is
  // added, from the space's start, before this host has read whether it is
  // signed in: the controller decides on the UI thread whether a report still
  // applies (AccountSignInStepFor with IsLoggedIn), so none is dropped here.
  apiAccountSignInSub_.reset();
  apiAccountSignInSub_.emplace(api_->addAccountSignInRequiredListener([this, api = api_->handle()] {
    // the sdk dropped the account's credential from the stored sign-in before
    // it reports: read it again before anyone is told (ReadStoredSignIn)
    ReadStoredSignIn();
    if (!onAccountSignInRequired_) return;
    onAccountSignInRequired_(authlogout::AccountSignInCause(api));
  }));
}

void SdkHost::OpenReengageLocked() {
  // caller holds mutex_
  std::shared_ptr<ReengageInApp> reengage;
  if (networkSpace_ && events_) {
    reengage = std::make_shared<ReengageInApp>(networkSpace_->handle(), events_->Handle());
    if (reengage->Valid()) {
      // the user's region setting, for the items meant for one country
      reengage->SetDeviceRegion(ReengageDeviceRegion());
    } else {
      LogWarn("sdkhost: the sdk made no in-app re-engagement for this network space");
      reengage.reset();
    }
  }
  std::scoped_lock reengageLock(reengageMutex_);
  reengage_ = std::move(reengage);
}

std::shared_ptr<ReengageInApp> SdkHost::Reengage() const {
  std::scoped_lock reengageLock(reengageMutex_);
  return reengage_;
}

bool SdkHost::Initialize() {
  std::scoped_lock lock(mutex_);
  // Advanced Mode, BEFORE anything else here. It is a preference on disk, and
  // this function runs on startup — the main window, and therefore any handler
  // that could receive an "advanced mode is on" event, does not exist until the
  // first tray click. Loading it into standing state now is what lets a window
  // built thirty seconds later ask, rather than having to have been listening.
  // See the field comment on advancedMode_ in SdkHost.h.
  advancedMode_.store(LoadAppPrefs().value("advanced_mode", false),
                      std::memory_order_release);
  // A sign-out an earlier run could not deliver, read before any pass: the
  // launch's first pass delivers it before it adopts or starts anything.
  signOut_.Load();
  if (signOut_.Owed()) {
    LogWarn("sdkhost: a sign-out is still owed to the service from an earlier run; "
            "the first pass delivers it before anything starts");
  }
  requestedMode_ = StartModeFromEnvironment();
  if (requestedMode_ == proto::StartMode::RpcOnly) {
    LogWarn("sdkhost: URNETWORK_RPC_ONLY is set â€” asking the service for an "
            "RPC-ONLY session. The DeviceRemote will be live and every screen "
            "driveable, but NO tunnel is created and no traffic is carried; the "
            "connect state will never report 'up'.");
  }
  try {
    // The network country before the space manager: the spaces it builds dial
    // at once, and an extender dial under a name the network refuses holds
    // that extender's address for minutes.
    StartNetworkCountryWatch();
    // The location searches find a country by the name the rows show
    // (LocationSheets.cpp LocationName): the sdk matches a search against the
    // rows' own lookup, RegionDisplayName, beside the server's English names.
    // Process-wide, before any list opens. The sdk calls it from its own
    // threads; RegionDisplayName answers "" for anything it cannot name.
    urnet::setCountryNamer([](std::string countryCode) {
      return Narrow(RegionDisplayName(connection_region::Lower(countryCode)));
    });
    spaceManager_ =
        urnet::newNetworkSpaceManager(Narrow(SdkStorageDir(false).wstring()));
    // The legacy official space is re-keyed BEFORE the bundled space is
    // written, bound or read (NetworkSpaceStartup.h has the order and the SDK
    // contract behind it); the DeviceRemote is built later, in the session
    // bootstrap, from the space this returns.
    networkSpace_ = netspace::StartBundledSpace(
        [this](const netspace::Key& from, const netspace::Key& to) {
          MigrateLegacyNetworkSpace(*spaceManager_, from, to);
        },
        [this] { return BuildNetworkSpace(); });
    // the space's start gate, which every connect entry point asks (StartGate)
    RenewStartGateLocked();
    api_ = networkSpace_->getApi();
    BindApiLocked();
    asyncLocalState_ = networkSpace_->getAsyncLocalState();
    localState_ = asyncLocalState_->getLocalState();
    PublishLocalStateReadLocked();
    WatchAppearanceLocked();
    WatchAdvancedLocked();
    OpenStoredSplitControllersLocked();
    // the SDK's client event queue over this network space: it persists,
    // batches and sends the product events (ClientEvents.h)
    events_ = std::make_unique<ClientEventQueue>(networkSpace_->handle(), appVersion_,
                                                 ClientEventLocale());
    // ...and beside it the space's in-app re-engagement, whose events it sends
    // (ReengageInApp.h)
    OpenReengageLocked();
    // sign-up network-name availability (bound once; api-scoped)
    OpenNetworkNameVcLocked();
    SetupWalletCallbacks();

    // The sdk's decision over the service's runs (CurrentServiceKeepsStopping),
    // before the first dial below can report one. Wanted always: see the
    // header. A line, not a session: if the sdk cannot make it, the app runs
    // without the line rather than failing its start.
    try {
      auto backoff = std::make_shared<urnet::TunnelStartBackoff>(
          urnet::newTunnelStartBackoffWithDefaults());
      backoff->setWanted(true);
      std::scoped_lock runLock(serviceRunMutex_);
      serviceRunBackoff_ = std::move(backoff);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: no service restart backoff, so the connect page cannot "
              "say the service keeps stopping: {}",
              e.what());
    }

    service_.SetStateHandler([this](const proto::TunnelStatus& st) {
      const proto::TunnelState before = lastServiceState_.load();
      // Remember the two facts only the SERVICE can know, so the statuses this
      // process synthesises (SessionStatus) do not overwrite them with their
      // defaults and render a healthy tunnel as degraded.
      AdoptServiceFacts(st);
      // A reset_extenders the service refused as busy goes again once a status
      // ends the operation that held its lock (Common/ExtenderReset.h). Not
      // from here: this reader thread must stay free to read the answer.
      if (auto due = owedExtenderReset_.TakeDue(st.state)) {
        QueueExtenderResetResend(std::move(*due));
      }
      // The same for an ingress dns the service refused as busy
      // (Common/IngressDnsSync.h): the session that refused it still resolves
      // through the values it imported until it takes these.
      if (auto due = owedIngressDns_.TakeDue(st.state)) {
        QueueIngressDnsResend(std::move(*due));
      }
      toldTunnel_.Tell(st);
      // Terminal activation failure may close the SDK feed before another
      // stats event arrives. Publish the service truth without an SDK getter
      // on the control-pipe reader, where a blocking getter could deadlock RPC.
      if (st.state != proto::TunnelState::Up && onStats_) {
        LiveStats stats;
        stats.rpcOnly = st.mode == proto::StartMode::RpcOnly;
        // With no session the provider-only device is what provides, and this
        // very status says how (adopted just above) — not a default "off".
        if (!HasSession()) FillProviderOnlyStats(stats);
        ClampCaptureStats(stats);
        onStats_(stats);
      }
      // An unexpected drop: the service tore a live session down by itself (the
      // dead-tunnel failsafe), on the edge. The DeviceRemote this side holds now
      // points at a listener that is gone, and with it went the provider. Ask
      // for a session the D8 way — the table drops the stale device, the
      // attach-only bootstrap finds nothing and starts nothing, which keeps the
      // failsafe's "it never reconnects" — and the pass ends with the provider
      // reconcile: providing resumes without a tunnel unless the kill switch's
      // armed floor holds the machine, which the reconcile respects.
      //
      // THE SERVICE HOLDS THE FLOOR FOR IT NOW (owner rule, 2026-12-16:
      // "Restarts the app starts on its own keep traffic held"). A failsafe
      // teardown keeps this machine's traffic blocked, kill switch on or off,
      // and says so (held_for_reconnect); the user never ended the session, so
      // this app reconnects it rather than leaving the machine blocked. That
      // replaces the failsafe's "it never reconnects" for this case: the old
      // drop let the traffic out (kill switch off), so there was nothing to
      // come back for.
      if (proto::IsFailsafeStop(st.stop_reason) && proto::IsSessionLive(before) &&
          !proto::IsSessionLive(st.state) && st.state != proto::TunnelState::Starting) {
        if (st.held_for_reconnect) {
          ReconnectHeldSession("reconnect after the service held a failsafe teardown");
        } else {
          EnsureSession("unexpected drop", /*automaticRecovery=*/true);
        }
      }
    });
    service_.SetDisconnectHandler([this] { OnServiceDisconnected(); });
    service_.SetConnectHandler([this] { NoteServiceRunReached(); });
    service_.Connect();  // ok if the service isn't up yet; retried on demand
    // The provider-only device's statistics (ProviderOnlyStatsLoop): idle until
    // there is a provider-only device to ask about and a window to show it in.
    if (!providerOnlyThread_.joinable()) {
      providerOnlyThread_ = std::thread([this] { ProviderOnlyStatsLoop(); });
    }

    // RESTORE THE API'S AUTHORIZATION FROM THE PERSISTED SESSION.
    //
    // Without this every authenticated Api call 401s on the second and every
    // subsequent launch, for every signed-in user. api_->setByJwt was called in
    // exactly ONE place - RegisterNetworkClient, on the fresh-login path - so
    // the token lived only in the Api object of the process that did the login.
    // Relaunch rebuilt the Api with no token while the app still LOOKED signed
    // in: the client jwt is on disk, the by jwt parses locally, the home view
    // renders and the network name is right, and then every request comes back
    // "401 Unauthorized: Not authorized."
    //
    // Measured on the beta test network: sign in, restart, and getNetworkUser,
    // getNetworkReferralCode, getReferralNetwork, accountPreferencesGet and
    // subscriptionBalance all 401. This is why no screen in this client had
    // ever rendered a 200 - every Class A surface was being judged against
    // "empty states" that were really auth failures.
    //
    // byJwt is the USER jwt, which the store keeps only until this device has a
    // client (NetworkSpaceStartup.h); byClientJwt is the device credential, which
    // the tunnel session needs and which the Api authorizes with after a restart.
    //
    // Both from one snapshot of the stored sign-in, published with its claims
    // before the auth push below (PublishStoredSignIn): the window built right
    // after this returns reads them (ParsedJwt) and IsLoggedIn at once. Read
    // here, on the ui thread, unlike every later read of it, because nothing
    // else in this process writes the auth state yet (the space was built just
    // above; no device, sign-in or renewal exists), so the read waits on no
    // other write's sync to disk; and moving the decision off this thread
    // would show the sign-in screen at every launch until it landed.
    const std::uint64_t storedRevision = BeginStoredSignInRead();
    StoredSignIn stored = ReadStoredSignInFrom(*localState_);
    networkSpace_->restoreApiAuthorization();
    // A new account's saved sign-in (owner decision 10): its token with no
    // device client stored is the unregistered sign-in, which the sign-in page
    // offers to finish (RetryRegistration).
    LoadNewAccountSignInLocked(networkSpace_->getHostName(), !stored.byClientJwt.empty(),
                               stored.claimsJwt());

    loggedIn_.store(!stored.byClientJwt.empty(), std::memory_order_release);
    PublishStoredSignIn(storedRevision, std::move(stored));
    // The saved settings the window's pages show (StoredSettings), read here
    // with the stored sign-in and for its reasons: the pages built right after
    // this returns read them at once, and nothing else writes them yet.
    {
      const std::uint64_t settingsRevision = BeginStoredSettingsRead();
      PublishStoredSettings(settingsRevision, ReadStoredSettingsFrom(*localState_));
    }
    if (loggedIn_.load(std::memory_order_acquire)) {
      SetAuthState(AuthState::LoggedIn);
      // Resume the session off the UI path.
      //
      // The result is CONSUMED. It used to be discarded, so every bootstrap
      // failure on resume â€” service down, service too old, a mode refusal â€”
      // produced a logged-in home screen with no DeviceRemote, no dialog and no
      // error state, with the only evidence a LogError in a file a WinUI3 app
      // never shows anyone. A failure the user cannot see is a failure that
      // gets reported as "the app just doesn't work".
      //
      // It is the SHARED worker now rather than a thread of its own. Bootstrap
      // is no longer a thing that happens once at launch: Connect asks for it,
      // a network-server change asks for it, and the service coming back asks
      // for it. One worker means those can never race into two concurrent
      // start_tunnels, and the failure reporting is written once.
      //
      // NOT AuthState::Error on failure. That enum means "authentication
      // failed", and the window derives `loggedIn = (state == LoggedIn)` from
      // it — so reporting a transport failure that way dumps a user whose JWT
      // is completely intact onto the sign-in screen, and it LATCHES. The auth
      // state stays LoggedIn (already set above) and the reason goes out on the
      // notice channel, which exists precisely to carry "why this app is not
      // carrying traffic" without touching auth.
      //
      // D8: "resume" REATTACHES ONLY. An app launch is not a Connect gesture,
      // so a launch that finds a live session adopts it (that is #40's whole
      // flow, unchanged) and a launch that finds none starts nothing — the
      // forensics have app-launch resumes installing capture routes on
      // machines nobody touched, and the owner's decision is click-only.
      //
      // A launch that finds none still provides when the stored mode says so:
      // the pass ends with the provider reconcile, and the provider-only
      // device installs nothing on this machine (ProvideLifecycle.h), so D8 is
      // untouched by it.
      EnsureSession("resume");
    } else {
      SetAuthState(AuthState::LoggedOut);
      // Signed out on THIS space, which on a custom-server build is a normal
      // and recoverable state rather than an error — but it is also the state
      // the app used to enter by accident every launch (see BuildNetworkSpace),
      // so say which space the answer came from.
      LogInfo("sdkhost: no stored device credentials in network space '{}' — "
              "starting signed out",
              networkSpace_->getHostName());
      // A provider-only device an earlier run left for another space's account
      // outlives the app with the service; signed out, nothing provides.
      RequestProviderReconcile("launch, signed out");
    }
    return true;
  } catch (const std::exception& e) {
    LogError("sdkhost: initialize failed: {}", e.what());
    SetAuthState(AuthState::Error, e.what());
    return false;
  }
}

// LOCK-FREE ON PURPOSE. This used to take mutex_ and read
// localState_->getByClientJwt(), which put it behind whatever else held the
// lock — and on a resume that is the detached bootstrap thread, holding mutex_
// for the WHOLE of BootstrapSession (service connect, Hello, start_tunnel:
// seconds, and on a machine with no service running, the full timeout).
// MainWindow's constructor calls this, so the main window did not appear until
// the tunnel bootstrap had finished, measured at roughly ten seconds. The
// answer to "is there a stored session" cannot be worth waiting on a network
// round trip for.
//
// loggedIn_ is written wherever the stored client jwt changes: Initialize,
// RegisterNetworkClient's success, ApplyNetworkServer's re-derive, and Logout.
// Logout clears this flag on the click. Its worker clears local state
// synchronously before releasing any sign-in waiting for that logout.
bool SdkHost::IsLoggedIn() const { return loggedIn_.load(std::memory_order_acquire); }

void SdkHost::SetAuthState(AuthState s, const std::string& error) {
  const std::uint64_t epoch = signOutRun_.Epoch();
  if (!signOutRun_.ApplyIfCurrent(epoch, [&] { authState_ = s; })) return;
  if (onAuth_) onAuth_(s, error, epoch);
}

// Auth state belongs to the attempt's original epoch, including its errors.
// Commit only atomic flags against Logout's Begin; storage stays
// under mutex_, and UI callbacks run after releasing the short epoch lock.
bool SdkHost::SetRegistrationAuthState(std::uint64_t epoch, AuthState s,
                                      const std::string& error) {
  // this device is signed in and stays so: the page that asks shows each answer itself
  if (IsAccountSignIn(epoch)) return AuthEventIsCurrent(epoch);
  if (!signOutRun_.ApplyIfCurrent(epoch, [&] {
        authState_ = s;
        if (s == AuthState::LoggedIn) loggedIn_.store(true, std::memory_order_release);
      })) return false;
  if (onAuth_) onAuth_(s, error, epoch);
  return true;
}

bool SdkHost::ContinueAuthAttempt(std::uint64_t epoch,
                                const std::function<void(AuthResult)>& done) {
  if (AuthEventIsCurrent(epoch)) return true;
  if (done) done(AuthResult{false, false, "signed out while this sign-in was pending"});
  return false;
}

void SdkHost::LoginWithPassword(const std::string& userAuth,
                                const std::string& password,
                                std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  urnet::AuthLoginWithPasswordArgs args;
  args.user_auth = userAuth;
  args.password = password;
  // an unverified account gets a numeric one-time code (macOS parity); the UI
  // routes verification_required into the verify step
  args.verify_otp_numeric = true;

  api_->authLoginWithPassword(
      args, [this, done, authEpoch](std::optional<urnet::AuthLoginWithPasswordResult> result,
                         std::optional<std::string> err) {
        if (!ContinueAuthAttempt(authEpoch, done)) return;
        if (err || !result) {
          const AuthResult r = SignInCallFailed(err, "no result");
          SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
          if (done) done(r);
          return;
        }
        // the session cap's refusal as its token, else the server's message,
        // with its words for the screen (SignInRefused)
        if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
          const AuthResult r = SignInRefused(error);
          SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
          if (done) done(r);
          return;
        }
        if (result->verification_required) {
          AuthResult r{false, true, ""};
          r.verify_send = VerifySendNoticeOf(result->verification_required->send_error);
          SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
          if (done) done(r);  // UI routes to the verify screen
          return;
        }
        if (result->network && result->network->by_jwt) {
          if (LinkedFirst(*result->network->by_jwt, authEpoch, done)) return;
          RegisterNetworkClient(*result->network->by_jwt, done, authEpoch);
        } else {
          const AuthResult r = SignInCallFailed(std::nullopt, "login returned no network");
          SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
          if (done) done(r);
        }
      });
}

void SdkHost::LoginWithCode(const std::string& authCode,
                            std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  urnet::AuthCodeLoginArgs args;
  args.auth_code = authCode;
  keyedSignIns_.fetch_add(1, std::memory_order_acq_rel);
  api_->authCodeLogin(args, [this, done, authEpoch](std::optional<urnet::AuthCodeLoginResult> result,
                                         std::optional<std::string> err) {
    keyedSignIns_.fetch_sub(1, std::memory_order_acq_rel);
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    if (err || !result) {
      const AuthResult r = SignInCallFailed(err, "no result");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      const AuthResult r = SignInRefused(error);
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    if (!result->by_jwt.empty()) {
      RegisterNetworkClient(result->by_jwt, done, authEpoch);
    } else {
      const AuthResult r = SignInCallFailed(std::nullopt, "code login returned no jwt");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
    }
  });
}

// ---- account discovery / sign-up / verify / reset ---------------------------
// macOS Authenticate/** parity. All results are delivered on SDK callback
// threads; the UI marshals onto its thread.

void SdkHost::StartLogin(const std::string& userAuth,
                         std::function<void(LoginRouting)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  urnet::AuthLoginArgs args;
  args.user_auth = userAuth;

  api_->authLogin(args, [this, userAuth, done, authEpoch](std::optional<urnet::AuthLoginResult> result,
                                               std::optional<std::string> err) {
    LoginRouting routing;
    if (!AuthEventIsCurrent(authEpoch)) {
      routing.route = LoginRoute::Error;
      routing.error = "signed out while this sign-in was pending";
      if (done) done(routing);
      return;
    }
    routing.userAuth = userAuth;
    if (err || !result) {
      const AuthResult failed = SignInCallFailed(err, "no result");
      routing.route = LoginRoute::Error;
      routing.error = failed.error;
      routing.refusalText = failed.refusalText;
      routing.signInFailureKind = failed.signInFailureKind;
      if (done) done(routing);
      return;
    }
    if (result->user_auth && !result->user_auth->empty()) {
      routing.userAuth = *result->user_auth;  // the normalized echo
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      const AuthResult refused = SignInRefused(error);
      routing.route = LoginRoute::Error;
      routing.error = refused.error;
      routing.refusalText = refused.refusalText;
      if (done) done(routing);
      return;
    }
    // a jwt straight from discovery (not the user-auth path, but handle it)
    if (result->network && !result->network->by_jwt.empty()) {
      const std::function<void(AuthResult)> routedDone = [done](AuthResult r) {
        LoginRouting routed;
        routed.route = r.ok ? LoginRoute::Login : LoginRoute::Error;
        routed.error = r.error;
        routed.refusalText = r.refusalText;
        if (done) done(routed);
      };
      if (LinkedFirst(result->network->by_jwt, authEpoch, routedDone)) return;
      RegisterNetworkClient(result->network->by_jwt, routedDone, authEpoch);
      return;
    }
    if (result->auth_allowed && !result->auth_allowed->empty()) {
      const auto& allowed = *result->auth_allowed;
      if (std::find(allowed.begin(), allowed.end(), "password") != allowed.end()) {
        routing.route = LoginRoute::Password;
      } else {
        // the account exists under another sign-in method (e.g. a wallet)
        routing.route = LoginRoute::IncorrectAuth;
        for (const auto& method : allowed) {
          if (!routing.authAllowed.empty()) routing.authAllowed += ", ";
          routing.authAllowed += method;
        }
      }
      if (done) done(routing);
      return;
    }
    // unknown user auth: create a new network
    routing.route = LoginRoute::Create;
    if (done) done(routing);
  });
}

void SdkHost::CreateNetwork(const CreateNetworkParams& params,
                            std::function<void(AuthResult)> done) {
  std::uint64_t authEpoch = signOutRun_.Epoch();
  if (params.useWalletAuth || params.useAuthJwt) {
    std::scoped_lock lock(mutex_);
    authEpoch = params.useWalletAuth ? pendingWalletEpoch_ : pendingAuthEpoch_;
  }
  if (!ContinueAuthAttempt(authEpoch, done)) return;
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  if (params.useWalletAuth) {
    std::optional<urnet::WalletAuthArgs> identity;
    {
      std::scoped_lock lock(mutex_);
      identity = pendingWalletAuth_;
    }
    if (!identity) {
      const AuthResult r = SignInCallFailed(std::nullopt, "no wallet sign-in is pending");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }

    const std::string blockchain = identity->blockchain.value_or(std::string());
    const std::string expectedAddress =
        identity->wallet_address.value_or(std::string());
    // The creation is a wallet flow from here: it supersedes any other at once, and
    // its challenge opens the bridge only while it is still the current flow.
    const uint64_t flow = CancelPendingWalletFlows("superseded by wallet network creation");
    if (blockchain == urnet::TAO) {
      // a second proof with the same wallet, bound to the same address (the
      // session refuses another signing account)
      const std::string walletId = pendingBittensorWalletId_.empty()
                                       ? std::string(bittensor::kWalletTalisman)
                                       : pendingBittensorWalletId_;
      BeginBittensorProof(
          flow, walletId, std::string(bittensor::kPurposeCreate), expectedAddress,
          [this, params, identity = *identity, flow, authEpoch,
           done = std::move(done)](BittensorProofOutcome outcome) mutable {
            if (!outcome.ok) {
              if (!walletFlows_.IsCurrent(flow)) {
                // another wallet flow superseded the creation; the auth state is its
                if (done) done({false, false, outcome.error});
                return;
              }
              AuthResult r{false, false, outcome.error};
              SetRegistrationAuthState(authEpoch, AuthState::LoggedOut, r.error);
              if (done) done(r);
              return;
            }
            auto createAuth = identity;
            createAuth.wallet_address = outcome.proof.Address;
            createAuth.wallet_message = outcome.proof.Message;
            createAuth.wallet_signature = outcome.proof.Signature;
            SubmitCreateNetwork(params, std::move(createAuth), std::move(done), authEpoch);
          });
      return;
    }
    RequestWalletChallenge(
        blockchain, expectedAddress, std::string(),
        [this, params, identity = *identity, expectedAddress, blockchain, flow, authEpoch,
         done = std::move(done)](std::optional<std::string> message,
                                 std::string error) mutable {
      if (!walletFlows_.IsCurrent(flow)) {
        // Another wallet flow took the bridge meanwhile. Nothing waits in a slot
        // for this creation, so it answers its own caller; the auth state is the
        // newer flow's to move.
        LogWarn("sdkhost: a superseded network creation's wallet challenge arrived, dropping it");
        if (done) done({false, false, "superseded by another wallet request"});
        return;
      }
      if (!message) {
        AuthResult r{false, false,
                     error.empty() ? "could not fetch wallet challenge" : error};
        SetRegistrationAuthState(authEpoch, AuthState::LoggedOut, r.error);
        if (done) done(r);
        return;
      }

      walletSignMessage_ = *message;
      walletSignDone_ =
          [this, params, identity, expectedAddress, message = *message, authEpoch,
           done = std::move(done)](bool ok, std::string publicKey,
                                   std::string signature,
                                   std::string signError) mutable {
        if (!ok) {
          AuthResult r{false, false,
                       signError.empty() ? "wallet signing failed" : signError};
          SetRegistrationAuthState(authEpoch, AuthState::LoggedOut, r.error);
          if (done) done(r);
          return;
        }
        if (publicKey != expectedAddress) {
          AuthResult r{false, false,
                       "wallet account changed; use the same account to create the network"};
          SetRegistrationAuthState(authEpoch, AuthState::LoggedOut, r.error);
          if (done) done(r);
          return;
        }

        auto createAuth = identity;
        createAuth.wallet_address = publicKey;
        createAuth.wallet_message = message;
        createAuth.wallet_signature = signature;
        SubmitCreateNetwork(params, std::move(createAuth), std::move(done), authEpoch);
      };

      wallet_.SignMessage(*message);
    });
    return;
  }

  SubmitCreateNetwork(params, std::nullopt, std::move(done), authEpoch);
}

void SdkHost::SubmitCreateNetwork(const CreateNetworkParams& params,
                                  std::optional<urnet::WalletAuthArgs> walletAuth,
                                  std::function<void(AuthResult)> done,
                                  std::uint64_t authEpoch) {
  if (!ContinueAuthAttempt(authEpoch, done)) return;
  urnet::NetworkCreateArgs args;
  // the provider of a sign-up with an identity token, whose refusal shows the
  // server's words or the provider's own line (SignInRefusalWords); "" for a
  // sign-up with an email or a wallet, whose refusal is the server's message
  std::string ssoProvider;
  // the request is kept as it is sent, until its sign-up has an answer, with
  // the identity it signs up
  KeptSignUp kept;
  kept.epoch = authEpoch;
  ApplySignupPreferences(args);
  args.user_name = std::string();
  args.network_name = params.networkName;
  args.terms = params.terms;
  args.verify_use_numeric = true;
  if (params.useWalletAuth) {
    if (!walletAuth) {
      const AuthResult r = SignInCallFailed(std::nullopt, "no wallet sign-in is pending");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    kept.walletAddress = walletAuth->wallet_address.value_or(std::string());
    args.wallet_auth = std::move(walletAuth);
    // a signature from another account than the address comes back as
    // result.error.code (a 401 error otherwise)
    args.result_errors = true;
  } else if (params.useAuthJwt) {
    std::scoped_lock lock(mutex_);
    if (!pendingAuthJwt_) {
      const AuthResult r = SignInCallFailed(std::nullopt, "no SSO sign-in is pending");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    ssoProvider = pendingAuthJwtType_.empty() ? std::string("google") : pendingAuthJwtType_;
    args.auth_jwt_type = ssoProvider;
    args.auth_jwt = *pendingAuthJwt_;
    kept.authJwt = *pendingAuthJwt_;
  } else {
    args.user_auth = params.userAuth;
    args.password = params.password;
    kept.userAuth = params.userAuth;
  }
  if (!params.referralCode.empty()) args.referral_code = params.referralCode;

  kept.args = std::move(args);
  kept.ssoProvider = ssoProvider;
  SendNetworkCreate(std::move(kept), std::move(done));
}

void SdkHost::SendNetworkCreate(KeptSignUp kept, std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = kept.epoch;
  const std::string ssoProvider = kept.ssoProvider;
  const urnet::NetworkCreateArgs args = kept.args;
  std::uint64_t serial = 0;
  {
    std::scoped_lock lock(refusedSignInMutex_);
    serial = ++keptSignUpSerial_;
    kept.serial = serial;
    keptSignUp_ = std::move(kept);
  }

  api_->networkCreate(args, [this, done, authEpoch, ssoProvider, serial](
                                std::optional<urnet::NetworkCreateResult> result,
                                std::optional<std::string> err) {
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    if (err || !result) {
      // No answer: the sdk keeps the sign-up to resume with its first key, and
      // the request stays kept for the step's resend (ResendCreateNetwork).
      const AuthResult r = SignInCallFailed(err, "no result");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // an answer: the sign-up is decided, and its request is no longer kept
    {
      std::scoped_lock lock(refusedSignInMutex_);
      if (keptSignUp_ && keptSignUp_->serial == serial) keptSignUp_.reset();
    }
    // the session cap's refusal as its token, else the server's message: for a
    // sign-up with an identity token its words or the provider's own line
    // (SignInRefusalWords)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      // the server's words for the screen (SignInRefused); a sign-up with an
      // identity token shows the provider's own line for none
      AuthResult r = SignInRefused(error);
      if (!ssoProvider.empty() && !sessionlimit::SignInRefusalKey(error)) {
        r.error = SignInRefusalWords(ssoProvider, error);
        r.refusalText = r.error;
      }
      SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);  // a form error, not a session error
      if (done) done(r);
      return;
    }
    if (result->verification_required) {
      AuthResult r{false, true, ""};
      r.verify_send = VerifySendNoticeOf(result->verification_required->send_error);
      SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
      if (done) done(r);  // the UI routes to the verify step
      return;
    }
    if (result->network && result->network->by_jwt && !result->network->by_jwt->empty()) {
      bool current = false;
      {
        std::scoped_lock lock(mutex_);
        current = AuthEventIsCurrent(authEpoch);
        // consumed by this create, or unused by it
        if (current) {
          pendingWalletAuth_.reset();
          pendingAuthJwt_.reset();
          pendingAuthJwtType_.clear();
        }
      }
      if (!current) {
        ContinueAuthAttempt(authEpoch, done);
        return;
      }
      // the account is made: its token is saved before the client step
      // (owner decision 10)
      SaveNewAccountSignIn(*result->network->by_jwt, false);
      if (LinkedFirst(*result->network->by_jwt, authEpoch, done)) return;
      RegisterNetworkClient(*result->network->by_jwt, done, authEpoch);
      return;
    }
    const AuthResult r = SignInCallFailed(std::nullopt, "create network returned no network");
    SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
    if (done) done(r);
  });
}

void SdkHost::VerifyCode(const std::string& userAuth, const std::string& code,
                         std::function<void(AuthResult)> done, bool newAccount) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  urnet::AuthVerifyArgs args;
  args.user_auth = userAuth;
  args.verify_code = code;

  api_->authVerify(args, [this, done, authEpoch, newAccount](std::optional<urnet::AuthVerifyResult> result,
                                      std::optional<std::string> err) {
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    if (err || !result) {
      AuthResult r = SignInCallFailed(err, "no result");
      // the sdk's kind of the failed verify, which the step words itself:
      // the very error text this callback was handed, which the sdk reads by
      // the error it handed out (a 429, no answer, a 503)
      r.verifyRefusalKind = urnet::verifyRefusalKindForError(err, result.has_value(), std::string(),
                                                             std::string());
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      AuthResult r = SignInRefused(error);
      r.verifyRefusalKind = urnet::verifyRefusalKindForError(
          std::nullopt, true, result->error->code.value_or(std::string()), error);
      // a wrong code or the session cap, not a session error
      SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
      if (done) done(r);
      return;
    }
    if (result->network && !result->network->by_jwt.empty()) {
      // a new account's token is saved before the client step (owner
      // decision 10)
      if (newaccount::SavesOnVerify(newAccount)) SaveNewAccountSignIn(result->network->by_jwt, false);
      if (LinkedFirst(result->network->by_jwt, authEpoch, done)) return;
      RegisterNetworkClient(result->network->by_jwt, done, authEpoch);
      return;
    }
    AuthResult r = SignInCallFailed(std::nullopt, "verify returned no network");
    r.verifyRefusalKind =
        urnet::verifyRefusalKindForError(r.error, false, std::string(), std::string());
    SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
    if (done) done(r);
  });
}

void SdkHost::ResendVerifyCode(const std::string& userAuth,
                               std::function<void(VerifySendNotice)> done) {
  urnet::AuthVerifySendArgs args;
  args.user_auth = userAuth;
  args.use_numeric = true;
  // a code the server did not send comes back as result.error; a server that
  // predates the flag answers an error status instead
  args.result_errors = true;
  api_->authVerifySend(args, [done](std::optional<urnet::AuthVerifySendResult> result,
                                    std::optional<std::string> err) {
    if (!done) return;
    if (err || !result) {
      // the sdk's kind of the call's failure, read here, never its text
      done(VerifySendNoticeForFailure(apierror::FailureOf(err)));
      return;
    }
    done(VerifySendNoticeOf(result->error));
  });
}

void SdkHost::SendPasswordResetLink(const std::string& userAuth,
                                    std::function<void(VerifySendNotice)> done) {
  urnet::AuthPasswordResetArgs args;
  args.user_auth = userAuth;
  // a link the server did not send comes back as result.error; a server that
  // predates the flag answers an error status instead
  args.result_errors = true;
  api_->authPasswordReset(args, [done](std::optional<urnet::AuthPasswordResetResult> result,
                                       std::optional<std::string> err) {
    if (err || !result) {
      LogWarn("sdkhost: authPasswordReset failed: {}", err ? *err : std::string());
      // the sdk's kind of the call's failure, read here, never its text
      if (done) done(VerifySendNoticeForFailure(apierror::FailureOf(err)));
      return;
    }
    if (done) done(VerifySendNoticeOf(result->error));
  });
}

// ---- seedphrase -------------------------------------------------------------
// macOS LoginSeedphrase / CreateNetworkInstant parity. A seedphrase is the whole
// credential and has no reset path, so: it is never written to the log, never
// persisted by this app, and the instant-account flow refuses to leave a live
// session behind a seedphrase the user has not been shown.

namespace {

// lowercase, trimmed, single-spaced — the normalization every client applies
// before sending a seedphrase, so a phrase pasted with newlines or double
// spaces authenticates (macOS LoginSeedphraseViewModel.normalizedSeedphrase).
std::string NormalizeSeedphrase(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  bool pendingSpace = false;
  for (unsigned char c : raw) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      pendingSpace = !out.empty();
      continue;
    }
    if (pendingSpace) {
      out.push_back(' ');
      pendingSpace = false;
    }
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

}  // namespace

void SdkHost::LoginWithSeedphrase(const std::string& seedphrase,
                                  std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  urnet::AuthLoginArgs args;
  args.seedphrase = NormalizeSeedphrase(seedphrase);

  // NOTE: nothing on any path below may echo the args. An error log that
  // included the request would put the credential in a file on disk.
  api_->authLogin(args, [this, done, authEpoch](std::optional<urnet::AuthLoginResult> result,
                                     std::optional<std::string> err) {
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    if (err || !result) {
      const AuthResult r = SignInCallFailed(err, "no result");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      // a wrong phrase is a form error, not a session error
      const AuthResult r = SignInRefused(error);
      SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
      if (done) done(r);
      return;
    }
    if (result->network && !result->network->by_jwt.empty()) {
      if (LinkedFirst(result->network->by_jwt, authEpoch, done)) return;
      RegisterNetworkClient(result->network->by_jwt, done, authEpoch);
      return;
    }
    const AuthResult r = SignInCallFailed(std::nullopt, "seedphrase login returned no network");
    SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
    if (done) done(r);
  });
}

void SdkHost::CreateInstantAccount(std::function<void(InstantAccount)> done) {
  const std::uint64_t authEpoch = signOutRun_.Epoch();
  // NO user_auth, password, auth_jwt or wallet_auth: that combination is what
  // makes the server mint a seedphrase-secured network and return the phrase.
  urnet::NetworkCreateArgs args;
  ApplySignupPreferences(args);
  args.terms = true;  // the form's button is gated on the terms consent

  api_->networkCreate(args, [this, done, authEpoch](std::optional<urnet::NetworkCreateResult> result,
                                         std::optional<std::string> err) {
    InstantAccount out;
    if (!AuthEventIsCurrent(authEpoch)) {
      out.error = "signed out while this sign-in was pending";
      if (done) done(out);
      return;
    }
    if (err || !result) {
      const AuthResult failed = SignInCallFailed(err, "no result");
      out.error = failed.error;
      out.refusalText = failed.refusalText;
      out.signInFailureKind = failed.signInFailureKind;
      out.failure = failed.failure;
      if (done) done(out);
      return;
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      const AuthResult refused = SignInRefused(error);
      out.error = refused.error;
      out.refusalText = refused.refusalText;
      if (done) done(out);
      return;
    }
    if (result->verification_required) {
      // An instant account carries no user auth, so there is nothing to verify
      // and no step that could take a code. Say so rather than routing the user
      // to a dead verify screen (macOS parity).
      out.error = "the server asked to verify an account with no user auth";
      if (done) done(out);
      return;
    }
    if (!result->seedphrase || result->seedphrase->empty()) {
      // Refuse to register. A network whose only credential never reached the
      // user is an account nobody can ever get back into.
      out.error = "instant account returned no seedphrase";
      if (done) done(out);
      return;
    }
    if (!result->network || !result->network->by_jwt || result->network->by_jwt->empty()) {
      out.error = "instant account returned no network";
      if (done) done(out);
      return;
    }
    bool current = false;
    {
      std::scoped_lock lock(mutex_);
      current = AuthEventIsCurrent(authEpoch);
      if (current) {
        pendingInstantJwt_ = *result->network->by_jwt;
        pendingInstantEpoch_ = authEpoch;
      }
    }
    if (!current) {
      out.error = "signed out while this sign-in was pending";
      if (done) done(out);
      return;
    }
    // the account is made: its token is saved before its phrase shows, marked
    // unconfirmed (owner decision 10); the phrase never is
    SaveNewAccountSignIn(*result->network->by_jwt, true);
    out.ok = true;
    out.seedphrase = *result->seedphrase;
    if (done) done(out);
  });
}

void SdkHost::ConfirmInstantAccount(std::function<void(AuthResult)> done) {
  // the confirm takes mutex_, which a pass holds through a bring-up, and the
  // registration takes it again: on the write worker, after the writes asked
  // before it, never on the ui thread that asks
  PostWrite("confirm the instant account", [this, done = std::move(done)] {
    std::string jwt;
    std::uint64_t authEpoch = 0;
    {
      std::scoped_lock lock(mutex_);
      if (!pendingInstantJwt_) {
        if (done) done({false, false, "no instant account is pending"});
        return;
      }
      jwt = *pendingInstantJwt_;
      authEpoch = pendingInstantEpoch_;
      pendingInstantJwt_.reset();
    }
    // the sheet's confirm: the phrase was saved (owner decision 10)
    NoteRecoveryPhraseConfirmed(jwt);
    SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
    if (LinkedFirst(jwt, authEpoch, done)) return;
    RegisterNetworkClient(jwt, done, authEpoch);
  });
}

void SdkHost::DiscardInstantAccount() {
  std::scoped_lock lock(mutex_);
  pendingInstantJwt_.reset();
}

// ---- a sign-up whose answer was lost, a network whose client step failed ----

std::optional<SdkHost::WaitingSignUp> SdkHost::WaitingSignUpOf(bool seedphrase) {
  if (!api_) return std::nullopt;
  std::optional<urnet::PendingSignUp> pending;
  try {
    pending = api_->pendingSignUp(seedphrase);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the waiting sign-up could not be read: {}", e.what());
    return std::nullopt;
  }
  if (!pending) return std::nullopt;
  WaitingSignUp out;
  out.remainingMillis = apierror::MillisOf(pending->remaining_millis);
  out.productUpdates = !pending->product_updates_opt_out;
  out.referralCode = apierror::StringOf(pending->referral_code);
  out.networkName = apierror::StringOf(pending->network_name);
  if (out.remainingMillis <= 0) return std::nullopt;
  return out;
}

bool SdkHost::CreateWaitsFor(const CreateNetworkParams& params) {
  std::string authJwt;
  std::string walletAddress;
  if (params.useWalletAuth || params.useAuthJwt) {
    std::scoped_lock lock(mutex_);
    if (params.useAuthJwt && pendingAuthJwt_) authJwt = *pendingAuthJwt_;
    if (params.useWalletAuth && pendingWalletAuth_) {
      walletAddress = pendingWalletAuth_->wallet_address.value_or(std::string());
    }
  }
  {
    std::scoped_lock lock(refusedSignInMutex_);
    if (!keptSignUp_) return false;
    const KeptSignUp& kept = *keptSignUp_;
    const bool same = params.useWalletAuth ? !walletAddress.empty() && kept.walletAddress == walletAddress
                      : params.useAuthJwt  ? !authJwt.empty() && kept.authJwt == authJwt
                                           : !params.userAuth.empty() && kept.userAuth == params.userAuth;
    if (!same) return false;
  }
  return WaitingSignUpOf(false).has_value();
}

void SdkHost::ResendCreateNetwork(std::function<void(AuthResult)> done) {
  std::optional<KeptSignUp> kept;
  {
    std::scoped_lock lock(refusedSignInMutex_);
    kept = keptSignUp_;
  }
  if (!kept) {
    const AuthResult r = SignInCallFailed(std::nullopt, "no sign-up waits to be sent again");
    if (done) done(r);
    return;
  }
  if (!ContinueAuthAttempt(kept->epoch, done)) return;
  LogInfo("sdkhost: the waiting sign-up's request is sent again, as it was sent");
  SetRegistrationAuthState(kept->epoch, AuthState::Authenticating);
  SendNetworkCreate(std::move(*kept), std::move(done));
}

void SdkHost::DiscoverKeptSignUp(std::function<void(signup::Discovery)> done) {
  std::optional<KeptSignUp> kept;
  {
    std::scoped_lock lock(refusedSignInMutex_);
    kept = keptSignUp_;
  }
  if (!kept) {
    if (done) done(signup::Discovery::NoAccount);
    return;
  }
  // a definitive discovery ends the kept request: a new one starts from the
  // form, or the account signs in
  const std::uint64_t serial = kept->serial;
  auto decided = [this, serial, done](signup::Discovery discovery) {
    if (discovery != signup::Discovery::Failed) {
      std::scoped_lock lock(refusedSignInMutex_);
      if (keptSignUp_ && keptSignUp_->serial == serial) keptSignUp_.reset();
    }
    if (done) done(discovery);
  };
  if (!kept->walletAddress.empty()) {
    // the create spent the wallet's signature: a wallet signs in again
    // (owner decision 6)
    decided(signup::Discovery::WalletSignInAgain);
    return;
  }
  if (!kept->authJwt.empty()) {
    LogInfo("sdkhost: a waiting sign-up's identity token signs in to find its account");
    AuthLoginWithSso(kept->ssoProvider, kept->authJwt, [decided](AuthResult r) {
      decided(r.ok ? signup::Discovery::SignedIn
              : r.auth_needs_network ? signup::Discovery::NoAccount
                                     : signup::Discovery::Failed);
    }, kept->epoch);
    return;
  }
  LogInfo("sdkhost: a waiting sign-up's user auth is discovered to find its account");
  StartLogin(kept->userAuth, [decided](LoginRouting routing) {
    switch (routing.route) {
      case LoginRoute::Login: decided(signup::Discovery::SignedIn); return;
      case LoginRoute::Password:
      case LoginRoute::Verify:
      case LoginRoute::IncorrectAuth: decided(signup::Discovery::SignIn); return;
      case LoginRoute::Create: decided(signup::Discovery::NoAccount); return;
      case LoginRoute::Error: decided(signup::Discovery::Failed); return;
    }
    decided(signup::Discovery::Failed);
  });
}

bool SdkHost::HasUnregisteredSignIn() const {
  std::scoped_lock lock(refusedSignInMutex_);
  return unregisteredSignIn_.has_value();
}

bool SdkHost::UnregisteredSignInIsNewAccount() const {
  std::string byJwt;
  {
    std::scoped_lock lock(refusedSignInMutex_);
    if (!unregisteredSignIn_) return false;
    byJwt = unregisteredSignIn_->byJwt;
  }
  std::scoped_lock lock(newAccountMutex_);
  return newAccount_ && !byJwt.empty() && newAccount_->byJwt == byJwt;
}

// ---- signing in through a Team's own provider (TeamSignIn.h) ----------------

AuthResult SdkHost::SignInRefused(const std::string& error) {
  // an Owner whom the Team's own provider keeps out may repair it: the sdk has the
  // server's word for that, once
  if (error == teamsignin::kRequired && onTeamRepair_ && api().getTeamRepair()) onTeamRepair_();
  return urnw::SignInRefused(error);
}

bool SdkHost::LinkedFirst(const std::string& byJwt, std::uint64_t authEpoch,
                          const std::function<void(AuthResult)>& done) {
  return linksOwnSignIn_ && linksOwnSignIn_(byJwt, authEpoch, done);
}

urnet::TeamLoginViewController SdkHost::OpenTeamLogin() {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return {};
  return networkSpace_->getApi().openTeamLoginViewController(urnet::OAuthPlatformWindows);
}

urnet::TeamRepairViewController SdkHost::OpenTeamRepair() {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return {};
  return networkSpace_->getApi().openTeamRepairViewController();
}

void SdkHost::FinishSignIn(const std::string& byJwt, std::uint64_t authEpoch,
                           std::function<void(AuthResult)> done) {
  // the registration takes mutex_: never on the ui thread that asks (ConfirmInstantAccount)
  PostWrite("sign in after the Team's provider", [this, byJwt, authEpoch, done = std::move(done)] {
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
    RegisterNetworkClient(byJwt, done, authEpoch);
  });
}

void SdkHost::RefuseSignIn(std::uint64_t authEpoch, const std::function<void(AuthResult)>& done) {
  SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);  // a form error, not a session error
  if (done) done(urnw::SignInRefused(teamsignin::kOwnEnded));
}

void SdkHost::RetryRegistration(std::function<void(AuthResult)> done) {
  // the registration takes mutex_, which a pass holds through a bring-up: on
  // the write worker, never on the ui thread that asks (ConfirmInstantAccount)
  PostWrite("register the kept sign-in", [this, done = std::move(done)] {
    std::optional<UnregisteredSignIn> kept;
    {
      std::scoped_lock lock(refusedSignInMutex_);
      kept = unregisteredSignIn_;
    }
    if (!kept) {
      if (done) done(AuthResult{false, false, "no sign-in waits for this device's client"});
      return;
    }
    if (!ContinueAuthAttempt(kept->epoch, done)) return;
    LogInfo("sdkhost: the kept sign-in's client step runs again");
    SetRegistrationAuthState(kept->epoch, AuthState::Authenticating);
    RegisterNetworkClient(kept->byJwt, done, kept->epoch);
  });
}

// ---- a new account's saved sign-in (NewAccountSignIn.h, owner decision 10) ----

void SdkHost::SaveNewAccountSignIn(const std::string& byJwt, bool phraseUnconfirmed) {
  const std::string networkId = JwtClaimString(byJwt, "network_id").value_or(std::string());
  std::scoped_lock lock(newAccountMutex_);
  newAccount_ =
      newaccount::AfterCreated(newAccount_, newAccountHostName_, networkId, byJwt, phraseUnconfirmed);
  StoreNewAccountLocked();
  LogInfo("sdkhost: a new account's sign-in is saved{}",
          phraseUnconfirmed ? ", its recovery phrase not yet confirmed" : "");
}

void SdkHost::NoteNewAccountSignedIn(const std::string& byJwt) {
  const std::string networkId = JwtClaimString(byJwt, "network_id").value_or(std::string());
  std::scoped_lock lock(newAccountMutex_);
  if (!newAccount_) return;
  newAccount_ = newaccount::AfterSignedIn(newAccount_, networkId);
  StoreNewAccountLocked();
}

void SdkHost::NoteRecoveryPhraseConfirmed(const std::string& byJwt) {
  const std::string networkId = JwtClaimString(byJwt, "network_id").value_or(std::string());
  std::scoped_lock lock(newAccountMutex_);
  if (!newAccount_) return;
  newAccount_ = newaccount::AfterPhraseConfirmed(newAccount_, networkId);
  StoreNewAccountLocked();
}

void SdkHost::ClearNewAccountSignIn() {
  std::scoped_lock lock(newAccountMutex_);
  newAccount_.reset();
  StoreNewAccountLocked();
}

void SdkHost::StoreNewAccountLocked() {
  if (!newAccount_) {
    RemoveNewAccountFile();
    return;
  }
  // in memory either way: a file that could not be written loses only the
  // restart
  if (!WriteNewAccountFile(*newAccount_)) {
    LogWarn("sdkhost: a new account's sign-in could not be saved to disk");
  }
}

void SdkHost::LoadNewAccountSignInLocked(const std::string& hostName, bool clientStored,
                                         const std::string& storedByJwt) {
  newaccount::Offer offer;
  std::string byJwt;
  {
    std::scoped_lock lock(newAccountMutex_);
    newAccountHostName_ = hostName;
    std::optional<newaccount::Record> record = ReadNewAccountFile();
    // another space's record is that space's to lose
    if (record && record->hostName != hostName) record.reset();
    // a client stored for the record's account: its client step went through
    if (record && clientStored && !record->byJwt.empty()) {
      record = newaccount::AfterSignedIn(
          record, JwtClaimString(storedByJwt, "network_id").value_or(std::string()));
    }
    newAccount_ = record;
    StoreNewAccountLocked();
    offer = newaccount::OfferFor(newAccount_, hostName, clientStored, std::string_view());
    if (offer.finishSigningIn) byJwt = newAccount_->byJwt;
  }
  if (offer.finishSigningIn) {
    std::scoped_lock lock(refusedSignInMutex_);
    unregisteredSignIn_ = UnregisteredSignIn{byJwt, signOutRun_.Epoch()};
    LogInfo("sdkhost: a new account's saved sign-in has no device client yet: the sign-in "
            "page offers to finish it");
  }
}

bool SdkHost::RecoveryPhraseUnconfirmed() {
  if (!IsLoggedIn()) return false;
  const std::string networkId =
      JwtClaimString(StoredClaimsJwt(), "network_id").value_or(std::string());
  std::scoped_lock lock(newAccountMutex_);
  return newaccount::OfferFor(newAccount_, newAccountHostName_, true, networkId).showPhrase;
}

void SdkHost::RegenerateSeedphrase(
    std::function<void(std::string phrase, apierror::ApiFailure failure)> done) {
  if (!api_) {
    if (done) done(std::string(), apierror::ApiFailure{});
    return;
  }
  // NOTE: nothing below may log the answer: it is the account's new phrase,
  // its only copy outside the sheet that shows it once
  api_->regenerateSeedphrase(
      urnet::RegenerateSeedphraseArgs{},
      [done](std::optional<urnet::RegenerateSeedphraseResult> result,
             std::optional<std::string> err) {
        if (!done) return;
        if (err || !result) {
          // the sdk's kind of the call's own err, read here in its callback
          done(std::string(), apierror::FailureOf(err));
          return;
        }
        if (result->error || result->seedphrase.empty()) {
          LogInfo("sdkhost: a new recovery phrase was refused");
          done(std::string(), apierror::ApiFailure{});
          return;
        }
        std::string phrase = std::move(result->seedphrase);
        done(std::move(phrase), apierror::ApiFailure{});
      });
}

void SdkHost::ConfirmRegeneratedPhrase() {
  NoteRecoveryPhraseConfirmed(StoredClaimsJwt());
}

// ---- network server (iOS NetworkServerSheet parity) ------------------------

SdkHost::NetworkServer SdkHost::CurrentNetworkServer() {
  std::scoped_lock lock(mutex_);
  NetworkServer out;
  out.managerAvailable = spaceManager_.has_value();
  // The same resolution BuildNetworkSpace does, so "Use default network" means
  // the network this process was started against and not, silently, production.
  out.defaultHostName = EnvVar(L"URNETWORK_NETWORK_HOST");
  if (out.defaultHostName.empty()) out.defaultHostName = std::string(ids::kNetworkSpaceHostName);
  if (!networkSpace_) return out;
  try {
    out.hostName = networkSpace_->getHostName();
    out.apiUrl = networkSpace_->getApiUrl();
    out.connectUrl = networkSpace_->getPlatformUrl();
    out.configuredApiUrl = networkSpace_->getConfiguredApiUrl();
    out.configuredConnectUrl = networkSpace_->getConfiguredPlatformUrl();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read network space failed: {}", e.what());
  }
  return out;
}

bool SdkHost::ApplyNetworkServer(const std::string& hostName, const std::string& apiUrl,
                                 const std::string& connectUrl) {
  if (hostName.empty()) return false;
  // Another server is another account and another page to sign in on: an armed Google or
  // Apple attempt (or a wallet's) belongs to the server it began on, and is answered and
  // dropped here, before mutex_ like every caller of CancelPendingWalletFlows.
  CancelPendingWalletFlows("superseded by a network change");
  // A sign-out's tail still runs over the old space's state: no switch until it
  // has ended (SignOutRun.h). The sign-in sheet that asks shows only after its
  // LoggedOut, so this is the gap before its end.
  if (signOutRun_.Running()) {
    LogInfo("sdkhost: network switch refused: a sign-out is still ending");
    return false;
  }
  bool ok = false;
  bool loggedIn = false;
  {
    std::scoped_lock lock(mutex_);
    if (!spaceManager_) return false;

    // A different space is a different LocalState and so a different stored
    // jwt: the running session belongs to the OLD server and cannot survive it.
    if (device_) {
      try {
        TeardownSessionLocked();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: teardown before network switch failed: {}", e.what());
      }
    }
    {
      std::scoped_lock nameLock(networkNameVcMutex_);
      networkNameSub_.reset();
      if (networkNameVc_) {
        try {
          networkNameVc_->stop();
          networkNameVc_->close();
        } catch (...) {
        }
        networkNameVc_.reset();
      }
    }
    pendingWalletAuth_.reset();
    pendingAuthJwt_.reset();
    pendingAuthJwtType_.clear();
    pendingInstantJwt_.reset();
    // another space's sign-ups and tokens: a kept request, an unregistered
    // sign-in
    {
      std::scoped_lock keptLock(refusedSignInMutex_);
      keptSignUp_.reset();
      unregisteredSignIn_.reset();
    }
    // and a new account's saved sign-in (owner decision 10)
    ClearNewAccountSignIn();

    try {
      const bool official = (hostName == std::string(ids::kNetworkSpaceHostName));

      urnet::NetworkSpaceKey key;
      key.host_name = hostName;
      key.env_name = std::string(ids::kNetworkSpaceEnvName);

      // The same value set BuildNetworkSpace writes, with the host-dependent
      // parts varied (iOS DeviceManager.applyNetworkSpace parity), and written
      // over what the space stores under this key, because these values
      // replace the stored ones whole: what the user saved in that space -- its
      // extender settings, private extender, bootstrap DNS-over-HTTPS servers
      // and VLESS server, each edited on its own screen -- survives applying
      // the domain or its urls again. A host never applied before has none.
      // Only the host's values and the url overrides change
      // (NetworkSpaceStartup.h ServerSpaceValuesOver).
      const urnet::NetworkSpaceValues values = netspace::ServerSpaceValuesOver(
          StoredSpaceValuesLocked(key).value_or(urnet::NetworkSpaceValues{}), official, hostName,
          apiUrl, connectUrl);

      networkSpace_ = spaceManager_->updateNetworkSpaceValues(key, values);
      spaceManager_->setActiveNetworkSpace(*networkSpace_);
      // and its start gate (StartGate)
      RenewStartGateLocked();

      // Everything derived from the space has to be re-derived: the Api talks
      // to the new host, and the LocalState holds the new host's jwt.
      api_ = networkSpace_->getApi();
      BindApiLocked();
      asyncLocalState_ = networkSpace_->getAsyncLocalState();
      localState_ = asyncLocalState_->getLocalState();
      PublishLocalStateReadLocked();
      WatchAppearanceLocked();
      WatchAdvancedLocked();
      OpenStoredSplitControllersLocked();
      events_ = std::make_unique<ClientEventQueue>(networkSpace_->handle(), appVersion_,
                                                   ClientEventLocale());
      // the new space's re-engagement state, in its own local state dir: the
      // controller reschedules from it at the auth push below
      OpenReengageLocked();
      OpenNetworkNameVcLocked();
      // The new space's stored sign-in, from one snapshot and published before
      // the auth push below, as Initialize() reads it and for its reasons: the
      // sheet that asks is on the signed-out screen, and a space signed out has
      // no device, sign-in or renewal writing its auth state.
      const std::uint64_t storedRevision = BeginStoredSignInRead();
      StoredSignIn stored = ReadStoredSignInFrom(*localState_);
      loggedIn = !stored.byClientJwt.empty();
      loggedIn_.store(loggedIn, std::memory_order_release);
      // the new space's name for a new account's saved sign-in
      LoadNewAccountSignInLocked(networkSpace_->getHostName(), loggedIn, stored.claimsJwt());
      // the new space's Api needs the new space's jwt, for the same reason
      // Initialize() does (see the note there)
      networkSpace_->restoreApiAuthorization();
      PublishStoredSignIn(storedRevision, std::move(stored));
      // and the new space's saved settings, as Initialize() reads them
      {
        const std::uint64_t settingsRevision = BeginStoredSettingsRead();
        PublishStoredSettings(settingsRevision, ReadStoredSettingsFrom(*localState_));
      }
      ok = true;
    } catch (const std::exception& e) {
      LogError("sdkhost: switch network space to '{}' failed: {}", hostName, e.what());
      ok = false;
    }
  }
  if (!ok) return false;
  LogInfo("sdkhost: active network space is now '{}' (api '{}', connect '{}')", hostName,
          apiUrl.empty() ? "derived" : apiUrl,
          connectUrl.empty() ? "derived" : connectUrl);
  // The new space's stored auth decides what the window shows. It is almost
  // always LoggedOut — a fresh server has no jwt — and saying so is the point:
  // the old session is genuinely gone.
  SetAuthState(loggedIn ? AuthState::LoggedIn : AuthState::LoggedOut);
  // the new space's local state keeps an appearance of its own (Theme.h)
  TellAppearance(StoredAppearance());
  // ...and when it is NOT LoggedOut, the app is now signed in with NO SESSION,
  // which is the state Connect could not recover from.
  //
  // This is the second half of the launch bug BuildNetworkSpace describes. Every
  // recent run on this machine went: launch into the default space (signed out,
  // no bootstrap), user re-picks their server here, `loggedIn` comes back true,
  // the shell switches to Home — and nothing anywhere created a DeviceRemote,
  // because this function's only two callers of BootstrapSession were the resume
  // thread and a fresh sign-in, and this is neither. Sign in, look connected-
  // capable, press Connect, nothing happens, no reason given.
  //
  // Either way the provider-only device follows the space: that pass ends with
  // the provider reconcile, whose request now carries the new space and jwt
  // (so the service builds a new device), and a space with no stored
  // credentials stops the one the old account was running.
  if (loggedIn) {
    EnsureSession("network server change");
  } else {
    RequestProviderReconcile("network server change, signed out");
  }
  return true;
}

void SdkHost::OpenNetworkNameVcLocked() {
  auto vc = urnet::newNetworkNameValidationViewController(*api_);
  vc.start();
  // the form reads the state itself (CreateNetworkNameCheck) when it hears of
  // a change; the listener reads only networkNameChanged_, under its own lock
  auto sub = vc.addNetworkNameCheckListener(
      [this](std::optional<urnet::NetworkNameCheckSnapshot>) {
        std::function<void()> changed;
        {
          std::scoped_lock lock(networkNameListenerMutex_);
          changed = networkNameChanged_;
        }
        if (changed) changed();
      });
  std::scoped_lock nameLock(networkNameVcMutex_);
  networkNameSub_.reset();
  if (networkNameVc_) {
    try {
      networkNameVc_->close();
    } catch (...) {
    }
  }
  networkNameVc_ = std::move(vc);
  networkNameSub_ = std::move(sub);
}

void SdkHost::SetCreateNetworkName(const std::string& networkName) {
  std::scoped_lock nameLock(networkNameVcMutex_);
  if (!networkNameVc_) return;
  try {
    networkNameVc_->setNetworkName(networkName);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: network name check edit failed: {}", e.what());
  }
}

urnet::NetworkNameCheckSnapshot SdkHost::CreateNetworkNameCheck() {
  // before Initialize there is no check: the form shows an empty name
  urnet::NetworkNameCheckSnapshot empty;
  empty.state = urnet::NetworkNameCheckStateEmpty;
  std::scoped_lock nameLock(networkNameVcMutex_);
  if (!networkNameVc_) return empty;
  try {
    return networkNameVc_->getNetworkNameCheck().value_or(empty);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: network name check read failed: {}", e.what());
    return empty;
  }
}

void SdkHost::SetCreateNetworkNameListener(std::function<void()> changed) {
  std::scoped_lock lock(networkNameListenerMutex_);
  networkNameChanged_ = std::move(changed);
}

bool SdkHost::HasPendingWalletAuth() {
  std::scoped_lock lock(mutex_);
  return pendingWalletAuth_.has_value();
}

void SdkHost::PublishLocalStateReadLocked() {
  // caller holds mutex_. the new handle is made before the lock and the old
  // one is released after it, as `read` goes
  std::shared_ptr<const urnet::LocalState> read;
  if (asyncLocalState_) {
    read = std::make_shared<const urnet::LocalState>(asyncLocalState_->getLocalState());
  }
  std::scoped_lock lock(localStateReadMutex_);
  localStateRead_.swap(read);
}

std::shared_ptr<const urnet::LocalState> SdkHost::LocalStateForRead() const {
  std::scoped_lock lock(localStateReadMutex_);
  return localStateRead_;
}

namespace {
// Set on the file worker while it stores the app's own appearance. The sdk's
// listener answers on the writer's thread, inside the write, and the theme
// already shows what the app stored: an answer told back late could undo a
// newer choice for a moment.
thread_local bool storingAppearance = false;
}  // namespace

std::string SdkHost::StoredAppearance() const {
  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
  // dark until the user chooses (Appearance.h kDefault), as the sdk answers
  if (!localState) return urnet::AppearanceDark;
  try {
    return localState->getAppearance();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the stored appearance did not read: {}", e.what());
    return urnet::AppearanceDark;
  }
}

void SdkHost::SetAppearance(std::string appearance) {
  PostFileWork("the appearance", [this, appearance = std::move(appearance)] {
    const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
    if (!localState) return;
    storingAppearance = true;
    try {
      localState->setAppearance(appearance);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: the appearance '{}' was not stored: {}", appearance, e.what());
    }
    storingAppearance = false;
  });
}

void SdkHost::SetAppearanceHandler(std::function<void(std::string appearance)> handler) {
  std::scoped_lock lock(appearanceMutex_);
  appearanceHandler_ = std::move(handler);
}

void SdkHost::WatchAppearanceLocked() {
  // caller holds mutex_. the old listener is closed after the leaf lock
  std::optional<urnet::Sub> old;
  std::optional<urnet::Sub> sub;
  if (localState_) {
    sub = localState_->addAppearanceChangeListener([this](std::string appearance) {
      if (storingAppearance) return;
      TellAppearance(std::move(appearance));
    });
  }
  std::scoped_lock lock(appearanceMutex_);
  old.swap(appearanceSub_);
  appearanceSub_.swap(sub);
}

void SdkHost::TellAppearance(std::string appearance) {
  std::function<void(std::string appearance)> handler;
  {
    std::scoped_lock lock(appearanceMutex_);
    handler = appearanceHandler_;
  }
  if (handler) handler(std::move(appearance));
}

// ---- the Advanced settings' profile (AdvancedSheet.h) ---------------------------

void SdkHost::WatchAdvancedLocked() {
  // caller holds mutex_. the old listener is closed after the leaf lock
  std::optional<urnet::Sub> old;
  std::optional<urnet::Sub> sub;
  if (localState_) {
    // a signal: build the profile that carries them again (the panel's
    // controller reads them itself)
    sub = localState_->addAdvancedProviderSettingsChangeListener([this] { RebuildPerformanceProfile(); });
  }
  {
    std::scoped_lock lock(advancedSettingsMutex_);
    old.swap(advancedSub_);
    advancedSub_.swap(sub);
  }
}

// ---- the exit filter status (sdk Device.GetExitFilterStatus) -----------------

std::string SdkHost::ExitFilterStatus() const {
  std::scoped_lock lock(exitFilterMutex_);
  return exitFilterStatus_;
}

void SdkHost::SetNameReturnHandler(std::function<void(std::string url)> handler) {
  std::scoped_lock lock(nameReturnMutex_);
  nameReturnHandler_ = std::move(handler);
}

void SdkHost::SetExitFilterStatusHandler(std::function<void(std::string status)> handler) {
  std::scoped_lock lock(exitFilterMutex_);
  exitFilterHandler_ = std::move(handler);
}

void SdkHost::BeginExitFilterStatus(std::uint64_t generation, std::uint64_t device) {
  {
    std::scoped_lock lock(exitFilterMutex_);
    exitFilterDevice_ = device;
    exitFilterGeneration_ = generation;
  }
  exitFilterReader_.Request();
}

void SdkHost::EndExitFilterStatus() {
  std::function<void(std::string status)> handler;
  {
    std::scoped_lock lock(exitFilterMutex_);
    exitFilterDevice_ = 0;
    exitFilterGeneration_ = 0;
    if (exitFilterStatus_.empty()) return;
    exitFilterStatus_.clear();
    handler = exitFilterHandler_;
  }
  if (handler) handler(std::string());
}

void SdkHost::NoteExitFilterStatus(std::uint64_t generation, std::string status) {
  std::function<void(std::string status)> handler;
  {
    std::scoped_lock lock(exitFilterMutex_);
    // a session that ended or was replaced since says nothing
    if (generation == 0 || generation != exitFilterGeneration_) return;
    if (status == exitFilterStatus_) return;
    exitFilterStatus_ = status;
    handler = exitFilterHandler_;
  }
  if (handler) handler(std::move(status));
}

void SdkHost::ReadExitFilterStatusOnWorker() {
  std::uint64_t device = 0;
  std::uint64_t generation = 0;
  {
    std::scoped_lock lock(exitFilterMutex_);
    device = exitFilterDevice_;
    generation = exitFilterGeneration_;
  }
  if (device == 0) return;
  // Device::getExitFilterStatus by the handle, as the transport delay's read:
  // never nil in Go; a released handle answers null
  char* status = urnet_device_get_exit_filter_status(device);
  if (status == nullptr) return;
  std::string read(status);
  urnet_free_string(status);
  NoteExitFilterStatus(generation, std::move(read));
}

// ---- the Advanced panel (sdk Device.OpenAdvancedSettingsViewController) ------

void SdkHost::SetAdvancedSettingsHandler(std::function<void(urnet::AdvancedSettingsSnapshot)> handler) {
  std::scoped_lock lock(advancedVcMutex_);
  advancedVcHandler_ = std::move(handler);
}

urnet::AdvancedSettingsSnapshot SdkHost::AdvancedSnapshot() {
  std::scoped_lock publishLock(advancedVcPublishMutex_);
  return advancedSnapshot_;
}

void SdkHost::OpenAdvancedSettingsLocked() {
  // caller holds mutex_. the page keeps what it shows until the new one's
  // snapshot comes
  CloseAdvancedSettingsLocked(/*tellPage=*/false);
  if (!device_) return;
  std::uint64_t generation = 0;
  {
    std::scoped_lock publishLock(advancedVcPublishMutex_);
    generation = ++advancedVcGeneration_;
    advancedVcHeard_ = false;
  }
  std::shared_ptr<urnet::AdvancedSettingsViewController> vc;
  std::optional<urnet::Sub> sub;
  try {
    vc = std::make_shared<urnet::AdvancedSettingsViewController>(device_->openAdvancedSettingsViewController());
    // held before anything else can throw, so a close always finds it
    {
      std::scoped_lock lock(advancedVcMutex_);
      advancedVc_ = vc;
    }
    // each snapshot that changes, on the controller's goroutine
    sub = vc->addListener([this, generation](std::optional<urnet::AdvancedSettingsSnapshot> snapshot) {
      if (snapshot) PushAdvancedSettings(generation, std::move(*snapshot), /*heard=*/true);
    });
    vc->start();
    // read after the controller is held: a change after this read posts to
    // it (SetAdvancedCarriersWanted). Under the picker, so it asks for them
    if (advancedCarriersWanted_.load()) vc->setCarriersWanted(true);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the advanced settings failed: {}", e.what());
  }
  {
    std::scoped_lock lock(advancedVcMutex_);
    advancedVcSub_.swap(sub);
  }
  sub.reset();
  if (!vc) return;
  // the snapshot at once, loaded (the settings, their bounds and chips are
  // read as it opens), so the row and the editor draw it: the listener tells
  // the changes after it
  try {
    if (auto snapshot = vc->getSnapshot()) PushAdvancedSettings(generation, std::move(*snapshot), /*heard=*/false);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the advanced settings failed: {}", e.what());
  }
}

void SdkHost::CloseAdvancedSettingsLocked(bool tellPage) {
  // caller holds mutex_. a snapshot in flight of the controller closing here
  // is not handed on
  {
    std::scoped_lock publishLock(advancedVcPublishMutex_);
    ++advancedVcGeneration_;
  }
  std::shared_ptr<urnet::AdvancedSettingsViewController> vc;
  std::optional<urnet::Sub> sub;
  std::function<void(urnet::AdvancedSettingsSnapshot)> handler;
  {
    std::scoped_lock lock(advancedVcMutex_);
    vc.swap(advancedVc_);
    sub.swap(advancedVcSub_);
    handler = advancedVcHandler_;
  }
  sub.reset();
  if (!vc) return;
  try {
    vc->stop();
    vc->close();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: closing the advanced settings failed: {}", e.what());
  }
  // the page hears there is no controller now
  if (!tellPage) return;
  {
    std::scoped_lock publishLock(advancedVcPublishMutex_);
    advancedSnapshot_ = urnet::AdvancedSettingsSnapshot{};
  }
  if (handler) handler(urnet::AdvancedSettingsSnapshot{});
}

void SdkHost::PushAdvancedSettings(std::uint64_t generation, urnet::AdvancedSettingsSnapshot snapshot, bool heard) {
  std::function<void(urnet::AdvancedSettingsSnapshot)> handler;
  {
    std::scoped_lock lock(advancedVcMutex_);
    handler = advancedVcHandler_;
  }
  // one push at a time, in order: the listener's are in the controller's
  // order, and the open's read is dropped once the listener has spoken
  std::scoped_lock publishLock(advancedVcPublishMutex_);
  if (generation != advancedVcGeneration_) return;
  if (heard) {
    advancedVcHeard_ = true;
  } else if (advancedVcHeard_) {
    return;
  }
  advancedSnapshot_ = snapshot;
  if (handler) handler(std::move(snapshot));
}

void SdkHost::SetAdvancedCarriersWanted(bool wanted) {
  // once per change: the picker's open, its back, the editor's close
  if (advancedCarriersWanted_.exchange(wanted) == wanted) return;
  PostAdvancedAction(wanted ? "want the carriers" : "stop wanting the carriers",
                     [wanted](urnet::AdvancedSettingsViewController const& vc) { vc.setCarriersWanted(wanted); });
}

std::shared_ptr<urnet::AdvancedSettingsViewController> SdkHost::AdvancedController() {
  std::scoped_lock lock(advancedVcMutex_);
  return advancedVc_;
}

void SdkHost::PostAdvancedAction(const char* what,
                                 std::function<void(urnet::AdvancedSettingsViewController const&)> action) {
  PostWrite(what, [this, what, action = std::move(action)] {
    // through a reference, so a close that drops the host's cannot release
    // the handle under the call; the controller returns at once and runs its
    // actions in call order
    const auto vc = AdvancedController();
    if (!vc) {
      LogInfo("sdkhost: '{}' dropped: the advanced settings are closed", what);
      return;
    }
    try {
      action(*vc);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: {} failed: {}", what, e.what());
    }
  });
}

// ---- the earnings email row (sdk Api.OpenAccountPreferencesViewController) ----
//
// See SetEarningsEmailHandler in the header. The controller is the Api's, as
// the tray menu's network rows are, so it reads whether or not a tunnel is up.

void SdkHost::SetEarningsEmailHandler(std::function<void()> handler) {
  std::scoped_lock lock(earningsEmailMutex_);
  earningsEmailHandler_ = std::move(handler);
}

void SdkHost::OpenEarningsEmail(std::uint64_t apiHandle) {
  CloseEarningsEmail();
  std::shared_ptr<urnet::AccountPreferencesViewController> vc;
  std::optional<urnet::Sub> sub;
  try {
    vc = std::make_shared<urnet::AccountPreferencesViewController>(api().openAccountPreferencesViewController());
    if (!*vc) {
      // a handle of 0: the sdk refused the Api
      LogWarn("sdkhost: the sdk opened no account preferences controller");
      return;
    }
    // held before anything else can throw, so a close always finds it
    {
      std::scoped_lock lock(earningsEmailMutex_);
      earningsEmailVc_ = vc;
      earningsEmailApi_ = apiHandle;
    }
    // a signal: the page reads the row back on its own thread
    sub = vc->addEarningsEmailViewListener(
        [this](std::optional<urnet::EarningsEmailView>, std::string) { TellEarningsEmail(); });
    // reads the setting; the row is not drawn until the read lands
    vc->start();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the account preferences failed: {}", e.what());
  }
  {
    std::scoped_lock lock(earningsEmailMutex_);
    // a close since took the controller, and its listener goes with it
    if (earningsEmailVc_ == vc) earningsEmailSub_.swap(sub);
  }
  sub.reset();
  if (vc) TellEarningsEmail();
}

void SdkHost::CloseEarningsEmail() {
  std::shared_ptr<urnet::AccountPreferencesViewController> vc;
  std::optional<urnet::Sub> sub;
  {
    std::scoped_lock lock(earningsEmailMutex_);
    vc.swap(earningsEmailVc_);
    sub.swap(earningsEmailSub_);
    earningsEmailApi_ = 0;
  }
  sub.reset();
  if (!vc) return;
  try {
    vc->stop();
    vc->close();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: closing the account preferences failed: {}", e.what());
  }
  // the page reads no row now
  TellEarningsEmail();
}

void SdkHost::TellEarningsEmail() {
  std::function<void()> handler;
  {
    std::scoped_lock lock(earningsEmailMutex_);
    handler = earningsEmailHandler_;
  }
  if (handler) handler();
}

std::shared_ptr<urnet::AccountPreferencesViewController> SdkHost::EarningsEmailController() {
  std::scoped_lock lock(earningsEmailMutex_);
  return earningsEmailVc_;
}

SdkHost::EarningsEmailRow SdkHost::EarningsEmail() {
  // through a reference, so a close that drops the host's cannot release the
  // handle under the reads; the controller answers from its own state
  const auto vc = EarningsEmailController();
  if (!vc) return EarningsEmailRow{};
  EarningsEmailRow row;
  try {
    if (auto view = vc->getEarningsEmailView()) row.view = *view;
    row.error = vc->getEarningsEmailError();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the earnings email row failed: {}", e.what());
    return EarningsEmailRow{};
  }
  return row;
}

void SdkHost::RefreshEarningsEmail() {
  // signed out: no row, and no controller left from the last account
  if (!IsLoggedIn() || !apiReady()) {
    CloseEarningsEmail();
    return;
  }
  const std::uint64_t apiHandle = api().handle();
  std::shared_ptr<urnet::AccountPreferencesViewController> vc;
  {
    std::scoped_lock lock(earningsEmailMutex_);
    if (earningsEmailApi_ == apiHandle) vc = earningsEmailVc_;
  }
  if (!vc) {
    // none open yet, or one on an Api this one replaced: a controller on this
    // Api, whose start reads
    OpenEarningsEmail(apiHandle);
    return;
  }
  try {
    vc->refresh();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the earnings email setting again failed: {}", e.what());
  }
}

void SdkHost::UpdateEarningsEmail(bool checked) {
  // outside the leaf lock: the controller tells the change's first push from
  // inside this call, and that push takes the lock
  const auto vc = EarningsEmailController();
  if (!vc) return;
  LogInfo("sdkhost: the earnings email switch moved (send: {})", checked);
  try {
    vc->updateEarningsEmail(checked);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: changing the earnings email failed: {}", e.what());
  }
}

SdkHost::StoredSignIn SdkHost::ReadStoredSignInFrom(const urnet::LocalState& localState) {
  StoredSignIn read;
  try {
    // one read of the auth state; the snapshot's getters read the snapshot
    const urnet::LocalAuthStateSnapshot snapshot = localState.getAuthStateSnapshot();
    read.byJwt = snapshot.getByJwt();
    read.byClientJwt = snapshot.getByClientJwt();
    if (!read.claimsJwt().empty()) {
      try {
        read.parsedJwt = read.byJwt.empty() ? snapshot.parseByClientJwt() : snapshot.parseByJwt();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: parse jwt failed: {}", e.what());
      }
    }
  } catch (const std::exception& e) {
    // unreadable is none, as the sdk's getByJwt and getByClientJwt answer it
    LogWarn("sdkhost: read the stored sign-in failed: {}", e.what());
    read = StoredSignIn{};
  }
  return read;
}

std::uint64_t SdkHost::BeginStoredSignInRead() {
  std::scoped_lock lock(storedSignInMutex_);
  return ++storedSignInBegun_;
}

void SdkHost::PublishStoredSignIn(std::uint64_t revision, StoredSignIn read) {
  std::scoped_lock lock(storedSignInMutex_);
  // a read begun after this one has shown what it found: this one is older
  if (revision <= storedSignInPublished_) return;
  storedSignInPublished_ = revision;
  // the value it replaces goes with `read`, after the lock
  std::swap(storedSignIn_, read);
}

void SdkHost::ReadStoredSignIn() {
  // the revision before the handle (BeginStoredSignInRead)
  const std::uint64_t revision = BeginStoredSignInRead();
  StoredSignIn read;
  if (const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead()) {
    read = ReadStoredSignInFrom(*localState);
  }
  PublishStoredSignIn(revision, std::move(read));
}

std::optional<urnet::ByJwt> SdkHost::ParsedJwt() {
  storedSignInReader_.Request();
  std::scoped_lock lock(storedSignInMutex_);
  return storedSignIn_.parsedJwt;
}

std::string SdkHost::StoredClaimsJwt() {
  storedSignInReader_.Request();
  std::scoped_lock lock(storedSignInMutex_);
  return storedSignIn_.claimsJwt();
}

std::optional<urnet::LowDataWarning> SdkHost::LowDataWarningForBalance(
    urnet::SubscriptionBalanceResult const& result) {
  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
  if (!localState) return std::nullopt;
  try {
    return urnet::lowDataWarningForBalance(*localState, result);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: low data warning failed: {}", e.what());
    return std::nullopt;
  }
}

bool SdkHost::LowDataWarningEndedForBalance(urnet::SubscriptionBalanceResult const& result) {
  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
  if (!localState) return false;
  try {
    return urnet::lowDataWarningEndedForBalance(*localState, result);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: low data warning end failed: {}", e.what());
    return false;
  }
}

void SdkHost::DecideLowDataWarning(urnet::SubscriptionBalanceResult result,
                                   LowDataWarningDecided done) {
  // the two decisions in the order the caller made them, for the same balance
  const bool posted = lowDataDecider_.Post([this, result = std::move(result), done = std::move(done)] {
    const std::optional<urnet::LowDataWarning> warning = LowDataWarningForBalance(result);
    const bool ended = LowDataWarningEndedForBalance(result);
    if (done) done(warning, ended);
  });
  // refused only once the quit or the destructor stopped the worker
  if (!posted) LogInfo("sdkhost: a low data warning decision dropped: the app is quitting");
}

void SdkHost::RefreshJwt() {
  // the sdk refreshes in the background either way; only the ask waits here,
  // for mutex_, so it waits on the write worker
  PostWrite("refresh the device token", [this] {
    std::scoped_lock lock(mutex_);
    if (!device_) return;
    try {
      device_->refreshToken(0);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: refresh token failed: {}", e.what());
    }
  });
}

bool SdkHost::AccountSignInNeeded() {
  return IsLoggedIn() && apiReady() && !api().hasNetworkCredential();
}

void SdkHost::BeginAccountSignIn(std::function<void(std::string outcome)> told) {
  {
    std::scoped_lock lock(accountSignInMutex_);
    accountSignInTold_ = std::move(told);
  }
  accountSignIn_.store(kAccountSignInEpochs | ++accountSignIns_, std::memory_order_release);
}

void SdkHost::KeepAccountSignIn(const std::string& byJwt,
                                const std::function<void(AuthResult)>& done,
                                std::uint64_t authEpoch) {
  AuthResult r;
  std::string outcome;
  {
    std::scoped_lock lock(mutex_);
    if (AuthEventIsCurrent(authEpoch) && networkSpace_) {
      outcome = networkSpace_->keepAccountSignIn(byJwt);
      r.ok = outcome == urnet::AccountSignInKept;
    } else {
      r.error = "the account's sign-in was closed while this one was pending";
    }
  }
  LogInfo("sdkhost: the account's sign-in: {}", r.error.empty() ? outcome : r.error);
  if (done) done(r);
  if (outcome.empty()) return;
  std::function<void(std::string)> told;
  {
    std::scoped_lock lock(accountSignInMutex_);
    told = accountSignInTold_;
  }
  if (told) told(outcome);
}

void SdkHost::RegisterNetworkClient(const std::string& byJwt,
                                     std::function<void(AuthResult)> done,
                                     std::uint64_t authEpoch) {
  if (IsAccountSignIn(authEpoch)) {
    KeepAccountSignIn(byJwt, done, authEpoch);
    return;
  }
  // A sign-out still running: this sign-in waits for its tail and runs after it
  // (SignOutRun.h), so the tail never logs out, or clears the credential of, an
  // account that signed in after it began. An older one waiting is told.
  const std::uint64_t signOutEpoch = authEpoch;
  {
    std::optional<DeferredSignIn> replaced;
    if (signOutRun_.Defer(DeferredSignIn{byJwt, done, signOutEpoch}, replaced, signOutEpoch)) {
      LogInfo("sdkhost: sign-in: waits for the sign-out running to end");
      if (replaced && replaced->done) {
        replaced->done(AuthResult{false, false, "a newer sign-in replaced this one"});
      }
      return;
    }
  }
  // A sign-out that begins after this moves the epoch: the callback then
  // installs nothing for an account the user signed out of.
  bool signedOutBeforeDispatch = false;
  // A connected tunnel this registration tore down by itself: held for the
  // reconnect that follows a successful registration.
  bool reconnectAfterRegistration = false;
  {
    // A new network jwt invalidates a running session (guest upgrade, verify
    // after an upgrade): tear the device + tunnel down so the registration
    // below rebuilds them under the new auth (linux SdkHost parity). Fresh
    // sign-ins have no device and skip this.
    //
    // A RESTART THIS APP BEGINS BY ITSELF (owner rule, 2026-12-16: "Restarts
    // the app starts on its own keep traffic held"). With the user connected,
    // the stop asks the service to hold the floor, kill switch on or off, and
    // the session is reconnected once the new credential is installed. A
    // registration that fails leaves the floor held, and the user's Disconnect
    // lifts it.
    std::scoped_lock lock(mutex_);
    signedOutBeforeDispatch = signOutRun_.Epoch() != signOutEpoch;
    if (!signedOutBeforeDispatch && device_) {
      reconnectAfterRegistration = UserConnectedTunnelLocked();
      try {
        TeardownSessionLocked(/*stopTunnel=*/true, /*hold=*/reconnectAfterRegistration);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: pre-registration teardown failed: {}", e.what());
      }
    }
    // Teardown can wait for an RPC while Logout advances the epoch. The
    // tail takes this same session lock, so an old registration never writes
    // its API credential after that tail released the next account.
    signedOutBeforeDispatch = signOutRun_.Epoch() != signOutEpoch;
    if (!signedOutBeforeDispatch) api_->setByJwt(byJwt);
  }
  if (signedOutBeforeDispatch) {
    if (done) done(AuthResult{false, false, "signed out while this sign-in registered"});
    return;
  }

  urnet::AuthNetworkClientArgs args;
  args.description = DeviceDescription();
  args.device_spec = DeviceSpec();
  // its token stays on the disk, so it must not administer the account
  args.admin_refused = true;

  AuthNetworkClientWithLocale(args, [this, byJwt, done, signOutEpoch, reconnectAfterRegistration](
                                        std::optional<urnet::AuthNetworkClientResult> result,
                                        std::optional<std::string> err) {
    const auto complete = [this, byJwt, done, signOutEpoch,
                           reconnectAfterRegistration](AuthResult r) {
      if (!SetRegistrationAuthState(signOutEpoch, r.ok ? AuthState::LoggedIn : AuthState::Error,
                                   RelayErrorOf(r))) {
        r = AuthResult{false, false, "signed out while this sign-in registered"};
      } else if (r.ok && reconnectAfterRegistration) {
        // the session this registration tore down, held meanwhile: back up
        // under the new credential (D8 forbids a start a sign-in invents, not
        // the continuation of one the user never ended)
        ReconnectHeldSession("reconnect after a new credential");
      } else if (r.ok) {
        RequestProviderReconcile("signed in");
      } else {
        // The network's token stays, for its client step alone
        // (RetryRegistration): the step that answered it, a create or a
        // verify, must not run again (windows audit WIN-1).
        std::scoped_lock lock(refusedSignInMutex_);
        unregisteredSignIn_ = UnregisteredSignIn{byJwt, signOutEpoch};
        r.registrationPending = true;
      }
      if (done) done(r);
    };
    if (err || !result) {
      complete(SignInCallFailed(err, "no result"));
      return;
    }
    // The network's client limit refused this device. What that offers is the
    // sdk's decision (AuthNetworkClientError.ClientLimitPrompt: upgrade for a
    // free plan, remove_client for one already at its most devices), and the
    // sign-in page shows the words for it (ClientLimitNotice.h) instead of the
    // server's message, which said neither; the sdk reads production's 402
    // payment terms for this refusal as the same refusal, so they no longer
    // reach the page raw. Every other refusal keeps the server's message. The
    // sign-in is kept, so the device list it offers can run this registration
    // again once a removal frees a slot (OpenManageDevices, forSignIn).
    if (result->error) {
      if (auto token = clientlimit::SignInRefusalToken(result->error->client_limit_prompt)) {
        LogInfo("sdkhost: sign-in refused by the network's client limit (prompt {})",
                result->error->client_limit_prompt.value_or(""));
        {
          std::scoped_lock lock(refusedSignInMutex_);
          refusedSignIn_ = RefusedSignIn{byJwt, signOutEpoch};
        }
        complete(AuthResult{false, false, *token});
        return;
      }
    }
    // Every other refusal keeps the server's message, but the account's cap of
    // active sessions: its token, which the sign-in page shows in words
    // (SessionLimitNotice.h). That one is not the client limit's (its prompt
    // is empty): no device list frees a session, so nothing is kept to run
    // again.
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      // with the server's words for the screen (SignInRefused)
      complete(SignInRefused(error));
      return;
    }
    if (result->by_client_jwt && !result->admin_refused.value_or(false)) {
      {
        std::scoped_lock lock(mutex_);
        RemoveAbandonedClientLocked(result->client_id);
      }
      complete(SignInCallFailed(std::nullopt, "the server made a client that administers the account"));
      return;
    }
    if (result->by_client_jwt) {
      bool signedOutMeanwhile = false;
      std::string persistenceError;
      {
        std::scoped_lock lock(mutex_);
        // Under the lock the tail's logout takes: a sign-out that began after
        // this registration did signs its account out, so its credential is not
        // installed; one that began after this section clears what it installs.
        signedOutMeanwhile = signOutRun_.Epoch() != signOutEpoch;
        if (!signedOutMeanwhile) {
          try {
            // SYNCHRONOUS setters, under the lock. These were
            // asyncLocalState_->set*(..., [](bool){}): hand the commit to the
            // SDK's own thread and carry on — and the next reader (then an
            // immediate BootstrapSession, today the first Connect press's
            // bootstrap) raced it. On a fresh install there is no earlier value
            // to read, so the FIRST sign-in lost that race and reported "no
            // client credentials are stored for this device" over an authLogin
            // and an authNetworkClient that had both just succeeded. Pressing
            // sign in again worked, because by then the async commit had landed
            // — which is exactly what made it look like a flaky server rather
            // than our own ordering. A fast Connect press can still arrive
            // within milliseconds of this callback, so the setters stay
            // synchronous.
            localState_->setByJwt(byJwt);
            localState_->setByClientJwt(*result->by_client_jwt);
          } catch (const std::exception& e) {
            LogWarn("sdkhost: persist jwt failed: {}", e.what());
            persistenceError = "could not store the device credentials";
          }
          // what the setters left stored, the new jwt or the half one a failed
          // second setter leaves, shown before the auth push that follows
          ReadStoredSignIn();
        }
        // A client this sign-in will not install goes now, under the lock the
        // tail takes, while the network credential it needs is still set:
        // nothing else names it, so the sign-out cannot remove it.
        if (signedOutMeanwhile || !persistenceError.empty()) {
          RemoveAbandonedClientLocked(result->client_id);
        }
      }
      if (signedOutMeanwhile) {
        LogInfo("sdkhost: sign-in: signed out while it registered; its credential is not "
                "installed");
        AuthResult r{false, false, "signed out while this sign-in registered"};
        if (done) done(r);
        return;
      }
      if (!persistenceError.empty()) {
        complete(AuthResult{false, false, persistenceError});
        return;
      }
      // THE SIGN-IN SUCCEEDED, AND THAT IS ALL THAT HAPPENED. D8, owner
      // decision: signing in does not start the tunnel. BootstrapSession used
      // to run right here — the unlogged session start the forensics found
      // (start #5, no gesture, no reason line, because this call site never
      // went through the session worker and its 'starting a session' log). A
      // session now exists only when a Connect gesture asks for one, and the
      // one start_tunnel call site logs its reason every time.
      //
      // A sign-in with the service down is still a successful sign-in, and
      // reporting anything else here used to dump a user with a valid credential onto the
      // sign-in screen (the seedphrase step rendered it as "your phrase is
      // wrong" — the most alarming sentence this app can say to somebody
      // whose credential has no reset path).
      LogInfo("sdkhost: signed in; no session started — the tunnel starts "
              "only on a Connect gesture");
      // ...but a stored provide mode that provides while disconnected starts
      // the provider-only device, under the new client jwt (the service
      // replaces one built from an older jwt: the request differs). It installs
      // nothing on this machine, so this is not the session start D8 forbids
      // here.
      // A sign-in the client limit refused earlier, or whose client step
      // failed, has nothing left to retry.
      {
        std::scoped_lock lock(refusedSignInMutex_);
        refusedSignIn_.reset();
        unregisteredSignIn_.reset();
      }
      // a new account's saved token is no longer needed; its phrase's mark stays
      NoteNewAccountSignedIn(byJwt);
      AuthResult r{true, false, ""};
      complete(r);
    } else {
      complete(SignInCallFailed(std::nullopt, "device registration returned no client jwt"));
    }
  });
}

// ---- Sign in with a wallet (Solana / Bittensor via ur.io/wallet-connect) ----

void SdkHost::SetupWalletCallbacks() {
  // Every return is routed to the flow waiting for it (WalletBridgeRoute.h), and
  // one nobody waits for is dropped. The bridge page keeps "Return to URnetwork"
  // on screen after its automatic redirect and the key pair lives until the next
  // Connect, so a second delivery of a connect return decrypts again: it must
  // never become a wallet sign-in in a signed-in app. A wallet sign-in is waiting
  // when walletAuthDone_ is set and no sso attempt owns it.
  wallet_.on_public_key = [this](std::string publicKey, WalletConnect::Provider provider) {
    // Solana connects first, then signs. Bittensor has no connect step (it
    // returns the address with the signature), so nothing to chain here.
    const bool bittensor = provider == WalletConnect::Provider::Bittensor;
    switch (bridge::RoutePublicKey(bittensor, static_cast<bool>(walletSignDone_),
                                   walletAuthDone_ && !ssoAttempt_)) {
      case bridge::PublicKeyRoute::Drop:
        if (!bittensor) {
          LogWarn("sdkhost: a wallet connect return arrived with no flow in flight, ignoring it");
        }
        return;
      case bridge::PublicKeyRoute::SignForRequest:
        // A bare signature request carries its own message (SignSolanaForAdd).
        wallet_.SignMessage(walletSignMessage_);
        return;
      case bridge::PublicKeyRoute::SignIn:
        break;
    }

    // the sign-in's challenge opens the bridge only while that sign-in still owns it
    const uint64_t flow = walletFlows_.Current();
    RequestWalletChallenge(urnet::SOL, publicKey, std::string(),
                           [this, flow](std::optional<std::string> message, std::string error) {
      if (!walletFlows_.IsCurrent(flow)) {
        LogWarn("sdkhost: a superseded wallet sign-in's challenge arrived, dropping it");
        return;
      }
      if (!message) {
        if (wallet_.on_error)
          wallet_.on_error(error.empty() ? "could not fetch wallet challenge" : error);
        return;
      }
      walletAuthMessage_ = *message;
      wallet_.SignMessage(*message);
    });
  };
  wallet_.on_signature = [this](std::string publicKey, std::string signature,
                                WalletConnect::Provider provider) {
    // NO SIGN-IN IN FLIGHT: a signature from a superseded or abandoned tab (a
    // Bittensor connect the user replaced with a Solana one, a stale challenge)
    // must not reach AuthLoginWithWallet, which would move the auth state.
    switch (bridge::RouteSignature(static_cast<bool>(walletSignDone_),
                                   walletAuthDone_ && !ssoAttempt_)) {
      case bridge::SignatureRoute::Drop:
        LogWarn("sdkhost: a wallet signature arrived with no flow in flight, ignoring it");
        return;
      case bridge::SignatureRoute::AnswerRequest:
        std::exchange(walletSignDone_, nullptr)(true, std::move(publicKey), std::move(signature),
                                                std::string());
        return;
      case bridge::SignatureRoute::SignIn:
        break;
    }
    AuthLoginWithWallet(publicKey, signature, walletAuthMessage_, provider, walletAuthEpoch_);
  };
  wallet_.on_sso = [this](std::string provider, std::string authJwt, std::string state,
                          std::string error) {
    // NO ATTEMPT IN FLIGHT (see on_error below): a late or replayed callback
    // must not be able to move the auth state. A return for a state that was
    // already consumed lands here - a stale browser tab completed a second
    // time, a script re-firing the uri, or a restart of the app between the
    // click and the return. It is harmless: the first delivery consumed the
    // attempt below. (A real browser handoff delivers ONCE - measured; the
    // "launched twice" pairs seen in the log were two separate launches, each
    // with its own process, not a protocol double-fire.)
    if (!ssoAttempt_) {
      LogWarn("sdkhost: an sso callback arrived with no sign-in in flight, ignoring it");
      return;
    }
    // Not this attempt: the api's callback echoes `state` untouched, so a mismatch is a
    // stale tab or a forged link, not an answer.
    if (state.empty() || state != ssoAttempt_->state || provider != ssoAttempt_->provider) {
      LogWarn("sdkhost: an sso callback did not match the sign-in in flight, ignoring it");
      return;
    }
    const SsoAttempt attempt = *ssoAttempt_;
    const std::uint64_t authEpoch = walletAuthEpoch_;
    ssoAttempt_.reset();
    // Matched: say so. The drops above warn and the flow's own answer is
    // silent, so without this line a CONSUMED attempt reads in the log as if
    // it had died silently (the error value is a bridge token, not a secret).
    LogInfo("sdkhost: an sso callback matched the {} sign-in in flight{}", provider,
            error.empty() ? "" : "; it carried an error: " + error);
    if (!error.empty() || authJwt.empty()) {
      // The api's callback refused: its words, else the provider's own line
      // (SignInRefusalWords). not_configured stays the code, which the sign-in
      // screen words as unavailable (LoginPage::MapAuthErrorForDisplay).
      const std::string refusal =
          error.empty() ? std::string("sign-in returned no identity token") : error;
      if (wallet_.on_error) {
        wallet_.on_error(refusal == "not_configured" ? refusal
                                                     : SignInRefusalWords(provider, refusal));
      }
      return;
    }
    // The token must be the one this attempt asked for: the provider put the
    // attempt's nonce inside it.
    const auto nonce = JwtClaimString(authJwt, "nonce");
    if (!nonce || *nonce != attempt.nonce) {
      if (wallet_.on_error) wallet_.on_error("the identity token did not match this sign-in");
      return;
    }
    // Who started the attempt decides where its token goes: an add-owned
    // attempt adds the identity to the current network and never signs in.
    switch (add_sign_in::RouteSsoReturn(attempt.purpose)) {
      case add_sign_in::SsoReturnRoute::AddAuth:
        if (auto addDone = std::exchange(ssoAddDone_, nullptr)) addDone(authJwt, std::string());
        return;
      case add_sign_in::SsoReturnRoute::AuthLogin:
        break;
    }
    auto done = std::exchange(walletAuthDone_, nullptr);
    AuthLoginWithSso(attempt.provider, authJwt, done ? done : [](AuthResult) {}, authEpoch);
  };
  // Bittensor hand-backs go to the session helper, never through the routes
  // above: it decides whether the link belongs to the proof in flight.
  wallet_.on_bittensor_return = [this](std::string url) { HandleBittensorReturn(url); };
  // Microsoft's and X's returns go to the sdk's attempt in flight for that
  // provider, which checks the echoed state and the token's nonce itself.
  wallet_.on_microsoft_return = [this](std::string url) {
    HandleBrowserSignInReturn(urnet::AuthJwtTypeMicrosoft, url);
  };
  wallet_.on_name_return = [this](std::string url) {
    std::function<void(std::string)> handler;
    {
      std::scoped_lock lock(nameReturnMutex_);
      handler = nameReturnHandler_;
    }
    if (handler) handler(std::move(url));
  };
  wallet_.on_x_return = [this](std::string url) {
    HandleBrowserSignInReturn(urnet::AuthJwtTypeX, url);
  };
  wallet_.on_error = [this](std::string err) {
    // The browser could not open for a Bittensor proof: answer that proof.
    {
      uint64_t serial = 0;
      bool pending = false;
      {
        std::scoped_lock lock(bittensorLock_);
        pending = static_cast<bool>(bittensorDone_);
        serial = bittensorSerial_;
      }
      if (pending) {
        FinishBittensorProof(serial, {false, {}, err});
        return;
      }
    }
    // A failed signature request is NOT a failed sign-in: the user is signed in
    // throughout, and pushing AuthState::Error here would tear the session down
    // because a browser tab was closed.
    if (auto signDone = std::exchange(walletSignDone_, nullptr)) {
      signDone(false, std::string(), std::string(), err);
      return;
    }
    // an add-owned sso attempt failed: the add sheet shows it, the session stays
    if (auto addDone = std::exchange(ssoAddDone_, nullptr)) {
      ssoAttempt_.reset();
      addDone(std::string(), err);
      return;
    }
    // NO FLOW IS IN FLIGHT. The bridge is a pair of process-wide callbacks with
    // no request id, so a deep link arriving late - from an attempt the user
    // abandoned, or one already answered - lands here looking exactly like a
    // fresh failure. It must not be able to move the auth state: doing that is
    // how a signed-in user gets thrown back to the login screen by a browser tab
    // they closed ten minutes ago.
    if (!walletAuthDone_) {
      // the error text came off a link any program can fire at the app: it is dropped, not logged
      LogWarn("sdkhost: a wallet-bridge error arrived with no flow in flight, ignoring it");
      return;
    }
    auto done = std::exchange(walletAuthDone_, nullptr);
    SetRegistrationAuthState(walletAuthEpoch_, AuthState::Error, err);
    done({false, false, err});
  };
  // A Solana wallet's failure (WalletConnect::FailSolana) is answered as any
  // other is, by on_error above, with the message the sdk names for it. The
  // bridge page's own English is never shown. It is logged first, as one
  // bounded line, but only when a Solana flow takes the answer (the routes of
  // on_signature): it came off a link any program can fire at the app.
  wallet_.on_solana_error = [this](std::string message, std::string pageText) {
    const bool solanaFlowWaiting =
        bridge::RouteSignature(static_cast<bool>(walletSignDone_),
                               walletAuthDone_ && !ssoAttempt_) != bridge::SignatureRoute::Drop;
    if (solanaFlowWaiting && !pageText.empty()) {
      LogWarn("sdkhost: the Solana wallet bridge page said: {}", solana::PageTextLogLine(pageText));
    }
    if (wallet_.on_error) wallet_.on_error(std::move(message));
  };
}

// The bridge exposes ONE pair of callbacks, so starting either flow supersedes
// the other. Superseding it must ANSWER it: dropping the callback on the floor
// left whatever was waiting on it - a busy flag, a greyed-out button - waiting
// for a reply that could no longer come. Neither caller can see that from
// where it stands.
uint64_t SdkHost::CancelPendingWalletFlows(const char* reason) {
  // First: from here on every earlier flow's challenge continuation is stale.
  const uint64_t flow = walletFlows_.Start();
  // an sso attempt answers through walletAuthDone_ below; its state/nonce die
  // with it so the bridge's late answer is ignored rather than acted on. Said
  // out loud: this reset is otherwise silent when no done-callback was pending,
  // and an armed attempt that simply vanished from the log read as a bug.
  if (ssoAttempt_) {
    LogWarn("sdkhost: a pending {} sign-in attempt was dropped ({})", ssoAttempt_->provider,
            reason);
  }
  ssoAttempt_.reset();
  // a Bittensor proof is told, and its session refuses a late hand-back
  std::function<void(BittensorProofOutcome)> bittensorDone;
  {
    std::scoped_lock lock(bittensorLock_);
    bittensorDone = std::exchange(bittensorDone_, nullptr);
    if (bittensorSession_) bittensorSession_->cancel();
    bittensorSession_.reset();
    ++bittensorSerial_;
  }
  if (bittensorDone) {
    LogWarn("sdkhost: a Bittensor wallet proof was superseded ({})", reason);
    bittensorDone({false, {}, reason});
  }
  if (auto signDone = std::exchange(walletSignDone_, nullptr)) {
    LogWarn("sdkhost: a wallet signature request was superseded ({})", reason);
    signDone(false, std::string(), std::string(), reason);
  }
  if (auto addDone = std::exchange(ssoAddDone_, nullptr)) {
    LogWarn("sdkhost: adding a sign-in method was superseded ({})", reason);
    addDone(std::string(), reason);
  }
  if (auto authDone = std::exchange(walletAuthDone_, nullptr)) {
    LogWarn("sdkhost: a wallet sign-in was superseded ({})", reason);
    authDone({false, false, reason});
  }
  return flow;
}

void SdkHost::SignInWithSolana(WalletConnect::Provider provider,
                               std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  {
    std::scoped_lock lock(mutex_);
    pendingWalletAuth_.reset();  // a fresh sign-in supersedes any retained auth
  }
  // ...and any pending bare signature request, which is TOLD it was superseded
  CancelPendingWalletFlows("superseded by a wallet sign-in");
  walletAuthEpoch_ = authEpoch;
  walletAuthDone_ = std::move(done);
  wallet_.Connect(provider);  // opens the browser; the rest continues on the deep-link callback
}

void SdkHost::SignInWithBittensor(const std::string& walletId,
                                  std::function<void(AuthResult)> done) {
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  {
    std::scoped_lock lock(mutex_);
    pendingWalletAuth_.reset();  // a fresh sign-in supersedes any retained auth
  }
  const uint64_t flow = CancelPendingWalletFlows("superseded by a wallet sign-in");
  walletAuthEpoch_ = authEpoch;
  walletAuthDone_ = std::move(done);
  pendingBittensorWalletId_ = walletId;
  BeginBittensorProof(
      flow, walletId, std::string(bittensor::kPurposeLogin), std::string(),
      [this, flow, authEpoch](BittensorProofOutcome outcome) {
        // A newer flow superseded this sign-in and has answered it already.
        if (!walletFlows_.IsCurrent(flow) || !AuthEventIsCurrent(authEpoch)) return;
        if (!outcome.ok) {
          auto authDone = std::exchange(walletAuthDone_, nullptr);
          if (!authDone) return;
          SetRegistrationAuthState(authEpoch, AuthState::Error, outcome.error);
          authDone({false, false, outcome.error});
          return;
        }
        AuthLoginWithWallet(outcome.proof.Address, outcome.proof.Signature,
                            outcome.proof.Message, WalletConnect::Provider::Bittensor, authEpoch);
      });
}

namespace {

int64_t BittensorNowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// A wallet_error from the bridge page reads in this app's words for the page's
// code when the app knows it, else in the page's own text.
std::string BittensorErrorText(std::string const& code, std::string const& walletMessage,
                               std::string const& bridgeCode, std::string const& walletId) {
  const std::string key = bittensor::ErrorKey(code, "wallet_connect_failed");
  if (key.empty()) {
    const bittensor::BridgeErrorText bridge = bittensor::BridgeErrorTextFor(bridgeCode);
    if (!bridge.key.empty()) {
      return bridge.takesWalletName
                 ? Narrow(urnw::Format(bridge.key, Widen(urnet::bittensorWalletDisplayName(walletId))))
                 : Narrow(Localized(bridge.key));
    }
    return walletMessage.empty() ? Narrow(Localized("wallet_connect_failed")) : walletMessage;
  }
  return Narrow(Localized(key));
}

}  // namespace

std::shared_ptr<urnet::BittensorWalletSession> SdkHost::BeginBittensorSession(
    const std::string& walletId, const std::string& purpose,
    std::function<void(BittensorProofOutcome)> done, uint64_t& serial) {
  std::shared_ptr<urnet::BittensorWalletSession> session;
  try {
    session = std::make_shared<urnet::BittensorWalletSession>(urnet::newBittensorWalletSession(
        walletId, std::string(bittensor::kPlatform), purpose,
        std::string(bittensor::kRedirectLink)));
    // the WalletConnect page pairs with the app's configured project id, as
    // the pre-helper bridge did ("" = the page's own)
    if (bittensor::NeedsWalletConnectProjectId(walletId)) {
      session->setWalletConnectProjectId(urnw::config::kWalletConnectProjectId);
    }
  } catch (std::exception const& e) {
    LogError("sdkhost: no Bittensor wallet session for {}: {}", walletId, e.what());
    done({false, {}, Narrow(Localized("wallet_connect_failed"))});
    return nullptr;
  }
  {
    std::scoped_lock lock(bittensorLock_);
    serial = ++bittensorSerial_;
    bittensorSession_ = session;
    bittensorDone_ = std::move(done);
  }
  return session;
}

void SdkHost::BeginBittensorProof(uint64_t flow, const std::string& walletId,
                                  const std::string& purpose, const std::string& expectedAddress,
                                  std::function<void(BittensorProofOutcome)> done) {
  uint64_t serial = 0;
  auto session = BeginBittensorSession(walletId, purpose, std::move(done), serial);
  if (!session) return;
  auto args = session->challengeArgs(expectedAddress);
  if (!args) {
    FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed"))});
    return;
  }
  api_->authWalletChallenge(*args, [this, flow, serial, session](
                                       std::optional<urnet::AuthWalletChallengeResult> result,
                                       std::optional<std::string> err) {
    // A newer flow took over while the challenge was on its way: it has
    // answered this proof, and no tab may open for it now.
    if (!walletFlows_.IsCurrent(flow)) {
      LogWarn("sdkhost: a superseded Bittensor proof's challenge arrived, dropping it");
      return;
    }
    if (err || !result) {
      FinishBittensorProof(serial, {false, {}, err ? *err : std::string("wallet challenge returned no result")});
      return;
    }
    if (result->error && !result->error->message.empty()) {
      FinishBittensorProof(serial, {false, {}, result->error->message});
      return;
    }
    try {
      session->setChallenge(result, BittensorNowMillis());
    } catch (std::exception const& e) {
      LogError("sdkhost: the Bittensor challenge was refused: {}", e.what());
      FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed"))});
      return;
    }
    OpenBittensorWallet(serial, session);
  });
}

void SdkHost::OpenBittensorWallet(
    uint64_t serial, std::shared_ptr<urnet::BittensorWalletSession> const& session) {
  switch (bittensor::NextStepFor(session->transport())) {
    case bittensor::NextStep::OpenBrowser: {
      std::string url;
      try {
        url = session->bridgeUrl();
      } catch (std::exception const& e) {
        LogError("sdkhost: no Bittensor bridge url: {}", e.what());
        FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed"))});
        return;
      }
      wallet_.OpenBittensorBridge(url);
      return;
    }
    case bittensor::NextStep::Unsupported:
      break;
  }
  FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed"))});
}

void SdkHost::HandleBittensorReturn(const std::string& url) {
  std::shared_ptr<urnet::BittensorWalletSession> session;
  uint64_t serial = 0;
  {
    std::scoped_lock lock(bittensorLock_);
    session = bittensorSession_;
    serial = bittensorSerial_;
  }
  if (!session) {
    LogWarn("sdkhost: a Bittensor hand-back arrived with no proof in flight, ignoring it");
    return;
  }
  auto result = session->handleBridgeReturn(url, BittensorNowMillis());
  if (!result) {
    FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed"))});
    return;
  }
  if (result->Proof && result->ErrorCode.empty()) {
    FinishBittensorProof(serial, {true, *result->Proof, std::string()});
    return;
  }
  // another flow's tab, the bridge page's second "Return to URnetwork", a replay
  if (bittensor::IsForeignReturn(result->ErrorCode)) {
    LogWarn("sdkhost: ignoring a Bittensor hand-back that is not this proof's ({})",
            result->ErrorCode);
    return;
  }
  FinishBittensorProof(serial, {false, {}, BittensorErrorText(result->ErrorCode, result->ErrorMessage,
                                                             result->BridgeErrorCode,
                                                             session->walletId()),
                                result->ErrorCode});
}

void SdkHost::FinishBittensorProof(uint64_t serial, BittensorProofOutcome outcome) {
  std::function<void(BittensorProofOutcome)> done;
  {
    std::scoped_lock lock(bittensorLock_);
    if (serial != bittensorSerial_) return;
    done = std::exchange(bittensorDone_, nullptr);
    if (!outcome.ok && bittensorSession_) bittensorSession_->cancel();
    bittensorSession_.reset();
  }
  if (done) done(std::move(outcome));
}

void SdkHost::RequestWalletChallenge(
    const std::string& blockchain, const std::string& walletAddress,
    const std::string& purpose,
    std::function<void(std::optional<std::string> message, std::string error)> done) {
  urnet::AuthWalletChallengeArgs args;
  args.blockchain = blockchain;
  if (!walletAddress.empty()) args.wallet_address = walletAddress;
  if (!purpose.empty()) args.purpose = purpose;
  api_->authWalletChallenge(args, [done = std::move(done)](
                                      std::optional<urnet::AuthWalletChallengeResult> result,
                                      std::optional<std::string> err) mutable {
    if (err) {
      // the call's failure by the sdk's kind, read here (SignInCalls.h)
      done(std::nullopt, signin::WalletChallengeError(*err, apierror::FailureOf(err).kind));
      return;
    }
    if (!result) {
      done(std::nullopt, signin::WalletChallengeError(std::string(), apierror::kFailed));
      return;
    }
    if (result->error && !result->error->message.empty()) {
      done(std::nullopt, result->error->message);
      return;
    }
    if (!result->message_template || result->message_template->empty()) {
      done(std::nullopt, signin::WalletChallengeError(std::string(), apierror::kFailed));
      return;
    }
    done(*result->message_template, std::string());
  });
}

void SdkHost::SignWithSolanaWallet(
    WalletConnect::Provider provider, const std::string& message,
    std::function<void(bool, std::string, std::string, std::string)> done) {
  // No SetAuthState here on purpose: this is not a sign-in and the session must
  // not move (see on_error above).
  CancelPendingWalletFlows("superseded by a wallet signature request");
  walletSignMessage_ = message;
  walletSignDone_ = std::move(done);
  wallet_.Connect(provider);  // continues on the deep-link callback
}

void SdkHost::SignWithBittensorWallet(
    const std::string& walletId, const std::string& walletAddress, const std::string& purpose,
    std::function<void(bool, std::string, std::string, std::string, std::string)> done) {
  // Not a sign-in: the auth state does not move (see on_error above).
  const uint64_t flow = CancelPendingWalletFlows("superseded by a wallet signature request");
  BeginBittensorProof(flow, walletId, purpose, walletAddress,
                      [done = std::move(done)](BittensorProofOutcome outcome) {
                        if (!outcome.ok) {
                          done(false, std::string(), std::string(), std::string(),
                               std::move(outcome.error));
                          return;
                        }
                        done(true, outcome.proof.Address, outcome.proof.Signature,
                             outcome.proof.Message, std::string());
                      });
}

void SdkHost::SignNetworkConsent(
    const std::string& walletId, const urnet::SnNetworkConsentChallengeResult& challenge,
    std::function<void(bool, std::string, std::string, std::string, std::string, std::string)>
        done) {
  // Not a sign-in: the auth state does not move (see on_error above). Nothing
  // asks for a challenge on the way: the wallet signs the server's consent.
  CancelPendingWalletFlows("superseded by a payout consent signature");
  const std::string purpose(bittensor::kPurposeConsent);
  uint64_t serial = 0;
  auto session = BeginBittensorSession(
      walletId, purpose,
      [done = std::move(done)](BittensorProofOutcome outcome) {
        if (!outcome.ok) {
          done(false, std::string(), std::string(), std::string(), std::move(outcome.code),
               std::move(outcome.error));
          return;
        }
        done(true, outcome.proof.Address, outcome.proof.Signature, outcome.proof.Message,
             std::string(), std::string());
      },
      serial);
  if (!session) return;
  try {
    // the message verbatim, bound to its coldkey and expiry; a message that is
    // not a network consent is refused, and so is one already expired
    // (challenge_expired)
    session->setNetworkConsentChallenge(challenge, BittensorNowMillis());
  } catch (std::exception const&) {
    // the code alone, here and to the page, which logs it too: the sdk's text
    // can name the address
    const std::string refusal = session->errorCode();
    LogError("sdkhost: the payout consent challenge was refused: {}", refusal);
    FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed")), refusal});
    return;
  }
  OpenBittensorWallet(serial, session);
}

void SdkHost::SignFleetAuthorization(
    const std::string& walletId, const std::string& message, const std::string& coldkeySs58,
    std::function<void(bool, std::string, std::string, std::string)> done) {
  if (!bittensor::kBridgeSignsFleet) {
    done(false, std::string(), std::string(), Narrow(Localized(bittensor::kFleetUnavailableKey)));
    return;
  }
  CancelPendingWalletFlows("superseded by a Top 200 key signature");
  uint64_t serial = 0;
  auto session = BeginBittensorSession(
      walletId, std::string(bittensor::kPurposeFleet),
      [done = std::move(done)](BittensorProofOutcome outcome) {
        if (!outcome.ok) {
          done(false, std::string(), std::move(outcome.code), std::move(outcome.error));
          return;
        }
        done(true, outcome.proof.Signature, std::string(), std::string());
      },
      serial);
  if (!session) return;
  try {
    // the message verbatim, bound to its coldkey; anything else is refused
    session->setFleetAuthorization(message, coldkeySs58, BittensorNowMillis());
  } catch (std::exception const&) {
    // the code alone: the sdk's text can name the address
    const std::string refusal = session->errorCode();
    LogError("sdkhost: the Top 200 key approval was refused: {}", refusal);
    FinishBittensorProof(serial, {false, {}, Narrow(Localized("wallet_connect_failed")), refusal});
    return;
  }
  OpenBittensorWallet(serial, session);
}

void SdkHost::HandleDeepLink(const std::string& url) {
  // the campaign emails' buttons: urnetwork://onboarding/<step>
  if (url.rfind("urnetwork://onboarding/", 0) == 0) {
    if (onOnboardingLink_) onOnboardingLink_(url);
    return;
  }
  // Every browser round trip answers here: the wallet bridge hosts and the
  // urnetwork://oauth/<provider> return of the api's Google / Apple callbacks
  // (on_sso below) and of its Microsoft and X callbacks
  // (HandleBrowserSignInReturn).
  wallet_.HandleDeepLink(url);
}

void SdkHost::SetProductUpdatesOptOut(bool optOut) {
  productUpdatesOptOut_ = optOut;
  if (optOut && events_) events_->SignupOptoutChanged(false);
}

void SdkHost::ApplySignupPreferences(urnet::NetworkCreateArgs& args) const {
  if (productUpdatesOptOut_) args.product_updates = false;
}

void SdkHost::AuthNetworkClientWithLocale(const urnet::AuthNetworkClientArgs& args,
                                          urnet::AuthNetworkClientCallback callback) {
  nlohmann::json json = args;
  json["time_zone"] = LocalTimeZoneId();
  // the user's first language, else the app's; the sdk adds the whole list
  // (setMailLocale). An unknown one is left out, never sent as "en".
  const std::vector<std::string> languages = DeviceLanguages();
  const std::string locale = languages.empty() ? ClientEventLocale() : languages.front();
  if (!locale.empty()) json["locale"] = locale;
  const std::string body = json.dump();
  auto* fn = new urnet::AuthNetworkClientCallback(std::move(callback));
  urnet_api_auth_network_client(api_->handle(), body.c_str(),
                                &urnet::detail::oneshot_auth_network_client, fn);
}

// ---- Sign in with Google / Apple / Microsoft / X (the provider's web flow, the api's callback)


bool SdkHost::HasPendingAuthJwt() {
  std::scoped_lock lock(mutex_);
  return pendingAuthJwt_.has_value();
}

// ---- the single sign-on stack (SsoStack.h) ---------------------------------

std::vector<sso::Provider> SdkHost::SignInStack() {
  static std::atomic<bool> logged{false};
  // no api list: the sdk's default stack, with nothing asked of the api
  const auto stack = ReadSdkList(logged, "signInStack", [] {
    return urnet::signInStack(std::nullopt, sso::BuildMethods());
  });
  return stack ? sso::StackProviders(*stack) : std::vector<sso::Provider>{};
}

void SdkHost::SignInWithSso(const std::string& provider, std::function<void(AuthResult)> done) {
  if (!sso::ProviderFor(provider)) {
    if (done) done({false, false, "unknown sign-in provider"});
    return;
  }
  const std::uint64_t authEpoch = AttemptEpoch();
  SetRegistrationAuthState(authEpoch, AuthState::Authenticating);
  {
    std::scoped_lock lock(mutex_);
    // a fresh sign-in supersedes any retained token or wallet auth
    pendingAuthJwt_.reset();
    pendingAuthJwtType_.clear();
    pendingWalletAuth_.reset();
  }
  // the browser round trip has ONE pair of callbacks: whatever was waiting is TOLD
  CancelPendingWalletFlows("superseded by a sign-in");
  walletAuthEpoch_ = authEpoch;
  walletAuthDone_ = std::move(done);
  OpenSsoAttempt(provider, add_sign_in::SsoPurpose::SignIn);
}

void SdkHost::OpenSsoAttempt(const std::string& provider, add_sign_in::SsoPurpose purpose) {
  // Fresh per attempt: `state` is echoed by the provider and `nonce` rides
  // inside the identity token it issues, so a stale or replayed callback can
  // match neither. Both come from the SDK's random source, like a wallet nonce.
  // Both providers run their own web flow: the state carries the platform
  // claim the api's callback reads to redirect back to this app
  // (urnetwork://oauth/<provider>). The callback origin is pinned to the
  // OPERATOR's api (ids::kOperatorApiUrl), not the pointed-at space's:
  // bringyour manages the provider registrations and the exchange secret
  // centrally, and the token that comes back signs into the ACTIVE space
  // through AuthLoginWithSso -> /auth/login, which verifies signature +
  // audience with no provider config of its own.
  const std::string apiUrl = ids::kOperatorApiUrl;
  if (provider == urnet::AuthJwtTypeMicrosoft || provider == urnet::AuthJwtTypeX) {
    // Microsoft's and X's attempts are the sdk's (oauth_browser_sign_in.go):
    // the state (with this platform's claim) and the nonce, the start url on
    // the same operator's api, and the check of the return
    // (HandleBrowserSignInReturn). No attempt or no url opens no browser,
    // which on_error answers as one that would not open.
    const bool x = provider == urnet::AuthJwtTypeX;
    SsoAttempt attempt{.provider = provider, .purpose = purpose};
    std::string startUrl;
    try {
      if (x) {
        attempt.x = std::make_shared<urnet::XSignInAttempt>(
            urnet::newXSignInAttempt(urnet::OAuthPlatformWindows));
        startUrl = attempt.x->startUrl(apiUrl);
      } else {
        attempt.microsoft = std::make_shared<urnet::MicrosoftSignInAttempt>(
            urnet::newMicrosoftSignInAttempt(urnet::OAuthPlatformWindows));
        startUrl = attempt.microsoft->startUrl(apiUrl);
      }
    } catch (const std::exception& e) {
      LogError("sdkhost: no {} sign-in attempt: {}", provider, e.what());
      startUrl.clear();
    }
    ssoAttempt_ = attempt;
    LogInfo("sdkhost: {} sign-in armed{}", provider,
            purpose == add_sign_in::SsoPurpose::Add ? " (adding a sign-in method)" : "");
    // opens the browser; the rest continues on the deep-link callback
    wallet_.OpenApiSignIn(provider, startUrl,
                          Narrow(Localized(x ? "error_signing_in_with_x"
                                             : "error_signing_in_with_microsoft")));
    return;
  }
  const std::string state = WalletConnect::OAuthState(urnet::generateNonce());
  ssoAttempt_ = SsoAttempt{provider, state, urnet::generateNonce(), purpose};
  // the provider (and whether it is an add): the state and the nonce are the
  // attempt's secrets
  LogInfo("sdkhost: {} sign-in armed{}", provider,
          purpose == add_sign_in::SsoPurpose::Add ? " (adding a sign-in method)" : "");
  // opens the browser; the rest continues on the deep-link callback (on_sso)
  // both callers admit only these providers: no other flow exists
  if (provider == "apple") {
    wallet_.OpenAppleOAuth(apiUrl, ssoAttempt_->state, ssoAttempt_->nonce);
  } else if (provider == "google") {
    wallet_.OpenGoogleOAuth(apiUrl, ssoAttempt_->state, ssoAttempt_->nonce);
  }
}

void SdkHost::HandleBrowserSignInReturn(const std::string& provider, const std::string& url) {
  const bool x = provider == urnet::AuthJwtTypeX;
  // NO ATTEMPT OF THIS PROVIDER IN FLIGHT: as for a Google or Apple return
  // (on_sso), a late or replayed one must not move the auth state, and a
  // Microsoft return is no answer to an X attempt, nor the reverse.
  if (!ssoAttempt_ || ssoAttempt_->provider != provider ||
      !(x ? static_cast<bool>(ssoAttempt_->x) : static_cast<bool>(ssoAttempt_->microsoft))) {
    LogWarn("sdkhost: a {} sign-in return arrived with no {} sign-in in flight, ignoring it",
            provider, provider);
    return;
  }
  // The sdk checks the echoed state and the token's nonce. A return that
  // cannot be used comes back as an error whose message starts with its code
  // (urnet::BrowserSignInErrorCode*, the same for both providers). The code is
  // kept, and for a return the server refused (failed) its words
  // (urnet::browserSignInRefusalText), which say what to do (owner 2026-12-06,
  // Question 90): only a return with this attempt's state fails, so they are
  // the server's. The rest of any other message can quote the link, which any
  // program can fire.
  std::string idToken;
  std::string failure;
  std::string refusal;
  try {
    if (x) {
      if (auto result = ssoAttempt_->x->finish(url)) idToken = result->IdToken;
    } else {
      if (auto result = ssoAttempt_->microsoft->finish(url)) idToken = result->IdToken;
    }
    if (idToken.empty()) failure = urnet::BrowserSignInErrorCodeNoToken;
  } catch (const std::exception& e) {
    failure = urnet::browserSignInErrorCodeOf(e.what());
    if (failure.empty()) failure = urnet::BrowserSignInErrorCodeFailed;
    refusal = urnet::browserSignInRefusalText(e.what());
  }
  // another attempt's return (a stale tab, a replayed link): this one keeps
  // waiting for its own
  if (failure == urnet::BrowserSignInErrorCodeNotThisAttempt) {
    LogWarn("sdkhost: a {} sign-in return did not match the sign-in in flight, ignoring it",
            provider);
    return;
  }
  const SsoAttempt attempt = *ssoAttempt_;
  const std::uint64_t authEpoch = walletAuthEpoch_;
  ssoAttempt_.reset();
  LogInfo("sdkhost: a {} sign-in return matched the sign-in in flight{}", provider,
          failure.empty() ? std::string() : "; it carried " + failure);
  const bool add =
      add_sign_in::RouteSsoReturn(attempt.purpose) == add_sign_in::SsoReturnRoute::AddAuth;
  if (!failure.empty()) {
    // What the person sees: nothing for a cancel on the provider's page, the
    // unavailable line while the server has no sign-in configured for it, the
    // server's words for a return it refused in words, and the provider's own
    // line for anything else.
    const bool cancelled = failure == urnet::BrowserSignInErrorCodeCancelled;
    const bool unavailable = failure == urnet::BrowserSignInErrorCodeNotConfigured;
    std::string message;
    if (unavailable) {
      message = Narrow(Localized(x ? "x_sign_in_unavailable" : "microsoft_sign_in_unavailable"));
    } else if (!cancelled) {
      message = refusal.empty() ? Narrow(Localized(sso::RefusalLineKey(provider))) : refusal;
    }
    if (add) {
      if (auto addDone = std::exchange(ssoAddDone_, nullptr)) {
        addDone(std::string(),
                cancelled ? std::string(add_sign_in::kProviderCancelled) : message);
      }
      return;
    }
    auto done = std::exchange(walletAuthDone_, nullptr);
    if (!done) return;
    // a cancel leaves the sign-in screen as it was
    SetRegistrationAuthState(authEpoch, cancelled ? AuthState::LoggedOut : AuthState::Error,
                             message);
    done({false, false, message});
    return;
  }
  // Who started the attempt decides where its token goes, as for on_sso: an
  // add-owned attempt adds the identity to the current network and never
  // signs in.
  if (add) {
    if (auto addDone = std::exchange(ssoAddDone_, nullptr)) addDone(idToken, std::string());
    return;
  }
  auto done = std::exchange(walletAuthDone_, nullptr);
  AuthLoginWithSso(attempt.provider, idToken, done ? done : [](AuthResult) {}, authEpoch);
}

std::string SdkHost::SignInRefusalWords(const std::string& provider, const std::string& message) {
  std::string words = urnet::signInRefusalText(message);
  if (words.empty()) words = Narrow(Localized(sso::RefusalLineKey(provider)));
  return words;
}

// ---- adding a sign-in method (AddSignIn.h) ---------------------------------
// None of these touch the auth state, the pending sign-in auth or the jwt:
// the add sheet posts what they return to addAuth on the current network.

void SdkHost::SsoTokenForAdd(const std::string& provider,
                             std::function<void(std::string, std::string)> done) {
  if (!sso::ProviderFor(provider)) {
    if (done) done(std::string(), "unknown sign-in provider");
    return;
  }
  // the browser round trip has ONE pair of callbacks: whatever was waiting is TOLD
  CancelPendingWalletFlows("superseded by adding a sign-in method");
  ssoAddDone_ = std::move(done);
  OpenSsoAttempt(provider, add_sign_in::SsoPurpose::Add);
}

void SdkHost::SignSolanaForAdd(
    WalletConnect::Provider provider,
    std::function<void(std::string, std::string, std::string, std::string)> done) {
  const uint64_t flow = CancelPendingWalletFlows("superseded by adding a sign-in method");
  // the server's add-auth accepts only a message it issued, so always a fresh
  // one, under the add purpose: the server issues an add challenge only to the
  // network whose credential asks, and add-auth takes no other
  RequestWalletChallenge(urnet::SOL, std::string(), std::string(bittensor::kPurposeAdd),
                         [this, flow, provider, done](std::optional<std::string> message,
                                                      std::string error) {
    if (!walletFlows_.IsCurrent(flow)) {
      done(std::string(), std::string(), std::string(),
           std::string(bridge::kSupersededPrefix) + "another wallet flow");
      return;
    }
    if (!message) {
      // the add sheet shows the error as it is: a failed call's token in
      // words (SignInCalls.h), a refusal in the server's
      const char* key = signin::WalletChallengeFailureKey(error);
      done(std::string(), std::string(), std::string(),
           key ? Narrow(Localized(key))
               : error.empty() ? std::string("could not fetch wallet challenge") : error);
      return;
    }
    SignWithSolanaWallet(provider, *message,
                         [done, message = *message](bool ok, std::string address,
                                                    std::string signature, std::string signError) {
                           if (!ok) {
                             done(std::string(), std::string(), std::string(), std::move(signError));
                             return;
                           }
                           done(std::move(address), std::move(signature), message, std::string());
                         });
  });
}

void SdkHost::SignBittensorForAdd(
    const std::string& walletId,
    std::function<void(std::string, std::string, std::string, std::string)> done) {
  const uint64_t flow = CancelPendingWalletFlows("superseded by adding a sign-in method");
  BeginBittensorProof(
      flow, walletId, std::string(bittensor::kPurposeAdd), std::string(),
      [done = std::move(done)](BittensorProofOutcome outcome) {
        if (!outcome.ok) {
          done(std::string(), std::string(), std::string(), std::move(outcome.error));
          return;
        }
        done(outcome.proof.Address, outcome.proof.Signature, outcome.proof.Message,
             std::string());
      });
}

void SdkHost::CancelAddSignIn() {
  CancelPendingWalletFlows("superseded by the add sheet closing");
}

void SdkHost::AuthLoginWithSso(const std::string& provider, const std::string& idToken,
                               std::function<void(AuthResult)> done, std::uint64_t authEpoch) {
  if (!ContinueAuthAttempt(authEpoch, done)) return;
  urnet::AuthLoginArgs args;
  args.auth_jwt_type = provider;
  args.auth_jwt = idToken;
  // UNDER mutex_: the browser answers minutes after the pill was pressed, and
  // in between the user is free to open Change Network API, whose
  // ApplyNetworkServer reassigns api_ under this same lock and RELEASES the
  // handle this line is about to call through. urnet::Api is move-only, so
  // holding the lock across the dispatch is what there is. authLogin queues its
  // callback onto an SDK thread rather than running it inline, so this does
  // not re-enter.
  std::scoped_lock lock(mutex_);
  if (!api_) {
    const AuthResult r = SignInCallFailed(std::nullopt, "the network session went away during sign-in");
    SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
    if (done) done(r);
    return;
  }
  // The identity token is a bearer credential; nothing below logs the args.
  keyedSignIns_.fetch_add(1, std::memory_order_acq_rel);
  api_->authLogin(args, [this, provider, idToken, done, authEpoch](std::optional<urnet::AuthLoginResult> result,
                                                        std::optional<std::string> err) {
    keyedSignIns_.fetch_sub(1, std::memory_order_acq_rel);
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    if (err || !result) {
      const AuthResult r = SignInCallFailed(err, "no result");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // the session cap's refusal as its token, else the server's words for
    // the refusal or the provider's own line (SignInRefusalWords)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      AuthResult r = SignInRefused(error);
      if (!sessionlimit::SignInRefusalKey(error)) {
        r.error = SignInRefusalWords(provider, error);
        r.refusalText = r.error;
      }
      SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
      if (done) done(r);
      return;
    }
    if (result->network && !result->network->by_jwt.empty()) {
      if (LinkedFirst(result->network->by_jwt, authEpoch, done)) return;
      RegisterNetworkClient(result->network->by_jwt, done ? done : [](AuthResult) {}, authEpoch);
      return;
    }
    // Authenticated, but this identity has no network yet: retain the token
    // (and which provider issued it) and let the UI route to the
    // create-network step (name + terms, no password), the same shape the
    // wallet path uses.
    bool current = false;
    {
      std::scoped_lock lock(mutex_);
      current = AuthEventIsCurrent(authEpoch);
      if (current) {
        pendingAuthJwt_ = idToken;
        pendingAuthJwtType_ = provider;
        pendingAuthEpoch_ = authEpoch;
      }
    }
    if (!current) {
      ContinueAuthAttempt(authEpoch, done);
      return;
    }
    AuthResult r;
    r.auth_needs_network = true;
    // a new X account's sign-up starts with the server's name for it
    r.network_name = result->network_name.value_or(std::string());
    SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
    if (done) done(r);
  });
}

void SdkHost::AuthLoginWithWallet(const std::string& address, const std::string& signature,
                                  const std::string& message,
                                  WalletConnect::Provider provider,
                                  std::uint64_t authEpoch) {
  if (!AuthEventIsCurrent(authEpoch)) return;
  const std::uint64_t flow = walletFlows_.Current();
  urnet::WalletAuthArgs w;
  w.wallet_address = address;
  w.wallet_signature = signature;
  w.wallet_message = message;
  // TAO is sr25519 over an ss58 address; SOL is ed25519 over a base58 pubkey.
  w.blockchain = provider == WalletConnect::Provider::Bittensor ? urnet::TAO : urnet::SOL;
  urnet::AuthLoginArgs args;
  args.wallet_auth = w;
  // a signature from another account than the address comes back as
  // result.error.code (a 401 error otherwise)
  args.result_errors = true;
  keyedSignIns_.fetch_add(1, std::memory_order_acq_rel);
  api_->authLogin(args, [this, w, authEpoch, flow](std::optional<urnet::AuthLoginResult> result,
                                                     std::optional<std::string> err) {
    keyedSignIns_.fetch_sub(1, std::memory_order_acq_rel);
    std::function<void(AuthResult)> done;
    // Logout invalidates the epoch before answering this slot. An older API
    // response must not take the callback of a newer wallet sign-in.
    if (!ApplyToAttempt(authEpoch, [&] {
          if (walletFlows_.IsCurrent(flow)) done = std::exchange(walletAuthDone_, nullptr);
        }) || !done) return;
    if (err || !result) {
      const AuthResult r = SignInCallFailed(err, "no result");
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    // the session cap's refusal as its token, else the server's message,
    // with its words for the screen (SignInRefused)
    if (const std::string error = sessionlimit::SignInErrorOf(result->error); !error.empty()) {
      const AuthResult r = SignInRefused(error);
      SetRegistrationAuthState(authEpoch, AuthState::Error, RelayErrorOf(r));
      if (done) done(r);
      return;
    }
    if (result->network && !result->network->by_jwt.empty()) {
      if (LinkedFirst(result->network->by_jwt, authEpoch, done)) return;
      RegisterNetworkClient(result->network->by_jwt, done, authEpoch);
      return;
    }
    // The wallet authenticated but isn't linked to a network yet: retain the
    // signed wallet auth and let the UI route to the create-network step, which
    // calls CreateNetwork{useWalletAuth} (name + terms, no password).
    bool current = false;
    {
      std::scoped_lock lock(mutex_);
      current = AuthEventIsCurrent(authEpoch);
      if (current) {
        pendingWalletAuth_ = w;
        pendingWalletEpoch_ = authEpoch;
      }
    }
    if (!current) {
      ContinueAuthAttempt(authEpoch, done);
      return;
    }
    AuthResult r;
    r.wallet_needs_network = true;
    SetRegistrationAuthState(authEpoch, AuthState::LoggedOut);
    if (done) done(r);
  });
}

// "The device says it is on a location" -> the status the UI should see.
//
// In an rpc-only session there is no tunnel, so being on a location does NOT
// mean connected: the DeviceLocal will happily negotiate with providers, but no
// route exists and no packet is carried. Reporting RpcOnly rather than Up is
// what keeps every `state == TunnelState::Up` test in the UI reading false,
// which is the whole reason RpcOnly is a distinct state and not a flag beside
// Up.
void SdkHost::SetModeNoticeHandler(ModeNoticeHandler h) {
  std::scoped_lock lock(noticeMutex_);
  onModeNotice_ = std::move(h);
}

void SdkHost::SetModeNoticeObserver(ModeNoticeHandler h) {
  std::scoped_lock lock(noticeMutex_);
  onModeNoticeObserver_ = std::move(h);
}

SdkHost::ModeNoticeHandler SdkHost::ModeNoticeHandlerCopy() const {
  std::scoped_lock lock(noticeMutex_);
  return onModeNotice_;
}

SdkHost::ModeNoticeHandler SdkHost::ModeNoticeObserverCopy() const {
  std::scoped_lock lock(noticeMutex_);
  return onModeNoticeObserver_;
}

// Both subscribers, observer first, with the lock released before either runs.
void SdkHost::DeliverModeNotice(const ModeNotice& notice) const {
  if (auto observer = ModeNoticeObserverCopy()) observer(notice);
  if (auto handler = ModeNoticeHandlerCopy()) handler(notice);
}

// ---- Advanced Mode (D5) ----------------------------------------------------
//
// The same shape as the mode notice above, for the same reason: the value
// exists before any view does. See the block on CurrentAdvancedMode in SdkHost.h.

void SdkHost::SetAdvancedModeHandler(AdvancedModeHandler h) {
  std::scoped_lock lock(advancedMutex_);
  onAdvancedMode_ = std::move(h);
}

SdkHost::AdvancedModeHandler SdkHost::AdvancedModeHandlerCopy() const {
  std::scoped_lock lock(advancedMutex_);
  return onAdvancedMode_;
}

void SdkHost::SetAdvancedMode(bool on) {
  // PERSIST FIRST, PUBLISH SECOND — the order PublishSessionFailure uses, and
  // for the same reason. The publish is best-effort; the recorded value is what
  // actually reaches a surface built later, through RefreshAdvancedMode().
  advancedMode_.store(on, std::memory_order_release);
  SaveAppPref("advanced_mode", on);
  LogInfo("sdkhost: advanced mode {}", on ? "on" : "off");
  RefreshAdvancedMode();
}

void SdkHost::RefreshAdvancedMode() {
  // No mutex_ anywhere on this path. It reads one atomic and copies one
  // std::function, and taking mutex_ here would put a UI-thread call behind
  // whatever BootstrapSession is doing.
  auto handler = AdvancedModeHandlerCopy();
  if (!handler) return;
  handler(CurrentAdvancedMode());
}

// ---- the service keeps stopping (sdk TunnelStartBackoff) --------------------

namespace {

// Unix milliseconds from the system clock, the time the sdk's backoff takes.
int64_t ServiceRunNowUnixMilli() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::shared_ptr<urnet::TunnelStartBackoff> SdkHost::ServiceRunBackoff() const {
  std::scoped_lock lock(serviceRunMutex_);
  return serviceRunBackoff_;
}

bool SdkHost::CurrentServiceKeepsStopping() const {
  const auto backoff = ServiceRunBackoff();
  if (!backoff) return false;
  try {
    return backoff->failing(ServiceRunNowUnixMilli());
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the service restart backoff could not answer: {}", e.what());
    return false;
  }
}

void SdkHost::NoteServiceRunReached() {
  bool reached = false;
  {
    std::scoped_lock lock(serviceRunMutex_);
    if (serviceRunBackoff_ && !serviceRunOpen_) {
      serviceRunOpen_ = true;
      reached = true;
      try {
        const int64_t now = ServiceRunNowUnixMilli();
        // the run starts and connects together: reaching the service is
        // what a desktop app can see of a service that came up
        serviceRunBackoff_->started(now);
        serviceRunBackoff_->connected(now);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: the service restart backoff refused a start: {}", e.what());
      }
    }
  }
  if (reached) RefreshServiceKeepsStopping();
}

void SdkHost::NoteServiceRunGone() {
  bool gone = false;
  int64_t failures = 0;
  {
    std::scoped_lock lock(serviceRunMutex_);
    if (serviceRunBackoff_ && serviceRunOpen_) {
      serviceRunOpen_ = false;
      gone = true;
      try {
        const int64_t now = ServiceRunNowUnixMilli();
        serviceRunBackoff_->stopped(now);
        failures = serviceRunBackoff_->failureCount(now);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: the service restart backoff refused a stop: {}", e.what());
      }
    }
  }
  if (!gone) return;
  if (0 < failures) {
    LogWarn("sdkhost: the service went away {} time(s) in a row within the sdk's "
            "stable uptime; the scm starts it again at the sdk's slower pace",
            failures);
  }
  RefreshServiceKeepsStopping();
}

void SdkHost::SetServiceKeepsStoppingHandler(ServiceKeepsStoppingHandler h) {
  std::scoped_lock lock(keepsStoppingMutex_);
  onServiceKeepsStopping_ = std::move(h);
}

void SdkHost::RefreshServiceKeepsStopping() {
  // no mutex_ on this path, as RefreshAdvancedMode: one sdk read and a copy
  ServiceKeepsStoppingHandler handler;
  {
    std::scoped_lock lock(keepsStoppingMutex_);
    handler = onServiceKeepsStopping_;
  }
  if (!handler) return;
  handler(CurrentServiceKeepsStopping());
}

// The persistent "this app is not carrying traffic" notice.
void SdkHost::PublishModeNotice() {
  // No early return on "no handler": there are TWO subscribers now and the
  // bookkeeping below (clearing sessionFailure_ once a session exists) is state,
  // not presentation — skipping it because nobody happened to be listening left
  // a stale failure standing over a healthy session.
  // No session, nothing to say about one. This gate is load-bearing rather
  // than defensive: the notice derives from sessionMode_, whose default is
  // RpcOnly (the mode that claims less, so a stray read cannot render as
  // connected) â€” so without it an ordinary LOGGED-OUT launch publishes a
  // confident claim that the service is running with --rpc-only.
  // RefreshModeNotice() is public and is exactly what a view calls when it is
  // constructed, which makes that the common path, not an edge case.
  // A bounded secure-control failure can coexist with a live DeviceRemote: the
  // object was constructed, but it never reached an authenticated RPC level.
  // Keep that notice standing across window recreation just like a bootstrap
  // failure; CheckSessionSync clears it when the same generation recovers.
  if (!sessionFailure_.empty()) {
    ModeNotice failed;
    failed.active = true;
    failed.kind = ModeNotice::Kind::SessionFailed;
    failed.message = sessionFailure_;
    DeliverModeNotice(failed);
    return;
  }
  if (!device_) {
    DeliverModeNotice(ModeNotice{});
    return;
  }
  ModeNotice n;
  if (sessionMode_.load() == proto::StartMode::RpcOnly) {
    n.active = true;
    n.kind = ModeNotice::Kind::RpcOnly;
    n.requestedTunnel = requestedMode_ == proto::StartMode::Tunnel;
    n.message =
        n.requestedTunnel
            ? "Developer mode: the service is running with --rpc-only, so this "
              "app asked for a tunnel and did not get one. Nothing is "
              "connected and no traffic is carried."
            : "Developer mode: rpc-only session. Nothing is connected and no "
              "traffic is carried.";
  }
  DeliverModeNotice(n);
}

// "There is no session, and here is why." The user remains SIGNED IN: this is
// a transport/service failure, not an authentication one, and routing them to
// the sign-in screen would destroy a perfectly good session.
void SdkHost::PublishSessionFailure(const std::string& why) {
  // RECORD FIRST, PUBLISH SECOND. The publish is best-effort — on the startup
  // path there is usually no handler yet, because the window is not built until
  // the first tray click — so the record is what actually reaches the user, via
  // RefreshModeNotice() when the view is finally constructed.
  // The reasons are written as clause fragments ("the URnetwork service is not
  // running or cannot be reached"), because until now nothing ever RENDERED
  // one — the notice was dropped before it reached a view. Glued naively they
  // produce "...cannot be reached Nothing is connected.", which is what
  // actually appeared on screen the first time this was made visible. Make the
  // fragment a sentence: capitalise it, and give it a full stop if it has no
  // terminal punctuation of its own.
  if (why.empty()) {
    sessionFailure_ =
        "Could not start a session with the URnetwork service. Nothing is connected.";
  } else {
    std::string sentence = why;
    sentence[0] = static_cast<char>(
        std::toupper(static_cast<unsigned char>(sentence[0])));
    const char last = sentence.back();
    if (last != '.' && last != '!' && last != '?') sentence += '.';
    sessionFailure_ = sentence + " Nothing is connected.";
  }
  ModeNotice n;
  n.active = true;
  n.kind = ModeNotice::Kind::SessionFailed;
  n.message = sessionFailure_;
  DeliverModeNotice(n);
}

void SdkHost::AdoptServiceFacts(const proto::TunnelStatus& st) {
  lastServiceState_.store(st.state);
  serviceStateKnown_.store(true, std::memory_order_release);
  lastServiceDnsApplied_.store(st.dns_applied);
  // The third service-owned fact, adopted here for the same reason as the other
  // two: this process cannot observe it, and inferring it from a mode flag is
  // what let the app report a captured machine as disconnected.
  lastServiceRoutesInstalled_.store(st.routes_installed);
  lastServiceHeldForReconnect_.store(st.held_for_reconnect);
  // The system stop (owner decision 2026-12-18), from a status the service
  // sent: a failed call's default status says nothing of it.
  if (0 < st.protocol_version &&
      lastServiceSystemStopped_.exchange(st.system_stopped) != st.system_stopped) {
    LogInfo("sdkhost: the service says {}",
            st.system_stopped ? "an administrator stopped it: the kill switch holds nothing "
                                "until the user connects"
                              : "the system stop is over");
    std::function<void(bool)> handler;
    {
      std::scoped_lock lock(systemStoppedHandlerMutex_);
      handler = onServiceSystemStopped_;
    }
    if (handler) handler(st.system_stopped);
  }
  // A tunnel up again ends the held reconnects' backoff.
  if (st.state == proto::TunnelState::Up) heldReconnectAttempt_.store(0);
  // ...and the provider-only device, which only the service holds: what the
  // provide indicator shows while there is no session (FillProviderOnlyStats).
  const bool providerWasRunning = serviceProviderRunning_.exchange(st.provider_running);
  serviceProviderMode_.store(st.provider_running ? st.provider_mode : 0);
  serviceProviderNetworkKey_.store(st.provider_running && st.provider_network_key);
  serviceProviderKnown_.store(true);
  // Its client count is get_provider_stats' to say again; a provider that
  // started or stopped is that loop's to show or take off now, not next tick.
  if (!st.provider_running) serviceProviderClients_.store(-1);
  if (providerWasRunning != st.provider_running) KickProviderOnlyStats();
  // Bind this process's SDK whenever the service reports a tunnel session:
  // Preparing carries the routes since capture at Connect (protocol 5), and the
  // route flag keeps the binding through Up.
  const bool bindEgress = st.routes_installed ||
                         st.state == proto::TunnelState::Preparing;
  ApplySdkEgressBind(bindEgress ? st.egress_index4 : 0,
                     bindEgress ? st.egress_index6 : 0,
                     bindEgress ? "the service is preparing or carrying traffic"
                                : "the service reports no tunnel session");
  // The outcome of a feedback's log upload rides on the status the service
  // pushes when the upload ends.
  FollowServiceLogUpload(st);
  // Per-app split tunneling's availability: the driver loads in the service's
  // process, so only a status the service sent can say. A failed call hands
  // back a default status, protocol_version 0, which says nothing of it.
  if (0 < st.protocol_version) AdoptAppSplit(appsplit::FromStatus(st));
  std::scoped_lock lock(wfpStateMutex_);
  lastServiceWfpState_ = st.wfp_state;
}

void SdkHost::SetAppSplitHandler(std::function<void()> h) {
  std::scoped_lock lock(appSplitHandlerMutex_);
  onAppSplit_ = std::move(h);
}

void SdkHost::AdoptAppSplit(const appsplit::State& split) {
  if (serviceAppSplit_.exchange(split) == split) return;
  if (split.availability == appsplit::Availability::Unavailable) {
    LogInfo("sdkhost: per-app split tunneling is unavailable on this PC ({}, Windows "
            "error {}): the App split rules sheet keeps the rules set and takes no new one",
            appsplit::ToString(split.reason), split.error);
  } else {
    LogInfo("sdkhost: per-app split tunneling is {} on this PC",
            appsplit::ToString(split.availability));
  }
  // The split tunnel's capabilities follow the driver: the session's
  // enforcement derives the plan again, and with no session the stored rules'
  // plan goes to the service again.
  PostWrite("split capabilities", [this] {
    std::scoped_lock lock(mutex_);
    // every open screen, the session's and the stored rules'
    {
      std::vector<std::shared_ptr<urnet::SplitRulesViewController>> rules;
      std::vector<std::shared_ptr<urnet::AppSplitViewController>> apps;
      {
        std::scoped_lock drawerLock(drawerMutex_);
        rules = {splitRulesVc_, storedSplitRulesVc_};
        apps = {appSplitVc_, storedAppSplitVc_};
      }
      for (const auto& vc : rules) {
        if (vc) vc->setCapabilities(SplitCapabilities());
      }
      for (const auto& vc : apps) {
        if (vc) vc->setCapabilities(SplitCapabilities());
      }
    }
    if (splitEnforcement_) {
      splitEnforcement_->setCapabilities(SplitCapabilities());
    } else if (localState_) {
      if (auto list = localState_->getBlockActionOverrides()) PushStoredSplitPlan(*list);
    }
  });
  std::function<void()> tell;
  {
    std::scoped_lock lock(appSplitHandlerMutex_);
    tell = onAppSplit_;
  }
  if (tell) tell();
}

void SdkHost::ApplySdkEgressBind(int64_t index4, int64_t index6, const char* why) {
  const int64_t packed = (index4 << 32) | (index6 & 0xFFFFFFFFll);
  {
    std::scoped_lock lock(egressMutex_);
    if (sdkEgressBound_ == packed) return;
    sdkEgressBound_ = packed;
    // Inside the lock, so the last thread to decide is also the last to tell the
    // SDK. See the field comment: the interleaving this prevents leaves the
    // process pinned to a stale interface.
    urnet::setEgressInterfaceIndex(index4, index6);
  }
  // Moved TO an interface: what this process's sdk already holds was made
  // unbound or on the interface just left, so tell it the network moved
  // (urnet::networkChanged drops its pooled api connections). On a worker: this
  // may be the pipe reader, or the bootstrap thread holding mutex_.
  if (index4 != 0 || index6 != 0) sdkNetworkKick_.Request();
  if (index4 != 0) {
    LogInfo("sdkhost: [R1] this process's sdk sockets are now pinned to "
            "ifIndex v4={} v6={} ({}). The UI has its OWN sdk instance, so the "
            "service's bind never covered it and its platform traffic was being "
            "carried by the tunnel it reports on. It is only reachable because "
            "the service also permits URnetwork.exe by app id whenever its "
            "firewall is in force — without that permit this bind would make "
            "the app fail faster, not work.",
            index4, index6, why);
  } else {
    LogInfo("sdkhost: [R1] this process's sdk egress binding is CLEARED ({}); "
            "sockets follow the route table again, which is correct with no "
            "tunnel in force.",
            why);
  }
}

// ---- the slow-internet feed (SlowInternet.h) ----------------------------------
//
// See SetTransportDelayHandler in the header.

namespace {
// The sdk's TransportDelay onto the plain reading the tray and the pill
// decide on, so neither sees an sdk type and SlowInternet.h stays pure.
slow::Reading ReadingOf(const urnet::TransportDelay& delay) {
  slow::Reading reading;
  reading.upQuality = delay.UpQuality;
  reading.downQuality = delay.DownQuality;
  reading.upBitsPerSecond = delay.UpBitsPerSecond;
  reading.downBitsPerSecond = delay.DownBitsPerSecond;
  reading.upQueueDelayMillis = delay.UpQueueDelayMillis;
  reading.downQueueDelayMillis = delay.DownQueueDelayMillis;
  reading.fallback = delay.Fallback;
  reading.noNetwork = delay.NoNetwork;
  return reading;
}
}  // namespace

void SdkHost::BeginTransportDelay(std::uint64_t generation, std::uint64_t device) {
  std::scoped_lock lock(transportDelayMutex_);
  transportDelayDevice_ = device;
  transportDelayFeed_.Begin(generation);
  PublishTransportDelayLocked();
}

void SdkHost::EndTransportDelay() {
  std::scoped_lock lock(transportDelayMutex_);
  transportDelayDevice_ = 0;
  transportDelayFeed_.Begin(0);
  PublishTransportDelayLocked();
}

void SdkHost::NoteTransportDelay(std::uint64_t generation, slow::Reading reading) {
  std::scoped_lock lock(transportDelayMutex_);
  if (!transportDelayFeed_.Note(generation, std::move(reading))) return;
  PublishTransportDelayLocked();
}

void SdkHost::NoteTransportDelayRemote(std::uint64_t generation, bool remoteConnected) {
  {
    std::scoped_lock lock(transportDelayMutex_);
    const bool reconnected = transportDelayFeed_.NoteRemote(generation, remoteConnected);
    PublishTransportDelayLocked();
    if (!reconnected) return;
  }
  // Back: what the device says now, not what it said before the remote went
  // down. The sync replays the level too; this read also brings the numbers.
  transportDelayReader_.Request();
}

void SdkHost::PublishTransportDelayLocked() {
  std::optional<slow::Reading> value = transportDelayFeed_.Current();
  // nothing shows while the computer has no network (SlowInternet.h)
  value = slow::ShownReading(value);
  if (value == transportDelayPublished_) return;
  transportDelayPublished_ = value;
  if (onTransportDelay_) onTransportDelay_(std::move(value));
}

void SdkHost::ReadTransportDelayOnWorker() {
  std::uint64_t device = 0;
  std::uint64_t generation = 0;
  std::uint64_t revision = 0;
  {
    std::scoped_lock lock(transportDelayMutex_);
    device = transportDelayDevice_;
    generation = transportDelayFeed_.Generation();
    revision = transportDelayFeed_.Revision();
  }
  if (device == 0) return;
  // Device::getTransportDelay by the handle (see the header): never nil in Go;
  // a released handle answers null.
  char* json = urnet_device_get_transport_delay(device);
  if (json == nullptr) return;
  std::optional<slow::Reading> reading;
  try {
    reading = ReadingOf(nlohmann::json::parse(json).get<urnet::TransportDelay>());
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the transport delay failed: {}", e.what());
  }
  urnet_free_string(json);
  if (!reading) return;
  std::scoped_lock lock(transportDelayMutex_);
  if (!transportDelayFeed_.NoteRead(generation, revision, std::move(*reading))) return;
  PublishTransportDelayLocked();
}

// ---- the client limit feed (ClientLimitNotice.h) --------------------------------
//
// See SetClientLimitHandler and RetryClientLimit in the header.

namespace {
// The sdk's ClientLimitStatus onto the plain reading the window and the tray
// decide on.
clientlimit::Reading ClientLimitReadingOf(const urnet::ClientLimitStatus& status) {
  clientlimit::Reading reading;
  reading.status = status.Status;
  reading.retryTimeMillis = status.RetryTime;
  reading.prompt = status.Prompt;
  return reading;
}
}  // namespace

void SdkHost::BeginClientLimit(std::uint64_t generation, std::uint64_t device) {
  std::scoped_lock lock(clientLimitMutex_);
  clientLimitDevice_ = device;
  clientLimitFeed_.Begin(generation);
  PublishClientLimitLocked();
}

void SdkHost::EndClientLimit() {
  std::scoped_lock lock(clientLimitMutex_);
  clientLimitDevice_ = 0;
  clientLimitFeed_.Begin(0);
  PublishClientLimitLocked();
}

void SdkHost::NoteClientLimit(std::uint64_t generation, clientlimit::Reading reading) {
  std::scoped_lock lock(clientLimitMutex_);
  if (!clientLimitFeed_.Note(generation, std::move(reading))) return;
  PublishClientLimitLocked();
}

void SdkHost::NoteClientLimitRemote(std::uint64_t generation, bool remoteConnected) {
  {
    std::scoped_lock lock(clientLimitMutex_);
    const bool reconnected = clientLimitFeed_.NoteRemote(generation, remoteConnected);
    PublishClientLimitLocked();
    if (!reconnected) return;
  }
  // Back: what the device says now, not what it said before the remote went
  // down. A hold that began or ended meanwhile reported to no listener here.
  clientLimitReader_.Request();
}

void SdkHost::PublishClientLimitLocked() {
  std::optional<clientlimit::Reading> value = clientLimitFeed_.Current();
  if (value == clientLimitPublished_) return;
  clientLimitPublished_ = value;
  if (onClientLimit_) onClientLimit_(std::move(value));
}

void SdkHost::ReadClientLimitOnWorker() {
  std::uint64_t device = 0;
  std::uint64_t generation = 0;
  std::uint64_t revision = 0;
  {
    std::scoped_lock lock(clientLimitMutex_);
    device = clientLimitDevice_;
    generation = clientLimitFeed_.Generation();
    revision = clientLimitFeed_.Revision();
  }
  if (device == 0) return;
  // Device::GetClientLimitStatus by the handle: never nil in Go; a released
  // handle answers null.
  char* json = urnet_device_get_client_limit_status(device);
  if (json == nullptr) return;
  std::optional<clientlimit::Reading> reading;
  try {
    reading = ClientLimitReadingOf(nlohmann::json::parse(json).get<urnet::ClientLimitStatus>());
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the client limit status failed: {}", e.what());
  }
  urnet_free_string(json);
  if (!reading) return;
  std::scoped_lock lock(clientLimitMutex_);
  if (!clientLimitFeed_.NoteRead(generation, revision, std::move(*reading))) return;
  PublishClientLimitLocked();
}

void SdkHost::RetryClientLimitOnWorker() {
  std::uint64_t device = 0;
  {
    std::scoped_lock lock(clientLimitMutex_);
    device = clientLimitDevice_;
  }
  if (device == 0) {
    LogInfo("sdkhost: client limit retry: no session");
    return;
  }
  // Device::RetryClientLimit by the handle, forwarded to the service's device.
  // False: no hold was in force, or the sdk ended one in the last 30 s, or the
  // service is out of reach (nothing is queued for later).
  const bool ended = urnet_device_retry_client_limit(device);
  LogInfo("sdkhost: client limit retry: {}",
          ended ? "the hold ended; the device dials the platform again"
                : "no hold ended (none in force, one ended within the sdk's interval, or no "
                  "service)");
  // what the device says now: the hold gone, or back after a refusal
  if (ended) clientLimitReader_.Request();
}

void SdkHost::RetryClientLimitAfterChangeOnWorker() {
  std::uint64_t device = 0;
  {
    std::scoped_lock lock(clientLimitMutex_);
    device = clientLimitDevice_;
  }
  if (device == 0) {
    LogInfo("sdkhost: client limit retry after a change: no session");
    return;
  }
  // Device::RetryClientLimitAfterChange by the handle, forwarded to the
  // service's device; a service on an older sdk gets RetryClientLimit. False:
  // no hold was in force, a change retry ended one in the last 30 s, or the
  // service is out of reach (nothing is queued for later).
  const bool ended = urnet_device_retry_client_limit_after_change(device);
  LogInfo("sdkhost: client limit retry after a change: {}",
          ended ? "the hold ended; the device dials the platform again"
                : "no hold ended (none in force, one ended within the sdk's interval, or no "
                  "service)");
  if (ended) clientLimitReader_.Request();
}

// ---- the tray menu's network rows (NetworkMenuPresentation.h) -------------------
//
// See NetworkMenuOpened in the header. The decisions are the sdk's
// (NetworkMenuViewController): what is listed and in what order, what a row
// copies, and when the devices are read. These run on the UI thread, so they
// take networkMenuMutex_ alone and reach the Api as the pages do (api()).

void SdkHost::NetworkMenuOpened(const std::shared_ptr<const urnet::Sidecar>& sidecar) {
  // signed out: no rows, and no controller left from the last account
  if (!IsLoggedIn() || !apiReady()) {
    CloseNetworkMenu();
    return;
  }
  try {
    const uint64_t apiHandle = api().handle();
    const uint64_t sidecarHandle = sidecar ? sidecar->handle() : 0;
    std::scoped_lock lock(networkMenuMutex_);
    // the network space changed, and its Api with it, or the sidecar came or
    // went: a controller on the new one
    if (networkMenuVc_ &&
        (networkMenuApi_ != apiHandle || networkMenuSidecar_ != sidecarHandle)) {
      networkMenuVc_->close();
      networkMenuVc_.reset();
    }
    if (!networkMenuVc_) {
      networkMenuVc_.emplace(sidecar ? api().openNetworkMenuViewControllerWithSidecar(*sidecar)
                                     : api().openNetworkMenuViewController());
      networkMenuApi_ = apiHandle;
      networkMenuSidecar_ = sidecarHandle;
    }
    networkMenuVc_->menuOpened();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the tray menu's network rows did not open: {}", e.what());
  }
}

void SdkHost::NetworkMenuClosed() {
  try {
    std::scoped_lock lock(networkMenuMutex_);
    if (networkMenuVc_) networkMenuVc_->menuClosed();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the tray menu's network rows did not close: {}", e.what());
  }
}

void SdkHost::CloseNetworkMenu() {
  try {
    std::scoped_lock lock(networkMenuMutex_);
    if (!networkMenuVc_) return;
    networkMenuVc_->close();
    networkMenuVc_.reset();
    networkMenuApi_ = 0;
    networkMenuSidecar_ = 0;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the tray menu's network controller did not close: {}", e.what());
  }
}

urnet::SidecarShellViewController SdkHost::OpenSidecarShell(std::uint64_t epoch) {
  std::scoped_lock lock(mutex_);
  if (!AuthEventIsCurrent(epoch) || !IsLoggedIn() || !networkSpace_) return {};
  urnet::SidecarShellViewController shell = networkSpace_->getApi().openSidecarShellViewController();
#if defined(_DEBUG)
  wchar_t developer[4] = {};
  const DWORD length = ::GetEnvironmentVariableW(L"URNETWORK_SIDECAR_SHELL", developer, 4);
  shell.setBuild(/*developer_switch_allowed=*/true);
  shell.setDeveloperShell(length == 1 && developer[0] == L'1');
#else
  shell.setBuild(/*developer_switch_allowed=*/false);
#endif
  return shell;
}

urnet::Api SdkHost::OpenMemberApi(std::uint64_t epoch) {
  std::scoped_lock lock(mutex_);
  if (!AuthEventIsCurrent(epoch) || !IsLoggedIn() || !networkSpace_) return {};
  return networkSpace_->getApi();
}

std::pair<urnet::SidecarDaemon, urnet::Api> SdkHost::OpenSidecarDaemon(std::uint64_t epoch) {
  std::scoped_lock lock(mutex_);
  if (!AuthEventIsCurrent(epoch) || !IsLoggedIn() || !networkSpace_ || !asyncLocalState_) return {};
  // no presence signer: Windows has none yet, and the daemon refuses what needs
  // one in its own words. It returns at once and asks the daemon on its own thread
  urnet::Api api = networkSpace_->getApi();
  urnet::SidecarDaemonSettings settings =
      urnet::defaultSidecarDaemonSettings().value_or(urnet::SidecarDaemonSettings{});
  // this process runs it, unless the person's own ur does; no program is started
  settings.in_app = true;
  urnet::SidecarDaemon daemon = api.openSidecarDaemon(asyncLocalState_->getLocalState(), {}, settings);
  return {std::move(daemon), std::move(api)};
}

urnet::SidecarDaemon SdkHost::OpenSignedOutDaemon() {
  std::scoped_lock lock(mutex_);
  if (IsLoggedIn() || !networkSpace_ || !asyncLocalState_) return {};
  return networkSpace_->getApi().openSidecarDaemon(asyncLocalState_->getLocalState(), {},
                                                   urnet::defaultSidecarDaemonSettings());
}

void SdkHost::BindForwardingDevice(const urnet::Sidecar& sidecar) {
  std::scoped_lock lock(mutex_);
  if (device_) sidecar.setForwardingDevice(*device_);
}

void SdkHost::GiveLogDevice(const urnet::SidecarSupportViewController& controller) {
  std::scoped_lock lock(mutex_);
  if (device_) controller.setDeviceLogsDevice(*device_);
}

networkmenu::Snapshot SdkHost::NetworkMenu() {
  networkmenu::Snapshot plain;
  if (!IsLoggedIn()) return plain;
  std::optional<urnet::NetworkMenuSnapshot> snapshot;
  try {
    std::scoped_lock lock(networkMenuMutex_);
    if (!networkMenuVc_) return plain;
    snapshot = networkMenuVc_->getSnapshot();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the tray menu's network rows did not read: {}", e.what());
    return plain;
  }
  if (!snapshot) return plain;
  plain.active = true;
  const auto deviceOf = [](const urnet::NetworkMenuDevice& device) {
    networkmenu::Device plainDevice;
    plainDevice.name = device.Name;
    plainDevice.platform = device.Platform;
    plainDevice.online = device.Online;
    plainDevice.copyText = device.CopyText;
    return plainDevice;
  };
  if (snapshot->ThisDevice) {
    plain.hasThisDevice = true;
    plain.thisDevice = deviceOf(*snapshot->ThisDevice);
  }
  if (snapshot->Peers) {
    for (const urnet::NetworkMenuDevice& peer : *snapshot->Peers) plain.peers.push_back(deviceOf(peer));
  }
  plain.peerOverflowCount = snapshot->PeerOverflowCount;
  plain.loaded = snapshot->Loaded;
  plain.errorId = snapshot->ErrorId;
  plain.listenersState = snapshot->ListenersState;
  if (snapshot->ListenerGroups) {
    for (const urnet::NetworkMenuListenerGroup& group : *snapshot->ListenerGroups) {
      networkmenu::ListenerGroup plainGroup;
      plainGroup.deviceName = group.DeviceName;
      plainGroup.thisDevice = group.ThisDevice;
      plainGroup.badge = group.Badge;
      plainGroup.reviewInApp = group.ReviewInApp;
      if (group.Entries) {
        for (const urnet::NetworkMenuListenerEntry& entry : *group.Entries) {
          networkmenu::ListenerEntry plainEntry;
          plainEntry.address = entry.Address;
          plainEntry.description = entry.ListenerDescription;
          plainEntry.badge = entry.Badge;
          plainEntry.rule = entry.Rule;
          plainEntry.copyText = entry.CopyText;
          plainGroup.entries.push_back(std::move(plainEntry));
        }
      }
      plain.listenerGroups.push_back(std::move(plainGroup));
    }
  }
  plain.listenerOverflowCount = snapshot->ListenerOverflowCount;
  return plain;
}

// ---- the device list (ManageDevicesSheet) ----------------------------------------
//
// See OpenManageDevices in the header. The decisions are the sdk's
// (ManageDevicesViewController): what is listed and in what order, what can be
// removed, and the retry that adds this device again after a removal. This only
// opens it on the right thing, hands its snapshots to the sheet, and closes it.

void SdkHost::OpenManageDevices(bool forSignIn, ManageDevicesHandler handler) {
  const std::uint64_t generation = manageDevicesGeneration_.fetch_add(1) + 1;
  {
    std::scoped_lock lock(manageDevicesMutex_);
    manageDevicesHandler_ = std::make_shared<ManageDevicesHandler>(std::move(handler));
    manageDevicesForSignIn_ = forSignIn;
  }
  PostWrite("open the device list", [this, generation] {
    std::scoped_lock lock(mutex_);
    OpenManageDevicesLocked(generation);
  });
}

void SdkHost::OpenManageDevicesLocked(std::uint64_t generation) {
  std::scoped_lock lock(manageDevicesMutex_);
  // closed, or opened again, since this open was asked for
  if (generation != manageDevicesGeneration_.load()) return;
  CloseManageDevicesVcLocked();
  bool opened = false;
  try {
    if (!manageDevicesForSignIn_ && device_) {
      // on the session's device: a removal ends its client limit hold
      manageDevicesVc_ = device_->openManageDevicesViewController();
      manageDevicesOwner_ = ManageDevicesOwner::Device;
      manageDevicesSession_ = sessionGeneration_;
      opened = static_cast<bool>(manageDevicesVc_);
    } else {
      opened = OpenManageDevicesOnApiLocked(manageDevicesForSignIn_);
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the device list failed: {}", e.what());
  }
  if (!opened) {
    // signed out, or the refused sign-in is gone: the sheet says to sign in
    LogInfo("sdkhost: the device list has no sign-in to open with");
    manageDevicesOwner_ = ManageDevicesOwner::None;
    if (manageDevicesHandler_ && *manageDevicesHandler_)
      (*manageDevicesHandler_)(ManageDevicesUpdate{urnet::ManageDevicesSnapshot{}, false});
    return;
  }
  LogInfo("sdkhost: the device list is open (on {})",
          manageDevicesOwner_ == ManageDevicesOwner::Device ? "the session's device"
          : manageDevicesOwner_ == ManageDevicesOwner::SignIn ? "the refused sign-in"
                                                              : "the api");
  StartManageDevicesLocked(generation);
}

bool SdkHost::OpenManageDevicesOnApiLocked(bool forSignIn) {
  if (!api_) return false;
  std::string byJwt;
  urnet::ManageDevicesSignInRetry retry;
  if (forSignIn) {
    std::scoped_lock lock(refusedSignInMutex_);
    if (!refusedSignIn_) return false;
    byJwt = refusedSignIn_->byJwt;
    // a removal freed a slot: the refused sign-in registers again
    retry = [this] { RetryRefusedSignIn(); };
  } else {
    // no device to add again: the account's sign-in that the api holds, and no retry
    if (!loggedIn_.load(std::memory_order_acquire)) return false;
  }
  manageDevicesVc_ = forSignIn
                         ? urnet::newSignInManageDevicesViewController(*api_, byJwt, std::move(retry))
                         : api_->openManageDevicesViewController();
  manageDevicesOwner_ = forSignIn ? ManageDevicesOwner::SignIn : ManageDevicesOwner::Api;
  manageDevicesSession_ = 0;
  return static_cast<bool>(manageDevicesVc_);
}

void SdkHost::StartManageDevicesLocked(std::uint64_t generation) {
  bool canManage = false;
  try {
    canManage = manageDevicesVc_.getCanManage();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the device list's credential could not be read: {}", e.what());
  }
  // Copies the handler and takes no lock of this host's: the list calls it on
  // its goroutines, and from inside start, refresh and removeDevice too, while
  // manageDevicesMutex_ is held. A snapshot of an older open is dropped.
  const auto handler = manageDevicesHandler_;
  manageDevicesSub_ = manageDevicesVc_.addManageDevicesListener(
      [this, generation, handler, canManage](std::optional<urnet::ManageDevicesSnapshot> snapshot) {
        if (!snapshot || !handler || !*handler) return;
        if (generation != manageDevicesGeneration_.load()) return;
        (*handler)(ManageDevicesUpdate{std::move(*snapshot), canManage});
      });
  // loads the list; its first snapshot (loading) reaches the sheet from here
  manageDevicesVc_.start();
}

void SdkHost::CloseManageDevicesVcLocked() {
  manageDevicesSub_ = urnet::Sub{};
  if (manageDevicesVc_) {
    try {
      if (manageDevicesOwner_ == ManageDevicesOwner::Device && device_ &&
          manageDevicesSession_ == sessionGeneration_) {
        device_->closeManageDevicesViewController(manageDevicesVc_);
      } else {
        manageDevicesVc_.close();
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: closing the device list failed: {}", e.what());
    }
  }
  manageDevicesVc_ = urnet::ManageDevicesViewController{};
  manageDevicesOwner_ = ManageDevicesOwner::None;
  manageDevicesSession_ = 0;
}

void SdkHost::ReopenManageDevicesOffDeviceLocked() {
  std::scoped_lock lock(manageDevicesMutex_);
  if (manageDevicesOwner_ != ManageDevicesOwner::Device) return;
  CloseManageDevicesVcLocked();
  const std::uint64_t generation = manageDevicesGeneration_.load();
  if (OpenManageDevicesOnApiLocked(/*forSignIn=*/false)) {
    LogInfo("sdkhost: the session ended under the device list: it is open on the api now");
    StartManageDevicesLocked(generation);
  }
}

void SdkHost::RefreshManageDevices() {
  std::scoped_lock lock(manageDevicesMutex_);
  if (manageDevicesVc_) manageDevicesVc_.refresh();
}

void SdkHost::RemoveManagedDevice(const std::string& clientId) {
  std::scoped_lock lock(manageDevicesMutex_);
  if (!manageDevicesVc_) return;
  LogInfo("sdkhost: the device list removes a device");
  manageDevicesVc_.removeDevice(clientId);
}

void SdkHost::SearchManagedDevices(const std::string& search) {
  std::scoped_lock lock(manageDevicesMutex_);
  if (manageDevicesVc_) manageDevicesVc_.setSearch(search);
}

void SdkHost::FilterManagedDevices(const std::string& filterId) {
  std::scoped_lock lock(manageDevicesMutex_);
  if (manageDevicesVc_) manageDevicesVc_.setFilter(filterId);
}

void SdkHost::LoadManagedDevices(bool after) {
  std::scoped_lock lock(manageDevicesMutex_);
  if (!manageDevicesVc_) return;
  if (after) {
    manageDevicesVc_.loadMore();
  } else {
    manageDevicesVc_.loadBefore();
  }
}

void SdkHost::CloseManageDevices() {
  manageDevicesGeneration_.fetch_add(1);
  {
    std::scoped_lock lock(manageDevicesMutex_);
    manageDevicesHandler_.reset();
  }
  PostWrite("close the device list", [this] {
    std::scoped_lock lock(mutex_);
    std::scoped_lock vcLock(manageDevicesMutex_);
    CloseManageDevicesVcLocked();
  });
}

bool SdkHost::HasRefusedSignIn() const {
  std::scoped_lock lock(refusedSignInMutex_);
  return refusedSignIn_.has_value();
}

void SdkHost::RetryRefusedSignIn() {
  std::optional<RefusedSignIn> refused;
  {
    std::scoped_lock lock(refusedSignInMutex_);
    refused = refusedSignIn_;
  }
  if (!refused) return;
  LogInfo("sdkhost: the device list freed a slot: the refused sign-in registers again");
  // The auth state carries the outcome to the window, as it carried the
  // refusal: signed in, or the sign-in page's error again. The first attempt's
  // own callback has had its answer and is not called twice.
  RegisterNetworkClient(
      refused->byJwt,
      [](AuthResult r) {
        LogInfo("sdkhost: the refused sign-in's retry {}", r.ok ? "signed in" : "did not sign in");
      },
      refused->epoch);
}

// ---- the network country (P052) ---------------------------------------------
//
// See the contract in the header and Common/NetworkCountry.h.

namespace {
// How long a launch waits for the first reading. Microseconds on a PC whose
// default route is not a mobile broadband adapter (two IP helper reads), tens
// of milliseconds when it is (a COM call into the WWAN service); this bounds
// the case where that service does not answer.
constexpr std::chrono::milliseconds kNetworkCountryFirstReadWait{1000};
}  // namespace

void SdkHost::StartNetworkCountryWatch() {
  if (networkCountryWatch_) return;
  networkCountryWatch_ = std::make_unique<NetworkCountryWatch>(
      [] { return ReadNetworkCountry(); },
      [this](const netcountry::Reading& reading) { ApplyNetworkCountry(reading); });
  networkCountryChanges_ =
      std::make_unique<DefaultRouteChanges>(networkCountryWatch_->NetworkEventSink());
  if (!networkCountryWatch_->WaitFirstReport(kNetworkCountryFirstReadWait)) {
    LogWarn("sdkhost: the network country was not read within {}ms; the network "
            "spaces are built without it, and it applies in place when the read "
            "lands",
            kNetworkCountryFirstReadWait.count());
  }
}

void SdkHost::ApplyNetworkCountry(const netcountry::Reading& reading) {
  {
    std::scoped_lock lock(networkCountryMutex_);
    networkCountry_ = reading;
  }
  // This process's own dials (sign-in, the api) first: they need no service.
  urnet::setNetworkCountryCode(reading.code);
  LogInfo("sdkhost: network country \"{}\" ({})", reading.code, reading.source);
  PushNetworkCountry("the network country changed");
}

void SdkHost::PushNetworkCountry(const char* why) {
  std::scoped_lock pushLock(networkCountryPushMutex_);
  if (!service_.IsConnected()) return;
  const netcountry::Reading reading = CurrentNetworkCountry();
  proto::SetNetworkCountry country;
  country.network_country_code = reading.code;
  country.network_country_source = reading.source;
  if (!service_.SetNetworkCountry(country)) {
    LogInfo("sdkhost: the service did not take the network country \"{}\" ({}); one "
            "older than set_network_country keeps none",
            reading.code, why);
  }
}

void SdkHost::PushNetworkCountryIfMoved(const netcountry::Reading& sent, const char* why) {
  if (CurrentNetworkCountry() == sent) return;
  LogInfo("sdkhost: the network country moved while a request carried \"{}\" ({}); "
          "pushing the current one",
          sent.code, why);
  PushNetworkCountry(why);
}

netcountry::Reading SdkHost::CurrentNetworkCountry() const {
  std::scoped_lock lock(networkCountryMutex_);
  return networkCountry_;
}

// The control channel dropped and nobody asked it to. Runs on the pipe reader
// thread; both handlers it invokes marshal to the UI thread themselves
// (AppController::OnUi), and neither reconnects — see PipeClient.h.
void SdkHost::OnServiceDisconnected() {
  // A service run that went away without the app asking, for the "keeps
  // stopping" line (CurrentServiceKeepsStopping). First, and without mutex_,
  // like the rest of this handler: it runs on the pipe reader, and takes only
  // the runs' own small lock.
  NoteServiceRunGone();
  // WHAT IS TRUE AT THIS INSTANT. The service is what holds the tunnel: the
  // wintun adapter is a software device owned by ITS process, and the WFP
  // policy lives on a session opened with FWPM_SESSION_FLAG_DYNAMIC. If that
  // process exited, both are already gone and the machine is back on its
  // physical adapter in the clear. So the honest reading is "no routes, no DNS
  // applied, no leak guard", and it is also the fail-safe one: it claims less
  // than the truth if the channel dropped for some other reason.
  //
  // WHY IT HAS TO BE PUSHED. Nothing else notices. connectVc_ belongs to a
  // DeviceRemote whose mTLS listener has just gone away and getConnectionStatus()
  // keeps returning the last value it was told, so with no push here the hero
  // stays green, the button still reads Disconnect, the strip still says routes
  // are on, and the last throughput sample stays on screen — for as long as the
  // window is open, because no further push is coming from anywhere.
  lastServiceDnsApplied_.store(false);
  lastServiceRoutesInstalled_.store(false);
  // the floor died with the process too (a known gap: WfpPolicy.h)
  lastServiceHeldForReconnect_.store(false);
  lastServiceState_.store(proto::TunnelState::Stopped);
  // The provider-only device lived in that process too, so nothing provides
  // now. The service-reconnect watchdog's recovery pass re-reads the service
  // (hello) and ends with the provider reconcile, which starts it again on the
  // service that comes back.
  serviceProviderRunning_.store(false);
  serviceProviderMode_.store(0);
  serviceProviderNetworkKey_.store(false);
  serviceProviderClients_.store(-1);
  KickProviderOnlyStats();  // its plots come off now
  // ...and the tun went with it, so nothing must stay pinned to the interface
  // that existed to avoid it. A binding retained across the service's death
  // would outlive the reason for it and pin this process to one NIC for the rest
  // of its life, with nothing left to correct it.
  ApplySdkEgressBind(0, 0, "the service's control channel dropped");
  {
    std::scoped_lock lock(wfpStateMutex_);
    lastServiceWfpState_ = "off";
  }
  // Whether the split-tunnel driver loads is the next service's to say: one
  // started by an update may carry a driver this one did not.
  AdoptAppSplit({});
  // The session went with it. device_ is still constructed on this side, but it
  // points at an mTLS listener inside a process that is gone, so anything that
  // treats "there is a DeviceRemote" as "there is a session" is now wrong — the
  // strip included. The worker checks this same pair (device_ AND a live
  // channel) before it decides whether it has to bootstrap.
  hasSession_.store(false, std::memory_order_release);
  // Struct defaults are exactly the honest reading: Stopped, routes_installed
  // false, dns_applied false, wfp_state "off". The mode is kept so the advanced
  // strip still says which KIND of session this was.
  proto::TunnelStatus st;
  st.mode = sessionMode_.load();
  toldTunnel_.Tell(st);
  // ...and the connect surface, which does not read TunnelStatus at all. See the
  // control-channel clamp at the end of ReadStats.
  PublishStats();
  // NOTHING USED TO PUT THIS BACK. The app noticed the drop, said so in the log,
  // clamped every surface — and then waited forever. Restarting the service
  // under a running app produced an app that could never see it again, which on
  // this machine is the most common way of getting into "Connect does nothing":
  // the tunnel service is started and stopped by hand between runs.
  ScheduleServiceRetry();
}

proto::TunnelStatus SdkHost::SessionStatus(bool haveLocation) const {
  proto::TunnelStatus st;
  const proto::StartMode mode = sessionMode_.load();
  st.mode = mode;
  // THE LAST VALUE THE SERVICE REPORTED, not an inference. This used to read
  // `mode == Tunnel && service_.IsConnected()` — true for the whole life of a
  // tunnel session by construction, because both halves survive a stop. So
  // after a Disconnect, every status this process synthesised still asserted
  // "routes are installed right now" over a machine whose routes had just been
  // given back (or, worse, still claimed them honestly while the button said
  // Disconnected — which was the bug). It is the service that owns the routes;
  // carry what it said, exactly as dns_applied and wfp_state below already do.
  st.routes_installed = lastServiceRoutesInstalled_.load();
  // These two are the SERVICE's to report — this process cannot observe either
  // — so carry the last value it sent rather than the struct default. Defaulting
  // them here would make every app-synthesised push claim "dns not applied, no
  // leak guard" over a perfectly healthy tunnel.
  st.dns_applied = lastServiceDnsApplied_.load();
  {
    std::scoped_lock lock(wfpStateMutex_);
    st.wfp_state = lastServiceWfpState_;
    // The live session's rpc endpoint. Synthesised statuses used to leave this
    // empty, and they are the ONLY statuses a settled session produces — so the
    // advanced strip's RPC field read "none" over a working tunnel, which is
    // the same class of lie as "Session rpc-only" with no session at all.
    //
    // Under wfpStateMutex_ rather than mutex_ deliberately: this function runs
    // with mutex_ held (BootstrapSession, and the connect location listener
    // when ConnectLocked's write tells it inline: a DeviceRemote tells a
    // connect write's listeners from the write, sdk
    // device_remote_connect_state.go) and without it (that listener on an SDK
    // thread, for the device's own report). So it can neither take mutex_ nor
    // rely on it, and the string needs a lock of its own; this is already the
    // "last known session facts" lock. Lock order is mutex_ -> wfpStateMutex_,
    // never the reverse.
    st.rpc_listen_hostport = sessionRpcHostPort_;
  }
  if (mode == proto::StartMode::Tunnel &&
      lastServiceState_.load() == proto::TunnelState::Preparing) {
    st.state = proto::TunnelState::Preparing;
  } else if (!haveLocation) {
    st.state = proto::TunnelState::Stopped;
  } else {
    st.state = mode == proto::StartMode::RpcOnly ? proto::TunnelState::RpcOnly
                                                : lastServiceState_.load();
  }
  return st;
}

bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {
  // caller holds mutex_
  // Cleared on entry and set on every failure path, so a caller that gets false
  // can tell the user WHY. Both callers used to report the same hardcoded
  // "failed to start tunnel session", which is actively misleading for a mode
  // mismatch or an out-of-date service.
  bootstrapError_.clear();
  bootstrapServiceRetryable_ = false;
  // ...and the D8 outcome flag with it: a false return with this set is not a
  // failure, it is the click-only policy declining a cold start. The worker
  // reads it to keep the decline off the failure-notice channel.
  bootstrapDeclined_ = false;
  // Signed out: no session, adopted or started, and nothing to report. Read off
  // loggedIn_ rather than the stored jwt, which a sign-out's asynchronous local
  // logout may not have removed yet (Logout).
  if (!loggedIn_.load(std::memory_order_acquire)) {
    bootstrapDeclined_ = true;
    LogInfo("sdkhost: '{}' found the app signed out: no session is adopted or started",
            reason);
    return false;
  }
  const std::string clientJwt = localState_->getByClientJwt();
  if (clientJwt.empty()) {
    bootstrapError_ = "no client credentials are stored for this device";
    return false;
  }
  // The instance id THIS bootstrap will pair its DeviceRemote with.
  //
  // Mutable, and the reattach branch below overwrites it. Current SDK builds
  // preserve LocalState.instance_id across a JWT refresh, but installations
  // affected by the older rotation bug can still have a disk id different from
  // the one the service's running DeviceLocal was born with. Reattaching with
  // that drifted id is what made DeviceLocalRpc.Sync refuse every sync of a
  // reattached session for its whole life (see RpcSessionBlob.h).
  std::string instanceId = localState_->getInstanceId();

  if (!service_.IsConnected() && !service_.Connect()) {
    bootstrapServiceRetryable_ = true;
    bootstrapError_ =
        "the URnetwork service is not running or cannot be reached";
    LogError("sdkhost: service not reachable");
    return false;
  }
  // A sign-out the service has not done yet: what it runs may still be the old
  // account's, and its identity the old account's. Nothing is adopted or
  // started until it is done; this pass tried first, and the watchdog keeps
  // trying (SignOut.h).
  if (signOut_.Owed()) {
    bootstrapServiceRetryable_ = true;
    bootstrapError_ =
        "the URnetwork service has not yet stopped what the previous sign-in ran";
    LogWarn("sdkhost: '{}' adopts and starts no session: a sign-out is still owed to "
            "the service",
            reason);
    return false;
  }

  try {
    std::string clientPem, serverCertPem, hostPort, rpcSessionId;
    RpcSession persistenceRecord;

    proto::TunnelStatus hello = service_.Hello();
    // hello is a full TunnelStatus and it is the ONLY status a reattach ever
    // sees: nothing pushes an event for a session that was already running when
    // this process started. Its dns_applied and wfp_state were read for `state`
    // and `mode` and then dropped, so a reattached tunnel rendered with the
    // struct defaults — "dns not applied", "no leak guard" — over a session that
    // may be perfectly healthy, until some unrelated start/stop happened to
    // correct it.
    AdoptServiceFacts(hello);
    // The service's running devices may hold an older network country than
    // this process reads — a reattach after a relaunch, or a service that
    // restarted — and a hello is the first word with it either way.
    PushNetworkCountry("the service answered hello");

    // Capture at Connect (owner rule, 2026-12-16): an older service answers a
    // start with Preparing and nothing captured, so the user's traffic would go
    // out in the clear while this app showed a connect in progress. Refused
    // before any start, as the version-4 gate before it was.
    if (requestedMode_ == proto::StartMode::Tunnel &&
        hello.protocol_version < proto::kFirstCaptureAtConnectVersion) {
      bootstrapServiceRetryable_ = true;
      bootstrapError_ = "the running service must be updated before connecting "
                        "(holding traffic from connect requires control protocol v5)";
      LogError("sdkhost: stage=bootstrap protocol={} capture_at_connect=unsupported",
               hello.protocol_version);
      return false;
    }

    // Version 3 is the first protocol in which a live status proves which
    // DeviceLocal and which mTLS generation own the listener. Refuse before a
    // start: an older service would discard rpc_session_id and its Start()
    // begins by tearing down any existing tunnel.
    if (hello.protocol_version < proto::kFirstRpcSessionIdentityVersion) {
      bootstrapServiceRetryable_ = true;
      bootstrapError_ = std::format(
          "the running URnetwork service uses control protocol v{}; v{}+ is "
          "required for safe RPC session adoption. Update the service.",
          hello.protocol_version, proto::kFirstRpcSessionIdentityVersion);
      LogError("sdkhost: REFUSING to start or adopt an RPC session: service "
               "protocol v{} cannot report instance_id/rpc_session_id "
               "(requires v{}+)",
               hello.protocol_version, proto::kFirstRpcSessionIdentityVersion);
      return false;
    }
    if (hello.protocol_version > proto::kProtocolVersion) {
      bootstrapServiceRetryable_ = true;
      bootstrapError_ = std::format(
          "the running URnetwork service uses control protocol v{}, but this "
          "app understands through v{}. Update the app or reinstall the "
          "matching app and service together.",
          hello.protocol_version, proto::kProtocolVersion);
      LogError("sdkhost: REFUSING service protocol v{} with app protocol v{}; "
               "a partial upgrade/downgrade cannot be adopted safely",
               hello.protocol_version, proto::kProtocolVersion);
      return false;
    }

    if (requestedMode_ == proto::StartMode::RpcOnly) {
      // A service older than kFirstStartModeVersion has no `mode` handler: it
      // drops the field, runs all eight steps and rewrites this machine's
      // routes and DNS. Refuse BEFORE start_tunnel â€” after it the damage is
      // done and all we could do is revert. This check is the ONLY thing that
      // distinguishes "honours mode" from "ignores mode"; without it the
      // safest-looking configuration in the tree is the one that silently
      // builds a real tunnel.
      if (hello.protocol_version < proto::kFirstStartModeVersion) {
        LogError("sdkhost: REFUSING to start a session. URNETWORK_RPC_ONLY is "
                 "set, but the running service speaks control protocol v{} and "
                 "only v{}+ understands the start mode â€” it would ignore the "
                 "field, build a REAL TUNNEL and rewrite this machine's routes "
                 "and dns. Update the installed service, or run `urnetworkd "
                 "console --rpc-only` from this build.",
                 hello.protocol_version, proto::kFirstStartModeVersion);
        bootstrapError_ = std::format(
            "URNETWORK_RPC_ONLY is set, but the running service is too old to "
            "honour it (control protocol v{}, needs v{}+). It would build a "
            "real tunnel. Update the service, or run `urnetworkd console "
            "--rpc-only` from this build.",
            hello.protocol_version, proto::kFirstStartModeVersion);
        return false;
      }
      // A live TUNNEL when we asked for rpc-only. Attaching would be honestly
      // REPORTED, but it also hands this process the authority to tear that
      // tunnel down: TeardownSessionLocked -> StopTunnel -> NetworkConfig::
      // Revert, reachable from Logout and from re-registration. Somebody who
      // set the env var to guarantee "this run cannot touch my network" must
      // not find that Log out reverted the tunnel they were using.
      if (proto::IsSessionLive(hello.state) &&
          hello.mode == proto::StartMode::Tunnel) {
        LogError("sdkhost: REFUSING to attach. URNETWORK_RPC_ONLY is set, but "
                 "the service is running a REAL TUNNEL (state={} "
                 "routes_installed={}). This process would be able to stop it â€” "
                 "a log out or a re-registration reverts its routes. Stop the "
                 "tunnel first, or unset URNETWORK_RPC_ONLY.",
                 proto::ToString(hello.state),
                 hello.routes_installed ? "yes" : "no");
        bootstrapError_ =
            "URNETWORK_RPC_ONLY is set, but the service is running a real "
            "tunnel. This app could stop it, so it will not attach. Stop the "
            "tunnel first, or unset URNETWORK_RPC_ONLY.";
        return false;
      }
    }

    // Reattach only when the live session's mode is EXACTLY the one we asked
    // for. "At least as capable" was wrong in the rpc-only direction: a tunnel
    // does carry rpc-only traffic, but attaching to it also confers the power
    // to revert it â€” refused above.
    RpcSessionLoad loaded = LoadRpcSession();
    auto& saved = loaded.record;
    LogInfo("sdkhost: rpc session storage is {}", loaded.diagnostic);
    if (loaded.legacyPlaintext) {
      // Old builds persisted the client private key in cleartext. It lacks the
      // generation required for adoption anyway; remove it now rather than
      // leave credential material exposed until the next successful start.
      ClearRpcSession();
      LogWarn("sdkhost: removed legacy plaintext rpc session credentials; a "
              "future explicit Connect will create a protected v1 record");
    }
    const bool liveIsSufficient =
        proto::IsSessionLive(hello.state) && hello.mode == requestedMode_;
    const bool reattaching =
        liveIsSufficient && saved &&
        rpcsession::MatchesLiveSession(*saved, hello.instance_id,
                                       hello.rpc_session_id,
                                       hello.rpc_listen_hostport);
    if (liveIsSufficient && !reattaching) {
      LogWarn("sdkhost: refusing RPC adoption: the live service identity does "
              "not exactly match an adoptable saved record (storage={}, "
              "status_instance={}, status_session={}, status_rpc={})",
              loaded.diagnostic, hello.instance_id.empty() ? "missing" : "set",
              hello.rpc_session_id.empty() ? "missing" : "set",
              hello.rpc_listen_hostport);
    }
    // D8, owner decision: THE TUNNEL STARTS ONLY ON AN EXPLICIT CONNECT
    // GESTURE. An EnsureSession — the resume path at launch, a network-server
    // change, the service-reconnect watchdog — may ADOPT a session that is
    // already running (a reattach changes nothing on the machine), and may do
    // nothing else. The cold start below this gate installs routes, DNS and a
    // firewall policy on a machine nobody touched; the forensics have three
    // app launches and a space switch each doing exactly that with no gesture
    // anywhere in the log. Everything above this line was read-only (hello,
    // the saved blob); declining here leaves the service exactly as found.
    if (attachOnly && !reattaching) {
      bootstrapDeclined_ = true;
      LogInfo("sdkhost: '{}' found no live {} session to reattach to "
              "(service state={}) — NOT starting one. The tunnel starts only "
              "on a Connect gesture.",
              reason, proto::ToString(requestedMode_),
              proto::ToString(hello.state));
      return false;
    }
    if (reattaching) {
      clientPem = saved->client_pem;
      serverCertPem = saved->server_cert_pem;
      hostPort = saved->host_port;
      rpcSessionId = saved->rpc_session_id;
      persistenceRecord = *saved;
      // THE FIX. Pair with the id the session was STARTED with, which the blob
      // carries, not the id sitting on disk now — those differ after any JWT
      // refresh, and DeviceLocalRpc.Sync refuses a nonzero id that is not its
      // own, forever, with no retry that can ever succeed.
      instanceId = saved->instance_id;
      sessionMode_.store(hello.mode);
      LogInfo("sdkhost: reattaching to live {} session at {} (routes_installed={} "
              "instance={})",
              proto::ToString(hello.mode), hostPort,
              hello.routes_installed ? "yes" : "no", instanceId);
    } else {
      // THE ONE START SITE. Every path that can create a service session funnels
      // through this branch, so this line is the complete audit trail of "who
      // started a tunnel and why" — the space-switch start the forensics could
      // not attribute (start #5, 09:57:18, no gesture, no reason line) predates
      // it. Grep for "starting a session (" and every start has a reason.
      LogInfo("sdkhost: starting a session ({})", reason);
      // fresh session: generate per-session RPC key material
      urnet::DeviceRpcKeyMaterial km = urnet::generateDeviceRpcKeyMaterial();
      hostPort = RandomLoopbackHostPort();
      rpcSessionId = urnet::generateNonce();
      clientPem = km.getClientPem();
      serverCertPem = km.getServerCertPem();

      proto::StartTunnel cfg;
      cfg.by_jwt = clientJwt;
      cfg.network_space_json = networkSpace_->toJson();
      cfg.instance_id = instanceId;
      cfg.device_description = DeviceDescription();
      cfg.device_spec = DeviceSpec();
      cfg.app_version = appVersion_;
      cfg.rpc_server_pem = km.getServerPem();
      cfg.rpc_client_cert_pem = km.getClientCertPem();
      cfg.rpc_listen_hostport = hostPort;
      cfg.rpc_session_id = rpcSessionId;
      cfg.mode = requestedMode_;
      // The kill switch now drives a WFP policy in the SERVICE, not just the
      // SDK's routeLocal flag, so the service has to know the persisted
      // preference before it installs the first route. CurrentKillSwitch()
      // reads LocalState when there is no device yet, which is exactly the
      // state we are in here.
      cfg.kill_switch = CurrentKillSwitch();
      // The network country, which the service applies before it builds the
      // device.
      const netcountry::Reading networkCountry = CurrentNetworkCountry();
      cfg.network_country_code = networkCountry.code;
      cfg.network_country_source = networkCountry.source;
      // The user's system proxy, by kind only, for the service's line in the
      // log feedback uploads (SystemProxy.h): this process is the one that
      // can read the user's setting.
      cfg.system_proxy = ReadUserProxyKind();
      // The split rules in the shared model's shapes before any device reads
      // them (sdk MigrateSplitTunnelRules: once per start, before the device,
      // idempotent; Windows' stored rules keep every byte and get no default).
      // Then the tunnel starts with the plan the sdk derives from the stored
      // rules (device_ isn't connected yet); the session's enforcement sends
      // each later one once the device is up (SubscribeDrawer).
      if (localState_) {
        try {
          localState_->migrateSplitTunnelRules(SplitCapabilities(), std::nullopt);
        } catch (const std::exception& e) {
          LogWarn("sdkhost: split rules migration failed: {}", e.what());
        }
        static std::atomic<bool> logged{false};
        if (auto ov = ReadSdkList(logged, "getBlockActionOverrides (local seed)",
                                  [&] { return localState_->getBlockActionOverrides(); })) {
          if (auto plan = urnet::newSplitTunnelPlan(*ov, SplitCapabilities())) {
            const splitadapter::ServiceRules rules = splitadapter::RulesOf(*plan);
            cfg.excluded_app_paths = rules.paths;
            cfg.allowlist_mode = rules.allowlist;
            cfg.pinned_app_paths = rules.pinned;
            cfg.bypass_routes = rules.bypassRoutes;
          }
        }
      }

      // Pending is durable BEFORE the service starts. If this process dies
      // after the service binds RPC but before DeviceRemote syncs, the next
      // process still has the one set of credentials that can adopt it.
      persistenceRecord = {.version = rpcsession::kCurrentVersion,
                           .state = rpcsession::State::Pending,
                           .client_pem = clientPem,
                           .server_cert_pem = serverCertPem,
                           .host_port = hostPort,
                           .instance_id = instanceId,
                           .rpc_session_id = rpcSessionId};
      if (!SaveRpcSession(persistenceRecord)) {
        bootstrapError_ =
            "could not securely persist the RPC credentials before tunnel start";
        LogError("sdkhost: refusing to start: DPAPI/atomic persistence of the "
                 "pending rpc session failed");
        return false;
      }

      proto::TunnelStatus st = service_.StartTunnel(cfg);
      // The start reply is a full status and it is the FIRST one that can carry
      // a live egress index — the pushed event may or may not beat us here, and
      // waiting for it would leave the app's sockets in the tun for the gap.
      // Adopting it is idempotent with whatever arrives next.
      AdoptServiceFacts(st);
      // Whatever the outcome, the service may have applied the request's
      // network country (it does so partway through the start), and a newer
      // one the watch pushed meanwhile may have reached it first.
      PushNetworkCountryIfMoved(networkCountry, "start_tunnel");
      // Live, not "up": an rpc-only session reports state rpc_only and that is
      // success for this call. What the app must never do is treat it as a
      // tunnel, which is why sessionMode_ is taken from the SERVICE's answer
      // and not from what we asked for â€” the service can be clamped to
      // rpc-only, in which case the two differ.
      if (!proto::IsSessionLive(st.state)) {
        bootstrapError_ = st.error.empty()
                              ? std::string("the service could not start a ") +
                                    proto::ToString(cfg.mode) + " session"
                              : st.error;
        LogError("sdkhost: service failed to start a {} session: {}",
                 proto::ToString(cfg.mode), st.error);
        return false;
      }
      if (st.instance_id != instanceId || st.rpc_session_id != rpcSessionId ||
          st.rpc_listen_hostport != hostPort) {
        bootstrapError_ =
            "the service returned a different RPC session identity; the new "
            "session was stopped rather than paired with unknown credentials";
        LogError("sdkhost: REFUSING fresh RPC session: service identity did not "
                 "echo the requested instance/session/endpoint exactly");
        service_.StopTunnel();
        ClearRpcSession();
        return false;
      }
      // The mode we GOT, stored only once the mismatch below has been resolved.
      // Storing it above the check left the refusal branch with sessionMode_ ==
      // Tunnel and no session, which is exactly the state SessionStatus() reads
      // to report routes_installed = true.
      if (st.mode != cfg.mode) {
        if (cfg.mode == proto::StartMode::RpcOnly) {
          // The dangerous direction. We asked for no network changes and the
          // service built a tunnel: routes and DNS have ALREADY been rewritten.
          // The version gate above should make this unreachable, so reaching it
          // means a peer is misreporting its version â€” give the routes back
          // rather than keep a tunnel nobody asked for. This one stays a
          // refusal: adopting it would mean keeping a tunnel that the user
          // explicitly asked not to have.
          bootstrapError_ =
              "the service built a real tunnel for a request that asked for "
              "rpc-only; it has been stopped. Update the service.";
          LogError("sdkhost: the service returned a TUNNEL for an rpc-only "
                   "request (routes_installed={}). This machine's routes and "
                   "dns have already been rewritten by a request that asked for "
                   "the opposite. Stopping it and refusing the session.",
                   st.routes_installed ? "yes" : "no");
          service_.StopTunnel();
          sessionMode_.store(proto::StartMode::RpcOnly);  // no session; claim less
          return false;
        }
        // The safe direction: we asked for a tunnel and the service says it
        // served rpc-only â€” but VERIFY that rather than assume it. `mode` is
        // the peer's label; `routes_installed` is the field Protocol.h
        // designates as the one to trust for "was this machine's network
        // touched". They can disagree: an unrecognised mode string on the wire
        // degrades to RpcOnly, which was fail-safe while a mismatch meant
        // refusal and is NOT fail-safe under adopt. Refusing to check here
        // while checking in the branch above would apply "the peer may be
        if (st.routes_installed) {
          bootstrapError_ =
              "the service reported an rpc-only session but also reported that "
              "it installed routes; it has been stopped.";
          LogError("sdkhost: REFUSING to adopt. The service reports "
                   "mode=rpc_only but routes_installed=yes â€” those cannot both "
                   "be true, and an rpc-only session is defined by having "
                   "written nothing. Stopping it rather than adopting a session "
                   "that may be carrying traffic.");
          service_.StopTunnel();
          sessionMode_.store(proto::StartMode::RpcOnly);  // no session; claim less
          return false;
        }
        // Nothing was written to this machine.
        //
        // ADOPT it rather than refuse. Refusing was the wrong trade: the spec
        // defines the whole Class-B workflow as "needs the service in
        // --rpc-only mode", so a UI agent who starts that console and launches
        // the app must get a driveable app, not a dead one â€” and the previous
        // behaviour put the explanation in the SERVICE's help text, where
        // somebody debugging a dead APP has no reason to look.
        //
        // This is not a silent downgrade, which is the thing S3 exists to
        // prevent. The mechanism that makes it loud TODAY is the clamp at the
        // source: every rendered connect value says disconnected (see the end
        // of ReadStats). The persistent notice raised below is the second
        // mechanism and has NO CONSUMER on this branch â€” P2 binds it â€” so as
        // merged an adopted session shows no banner. Do not describe this as
        // two working mechanisms until that binding exists. Adopting also
        // writes nothing and can only happen when somebody deliberately started
        // a console with --rpc-only; the installed service never does.
        LogWarn("sdkhost: asked the service for a {} session and it served {} â€” "
                "the service is clamped (`urnetworkd console --rpc-only`). "
                "ADOPTING the rpc-only session: nothing was written to this "
                "machine and no traffic will be carried. Raising a persistent "
                "in-app notice so this is not a silent downgrade.",
                proto::ToString(cfg.mode), proto::ToString(st.mode));
      }
      sessionMode_.store(st.mode);
      if (st.mode == proto::StartMode::RpcOnly) {
        LogWarn("sdkhost: RPC-ONLY session at {} â€” the DeviceRemote is live and "
                "every screen is driveable, but no routes exist and no traffic "
                "is carried (routes_installed={}).",
                hostPort, st.routes_installed ? "yes" : "no");
      }
    }

    // The controlling DeviceRemote dials the service's mTLS RPC listener.
    device_ = urnet::newDeviceRemoteWithDefaults(*networkSpace_, clientJwt, instanceId);
    ++sessionGeneration_;
    const std::uint64_t generation = sessionGeneration_;
    activeRpcPersistenceGeneration_.store(generation, std::memory_order_release);
    confirmedRpcPersistenceGeneration_.store(
        persistenceRecord.state == rpcsession::State::Confirmed ? generation : 0,
        std::memory_order_release);
    // The slow-internet feed belongs to this session from here on, before the
    // presence listener below reports on it. So does the client limit feed.
    BeginTransportDelay(generation, device_->handle());
    BeginClientLimit(generation, device_->handle());
    // and the sharing limits', which are known from its first sync
    BeginProvideShare(generation);
    // and the exit filter status (the Advanced settings' word on the exits)
    BeginExitFilterStatus(generation, device_->handle());
    // and the hotspot proxy's join notification (its listener is below)
    BeginProxyDeviceEvents(generation);
    // and the sidecar's forwarding goes through it, while the gate is open
    if (onSidecarDevice_) onSidecarDevice_();
    // and the DNS editor's blocked count reads by this handle, for this session
    {
      std::scoped_lock lock(dnsBlockedCountMutex_);
      dnsBlockedCountDevice_ = device_->handle();
      dnsBlockedCountGeneration_ = generation;
    }

    // Register BEFORE setRpcServer: a loopback sync may complete immediately,
    // and a transition-only listener installed afterwards would miss the only
    // event that confirms the pending credential record. A change that comes
    // while the level check at the end is answered wins over its answer
    // (ReportedValue.h).
    auto remoteChanged = std::make_shared<ReportedValue<bool>>(
        [this, generation, record = persistenceRecord](const bool& remoteConnected) mutable {
      if (remoteConnected) {
        std::scoped_lock persistenceLock(rpcPersistenceMutex_);
        if (activeRpcPersistenceGeneration_.load(std::memory_order_acquire) ==
                generation &&
            confirmedRpcPersistenceGeneration_.load(std::memory_order_acquire) !=
                generation) {
          record.state = rpcsession::State::Confirmed;
          if (SaveRpcSession(record)) {
            confirmedRpcPersistenceGeneration_.store(generation,
                                                      std::memory_order_release);
            LogInfo("sdkhost: rpc session credentials confirmed after authenticated "
                    "DeviceRemote sync");
          } else {
            LogWarn("sdkhost: authenticated rpc sync succeeded, but the confirmed "
                    "credential state could not be persisted");
          }
        }
      }
      // the slow-internet feed is shown only over a connected remote: down,
      // its last level is stale (connect/DELAY.md §10.5)
      NoteTransportDelayRemote(generation, remoteConnected);
      // and so is the client limit feed: down, the last readout may be a hold
      // that has ended since
      NoteClientLimitRemote(generation, remoteConnected);
      NoteProvideShareRemote(generation, remoteConnected);
      if (onRemoteChanged_) onRemoteChanged_(remoteConnected);
    });
    subs_.push_back(device_->addRemoteChangeListener(
        [remoteChanged](bool remoteConnected) { remoteChanged->Reported(remoteConnected); }));
    // The exit filter status (AdvancedSheet.h), functional like the notice
    // below: the Advanced row says it whatever the window shows. Registered
    // here, and read once off this pass (BeginExitFilterStatus above): the
    // getter is an rpc, and registration does not replay the current value.
    subs_.push_back(device_->addExitFilterStatusChangeListener([this, generation](std::string status) {
      NoteExitFilterStatus(generation, std::move(status));
    }));
    // The device's notice that the selected location has no post-quantum exits
    // right now (owner, 2026-11-24), functional like the session listeners
    // below: kept here and carried by the stats push each change asks for, so
    // the tray says it in place of connecting with the window hidden
    // (ReadStats). Registered before setRpcServer, as the remote listener is:
    // the remote fires it with the service's notice when it syncs, so the first
    // sync, which may complete at once, brings a reattached session's notice.
    {
      std::scoped_lock lock(devicePostQuantumMutex_);
      devicePostQuantumGeneration_ = generation;
      devicePostQuantumUnavailable_.reset();
    }
    subs_.push_back(device_->addPostQuantumUnavailableChangeListener(
        [this, generation](std::optional<urnet::PostQuantumUnavailable> notice) {
          {
            std::scoped_lock lock(devicePostQuantumMutex_);
            // a session that ended or was replaced since says nothing
            if (generation != devicePostQuantumGeneration_) return;
            devicePostQuantumUnavailable_ = std::move(notice);
          }
          // on the publish worker: the read's getters are rpcs
          RepublishStats();
        }));
    device_->setRpcServer(clientPem, serverCertPem, hostPort);
    // Listener APIs are edge-triggered. Perform the level check as well so an
    // already-connected remote cannot remain pending forever.
    remoteChanged->Answered(device_->getRemoteConnected());
    {
      std::scoped_lock lock(wfpStateMutex_);
      sessionRpcHostPort_ = hostPort;
    }
    // There IS a session, from here on. Set before the listeners below, because
    // the first status they push reads it.
    hasSession_.store(true, std::memory_order_release);
    // this device's own place in the network's Top 200 spot
    Top200Claim::Shared().SetDevice(*device_);

    // These session listeners are functional rather than presentational: auth
    // invalidation and tray connection state must keep working while hidden.
    // The device is built on this space's Api, so its logout reports the
    // rejection the Api's listener reports (BindApiLocked), after it, a 401
    // that came back over the rpc included. It reads the device's cause by the
    // device's handle before the hop (AuthLogoutCause.h), and the app signs
    // out once for the two reports (AppController, AuthLogoutNotice.h).
    // Each reads the stored sign-in again first (ReadStoredSignIn), so the ui
    // the handler tells reads what the sdk stored: the device removes its
    // sign-in before it reports a logout, and stores a refreshed jwt before it
    // reports the refresh.
    subs_.push_back(device_->addAuthLogoutListener([this, device = device_->handle()] {
      ReadStoredSignIn();
      if (onAuthInvalid_) onAuthInvalid_(authlogout::DeviceCause(device));
    }));
    subs_.push_back(device_->addJwtRefreshListener([this](std::string) {
      ReadStoredSignIn();
      if (onJwtRefreshed_) onJwtRefreshed_();
    }));
    // Whether there is a destination, for the tray: this listener's reports and
    // the answer read at the end of this pass, which a report that comes
    // meanwhile wins over (ReportedValue.h).
    auto hasDestination = std::make_shared<ReportedValue<bool>>([this](const bool& has) {
      toldTunnel_.TellComposed([this, has] { return SessionStatus(has); });
    });
    subs_.push_back(device_->addConnectLocationChangeListener(
        [this, hasDestination](std::optional<urnet::ConnectLocation> location) {
          // what a held reconnect returns to (ReconnectHeldSession)
          if (location) {
            std::scoped_lock lock(selectedLocationMutex_);
            lastConnectLocation_ = location;
          }
          hasDestination->Reported(location.has_value());
        }));
    // The slow-internet feed (SlowInternet.h), functional for the same reason:
    // the tray follows it while the window is hidden. Registered first, then
    // read once: registration does not replay the current value
    // (apple/DELAY.md §5.1), and the getter is an rpc that can wait out the
    // rpc timeout, so the reader asks it, off this pass and off mutex_.
    subs_.push_back(device_->addTransportDelayChangeListener(
        [this, generation](std::optional<urnet::TransportDelay> delay) {
          if (delay) NoteTransportDelay(generation, ReadingOf(*delay));
        }));
    transportDelayReader_.Request();
    // The client limit feed (ClientLimitNotice.h), functional for the same
    // reason: the tray's notice follows it while the window is hidden. The same
    // registration first, then one read off this pass, for the same reasons: a
    // hold the service's device began before this session attached (a relaunch
    // into a held tunnel) reaches the app through the read.
    subs_.push_back(device_->addClientLimitStatusChangeListener(
        [this, generation](std::optional<urnet::ClientLimitStatus> status) {
          if (status) NoteClientLimit(generation, ClientLimitReadingOf(*status));
        }));
    clientLimitReader_.Request();
    // The hotspot proxy's join notification (sdk PROXY-DEVICES.md), functional
    // for the same reason: a device joins while the window is hidden, and on
    // Windows the app posts it, since the service has no screen. The one
    // listener of the session: the service's device tells each join and leave
    // once, in order, with the notify setting as it was at the join, and joins
    // from while this app was away are not replayed, so there is nothing to read.
    subs_.push_back(device_->addHotspotProxyDeviceEventListener(
        [this, generation](std::optional<urnet::HotspotProxyDeviceEvent> event) {
          if (event) NoteProxyDeviceEvent(generation, *event);
        }));
    // Re-apply the persisted performance profile onto the (re)created device
    // (macOS DeviceManager parity: LocalState is the profile's persistence).
    try {
      device_->setPerformanceProfile(localState_->getPerformanceProfile());
    } catch (const std::exception& e) {
      LogWarn("sdkhost: restore performance profile failed: {}", e.what());
    }
    // Seed the provide control mode the same way (macOS parity): the service's
    // DeviceLocal does not restore it from local state itself. There is no
    // provide toggle on windows yet, so this applies the stored default
    // ("never" â€” providing is opt-in) and keeps the device consistent with
    // local state once the toggle lands.
    try {
      device_->setProvideControlMode(localState_->getProvideControlMode());
    } catch (const std::exception& e) {
      LogWarn("sdkhost: restore provide control mode failed: {}", e.what());
    }
    // Seed the transport policies (TRANSPORTSTATS) from the app-side mirror,
    // ONLY when one exists: nullopt means never edited here, and the service's
    // persisted (or default) policy stands. Setting a nullopt would normalize
    // the service's policy back to the default on every bootstrap. The seed
    // queues on the remote and is applied on the next sync, before the
    // destination, then persisted service-side; offline reads answer with it.
    // See ApplyTransportSettings for why the mirror exists.
    try {
      if (auto settings = localState_->getTransportSettings()) {
        device_->setTransportSettings(settings);
      }
      if (auto settings = localState_->getProviderTransportSettings()) {
        device_->setProviderTransportSettings(settings);
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: restore transport settings failed: {}", e.what());
    }
    if (presentationActive_) {
      SubscribeStats();
      SubscribeDrawer();
      // The locations/peers feeds are presentation-scoped too, and EnsureLocations
      // is gated on `device_`. A window that was already presenting while the
      // session bootstrapped (the normal case: the user is looking at Network or
      // has the chooser open while the service comes up) had NO device when it
      // last asked, and nothing re-asked afterwards - so the pane stayed empty
      // for the life of the window. Re-arm here, where the device first exists.
      EnsureLocationsLocked();
    } else {
      // nothing presents, so nothing subscribes: cache the device's answer for the
      // seed a window reads when it is built or navigates to Earnings (O8)
      const bool hasProviderStats = DeviceHasProviderStatsLocked();
      std::scoped_lock drawerLock(drawerMutex_);
      lastHasProviderStats_ = hasProviderStats;
    }

    hasDestination->Answered(device_->getConnectLocation().has_value());

    // Raise the persistent notice LAST, once the session is actually usable, so
    // it can never appear on a bootstrap that then failed. It is deliberately
    // not dismissible: it describes a property of the whole session, not an
    // event, and it stays true until the app is restarted against a normal
    // service.
    sessionFailure_.clear();  // there is a session; the standing reason is gone
    PublishModeNotice();

    LogInfo("sdkhost: session bootstrapped (mode={} rpc={})",
            proto::ToString(sessionMode_.load()), hostPort);
    // A reattached session imported the space when it started, so a region or
    // servers saved since then, by an earlier run of this app or while the
    // service could not take them, have not reached it: hand it the values this
    // space holds (Common/IngressDnsSync.h). A session started here imported
    // them with start_tunnel.
    if (reattaching) QueueIngressDnsLocked("reattached to a running session");
    // …and then GO AND CHECK, because every line above this one succeeded
    // without the service having answered once. See the rpc-sync watchdog in
    // SdkHost.h: this log used to be the last word on a session that was in
    // fact refused, and the user's only symptom was a screen that said nothing.
    ArmSyncWatchdogLocked(sessionGeneration_, reattaching);
    return true;
  } catch (const std::exception& e) {
    bootstrapError_ = e.what();
    bootstrapServiceRetryable_ = !service_.IsConnected();
    LogError("sdkhost: bootstrap failed: {}", e.what());
    return false;
  }
}

// ---- live stats (macOS parity: listener-push, not polling) ----------------

void SdkHost::SubscribeStats() {
  if (!device_ || connectVc_) return;
  connectVc_ = device_->openConnectViewController();
  connectVc_->start();
  contractVc_ = device_->openContractViewController();  // live throughput feed
  auto pub = [this] { PublishStats(); };
  // ConnectViewController: status, provider grid/window size, selected location.
  presentationSubs_.push_back(connectVc_->addConnectionStatusListener(pub));
  presentationSubs_.push_back(connectVc_->addGridListener(pub));
  // The controller's snapshot: its display state can change with no status or
  // grid event, when its degrade hold runs out, and every surface has to hear
  // it then
  presentationSubs_.push_back(
      connectVc_->addSnapshotListener([this](std::optional<urnet::ConnectSnapshot>) { PublishStats(); }));
  // the notice that the selected location has no post-quantum exits
  presentationSubs_.push_back(connectVc_->addPostQuantumUnavailableListener(pub));
  // The selection the sheets read (KeepSelectedLocation). The listener first,
  // then the question, so no change is missed; a report that comes while it is
  // answered wins over the answer (ReportedValue.h).
  auto selection = std::make_shared<ReportedValue<std::optional<urnet::ConnectLocation>>>(
      [this](const std::optional<urnet::ConnectLocation>& location) {
        KeepSelectedLocation(location);
      });
  presentationSubs_.push_back(connectVc_->addSelectedLocationListener(
      [this, selection](std::optional<urnet::ConnectLocation> location) {
        selection->Reported(std::move(location));
        PublishStats();
      }));
  selection->Answered(connectVc_->getSelectedLocation());
  presentationSubs_.push_back(device_->addConnectLocationChangeListener(
      [this](std::optional<urnet::ConnectLocation>) { PublishStats(); }));
  // ContractViewController: throughput points (bytes/bit rate up/down).
  presentationSubs_.push_back(contractVc_->addThroughputListener(pub));
  // Device: contract status (balance/permission), provide on/off/paused,
  // provide secret keys (network-visible bit), tunnel.
  presentationSubs_.push_back(device_->addContractStatusChangeListener(
      [this](std::optional<urnet::ContractStatus>) { PublishStats(); }));
  presentationSubs_.push_back(device_->addProvideChangeListener([this](bool) { PublishStats(); }));
  presentationSubs_.push_back(
      device_->addProvidePausedChangeListener([this](bool) { PublishStats(); }));
  presentationSubs_.push_back(device_->addProvideSecretKeysListener(
      [this](std::optional<urnet::ProvideSecretKeyList> keys) {
        bool hasNetworkKey = false;
        if (keys) {
          for (const auto& key : *keys) {
            if (key.provide_mode == 1 /* network â€” bit set, per-case */) {
              hasNetworkKey = true;
              break;
            }
          }
        }
        provideHasNetworkKey_.store(hasNetworkKey);
        PublishStats();
      }));
  presentationSubs_.push_back(device_->addTunnelChangeListener([this](bool) { PublishStats(); }));
  PublishStats();  // initial snapshot
}

LiveStats SdkHost::ReadStats() {
  LiveStats s;
  // Taken before any read below: the UI orders snapshots by when their read
  // began (StatsReadOrder.h).
  s.readSequence = statsReadSequence_.fetch_add(1, std::memory_order_relaxed) + 1;
  // ...and so is how far the user's gestures had settled: a snapshot read from
  // here on carries what every gesture through it left (TapHold.h). The slot's
  // lock is a leaf, taken inside mutex_ by a read the session worker's write
  // tells inline.
  {
    std::scoped_lock lock(pendingMutex_);
    s.gestureSettled = taphold::SettledThrough(
        gestureIssued_, pendingRequested_ ? pending_.gesture : 0, gestureInFlight_);
  }
  // D4: the DeviceRemote getters below are NOT cached reads. While the rpc
  // transport thinks it is attached, every one of them is a synchronous
  // DeviceLocalRpc.Get* call (device_rpc.go), and against a service that is
  // DYING — socket open, process gone — each blocks until the transport's
  // write timeout tears it down, and each waits on the device's state lock
  // while a connect write holds it through its rpc, up to the rpc timeout.
  // ReadStats used to run on the UI thread (ConnectPage's 1s health tick via
  // RepublishStats, and window activation), and the friend's app glog ended
  // mid Get* burst 4-5s before Windows recorded AppHangB1; it now runs only on
  // SDK callback threads, the session worker and the stats publish worker
  // (RepublishStats), never on the UI thread. The pipe drop is this process's
  // EARLY notice of the death — Go's transport
  // needs seconds more to notice — so with the channel down the device getters
  // are skipped outright. Nothing rendered is lost: the SERVICE_DOWN clamp at
  // the end of this function already replaces everything they would produce.
  // The view-controller reads stay — those objects live in this process and
  // answer from their own pushed state, no rpc involved.
  const bool serviceUp = service_.IsConnected();
  if (connectVc_) {
    s.connectionStatus = connectVc_->getConnectionStatus();
    s.connected = connectVc_->getConnected();
    // The SDK's display state, the one every app draws: connected by its
    // count-based rule, finding providers, its degrade hold and degraded after
    // it, failed. A view-controller read like the two above, no rpc.
    if (auto snapshot = connectVc_->getSnapshot()) s.displayState = snapshot->DisplayState;
    // The SDK decides the no-post-quantum-exits notice; this only carries it
    // to the page. A view-controller read like the two above, no rpc.
    if (auto notice = connectVc_->getPostQuantumUnavailable()) {
      s.postQuantumUnavailable = true;
      if (notice->location && notice->location->name) {
        s.postQuantumUnavailableLocation = *notice->location->name;
      }
    }
    // getGrid() returns a HANDLE, not a value, and while nothing is connected
    // the Go side has no grid object at all — the call comes back as handle 0.
    // The old code called all four grid getters on that zero handle anyway,
    // and each call was a nil-receiver panic on the Go side, recovered and
    // logged by the cgo guard (handles.go: resolveHandle(0) answers ok=true).
    // MEASURED at ~570 "[cgo]urnet_connect_grid_get_* panicked" lines across a
    // session left sitting disconnected, four per stats push, all noise (the
    // owner's beta logs; signed-out never even opens this controller, so the
    // spam was the signed-in idle state — the commonest state there is). A
    // zero handle is the
    // SDK saying "there is no grid"; treat it as the empty grid it is — the
    // defaults below (0 providers, 0x0, no points) are exactly what the
    // rpc-only and service-down clamps already produce, and the hero renders
    // them as its bare lattice. The guard stays correct against the coming SDK
    // fix too (resolveHandle(0) -> ok=false): the calls are simply never made.
    if (auto grid = connectVc_->getGrid()) {
      s.providerCount = grid.getWindowCurrentSize();
      // The provider grid itself, for the hero canvas. getWidth/getHeight return
      // scalars and cannot throw; the point LIST goes through ReadSdkList like
      // every other list getter, because a nil Go slice marshals as the four-byte
      // document `null` and seven of eleven list getters were observed throwing
      // type_error.302 against a live session. An empty grid is a normal state
      // here, so a nullopt simply leaves the vector empty and the hero renders
      // its bare lattice.
      s.gridWidth = grid.getWidth();
      s.gridHeight = grid.getHeight();
      static std::atomic<bool> gridLogged{false};
      if (auto pts = ReadSdkList(gridLogged, "getProviderGridPointList",
                                 [&] { return grid.getProviderGridPointList(); })) {
        s.gridPoints = std::move(*pts);
      }
    }
  } else if (device_ && serviceUp) {  // getConnectLocation is an rpc — see above
    s.connected = device_->getConnectLocation().has_value();
    s.connectionStatus = s.connected ? "DESTINATION_SET" : "DISCONNECTED";
    // no controller reports on it: the health tracker reads it over an active
    // capture as the connection asked for (ConnectionHealth.h)
    s.statusFromLocation = s.connected;
    // nor says the no-post-quantum-exits notice: the device's, as its listener
    // kept it (BootstrapSession), for the tray. Not an rpc.
    {
      std::scoped_lock lock(devicePostQuantumMutex_);
      if (devicePostQuantumUnavailable_) {
        s.postQuantumUnavailable = true;
        const auto& location = devicePostQuantumUnavailable_->location;
        if (location && location->name) s.postQuantumUnavailableLocation = *location->name;
      }
    }
  }
  if (contractVc_) {
    // Most recent throughput point that has a Remote (tunneled) sample.
    // Guarded: see ReadList. This is the site the spec predicted would fire
    // first, because it is on the window-activation path.
    static std::atomic<bool> logged{false};
    auto pts = ReadSdkList(logged, "getThroughputPoints (stats)",
                        [&] { return contractVc_->getThroughputPoints(); });
    if (pts && !pts->empty()) {
      for (auto it = pts->rbegin(); it != pts->rend(); ++it) {
        if (it->Remote) {
          s.downBitsPerSecond = it->Remote->IngressBitRate;
          s.upBitsPerSecond = it->Remote->EgressBitRate;
          break;
        }
      }
    }
  }
  if (device_ && serviceUp) {  // five more rpc getters — see the note at the top
    if (auto cs = device_->getContractStatus(); cs) s.insufficientBalance = cs->InsufficientBalance;
    s.provideEnabled = device_->getProvideEnabled();
    s.providePaused = device_->getProvidePaused();
    s.provideMode = static_cast<int64_t>(device_->getProvideMode());
    s.provideHasNetworkKey = provideHasNetworkKey_.load();
    std::optional<urnet::NetworkPeerList> connectedPeers;
    if (auto np = device_->getNetworkPeers(); np && np->Connected) {
      s.provideClients = static_cast<int64_t>(np->Connected->size());
      s.connectedPeerCount = s.provideClients;
      connectedPeers = std::move(np->Connected);
    }
    // the peers line's other reading, which RemoteConnected() would take
    // mutex_ for on the UI thread
    s.remoteConnected = device_->getRemoteConnected();
    // selected provider (read-only row + dns regional recommendations)
    const std::optional<urnet::ConnectLocation> loc = device_->getConnectLocation();
    if (loc) {
      if (loc->name) s.locationName = *loc->name;
      if (loc->country_code) s.countryCode = *loc->country_code;
      if (loc->country) s.countryName = *loc->country;
    }
    // A selected network peer is named after its device (req4), here rather
    // than in ConnectPage::ApplyStats, whose two reads took mutex_ on the UI
    // thread. The selection is what SelectedLocation answers, without its lock:
    // the presented controller's, read lock-free like its status above, else
    // the device's location.
    s.selectedLocation = connectVc_ ? connectVc_->getSelectedLocation() : loc;
    s.locationName =
        SelectedLocationName(std::move(s.locationName), s.selectedLocation, connectedPeers);
    // The window honesty diagnosis (track 2): the SDK's stall reason and the
    // terminal failed latch. One more rpc getter under the same serviceUp
    // gate as the five above; an old service simply omits the JSON keys and
    // both fields stay at their defaults, which renders as before this
    // feature existed.
    if (auto ws = device_->getWindowStatus()) {
      s.windowStallReason = ws->StallReason;
      s.windowFailed = ws->Failed;
      s.deviceClockWrong = ws->DeviceClockWrong;
      s.deviceClockSkewMillis = ws->DeviceClockSkewMillis;
    }
  } else if (!device_) {
    // No session, so no DeviceRemote: what provides now, if anything, is the
    // service's provider-only device, as its last status said. The provide
    // dot, its ring and the discoverable line read these; without them they
    // said "not providing" over a device that is.
    FillProviderOnlyStats(s);
  }

  // ---- rpc-only: clamp the RENDERED connection state ----------------------
  //
  // LAST, so it covers every field the window renders, including the throughput
  // rates filled in above. It belongs here rather than in the window for two
  // reasons: this is where the fields the UI renders are produced, and it is
  // the only place a fix can reach them without touching the UI layer.
  //
  // Clamping TunnelState was NOT enough, because the user-visible connect
  // status never read TunnelState. The chain that reaches the pixels is
  // getConnectionStatus() -> LiveStats::connectionStatus ->
  // MainWindow::ParseConnectStatus -> ApplyConnectStatus. In rpc-only the
  // DeviceLocal is live and negotiates provider transports normally â€” that is
  // the POINT of the mode, and the spec puts connect controls inside it â€” so
  // the moment a location is picked getConnectionStatus() returns CONNECTED and
  // the window shows "Connected", a green dot, a Disconnect button, "Connected
  // to N providers" and a live rate, with zero packets carried. The tray
  // meanwhile reads TunnelState and stays disconnected, so the app contradicts
  // itself.
  //
  // "RPC_ONLY" is deliberately a value the window does not recognise:
  // ParseConnectStatus documents that anything unrecognised reads as
  // Disconnected, precisely so an unknown status cannot leave the button
  // claiming a connection the SDK never made. This uses that existing fail-safe
  // rather than adding a parallel one.
  s.rpcOnly = sessionMode_.load() == proto::StartMode::RpcOnly;
  if (s.rpcOnly) {
    // The true SDK values are kept, not discarded: the developer surface (P2)
    // is the one place that SHOULD see them. Everything the connect page
    // renders is clamped.
    s.rawConnectionStatus = s.connectionStatus;
    s.rawConnected = s.connected;
    s.connectionStatus = "RPC_ONLY";
    s.displayState.clear();
    s.statusFromLocation = false;
    s.connected = false;  // gates "Connected to N providers" and the rate line
    s.providerCount = 0;
    s.downBitsPerSecond = 0;
    s.upBitsPerSecond = 0;
    // and the grid, for the same reason: the hero canvas renders provider
    // points, and an rpc-only session's DeviceLocal negotiates provider
    // transports normally, so an unclamped grid would draw a live, populated
    // provider window for a mode that carries no traffic.
    s.gridPoints.clear();
    s.gridWidth = 0;
    s.gridHeight = 0;
    // and the window honesty diagnosis: a session that carries no traffic by
    // design cannot claim the connect attempt failed
    s.windowStallReason.clear();
    s.windowFailed = false;
    s.deviceClockWrong = false;
    s.deviceClockSkewMillis = 0;
    // nor that a location has no post-quantum exits for it
    s.postQuantumUnavailable = false;
    s.postQuantumUnavailableLocation.clear();
  }

  // ---- the control channel is gone: the same clamp, the same reason -------
  //
  // The service owns the tunnel. Its process dying takes the wintun adapter and
  // the dynamic WFP session with it, so at that instant nothing is carried and
  // nothing is protected — but connectVc_ hangs off a DeviceRemote whose mTLS
  // listener has just disappeared, and getConnectionStatus() keeps returning the
  // last value it was told. Unclamped, that is a hero that stays green, a button
  // that still says Disconnect and a rate line frozen at its last sample, over a
  // tunnel that no longer exists. Optimistic, and permanent: no correcting push
  // is coming.
  //
  // Deliberately the SAME mechanism as the rpc-only clamp rather than a second
  // one: an unrecognised connection status renders as disconnected
  // (ConnectPage::ParseConnectStatus), so this needs no new UI branch anywhere.
  // Skipped when the rpc-only clamp already fired — that one has already zeroed
  // everything and its notice is the more specific explanation.
  if (!s.rpcOnly && !service_.IsConnected()) {
    s.rawConnectionStatus = s.connectionStatus;
    s.rawConnected = s.connected;
    s.connectionStatus = "SERVICE_DOWN";
    s.displayState.clear();
    s.statusFromLocation = false;
    s.connected = false;
    s.providerCount = 0;
    s.downBitsPerSecond = 0;
    s.upBitsPerSecond = 0;
    s.gridPoints.clear();
    s.gridWidth = 0;
    s.gridHeight = 0;
    s.windowStallReason.clear();
    s.windowFailed = false;
    s.deviceClockWrong = false;
    s.deviceClockSkewMillis = 0;
    s.postQuantumUnavailable = false;
    s.postQuantumUnavailableLocation.clear();
  }

  // ---- aggregate connection health (#27) -----------------------------------
  // LAST, after both clamps, so the tracker consumes exactly the fields the UI
  // will render: an rpc-only or service-down snapshot has already had its
  // status replaced with a sentinel ActivityFromStatus reads as Inactive and
  // its display state cleared. The verdict on the connection is the SDK's
  // display state; ConnectionHealth.h adds only this platform's facts, and
  // what to say with no controller presented, where the service selftest pins
  // it.
  {
    health::Signals hs;
    hs.serviceConnected = service_.IsConnected();
    hs.activity = health::ActivityFromStatus(s.connectionStatus);
    // The display state only counts while a presented controller produced it.
    // connectVc_ is read lock-free here like every other field in this
    // function (see the function's own locking notes).
    hs.displayKnown = !s.rpcOnly && connectVc_.has_value() && hs.serviceConnected;
    hs.display = health::FromDisplayState(s.displayState);
    // the SDK's terminal verdict (already clamped above with everything else)
    hs.windowFailed = s.windowFailed;
    // a hidden window's destination set from the location alone
    hs.statusFromLocation = s.statusFromLocation;
    std::scoped_lock healthLock(healthMutex_);
    s.health = healthTracker_.Update(hs);
    // With no controller presented, Connected is the location's claim or a
    // held one, and the device's no-post-quantum-exits notice is its word that
    // its window has not connected (sdk device_local_post_quantum.go): the
    // snapshot reads connecting, which the tray says the notice in place of.
    if (!hs.displayKnown && s.postQuantumUnavailable && s.health == health::State::Connected) {
      s.health = health::State::Connecting;
    }
  }
  ClampCaptureStats(s);
  return s;
}

void SdkHost::ClampCaptureStats(LiveStats& stats) const {
  const auto state = lastServiceState_.load();
  const health::CaptureSignals capture{
      .serviceConnected = service_.IsConnected(),
      // a floor held for a reconnect is a connect in progress too (owner
      // rule, 2026-12-16: the user never ended the session)
      .preparing = !stats.rpcOnly && (state == proto::TunnelState::Preparing ||
                                     state == proto::TunnelState::Starting ||
                                     lastServiceHeldForReconnect_.load()),
      .active = !stats.rpcOnly && state == proto::TunnelState::Up &&
                lastServiceRoutesInstalled_.load() && lastServiceDnsApplied_.load(),
      .failed = state == proto::TunnelState::Error};
  stats.health = health::WithCapture(stats.health, capture);
  if (!capture.active) {
    if (stats.rawConnectionStatus.empty()) {
      stats.rawConnectionStatus = stats.connectionStatus;
      stats.rawConnected = stats.connected;
    }
    stats.connected = false;
    stats.downBitsPerSecond = stats.upBitsPerSecond = 0;
    stats.connectionStatus = !capture.serviceConnected ? "SERVICE_DOWN"
        : stats.rpcOnly ? "RPC_ONLY"
        : stats.health == health::State::Failed ? "CONNECT_FAILED"
        : capture.preparing ? "CONNECTING" : "DISCONNECTED";
  }
}

void SdkHost::FillProviderOnlyStats(LiveStats& stats) const {
  if (!serviceProviderRunning_.load()) return;
  stats.provideMode = serviceProviderMode_.load();
  // The sdk's own definition (DeviceLocal.GetProvideEnabled): a provider
  // exists exactly when the tier is not none.
  stats.provideEnabled = stats.provideMode != 0;
  stats.provideHasNetworkKey = serviceProviderNetworkKey_.load();
  // Its peers, as the last get_provider_stats answer said. Until one says (or
  // from an older service, which never does) a count would be a guess.
  const int64_t clients = serviceProviderClients_.load();
  stats.provideClients = clients < 0 ? 0 : clients;
  stats.provideClientsUnknown = stats.provideEnabled && clients < 0;
  // The peers line, from the same answer: every connected device, providing or
  // not, as a session's line counts them.
  if (0 <= clients) {
    stats.connectedPeerCount = clients;
    stats.providerOnlyPeers = true;
  }
}

void SdkHost::PublishStats() {
  if (onStats_) onStats_(ReadStats());
}

void SdkHost::PublishStatsOnWorker() {
  try {
    PublishStats();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: a stats publish failed: {}", e.what());
  }
}

// ---- connect drawer feeds (macOS ThroughputStore/ContractDetailsStore/
// BlockActionsStore/DnsSettingsStore parity) --------------------------------

void SdkHost::SubscribeDrawer() {
  // caller holds mutex_ (BootstrapSession)
  if (!device_ || !contractVc_) return;
  blockVc_ = device_->openBlockActionViewController();
  // single-feed view controller: the current sheet is client-only, so open the
  // client feed (open a provider feed into a second VC if a provider sheet is
  // ever added). It owns the display order, the scrolled-away freeze, and the
  // "N new" pending count -- the sheet just reports scroll and renders its rows.
  contractDetailsVc_ = device_->openClientContractDetailsViewController();

  // The stored rules reach the device without a merge here: the DeviceRemote
  // queues the LocalState's rules, the ones set while disconnected included,
  // at its construction and saves what the device reports back
  // (device_remote_saved_settings.go).

  // throughput points feed the three transfer charts
  presentationSubs_.push_back(
      contractVc_->addThroughputListener([this] { PublishThroughput(); }));
  // aggregated per-peer contract rows: the ContractDetailsViewController coalesces
  // the egress + ingress change streams and does the per-peer aggregation +
  // closing lifecycle, then fires one settled ContractRowsChanged we re-read
  presentationSubs_.push_back(
      contractDetailsVc_->addContractRowsListener([this] { PublishContractRows(); }));
  contractDetailsVc_->start();
  // live routing decisions + allow/block counters + overrides ("split rules")
  presentationSubs_.push_back(
      blockVc_->addBlockActionsListener([this] { PublishBlockActions(); }));
  presentationSubs_.push_back(
      blockVc_->addBlockActionStatsListener([this] { PublishBlockStats(); }));
  // The host split rules screen and the inspector's quick actions: the sdk's
  // SplitRulesViewController, which reads the rules and every rule shape.
  {
    auto rulesVc = std::make_shared<urnet::SplitRulesViewController>(
        device_->openSplitRulesViewController());
    rulesVc->setCapabilities(SplitCapabilities());
    presentationSubs_.push_back(rulesVc->addListener(
        [this](std::optional<urnet::SplitRulesSnapshot>) { PublishSplitRules(); }));
    rulesVc->start();
    std::scoped_lock drawerLock(drawerMutex_);
    splitRulesVc_ = std::move(rulesVc);
  }
  // The App split rules sheet: the sdk's AppSplitViewController. Its changes
  // reach the sheet through the app split handler, as the driver's
  // availability does.
  {
    auto appVc = std::make_shared<urnet::AppSplitViewController>(
        device_->openAppSplitViewController());
    appVc->setCapabilities(SplitCapabilities());
    presentationSubs_.push_back(appVc->addListener([this](std::optional<urnet::AppSplitSnapshot>) {
      std::function<void()> tell;
      {
        std::scoped_lock lock(appSplitHandlerMutex_);
        tell = onAppSplit_;
      }
      if (tell) tell();
    }));
    appVc->start();
    std::scoped_lock drawerLock(drawerMutex_);
    appSplitVc_ = std::move(appVc);
  }
  // The split tunnel's enforcement (sdk SplitTunnelEnforcement): the sdk
  // derives the plan from the rules and this PC's capabilities and hands each
  // one to the adapter, which sends it to the service (the driver, the
  // firewall, the pin lookup). The first comes at once.
  splitEnforcement_ = device_->openSplitTunnelEnforcement();
  splitEnforcement_->setCapabilities(SplitCapabilities());
  splitEnforcement_->setAdapter([this](std::optional<urnet::SplitTunnelPlan> plan) {
    // a change of the host rules comes as a plan too (HostRulesChanged), with
    // its bypass host routes
    if (plan) ApplySplitPlan(*plan);
  });
  // the DNS editor's live lookups, the routing decisions' twin, while the
  // editor shows (SetDnsLookupsShown); the open seeds its own list
  if (dnsLookupsShown_.load()) OpenDnsLookupsLocked();
  // the Hotspot proxy sheet's controller the same way, while the sheet shows
  // (SetProxyDevicesShown): this session's device, or the window back from a
  // hide, under the sheet; the open pushes its own first snapshot
  if (proxyDevicesShown_.load()) OpenProxyDevicesLocked();
  // the Advanced panel's controller, kept open with the connect screen: the
  // row's chips and the editor (it asks the api nothing until the carrier
  // picker wants carriers)
  OpenAdvancedSettingsLocked();
  // dns resolver settings + ad/tracker blocker
  presentationSubs_.push_back(device_->addDnsResolverSettingsChangeListener(
      [this](std::optional<urnet::DnsResolverSettings> settings) {
        if (onDnsSettings_) onDnsSettings_(std::move(settings));
      }));
  // the dns resolver's status (connect ADBLOCK3RD C5, C6): its state, its
  // verification and the selection it describes, never the blocked count
  presentationSubs_.push_back(device_->addDnsResolverStatusChangeListener(
      [this](std::optional<urnet::DnsResolverStatus> status) {
        if (onDnsStatus_) onDnsStatus_(std::move(status));
      }));
  presentationSubs_.push_back(device_->addBlockerEnabledChangeListener([this](bool on) {
    if (onBlockerEnabled_) onBlockerEnabled_(on);
  }));
  // transport settings, client + provider policies (TRANSPORTSTATS): the dns
  // settings pattern -- fired by the service's DeviceLocal on change, forwarded
  // over the rpc, re-fired with the service's truth on every sync, and locally
  // by the DeviceRemote for an edit queued while the rpc is down. Seeded below
  // with the getters, like dns.
  presentationSubs_.push_back(device_->addTransportSettingsChangeListener(
      [this](std::optional<urnet::TransportSettings> settings) {
        if (onTransportSettings_) {
          onTransportSettings_(TransportSettingsKind::Client, std::move(settings));
        }
      }));
  presentationSubs_.push_back(device_->addProviderTransportSettingsChangeListener(
      [this](std::optional<urnet::TransportSettings> settings) {
        if (onTransportSettings_) {
          onTransportSettings_(TransportSettingsKind::Provider, std::move(settings));
        }
      }));
  // NO routeLocal LISTENER HERE, and its absence is deliberate. This block used
  // to also push `addRouteLocalChangeListener` into `onRouteLocal_`, which the
  // window turned into ApplyKillSwitchUi. That whole mechanism was replaced: the
  // kill switch is now read through the service facts and driven by
  // SetKillSwitch (AppController), so `onRouteLocal_` no longer exists. Re-adding
  // the listener would install a second, silent source of truth for the one
  // control whose whole job is to be unambiguous about whether this machine is
  // blocked.
  //
  // The provider-locations view controller: the SDK's, so the display order
  // (west to east about the providers' centroid), the selection and the wheel's
  // clamped ends are identical in every app.
  //
  // OPENED BEFORE the connected-provider listener below, and that order is
  // load-bearing: the controller subscribes to the same device listener when it
  // is opened, callbacks fire in subscription order, and PublishProviderLocations
  // reads the controller's ordered window. Registering first would read a window
  // one notify behind.
  //
  // Published under drawerMutex_ (ProviderLocationsController) before its
  // selection listener is added, so a selection the listener tells is read back
  // from this controller.
  {
    auto providerLocations = std::make_shared<urnet::ProviderLocationsViewController>(
        device_->openProviderLocationsViewController());
    std::scoped_lock drawerLock(drawerMutex_);
    providerLocationsVc_ = std::move(providerLocations);
  }
  // signal only: this fires on the thread that moved the selection -- the UI
  // thread's tap or wheel step (SetSelectedProviderClientId,
  // StepProviderSelection), the write worker's removal, the sdk's own as the
  // window drops the selected provider -- so it reads nothing here: the handler
  // marshals first and reads the selection back on the UI thread
  presentationSubs_.push_back(providerLocationsVc_->addSelectedProviderLocationChangeListener(
      [this] {
        if (onProviderSelection_) onProviderSelection_();
      }));
  providerLocationsVc_->start();
  // connected provider locations: signal-only (no payload), so re-read the
  // getter and publish only when the rows actually changed
  presentationSubs_.push_back(device_->addConnectedProviderLocationChangeListener(
      [this] { PublishProviderLocations(); }));
  // provider identities (the e2e-verified set behind the locations badge, and
  // Settings > Post-quantum identity): the sdk's
  // PostQuantumIdentityViewController, whose rows carry the canonical hash in
  // the forms the screens show. start() attaches it to the device's identity
  // feed and seeds it; signal-only, same as the locations feed -- re-read and
  // value-compare
  {
    auto identities = std::make_shared<urnet::PostQuantumIdentityViewController>(
        device_->openPostQuantumIdentityViewController());
    std::scoped_lock drawerLock(drawerMutex_);
    pqiVc_ = std::move(identities);
  }
  presentationSubs_.push_back(
      pqiVc_->addPostQuantumIdentityListener([this] { PublishProviderIdentities(); }));
  pqiVc_->start();

  // The extender network (EXTENDER.md K4, K5). The status listener is on the
  // DEVICE, not the space: DeviceRemote answers it over the rpc with the last
  // value cached, exactly as the transport settings do, so this app sees the
  // service's truth rather than its own process's empty directory. The SDK
  // already coalesces to one callback per second, so there is no throttle here.
  presentationSubs_.push_back(device_->addExtenderStatusChangeListener(
      [this](std::optional<urnet::ExtenderStatus> status) {
        PublishExtenderStatus(std::move(status));
      }));
  // The provider extender role on this device (EXTENDER.md N2, N7): its status
  // and, for a status whose row shows, its setting. Relayed by the DeviceRemote
  // through the rpc listener registry with the last value cached, like the
  // extender status above. The device pushes after any change of the setting,
  // the provide state or the role, coalesced to one status per epoch, and never
  // on registration, so the seed below is the first reading. A device process
  // too old to have the listener keeps its session and reports the role
  // unsupported, which hides the rows.
  presentationSubs_.push_back(device_->addExtenderProvideStatusChangeListener(
      [this](std::optional<urnet::ExtenderProvideStatus> status) {
        PublishExtenderProvideStatus(std::move(status));
      }));
  // The sharing limits under the provide group (sdk provide_share.go; owner,
  // 2026-11-28): the device's status, the limits in force with this month's
  // data against them. Relayed by the DeviceRemote through the rpc listener
  // registry like the client limit status, and pushed at once for a change of
  // the limits, the month or the budget, at most once a second while the data
  // grows, never on registration, so the seed below is the first reading. A
  // device process too old to have the listener keeps its session and answers
  // the getter.
  presentationSubs_.push_back(device_->addProvideShareStatusChangeListener(
      [this, generation = sessionGeneration_](std::optional<urnet::ProvideShareStatus> status) {
        NoteProvideShareStatus(generation, std::move(status));
      }));
  // The view controller behind the account section (K6, K7). Opened with the
  // rest of the drawer so its lifetime is the session's, and deliberately NOT
  // started: start() only subscribes it to the device's extender status -- a
  // second rpc listener for a stream this app already takes directly above --
  // and the settings, share, decode and import calls it is opened for need no
  // subscription at all.
  {
    auto controller = std::make_shared<urnet::ExtenderViewController>(
        device_->openExtenderViewController());
    std::scoped_lock lock(drawerMutex_);
    extenderVc_ = std::move(controller);
  }

  // initial snapshots
  // The throughput one carries the device's own answer for the provider
  // section's gate: the controller SubscribeStats just opened reports no
  // provider stats until it samples, and notifies only after its second sample.
  PublishThroughput(DeviceHasProviderStatsLocked());
  PublishContractRows();
  // The controller read the window as it opened, and its listener hears changes
  // only: a hide emptied the page's list, and the same providers are no change.
  PublishProviderLocations();
  PublishBlockActions();
  PublishBlockStats();
  PublishSplitRules();
  if (onDnsSettings_) onDnsSettings_(device_->getDnsResolverSettings());
  if (onDnsStatus_) onDnsStatus_(device_->getDnsResolverStatus());
  if (onBlockerEnabled_) onBlockerEnabled_(device_->getBlockerEnabled());
  // the always use extenders switch's first value, before the status below:
  // the device's answer holds a write the remote queued until the service
  // took it (AlwaysUseExtendersToggle)
  if (onAlwaysUseExtenders_) onAlwaysUseExtenders_(CurrentAlwaysUseExtenders());
  if (onTransportSettings_) {
    onTransportSettings_(TransportSettingsKind::Client, device_->getTransportSettings());
    onTransportSettings_(TransportSettingsKind::Provider,
                         device_->getProviderTransportSettings());
  }
  {
    static std::atomic<bool> loggedExtenderStatus{false};
    PublishExtenderStatus(ReadSdkList(loggedExtenderStatus, "getExtenderStatus",
                                      [&] { return device_->getExtenderStatus(); }));
  }
  {
    static std::atomic<bool> loggedExtenderProvideStatus{false};
    PublishExtenderProvideStatus(
        ReadSdkList(loggedExtenderProvideStatus, "getExtenderProvideStatus",
                    [&] { return device_->getExtenderProvideStatus(); }));
  }
  if (onProvideShareStatus_) {
    static std::atomic<bool> loggedProvideShareStatus{false};
    NoteProvideShareStatus(sessionGeneration_,
                           ReadSdkList(loggedProvideShareStatus, "getProvideShareStatus",
                                       [&] { return device_->getProvideShareStatus(); }));
  }
}

namespace {
// The SDK's TransportDistribution onto the app snapshot the bar draws. A
// struct-shaped getter (the generated from_json early-returns a default value
// for a null document), so unlike the *List getters this cannot throw on nil --
// but the read is still routed through ReadSdkList by the caller for the one
// remaining hazard, a malformed document, which must never take the listener
// thread down.
TransportDistributionSnapshot MapTransportDistribution(
    std::optional<urnet::TransportDistribution> const& distribution) {
  TransportDistributionSnapshot snapshot;
  if (!distribution) return snapshot;
  if (distribution->Shares) {
    snapshot.shares.reserve(distribution->Shares->size());
    for (const auto& share : *distribution->Shares) {
      TransportShareRow row;
      row.transportType = share.TransportType;
      row.h1PlusActive = share.TransportType == urnet::TransportTypeH1 && share.H1PlusConnectionCount > 0;
      row.egressByteCount = share.EgressByteCount;
      row.ingressByteCount = share.IngressByteCount;
      row.share = share.Share;
      row.boundary = share.Boundary;
      row.percent = share.Percent;
      row.used = share.Used;
      row.enabled = share.Enabled;
      snapshot.shares.push_back(std::move(row));
    }
  }
  snapshot.byteCount = distribution->ByteCount;
  snapshot.active = distribution->Active;
  return snapshot;
}
}  // namespace

// The provider section's gate asked of the device itself (EXTENDER.md O8). A
// ContractViewController opened a moment ago reports no provider stats until
// its first sample and notifies only after its second, so the moments that open
// one (a bootstrap, a presentation) ask the device; the throughput tick reads
// the controller, which has sampled by then.
bool SdkHost::DeviceHasProviderStatsLocked() {
  if (!device_) return false;
  static std::atomic<bool> logged{false};
  return ReadSdkList(logged, "getProviderPacketStats (device)",
                     [&] { return device_->getProviderPacketStats(); })
      .has_value();
}

void SdkHost::PublishThroughput(std::optional<bool> deviceHasProviderStats) {
  if (!contractVc_) return;
  std::vector<urnet::ThroughputPoint> points;
  static std::atomic<bool> logged{false};
  if (auto p = ReadSdkList(logged, "getThroughputPoints",
                        [&] { return contractVc_->getThroughputPoints(); }))
    points = std::move(*p);
  int64_t window = contractVc_->getWindowDurationSeconds();
  if (window <= 0) window = 60;
  // The window's remote traffic by transport, read on the SAME tick as the
  // points (TRANSPORTSTATS): the SDK view controller computes the shares,
  // boundaries, percents, used and enabled flags; the app only draws them.
  // Published only when it actually changed, so an idle tick (the series keeps
  // notifying while any retained point is active) does not retrigger the bar.
  static std::atomic<bool> loggedDistribution{false};
  TransportDistributionSnapshot distribution = MapTransportDistribution(
      ReadSdkList(loggedDistribution, "getTransportDistribution",
                  [&] { return contractVc_->getTransportDistribution(); }));
  // The Earnings page's statistics (EXTENDER.md O5, O8), from the same view
  // controller on the same tick: the provider series, the extender series,
  // whether provider packet stats exist and the provider distribution. They are
  // view-controller reads, answered from its own sampled state without an rpc,
  // except the stats gate when the caller brings the device's own answer. No
  // extender stats are read here: whether the role runs is the pushed status's
  // `enabled`, and the view controller samples the stats for its series itself.
  ProviderThroughputSnapshot provider;
  provider.windowSeconds = window;
  static std::atomic<bool> loggedProviderPoints{false};
  if (auto p = ReadSdkList(loggedProviderPoints, "getProviderThroughputPoints",
                           [&] { return contractVc_->getProviderThroughputPoints(); }))
    provider.providerPoints = std::move(*p);
  static std::atomic<bool> loggedExtenderPoints{false};
  if (auto p = ReadSdkList(loggedExtenderPoints, "getExtenderThroughputPoints",
                           [&] { return contractVc_->getExtenderThroughputPoints(); }))
    provider.extenderPoints = std::move(*p);
  if (deviceHasProviderStats) {
    provider.hasProviderStats = *deviceHasProviderStats;
  } else {
    static std::atomic<bool> loggedProviderStats{false};
    provider.hasProviderStats =
        ReadSdkList(loggedProviderStats, "getProviderPacketStats",
                    [&] { return contractVc_->getProviderPacketStats(); })
            .has_value();
  }
  static std::atomic<bool> loggedProviderDistribution{false};
  TransportDistributionSnapshot providerDistribution = MapTransportDistribution(
      ReadSdkList(loggedProviderDistribution, "getProviderTransportDistribution",
                  [&] { return contractVc_->getProviderTransportDistribution(); }));
  bool distributionChanged = false;
  {
    std::scoped_lock lock(drawerMutex_);
    lastThroughputPoints_ = points;
    throughputWindowSeconds_ = window;
    if (distribution != lastTransportDistribution_) {
      lastTransportDistribution_ = distribution;
      distributionChanged = true;
    }
    lastProviderPoints_ = provider.providerPoints;
    lastExtenderPoints_ = provider.extenderPoints;
    lastHasProviderStats_ = *provider.hasProviderStats;
    // published only when it changed, as the client distribution is
    if (providerDistribution != lastProviderDistribution_) {
      lastProviderDistribution_ = providerDistribution;
      provider.providerDistribution = std::move(providerDistribution);
    }
  }
  if (onThroughput_) onThroughput_(std::move(points), window);
  if (distributionChanged && onTransportDistribution_) {
    onTransportDistribution_(std::move(distribution));
  }
  if (onProviderThroughput_) onProviderThroughput_(std::move(provider));
}

// ---- the provider-only device's statistics (no session) ---------------------
//
// See the contract in the header (ProviderOnlyStatsLoop, and the provider-only
// provider status beside CurrentProviderThroughput).

void SdkHost::ProviderOnlyStatsLoop() {
  // What this loop has on screen, so taking it off never touches what a
  // session's own feed published.
  bool shown = false;
  bool wasWanted = false;
  int64_t lastClients = -1;
  std::chrono::steady_clock::time_point nextStatus{};
  for (;;) {
    bool wanted = false;
    std::optional<bool> extenderWrite;
    std::optional<bool> measurementsWrite;
    std::optional<bool> portMappingWrite;
    std::optional<proto::ResetExtenders> extenderReset;
    std::optional<proto::SetIngressDns> ingressDns;
    {
      std::unique_lock lock(providerOnlyMutex_);
      providerOnlyCv_.wait_for(lock, kProviderOnlyStatsInterval,
                               [this] { return providerOnlyStop_ || providerOnlyKick_; });
      if (providerOnlyStop_) return;
      providerOnlyKick_ = false;
      wanted = providerOnlyStatusWanted_;
      extenderWrite = std::exchange(providerOnlyExtenderWrite_, std::nullopt);
      measurementsWrite = std::exchange(providerOnlyMeasurementsWrite_, std::nullopt);
      portMappingWrite = std::exchange(providerOnlyPortMappingWrite_, std::nullopt);
      extenderReset = std::exchange(extenderResetResend_, std::nullopt);
      ingressDns = std::exchange(ingressDnsSend_, std::nullopt);
    }
    try {
      // The Extender switch's write, outside mutex_ like the read below and
      // before it, so this pass's answer already carries it.
      if (extenderWrite) WriteProviderOnlyExtender(*extenderWrite);
      // The speed tests switch's write, the same way.
      if (measurementsWrite) WriteProviderOnlyMeasurements(*measurementsWrite);
      // The router port mapping switch's write, the same way.
      if (portMappingWrite) WriteProviderOnlyPortMapping(*portMappingWrite);
      // An owed extender reset, sent once more, outside mutex_ too.
      if (extenderReset) ResendExtenderReset(*extenderReset);
      // The ingress dns the app's space holds, outside mutex_ too.
      if (ingressDns) SendIngressDns(*ingressDns);
      bool presenting = false;
      {
        std::scoped_lock lock(presentationMutex_);
        presenting = presentationDesired_;
      }
      // Outside mutex_, which a bootstrap holds for seconds. Nothing is asked
      // of a service that runs no provider-only device, nor while nothing
      // presents.
      const bool asking = presenting && !HasSession() && serviceProviderRunning_.load() &&
                          service_.IsConnected();
      proto::ProviderStats stats;
      const bool answered = asking && service_.GetProviderStats(stats) && stats.available;
      // A want polls at once, as the controller's start() does.
      if (wanted && !wasWanted) nextStatus = {};
      wasWanted = wanted;
      if (!answered && !shown && !wanted) {
        // Nothing on screen and nothing asked for, which is most passes: no
        // session lock, only a snapshot and an extender status whose source
        // went to forget. A hide kept the status (ClearDrawer's rule).
        if (HasSession() || !serviceProviderRunning_.load() || !service_.IsConnected()) {
          ResetProviderOnlyStatus();
          ForgetProviderOnlyExtenderStatus();
        }
      } else {
        std::scoped_lock lock(mutex_);
        if (device_) {
          // A session's own device feeds every surface now, and its
          // controller the provider status.
          shown = false;
          serviceProviderClients_.store(-1);
          lastClients = -1;
          // its PeerViewController's pushes fill the peers feed now
          ForgetProviderOnlyPeers();
          ResetProviderOnlyStatus();
          ForgetProviderOnlyExtenderStatus();
          continue;
        }
        const bool providerGone = !serviceProviderRunning_.load() || !service_.IsConnected();
        if (answered) {
          ShowProviderOnlyStatsLocked(stats);
          shown = true;
          const auto now = std::chrono::steady_clock::now();
          if (wanted && now >= nextStatus && !stats.client_id.empty()) {
            nextStatus = now + kProviderOnlyStatusInterval;
            FetchProviderOnlyStatusLocked(stats.client_id);
          }
        } else if (shown) {
          ClearProviderOnlyStatsLocked(providerGone);
          shown = false;
        }
        if (providerGone) {
          ResetProviderOnlyStatus();
          ForgetProviderOnlyExtenderStatus();
        }
        // Wanted, and the service cannot say (an older service, no
        // provider-only device, no channel): unavailable, never loading for
        // good.
        if (wanted && !answered && (asking || providerGone)) ProviderOnlyStatusUnavailable();
      }
      // The Connect page's count follows the answers.
      if (const int64_t clients = serviceProviderClients_.load(); clients != lastClients) {
        lastClients = clients;
        PublishStats();
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: provide: a provider statistics pass failed: {}", e.what());
    }
  }
}

void SdkHost::StopProviderOnlyStats() {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    providerOnlyStop_ = true;
  }
  providerOnlyCv_.notify_all();
  // Joined, not detached, for StopPresentationWorker's reason. At worst it
  // waits out a get_provider_stats in flight: a loopback round trip, or the
  // pipe's own timeout against a service that stopped answering.
  if (providerOnlyThread_.joinable()) providerOnlyThread_.join();
}

void SdkHost::KickProviderOnlyStats() {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::QueueProviderOnlyExtenderWrite(bool on) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // a flip that has not gone out yet is replaced by the newer one
    providerOnlyExtenderWrite_ = on;
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::WriteProviderOnlyExtender(bool on) {
  std::string error;
  const bool written = service_.IsConnected() && service_.SetProvideExtender(on, &error);
  if (!written) {
    LogWarn("sdkhost: provide: the service did not write the provide extender setting: {}",
            error.empty() ? "no control channel" : error);
  }
  // Written or refused, the next status replaces the switch's guess. Set only
  // after the answer, so a status read before the write cannot replace it.
  std::scoped_lock lock(drawerMutex_);
  extenderProvideRepublish_ = true;
}

void SdkHost::QueueProviderOnlyMeasurementsWrite(bool on) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // a flip that has not gone out yet is replaced by the newer one
    providerOnlyMeasurementsWrite_ = on;
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::WriteProviderOnlyMeasurements(bool on) {
  std::string error;
  const bool written = service_.IsConnected() && service_.SetMeasurementsEnabled(on, &error);
  if (!written) {
    LogWarn("sdkhost: provide: the service did not write the measurements setting: {}",
            error.empty() ? "no control channel" : error);
  }
  // Written or refused, the next status replaces the switch's guess.
  std::scoped_lock lock(drawerMutex_);
  extenderProvideRepublish_ = true;
}

void SdkHost::QueueProviderOnlyPortMappingWrite(bool on) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // a flip that has not gone out yet is replaced by the newer one
    providerOnlyPortMappingWrite_ = on;
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::WriteProviderOnlyPortMapping(bool on) {
  std::string error;
  const bool written =
      service_.IsConnected() && service_.SetProvideExtenderPortMapping(on, &error);
  if (!written) {
    LogWarn("sdkhost: provide: the service did not write the router port mapping setting: {}",
            error.empty() ? "no control channel" : error);
  }
  // Written or refused, the next status replaces the switch's guess: a refused
  // write shows the setting as it stands.
  std::scoped_lock lock(drawerMutex_);
  extenderProvideRepublish_ = true;
}

void SdkHost::QueueExtenderResetResend(proto::ResetExtenders request) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    extenderResetResend_ = std::move(request);
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::ResendExtenderReset(const proto::ResetExtenders& request) {
  // Once (Common/ExtenderReset.h): the answer is only logged, never owed again,
  // and what this does not deliver the service's next import of the space does.
  if (!service_.IsConnected()) {
    LogInfo("sdkhost: the owed extender reset was dropped: no control channel; the service's "
            "next import applies it");
    return;
  }
  bool reset = false;
  std::string error;
  const extenderreset::ServiceAnswer answer = service_.ResetExtenders(request, &reset, &error);
  LogInfo("sdkhost: the owed extender reset went again: {}{}", extenderreset::ToString(answer),
          answer == extenderreset::ServiceAnswer::Taken
              ? (reset ? " (applied)" : " (no such space, or applied already)")
              : "; the service's next import applies it");
}

// ---- the ingress dns to the service (Common/IngressDnsSync.h) -----------------
//
// Nothing here logs the region or the servers, as above: only that they went.

void SdkHost::QueueIngressDnsLocked(const char* reason) {
  // caller holds mutex_: networkSpace_ is reassigned under it
  if (!networkSpace_) return;
  std::optional<proto::SetIngressDns> request;
  try {
    // The space's own reading, after the save: the region it stored (an
    // unknown code stores "") and the servers it normalized.
    request = proto::SetIngressDnsRequestFor(
        networkSpace_->getKey(), networkSpace_->getIngressCountryCode(),
        networkSpace_->getControlDohUrls().value_or(urnet::StringList{}));
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the ingress dns for the service failed ({}): {}", reason, e.what());
    return;
  } catch (...) {
    LogWarn("sdkhost: reading the ingress dns for the service failed ({})", reason);
    return;
  }
  if (!request) {
    LogWarn("sdkhost: the space names no key for the service's ingress dns ({}); its next "
            "import carries it",
            reason);
    return;
  }
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // newer values replace any not yet sent
    ingressDnsSend_ = std::move(request);
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
  LogInfo("sdkhost: the ingress dns goes to the service ({})", reason);
}

void SdkHost::QueueIngressDnsResend(proto::SetIngressDns request) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // values queued since the refusal are newer than the owed ones
    if (!ingressDnsSend_) ingressDnsSend_ = std::move(request);
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

void SdkHost::SendIngressDns(const proto::SetIngressDns& request) {
  if (!service_.IsConnected()) {
    owedIngressDns_.Answered(request, ingressdns::ServiceAnswer::NotTaken);
    LogInfo("sdkhost: no control channel; the service takes the ingress dns at its next import "
            "of the space");
    return;
  }
  bool held = false;
  std::string error;
  const ingressdns::ServiceAnswer answer = service_.SetIngressDns(request, &held, &error);
  // A busy refusal is owed until a pushed status ends the operation that held
  // the service's lock (the state handler); any other answer owes nothing.
  owedIngressDns_.Answered(request, answer);
  switch (answer) {
    case ingressdns::ServiceAnswer::Taken:
      LogInfo("sdkhost: the service {} the ingress dns",
              held ? "applied" : "held no such space; its next import carries");
      break;
    case ingressdns::ServiceAnswer::Busy:
      LogInfo("sdkhost: the service is busy with a tunnel operation; the ingress dns goes again "
              "once it ends");
      break;
    case ingressdns::ServiceAnswer::NotTaken:
      LogWarn("sdkhost: the service did not take the ingress dns ({}); its next import of the "
              "space carries it",
              error.empty() ? "no detail" : error);
      break;
  }
}

void SdkHost::ShowProviderOnlyStatsLocked(const proto::ProviderStats& stats) {
  // caller holds mutex_, with no session
  serviceProviderClients_.store(stats.client_count);
  // The same snapshot PublishThroughput builds from a session's controller,
  // from the provider-only device's own controller in the service.
  ProviderThroughputSnapshot provider;
  provider.windowSeconds = stats.window_seconds > 0 ? stats.window_seconds : 60;
  provider.providerPoints = proto::ProviderPointsOf<urnet::ThroughputPoint>(stats);
  provider.extenderPoints = proto::ExtenderPointsOf<urnet::ThroughputPoint>(stats);
  provider.hasProviderStats = stats.has_provider_stats;
  TransportDistributionSnapshot distribution = MapTransportDistribution(
      proto::ProviderDistributionOf<urnet::TransportDistribution>(stats));
  {
    std::scoped_lock lock(drawerMutex_);
    lastProviderPoints_ = provider.providerPoints;
    lastExtenderPoints_ = provider.extenderPoints;
    lastHasProviderStats_ = stats.has_provider_stats;
    // published only when it changed, as PublishThroughput does
    if (distribution != lastProviderDistribution_) {
      lastProviderDistribution_ = distribution;
      provider.providerDistribution = std::move(distribution);
    }
  }
  if (onProviderThroughput_) onProviderThroughput_(std::move(provider));
  // The extender role (EXTENDER.md N7): the rows, the switch and the extender
  // plot's gate, read as a session's listener reads its push, from the status
  // and the setting the service read off the device. The status is the
  // device's whole, so the port mapping line under its switch reads the
  // router's state and texts from it as from a session's (S10). No status (an
  // older service, or a reading that could not be opened) is the role
  // unsupported: all hidden.
  ExtenderProvideStatusView extender = ExtenderProvideStatusViewOf(
      proto::ExtenderProvideStatusOf<urnet::ExtenderProvideStatus>(stats),
      [&stats] { return stats.provide_extender; },
      [&stats] { return stats.measurements_enabled; },
      [&stats] { return stats.provide_extender_port_mapping; });
  extender.providerOnly = true;
  extender.serviceWritable = stats.provide_extender_writable;
  extender.measurementsServiceWritable = stats.measurements_enabled_writable;
  extender.portMappingServiceWritable = stats.provide_extender_port_mapping_writable;
  PublishExtenderProvideView(std::move(extender));
  // The peers it discovers with no session: the lists a session's
  // PeerViewController fills, filtered as it filters them. An older service
  // sends none, and the lists stay as they were.
  if (auto peers = proto::NetworkPeersOf<urnet::NetworkPeerList>(stats)) {
    PublishProviderOnlyPeersLocked(ConnectablePeers(std::move(*peers)));
  }
}

void SdkHost::PublishProviderOnlyPeersLocked(urnet::NetworkPeerList peers) {
  // caller holds mutex_, with no session
  {
    std::scoped_lock lock(drawerMutex_);
    if (lastProviderOnlyPeers_ && SamePeerRows(*lastProviderOnlyPeers_, peers)) return;
    lastProviderOnlyPeers_ = peers;
  }
  if (onPeersObserver_) onPeersObserver_(peers);
  if (onPeers_) onPeers_(std::move(peers));
}

void SdkHost::ForgetProviderOnlyPeers() {
  std::scoped_lock lock(drawerMutex_);
  lastProviderOnlyPeers_.reset();
}

void SdkHost::ClearProviderOnlyStatsLocked(bool providerGone) {
  // caller holds mutex_, with no session
  if (providerGone) serviceProviderClients_.store(-1);
  // The rows of a provider that stopped do not stay. A hide leaves them, as
  // ClearDrawer's rule is, and the next answer pushes again.
  if (providerGone) {
    bool pushed = false;
    {
      std::scoped_lock lock(drawerMutex_);
      pushed = lastProviderOnlyPeers_.has_value();
    }
    if (pushed) PublishProviderOnlyPeersLocked({});
  }
  ForgetProviderOnlyPeers();
  {
    std::scoped_lock lock(drawerMutex_);
    lastProviderPoints_.clear();
    lastExtenderPoints_.clear();
    lastProviderDistribution_ = {};
    if (providerGone) lastHasProviderStats_ = false;
  }
  if (onProviderThroughput_) {
    ProviderThroughputSnapshot empty;
    empty.providerDistribution = TransportDistributionSnapshot{};
    if (providerGone) empty.hasProviderStats = false;
    onProviderThroughput_(std::move(empty));
  }
}

void SdkHost::FetchProviderOnlyStatusLocked(const std::string& clientId) {
  // caller holds mutex_: ApplyNetworkServer reassigns api_ under it
  if (!api_) return;
  uint64_t generation = 0;
  {
    std::scoped_lock lock(providerOnlyMutex_);
    generation = providerOnlyStatusGeneration_;
  }
  try {
    api_->getProviderStatus([this, generation, clientId](
                                std::optional<urnet::GetProviderStatusResult> result,
                                std::optional<std::string> error) {
      ProviderOnlyStatus status;
      {
        std::scoped_lock lock(providerOnlyMutex_);
        // unwanted or reset while this poll was in flight: it answers nobody
        if (generation != providerOnlyStatusGeneration_) return;
        providerOnlyStatus_.Fetched(result, error, clientId);
        status = providerOnlyStatus_;
      }
      if (onProviderOnlyStatus_) onProviderOnlyStatus_(std::move(status));
    });
  } catch (const std::exception& e) {
    LogWarn("sdkhost: provide: the provider status request failed: {}", e.what());
  }
}

void SdkHost::ResetProviderOnlyStatus() {
  ProviderOnlyStatus status;
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // a poll in flight belongs to the source that went
    ++providerOnlyStatusGeneration_;
    // Only a snapshot is forgotten: an "unavailable" stays until an answer
    // replaces it, so a source that stays gone publishes nothing per tick.
    if (!providerOnlyStatus_.loaded) return;
    providerOnlyStatus_ = ProviderOnlyStatus{};
    status = providerOnlyStatus_;
  }
  if (onProviderOnlyStatus_) onProviderOnlyStatus_(std::move(status));
}

void SdkHost::ProviderOnlyStatusUnavailable() {
  ProviderOnlyStatus status;
  {
    std::scoped_lock lock(providerOnlyMutex_);
    // a failed poll already says so, and so does an earlier pass
    if (!providerOnlyStatus_.error.empty()) return;
    providerOnlyStatus_.Failed("the service reports no provider-only device statistics");
    status = providerOnlyStatus_;
  }
  if (onProviderOnlyStatus_) onProviderOnlyStatus_(std::move(status));
}

void SdkHost::SetProviderOnlyStatusWanted(bool wanted) {
  {
    std::scoped_lock lock(providerOnlyMutex_);
    if (providerOnlyStatusWanted_ == wanted) return;
    providerOnlyStatusWanted_ = wanted;
    // An unwant drops the poll in flight and keeps the snapshot, the
    // controller's stop().
    if (!wanted) ++providerOnlyStatusGeneration_;
    providerOnlyKick_ = true;
  }
  providerOnlyCv_.notify_all();
}

ProviderOnlyStatus SdkHost::CurrentProviderOnlyStatus() {
  std::scoped_lock lock(providerOnlyMutex_);
  return providerOnlyStatus_;
}

void SdkHost::PublishContractRows() {
  if (!contractDetailsVc_) return;

  // The view controller returns render-ready rows: per-peer send/receive stacks
  // (newest first), the two bit-rate sums, the last-activity timestamp, and the
  // closing flag. Map them onto the app row type -- the grouping, ordering,
  // activity signal, and closing lifecycle all live in the VC (macOS
  // ContractDetailsStore.update parity).
  auto entries = [](const std::optional<urnet::ContractEntryList>& list) {
    std::vector<ContractEntry> out;
    if (list) {
      out.reserve(list->size());
      for (const auto& e : *list) {
        out.push_back(ContractEntry{e.ContractId, e.UsedByteCount, e.TotalByteCount, e.BitRate,
                                    e.HasStream});
      }
    }
    return out;
  };
  std::vector<ContractPeerRow> rows;
  static std::atomic<bool> logged{false};
  if (auto list = ReadSdkList(logged, "getContractRows",
                           [&] { return contractDetailsVc_->getContractRows(); })) {
    rows.reserve(list->size());
    for (const auto& r : *list) {
      ContractPeerRow row;
      row.clientId = r.ClientId;
      row.send = entries(r.SendContracts);
      row.receive = entries(r.ReceiveContracts);
      row.sendByteCount = r.SendByteCount;
      row.receiveByteCount = r.ReceiveByteCount;
      row.lastActivityMillis = r.LastActivityMillis;
      row.closing = r.Closing;
      rows.push_back(std::move(row));
    }
  }

  bool changed = false;
  {
    std::scoped_lock lock(drawerMutex_);
    changed = rows != lastContractRows_;
    if (changed) lastContractRows_ = rows;
  }
  if (changed && onContractRows_) onContractRows_(std::move(rows));
}

void SdkHost::PublishBlockActions() {
  if (!blockVc_) return;
  std::vector<BlockActionItem> items;
  // the sdk's actions by row id, for the split rules controller's editor and
  // quick actions, which take the action itself
  std::unordered_map<std::string, urnet::BlockAction> byId;
  static std::atomic<bool> logged{false};
  if (auto list = ReadSdkList(logged, "getBlockActions",
                           [&] { return blockVc_->getBlockActions(); })) {
    items.reserve(list->size());
    // the sdk window is oldest first; the UI wants newest first
    for (auto it = list->rbegin(); it != list->rend(); ++it) {
      BlockActionItem item;
      item.id = it->BlockActionId ? *it->BlockActionId
                                  : std::to_string(it->Time) + ":" +
                                        (it->Hosts && !it->Hosts->empty() ? (*it->Hosts)[0] : "");
      item.timeMillis = it->Time;
      if (it->Hosts) item.hosts = *it->Hosts;
      if (it->Ips) item.ips = *it->Ips;
      // the sdk keeps the matched hosts/ips disjoint from Hosts/Ips
      if (it->MatchedHosts) item.matchedHosts = *it->MatchedHosts;
      if (it->MatchedIps) item.matchedIps = *it->MatchedIps;
      item.block = it->Block;
      item.local = it->Local;
      if (it->OverrideId) item.overrideId = *it->OverrideId;
      item.hasBlockOverride = it->BlockOverride.has_value();
      item.hasRouteOverride = it->RouteOverride.has_value();
      // the row's reading is the sdk's; methods do not cross the c abi, so it
      // carries them as fields
      item.safetyRule = it->SafetyRule;
      item.offersRouteLocal = it->OffersRouteLocal;
      item.packetCount = it->PacketCount;
      item.byteCount = it->ByteCount;
      byId[item.id] = *it;
      items.push_back(std::move(item));
    }
  }
  bool changed = false;
  {
    // the sdk re-emits per routing decision; only publish when the list changed
    std::scoped_lock lock(drawerMutex_);
    lastBlockActionsById_ = std::move(byId);
    changed = items != lastBlockActions_;
    if (changed) lastBlockActions_ = items;
  }
  if (changed && onBlockActions_) onBlockActions_(std::move(items));
}

void SdkHost::PublishBlockStats() {
  if (!blockVc_) return;
  int64_t allowed = 0, blocked = 0;
  if (auto stats = blockVc_->getBlockStats()) {
    allowed = stats->AllowedCount;
    blocked = stats->BlockedCount;
  }
  bool changed = false;
  {
    std::scoped_lock lock(drawerMutex_);
    changed = allowed != lastAllowedCount_ || blocked != lastBlockedCount_;
    lastAllowedCount_ = allowed;
    lastBlockedCount_ = blocked;
  }
  if (changed && onBlockStats_) onBlockStats_(allowed, blocked);
}

void SdkHost::PublishSplitRules() {
  // The sdk's rows, newest first: every host rule with its mode. The per-app
  // rules are the App split rules sheet's.
  const auto controller = SplitRulesController();
  if (!controller) return;
  std::vector<SplitRule> rules;
  try {
    if (auto snapshot = controller->getSnapshot(); snapshot && snapshot->Rules) {
      rules.reserve(snapshot->Rules->size());
      for (const auto& row : *snapshot->Rules) {
        SplitRule rule;
        rule.overrideId = row.RuleId;
        if (row.Hosts) rule.hosts = *row.Hosts;
        rule.mode = row.Mode;
        rules.push_back(std::move(rule));
      }
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read split rules failed: {}", e.what());
    return;
  }
  bool changed = false;
  {
    std::scoped_lock lock(drawerMutex_);
    changed = rules != lastSplitRules_;
    if (changed) lastSplitRules_ = rules;
  }
  if (changed && onSplitRules_) onSplitRules_(std::move(rules));
}

void SdkHost::PublishProviderLocations() {
  // on the sdk's thread, which holds no mutex_: through a reference, so a
  // teardown that drops the host's cannot release the handle under the read
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return;
  std::vector<ProviderLocationRow> rows;
  try {
    // the view controller's window, not the device's: same providers, in the
    // shared display order, and read from the controller so the rows and the
    // selection always come from one snapshot
    if (auto locations = providerLocations->getProviderLocations()) {
      rows.reserve(locations->size());
      for (const auto& location : *locations) {
        ProviderLocationRow row;
        row.clientId = location.ClientId.value_or(std::string());
        row.country = location.Country;
        row.countryCode = location.CountryCode;
        row.region = location.Region;
        row.city = location.City;
        row.hasLocation = location.HasLocation;
        // the city centroid when known, else the region centroid
        if (location.HasCityCoordinates) {
          row.hasCoordinates = true;
          row.lat = location.CityLat;
          row.lon = location.CityLon;
        } else if (location.HasRegionCoordinates) {
          row.hasCoordinates = true;
          row.lat = location.RegionLat;
          row.lon = location.RegionLon;
        }
        row.connectedSinceMillis = location.ConnectedSinceMillis;
        row.ipFamily = location.IpFamily;
        row.ipFamilyLabel = location.IpFamilyLabel;
        // the extenders carrying the connection to it (EXTENDER.md K9): the
        // two comma-separated lists, paired by index
        row.extenders = ProviderExtenders(location.ExtenderIps, location.ExtenderColorHexes);
        rows.push_back(std::move(row));
      }
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read connected provider locations failed: {}", e.what());
    return;
  }
  // Value compare, not identity: the listener is signal-only and fires on every
  // window event, so publishing unconditionally would rebuild the sheet (and
  // restart its globe animation) many times a second.
  bool changed = false;
  {
    std::scoped_lock lock(drawerMutex_);
    changed = rows != lastProviderLocations_;
    if (changed) lastProviderLocations_ = rows;
  }
  if (changed && onProviderLocations_) onProviderLocations_(std::move(rows));
}

std::vector<ProviderLocationRow> SdkHost::CurrentProviderLocations() {
  std::scoped_lock lock(drawerMutex_);
  return lastProviderLocations_;
}

void SdkHost::PublishProviderIdentities() {
  const auto controller = PostQuantumIdentityController();
  if (!controller) return;
  std::vector<ProviderIdentityRow> rows;
  try {
    rows = ReadProviderIdentityRows(controller->getProviderIdentityRows());
    // The badge identicons, rendered by the controller on its own goroutine:
    // the first ask queues the render, which tells this listener once it is
    // ready, and the read then carries the png. Never rendered on the UI
    // thread (factury crash/android A22).
    for (ProviderIdentityRow& row : rows) {
      row.badgeIdenticonPng =
          controller->getIdenticonPng(row.key, static_cast<int32_t>(kBadgeIdenticonSize * 2));
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read provider identities failed: {}", e.what());
    return;
  }
  // Value compare, not identity: the listener is signal-only and re-fires on
  // window churn, so publishing unconditionally would rebuild the sheet. A
  // badge raster that lands is a change.
  bool changed = false;
  {
    std::scoped_lock lock(drawerMutex_);
    changed = !SameProviderIdentityRows(rows, lastProviderIdentities_);
    if (changed) lastProviderIdentities_ = rows;
  }
  if (changed && onProviderIdentities_) onProviderIdentities_(std::move(rows));
}

std::vector<ProviderIdentityRow> SdkHost::CurrentProviderIdentities() {
  std::scoped_lock lock(drawerMutex_);
  return lastProviderIdentities_;
}

std::shared_ptr<urnet::PostQuantumIdentityViewController> SdkHost::PostQuantumIdentityController() {
  std::scoped_lock lock(drawerMutex_);
  return pqiVc_;
}

std::shared_ptr<urnet::ProviderLocationsViewController> SdkHost::ProviderLocationsController() {
  std::scoped_lock lock(drawerMutex_);
  return providerLocationsVc_;
}

void SdkHost::RemoveConnectedProvider(const std::string& clientId) {
  if (clientId.empty()) return;
  // The removal is an rpc to the service (DeviceRemote.RemoveConnectedProvider
  // answers once the service does) and its fallback takes mutex_, so it runs on
  // the write worker, after the writes made before it, never on the UI thread
  // that taps the row.
  PostWrite("remove connected provider", [this, clientId] {
    if (const auto providerLocations = ProviderLocationsController()) {
      try {
        // through the view controller: it hands the selection to the nearest
        // other provider when the removed one is selected, the same as every
        // other app, and its selection listener tells the sheet
        providerLocations->removeProvider(clientId);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: remove connected provider failed: {}", e.what());
      }
      return;
    }
    std::scoped_lock lock(mutex_);
    if (!device_) return;
    try {
      device_->removeConnectedProvider(clientId);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: remove connected provider failed: {}", e.what());
    }
  });
  // the window takes a moment to drop the client; the monitor's change event
  // publishes the trimmed list when it does
}

// The selection calls below are the provider-locations sheet's, on the UI
// thread: through ProviderLocationsController, never under mutex_, which a
// session pass holds through a whole bring-up. The selection is the view
// controller's own state, so they make no rpc.
std::string SdkHost::SelectedProviderClientId() {
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return std::string();
  try {
    return providerLocations->getSelectedClientId();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read selected provider failed: {}", e.what());
    return std::string();
  }
}

void SdkHost::SetSelectedProviderClientId(const std::string& clientId) {
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return;
  try {
    providerLocations->setSelectedClientId(clientId);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: select provider failed: {}", e.what());
  }
}

void SdkHost::StepProviderSelection(int steps) {
  if (steps == 0) return;
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return;
  try {
    providerLocations->stepSelection(steps);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: step provider selection failed: {}", e.what());
  }
}

SdkHost::StayOnExitView SdkHost::StayOnExitOf(const std::string& clientId) {
  StayOnExitView view{urnet::StayOnExitNone, std::string()};
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return view;
  try {
    if (const auto stay = providerLocations->getStayOnExit(clientId)) {
      view.state = stay->State;
      view.extenderIp = stay->ExtenderIp;
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read stay on exit failed: {}", e.what());
  }
  return view;
}

std::optional<urnet::ConnectLocation> SdkHost::StayOnExitLocation(const std::string& clientId) {
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return std::nullopt;
  try {
    return providerLocations->getStayOnExitLocation(clientId);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read stay on exit location failed: {}", e.what());
    return std::nullopt;
  }
}

std::string SdkHost::StayingExtenderIp() {
  const auto providerLocations = ProviderLocationsController();
  if (!providerLocations) return std::string();
  try {
    return providerLocations->getStayingExtenderIp();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read staying extender failed: {}", e.what());
    return std::string();
  }
}

urnet::SplitTunnelCapabilities SdkHost::SplitCapabilities() const {
  // The sdk's matrix for Windows (NewSplitTunnelCapabilities), and what only
  // this PC knows: whether the split-tunnel driver loads (the service's word,
  // CurrentAppSplit) and the app's own images, never in a rule or a set.
  auto capabilities = urnet::newSplitTunnelCapabilities(urnet::SplitPlatformWindows, 0);
  urnet::SplitTunnelCapabilities caps = capabilities ? *capabilities : urnet::SplitTunnelCapabilities{};
  // App pins stay as the sdk's matrix has them (off) until the owner turns
  // them on there. The service's flow-owner lookup names each new flow's
  // process at its first packet (a table read that starts after it,
  // Service/FlowOwner.h) with no driver.
  const appsplit::State split = CurrentAppSplit();
  if (split.availability == appsplit::Availability::Unavailable) {
    caps.AppSplitAvailability = urnet::SplitAvailabilityUnavailable;
    caps.AppSplitUnavailableReason = appsplit::ToString(split.reason);
  } else if (split.availability == appsplit::Availability::Available) {
    caps.AppSplitAvailability = urnet::SplitAvailabilityAvailable;
  }
  urnet::StringList self;
  wchar_t image[MAX_PATH];
  const DWORD n = ::GetModuleFileNameW(nullptr, image, MAX_PATH);
  if (0 < n && n < MAX_PATH) {
    const std::filesystem::path dir = std::filesystem::path(std::wstring(image, n)).parent_path();
    self.push_back(Narrow((dir / L"URnetwork.exe").wstring()));
    self.push_back(Narrow((dir / L"urnetworkd.exe").wstring()));
  }
  caps.SelfAppIds = std::move(self);
  return caps;
}

void SdkHost::ApplySplitPlan(const urnet::SplitTunnelPlan& plan) {
  // One send at a time, the newest last: the session's enforcement and an
  // offline change run on different threads.
  std::scoped_lock pushLock(appSplitPushMutex_);
  const splitadapter::ServiceRules rules = splitadapter::RulesOf(plan);
  proto::SetSplitTunnel message;
  message.excluded_app_paths = rules.paths;
  message.allowlist_mode = rules.allowlist;
  message.pinned_app_paths = rules.pinned;
  message.bypass_routes = rules.bypassRoutes;
  if (service_.IsConnected()) service_.SetSplitTunnel(message);
}

void SdkHost::PushStoredSplitPlan(const urnet::BlockActionOverrideList& overrides) {
  // With no session there is no enforcement to derive the plan: the sdk
  // derives it from the stored rules the same way.
  const auto plan = urnet::newSplitTunnelPlan(overrides, SplitCapabilities());
  if (plan) ApplySplitPlan(*plan);
}

void SdkHost::OpenStoredSplitControllersLocked() {
  // the last space's first, by their own close (no device closes them)
  std::shared_ptr<urnet::SplitRulesViewController> oldRules;
  std::shared_ptr<urnet::AppSplitViewController> oldApps;
  {
    std::scoped_lock drawerLock(drawerMutex_);
    oldRules = std::move(storedSplitRulesVc_);
    oldApps = std::move(storedAppSplitVc_);
  }
  storedSplitSubs_.clear();
  try {
    if (oldRules) oldRules->close();
    if (oldApps) oldApps->close();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: close stored split screens failed: {}", e.what());
  }
  if (!localState_) return;
  try {
    auto rulesVc =
        std::make_shared<urnet::SplitRulesViewController>(localState_->openSplitRulesViewController());
    auto appsVc =
        std::make_shared<urnet::AppSplitViewController>(localState_->openAppSplitViewController());
    rulesVc->setCapabilities(SplitCapabilities());
    appsVc->setCapabilities(SplitCapabilities());
    storedSplitSubs_.push_back(rulesVc->addListener([this](std::optional<urnet::SplitRulesSnapshot>) {
      PublishSplitRules();
      OnStoredSplitRulesChanged();
    }));
    storedSplitSubs_.push_back(appsVc->addListener([this](std::optional<urnet::AppSplitSnapshot>) {
      std::function<void()> tell;
      {
        std::scoped_lock lock(appSplitHandlerMutex_);
        tell = onAppSplit_;
      }
      if (tell) tell();
      OnStoredSplitRulesChanged();
    }));
    rulesVc->start();
    appsVc->start();
    std::scoped_lock drawerLock(drawerMutex_);
    storedSplitRulesVc_ = std::move(rulesVc);
    storedAppSplitVc_ = std::move(appsVc);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: open stored split screens failed: {}", e.what());
  }
}

void SdkHost::OnStoredSplitRulesChanged() {
  // A change made with no session reaches the service's floor now; a
  // session's own enforcement sends its plans itself.
  PostWrite("stored split plan", [this] {
    std::scoped_lock lock(mutex_);
    if (splitEnforcement_ || !localState_) return;
    if (auto list = localState_->getBlockActionOverrides()) PushStoredSplitPlan(*list);
  });
}

void SdkHost::ClearDrawer(bool sessionEnding) {
  {
    std::scoped_lock lock(drawerMutex_);
    lastThroughputPoints_.clear();
    lastContractRows_.clear();
    lastBlockActions_.clear();
    lastAllowedCount_ = 0;
    lastBlockedCount_ = 0;
    lastSplitRules_.clear();
    lastProviderLocations_.clear();
    lastTransportDistribution_ = {};
    lastExtenderStatus_ = {};
    lastProviderPoints_.clear();
    lastExtenderPoints_.clear();
    lastProviderDistribution_ = {};
    // the peers feed is emptied below: the provider-only device's next answer
    // pushes its peers again (PublishProviderOnlyPeersLocked)
    lastProviderOnlyPeers_.reset();
    // a hide keeps these for the window that comes back (O8), and the next
    // presentation's reads confirm them
    if (sessionEnding) {
      lastExtenderProvideStatus_ = {};
      extenderProvideRepublish_ = false;
      lastHasProviderStats_ = false;
    }
  }
  if (onThroughput_) onThroughput_({}, 60);
  if (onTransportDistribution_) onTransportDistribution_({});
  // an empty status, not a stale one: with no session the panel says 0 of 0
  // with a red dot, which is the truth
  if (onExtenderStatus_) onExtenderStatus_({});
  // with no session the switch shows the account's saved setting, which it
  // writes until the next session
  if (sessionEnding && onAlwaysUseExtenders_) onAlwaysUseExtenders_(StoredAlwaysUseExtenders());
  // With no session there is no role and no provider to report (N1, O8). A
  // window that only hid keeps both: its rows and groups stay as they were, and
  // the next presentation's reads confirm them. The charts and the bar empty
  // either way, and refill from the next tick.
  if (sessionEnding && onExtenderProvideStatus_) onExtenderProvideStatus_({});
  // The sharing limits the same way: with no session there is no device to
  // read or write them, and a window that only hid keeps the last status until
  // the next presentation's seed replaces it.
  if (sessionEnding && onProvideShareStatus_) onProvideShareStatus_(std::nullopt);
  if (onProviderThroughput_) {
    ProviderThroughputSnapshot empty;
    empty.providerDistribution = TransportDistributionSnapshot{};
    if (sessionEnding) empty.hasProviderStats = false;
    onProviderThroughput_(std::move(empty));
  }
  if (onTransportSettings_) {
    onTransportSettings_(TransportSettingsKind::Client, std::nullopt);
    onTransportSettings_(TransportSettingsKind::Provider, std::nullopt);
  }
  if (onContractRows_) onContractRows_({});
  if (onBlockActions_) onBlockActions_({});
  if (onBlockStats_) onBlockStats_(0, 0);
  if (onSplitRules_) onSplitRules_({});
  if (onProviderLocations_) onProviderLocations_({});
  if (onDnsSettings_) onDnsSettings_(std::nullopt);
  if (onDnsStatus_) onDnsStatus_(std::nullopt);
  // clear the chooser's peer-count sub-label + any open sheet on logout
  if (onLocations_) onLocations_(std::nullopt);
  if (onPeers_) onPeers_(std::nullopt);
  // R4: the Network destination observes the same two feeds as the chooser
  // sheet, so it has to be cleared with them.
  if (onLocationsObserver_) onLocationsObserver_(std::nullopt);
  if (onPeersObserver_) onPeersObserver_(std::nullopt);
}

std::vector<urnet::ThroughputPoint> SdkHost::CurrentThroughputPoints(int64_t& windowSeconds) {
  std::scoped_lock lock(drawerMutex_);
  windowSeconds = throughputWindowSeconds_;
  return lastThroughputPoints_;
}

std::vector<ContractPeerRow> SdkHost::CurrentContractRows() {
  std::scoped_lock lock(drawerMutex_);
  return lastContractRows_;
}

void SdkHost::SetContractsAtTop(bool atTop) {
  // report the sheet's scroll position to the shared view controller, which owns
  // the at-top activity sort and the scrolled-away freeze (macOS setAtTop parity)
  std::scoped_lock lock(mutex_);
  if (contractDetailsVc_) contractDetailsVc_->setAtTop(atTop);
}

int64_t SdkHost::ContractsPendingCount() {
  // the VC's "N new" count: rows that arrived while scrolled away and are not yet
  // merged (0 at the top)
  std::scoped_lock lock(mutex_);
  return contractDetailsVc_ ? contractDetailsVc_->pendingCount() : 0;
}

std::vector<BlockActionItem> SdkHost::CurrentBlockActions() {
  std::scoped_lock lock(drawerMutex_);
  return lastBlockActions_;
}

void SdkHost::CurrentBlockCounts(int64_t& allowed, int64_t& blocked) {
  std::scoped_lock lock(drawerMutex_);
  allowed = lastAllowedCount_;
  blocked = lastBlockedCount_;
}

std::vector<SplitRule> SdkHost::CurrentSplitRules() {
  std::scoped_lock lock(drawerMutex_);
  return lastSplitRules_;
}

std::optional<urnet::DnsResolverSettings> SdkHost::CurrentDnsSettings() {
  if (!device_) return std::nullopt;
  try {
    return device_->getDnsResolverSettings();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get dns settings failed: {}", e.what());
    return std::nullopt;
  }
}

std::optional<urnet::DnsResolverStatus> SdkHost::CurrentDnsStatus() {
  if (!device_) return std::nullopt;
  try {
    return device_->getDnsResolverStatus();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get dns resolver status failed: {}", e.what());
    return std::nullopt;
  }
}

void SdkHost::ReadDnsBlockedCountOnWorker() {
  std::uint64_t device = 0;
  std::uint64_t generation = 0;
  {
    std::scoped_lock lock(dnsBlockedCountMutex_);
    device = dnsBlockedCountDevice_;
    generation = dnsBlockedCountGeneration_;
  }
  if (device == 0) return;
  // Device::GetDnsBlockedCount by the handle: 0 for a released handle, and
  // from the remote device 0 while the service cannot be reached. The count
  // stays on the device and is never logged (ADBLOCK3RD H5).
  const int64_t count = urnet_device_get_dns_blocked_count(device);
  // A count of a session that ended or was replaced while the read was out is
  // not this one's. The handler only marshals, so it runs under the leaf lock,
  // and a teardown cannot come between the check and the delivery.
  std::scoped_lock lock(dnsBlockedCountMutex_);
  if (generation == 0 || generation != dnsBlockedCountGeneration_) return;
  if (onDnsBlockedCount_) onDnsBlockedCount_(count);
}

// ---- the DNS editor's live lookups -------------------------------------------
// The routing decisions' twin (SubscribeDrawer, PublishBlockActions): one
// DnsLookupViewController with the sdk's window, open while the editor shows
// and the window presents with a session. While the editor's list is scrolled
// away from its top the controller holds it still and counts the newer lookups
// (SetDnsLookupsAtTop). A lookup never reaches the log: a failed read or
// summary is logged without its message, which could quote one.

void SdkHost::SetDnsLookupsShown(bool shown) {
  dnsLookupsShown_.store(shown);
  dnsLookupsOpener_.Request();
}

void SdkHost::SetDnsLookupsAtTop(bool atTop) {
  if (dnsLookupsAtTop_.exchange(atTop) == atTop) return;
  dnsLookupsOpener_.Request();
}

void SdkHost::ApplyDnsLookupsShownOnWorker() {
  try {
    std::scoped_lock lock(mutex_);
    // the block actions' gate: a presenting window with a session
    if (dnsLookupsShown_.load() && presentationActive_ && device_) {
      OpenDnsLookupsLocked();
      // one that was open already is told of the list's top here
      if (dnsLookupVc_) dnsLookupVc_->setAtTop(dnsLookupsAtTop_.load());
    } else {
      CloseDnsLookupsLocked();
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the dns lookups feed failed: {}", e.what());
  }
}

void SdkHost::OpenDnsLookupsLocked() {
  // caller holds mutex_
  if (dnsLookupVc_ || !device_) return;
  std::uint64_t generation = 0;
  {
    std::scoped_lock lock(drawerMutex_);
    generation = ++dnsLookupsGeneration_;
  }
  try {
    auto controller = std::make_shared<urnet::DnsLookupViewController>(
        device_->openDnsLookupViewController());
    // held before anything else can throw, so a close always finds it
    dnsLookupVc_ = controller;
    // a new one starts at the top, which the list may have left before: the
    // window hid and shows again over the open editor
    controller->setAtTop(dnsLookupsAtTop_.load());
    std::weak_ptr<urnet::DnsLookupViewController> weak = controller;
    dnsLookupsSub_ = controller->addDnsLookupsListener([this, weak, generation] {
      if (auto live = weak.lock()) PublishDnsLookups(*live, generation);
    });
    // the listener fires on later changes only
    PublishDnsLookups(*controller, generation);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the dns lookups feed failed: {}", e.what());
  }
}

void SdkHost::CloseDnsLookupsLocked() {
  // caller holds mutex_
  dnsLookupsSub_.reset();
  if (dnsLookupVc_) {
    // D4: the close is a courtesy to the service, paid only while its control
    // channel is up; the handle drops either way (ClosePresentationLocked)
    if (device_ && service_.IsConnected()) {
      try {
        device_->closeDnsLookupViewController(*dnsLookupVc_);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: closing the dns lookups feed failed: {}", e.what());
      }
    }
    dnsLookupVc_.reset();
  }
  bool cleared = false;
  {
    std::scoped_lock lock(drawerMutex_);
    ++dnsLookupsGeneration_;
    cleared = !lastDnsLookups_.empty() || lastDnsLookupsPendingCount_ != 0;
    lastDnsLookups_.clear();
    lastDnsLookupsPendingCount_ = 0;
  }
  if (cleared && onDnsLookups_) onDnsLookups_({}, 0);
}

namespace {
// A lookup as its row shows it, with the sdk's summary of its result and its
// source. A failed summary leaves the row its addresses or its code, and no
// source.
DnsLookupItem MapDnsLookup(urnet::DnsLookup const& lookup) {
  DnsLookupItem item;
  item.id = lookup.DnsLookupId
                ? *lookup.DnsLookupId
                : std::to_string(lookup.Time) + ":" + lookup.Type + ":" + lookup.Name;
  item.timeMillis = lookup.Time;
  item.name = lookup.Name;
  item.type = lookup.Type;
  item.result = lookup.Result;
  item.rcode = lookup.Rcode;
  if (lookup.Addrs) item.addrs = *lookup.Addrs;
  item.server = lookup.Server;
  item.cached = lookup.Cached;
  item.stale = lookup.Stale;
  item.latencyMillis = lookup.LatencyMillis;
  try {
    if (auto summary = urnet::describeDnsLookup(lookup)) {
      item.resultKey = summary->ResultKey;
      item.sourceKey = summary->SourceKey;
      item.sourceNameProvider = summary->SourceNameProvider;
      item.sourceCountryCode = summary->SourceCountryCode;
    }
  } catch (const std::exception&) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) LogWarn("sdkhost: describeDnsLookup failed (logged once)");
  }
  return item;
}
}  // namespace

void SdkHost::PublishDnsLookups(urnet::DnsLookupViewController const& controller,
                                std::uint64_t generation) {
  // one read and its push at a time
  std::scoped_lock publishLock(dnsLookupsPublishMutex_);
  std::optional<urnet::DnsLookupList> list;
  int64_t pendingCount = 0;
  try {
    list = controller.getDnsLookups();
    // the newer ones the list holds back away from its top
    pendingCount = controller.pendingCount();
  } catch (const std::exception&) {
    // ReadSdkList's rule without its message
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) {
      LogWarn("sdkhost: getDnsLookups failed, treating it as empty (logged once)");
    }
  }
  std::vector<DnsLookupItem> items;
  if (list) {
    items.reserve(list->size());
    // the sdk window is oldest first; the UI wants newest first
    for (auto it = list->rbegin(); it != list->rend(); ++it) items.push_back(MapDnsLookup(*it));
  }
  bool changed = false;
  {
    // a read of a controller closed since is dropped, and as for the block
    // actions only a changed list, or a changed pending count, is pushed
    std::scoped_lock lock(drawerMutex_);
    if (generation != dnsLookupsGeneration_) return;
    changed = items != lastDnsLookups_ || pendingCount != lastDnsLookupsPendingCount_;
    if (changed) {
      lastDnsLookups_ = items;
      lastDnsLookupsPendingCount_ = pendingCount;
    }
  }
  if (changed && onDnsLookups_) onDnsLookups_(std::move(items), pendingCount);
}

bool SdkHost::CurrentBlockerEnabled() {
  if (!device_) return false;
  try {
    return device_->getBlockerEnabled();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get blocker failed: {}", e.what());
    return false;
  }
}

bool SdkHost::CurrentAlwaysUseExtenders() {
  if (!device_) return StoredAlwaysUseExtenders();
  try {
    // a write queued while the service is out of contact is the answer here
    return device_->getAlwaysUseExtenders();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get always use extenders failed: {}", e.what());
    return StoredAlwaysUseExtenders();
  }
}

bool SdkHost::StoredAlwaysUseExtenders() {
  try {
    if (localState_) return localState_->getAlwaysUseExtenders();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get the stored always use extenders failed: {}", e.what());
  }
  return false;  // no account: the sdk's default, off
}

TransportDistributionSnapshot SdkHost::CurrentTransportDistribution() {
  std::scoped_lock lock(drawerMutex_);
  return lastTransportDistribution_;
}

namespace {
// The SDK's ExtenderStatus onto the plain view the panel draws (K4, K5).
// Mirrored rather than passed through so the UI layer never sees an SDK type
// and the mapping is exercised by tools/extender-tests.cpp.
ExtenderStatusView MapExtenderStatus(std::optional<urnet::ExtenderStatus> const& status) {
  ExtenderStatusView view;
  if (!status) return view;
  view.gossipState = status->GossipState;
  view.activeCount = status->ActiveCount;
  view.reserveCount = status->ReserveCount;
  view.eventCountLastMinute = status->EventCountLastMinute;
  view.alwaysUseExtenders = status->AlwaysUseExtenders;
  view.noExtenderReachable = status->NoExtenderReachable;
  if (status->Extenders) {
    view.extenders.reserve(status->Extenders->size());
    for (urnet::ExtenderInfo const& extenderInfo : *status->Extenders) {
      view.extenders.push_back(
          ExtenderInfoView{extenderInfo.Ip, extenderInfo.ColorHex, extenderInfo.InUse});
    }
  }
  return view;
}
}  // namespace

void SdkHost::PublishExtenderStatus(std::optional<urnet::ExtenderStatus> status) {
  ExtenderStatusView view = MapExtenderStatus(status);
  {
    std::scoped_lock lock(drawerMutex_);
    // The SDK fires once a second whether or not anything moved (it coalesces a
    // change stream, it does not suppress a repeat), and the panel's rebuild
    // tears down and rebuilds a row of shapes. Comparing here is what keeps an
    // idle extender network off the UI thread entirely.
    if (view == lastExtenderStatus_) return;
    lastExtenderStatus_ = view;
  }
  if (onExtenderStatus_) onExtenderStatus_(std::move(view));
}

ExtenderStatusView SdkHost::CurrentExtenderStatus() {
  std::scoped_lock lock(drawerMutex_);
  return lastExtenderStatus_;
}

void SdkHost::PublishExtenderProvideStatus(std::optional<urnet::ExtenderProvideStatus> status) {
  // The view reads only the fields the apps may read (N7), of the router port
  // mapping its state and the two texts its line shows and never the router's
  // own words (S10), and the setting only for a status whose row shows (N1).
  // The setting is the switch's position: the DeviceRemote answers the queued
  // or last-known value while the device process is out of contact, so the
  // switch holds through a daemon restart. It hands a listener its status after
  // releasing its own lock, so the read cannot deadlock it, and the read is
  // made without mutex_, as every listener callback here reads the device: the
  // subscription is dropped in ClosePresentationLocked before the device is,
  // and mutex_ is held across a whole bootstrap.
  const auto readSetting = [this] {
    // D4: with the control pipe down the getter is an rpc into a dying service
    // that waits out the transport timeout on the callback goroutine, holding the
    // DeviceRemote lock every UI-thread setter needs. The setting last published
    // stands in.
    if (device_ && service_.IsConnected()) return device_->getProvideExtender();
    std::scoped_lock lock(drawerMutex_);
    return lastExtenderProvideStatus_.provideExtender;
  };
  // the lag.dev measurements setting (the speed tests switch), by the same rule
  const auto readMeasurements = [this] {
    if (device_ && service_.IsConnected()) return device_->getMeasurementsEnabled();
    std::scoped_lock lock(drawerMutex_);
    return lastExtenderProvideStatus_.measurementsEnabled;
  };
  // the router port mapping setting (the Open a port on my router switch), by
  // the same rule: the setting last published stands in, off until a reading
  // said otherwise
  const auto readPortMapping = [this] {
    if (device_ && service_.IsConnected()) return device_->getProvideExtenderPortMapping();
    std::scoped_lock lock(drawerMutex_);
    return lastExtenderProvideStatus_.provideExtenderPortMapping;
  };
  ExtenderProvideStatusView view =
      ExtenderProvideStatusViewOf(status, readSetting, readMeasurements, readPortMapping);
  PublishExtenderProvideView(std::move(view));
}

void SdkHost::PublishExtenderProvideView(ExtenderProvideStatusView view) {
  {
    std::scoped_lock lock(drawerMutex_);
    // The device pushes after any change of the setting, the provide state or
    // the role, coalesced to one status per epoch and never on registration. A
    // push equal to the last one stays off the UI thread, unless a write since
    // the last publish left a guess on screen that only a push replaces.
    if (view == lastExtenderProvideStatus_ && !extenderProvideRepublish_) return;
    lastExtenderProvideStatus_ = view;
    extenderProvideRepublish_ = false;
  }
  if (onExtenderProvideStatus_) onExtenderProvideStatus_(std::move(view));
}

void SdkHost::ForgetProviderOnlyExtenderStatus() {
  {
    std::scoped_lock lock(drawerMutex_);
    // a session's own status, or none, is not this one to take off
    if (!lastExtenderProvideStatus_.providerOnly) return;
    lastExtenderProvideStatus_ = {};
  }
  if (onExtenderProvideStatus_) onExtenderProvideStatus_({});
}

ExtenderProvideStatusView SdkHost::CurrentExtenderProvideStatus() {
  std::scoped_lock lock(drawerMutex_);
  return lastExtenderProvideStatus_;
}

ProviderThroughputSnapshot SdkHost::CurrentProviderThroughput() {
  std::scoped_lock lock(drawerMutex_);
  ProviderThroughputSnapshot snapshot;
  snapshot.providerPoints = lastProviderPoints_;
  snapshot.extenderPoints = lastExtenderPoints_;
  snapshot.windowSeconds = throughputWindowSeconds_;
  snapshot.hasProviderStats = lastHasProviderStats_;
  snapshot.providerDistribution = lastProviderDistribution_;
  return snapshot;
}

std::shared_ptr<urnet::ExtenderViewController> SdkHost::ExtenderController() {
  std::scoped_lock lock(drawerMutex_);
  return extenderVc_;
}

bool SdkHost::ResetExtenders() {
  std::optional<proto::ResetExtenders> request;
  {
    std::scoped_lock lock(mutex_);
    if (!networkSpace_) return false;
    try {
      // In place, through the space's manager: this handle, the DeviceRemote
      // bound to it and the view controller opened on that stay valid.
      const std::string resetId = networkSpace_->resetExtenders();
      request = proto::ResetExtendersRequestFor(networkSpace_->getKey(), resetId);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: reset extenders failed: {}", e.what());
      return false;
    } catch (...) {
      LogWarn("sdkhost: reset extenders failed");
      return false;
    }
  }
  LogInfo("sdkhost: extenders reset in the app's network space");
  // No provider reconcile, unlike the other space saves:
  // the verb resets the space the provider-only device runs in where it runs,
  // so there is nothing to rebuild it for now. The next reconcile's request
  // carries the reset space, and an applied reset is a no-op there.
  if (!request) {
    LogWarn("sdkhost: the space names no key for the service's extender reset; its next "
            "import applies it");
    return true;
  }
  // Outside mutex_: the pipe serializes calls, and this one can wait behind a
  // start_tunnel.
  if (!service_.IsConnected()) {
    owedExtenderReset_.Answered(*request, extenderreset::ServiceAnswer::NotTaken);
    LogInfo("sdkhost: no control channel; the service applies the extender reset at its "
            "next import");
    return true;
  }
  bool reset = false;
  std::string error;
  const extenderreset::ServiceAnswer answer = service_.ResetExtenders(*request, &reset, &error);
  // A busy refusal is owed until a pushed status ends the operation that held
  // the service's lock (the state handler); any other answer owes nothing.
  owedExtenderReset_.Answered(*request, answer);
  switch (answer) {
    case extenderreset::ServiceAnswer::Taken:
      LogInfo("sdkhost: the service {} the extender reset",
              reset ? "applied" : "held no such space or had already applied");
      break;
    case extenderreset::ServiceAnswer::Busy:
      LogInfo("sdkhost: the service is busy with a tunnel operation; the extender reset goes "
              "again once it ends");
      break;
    case extenderreset::ServiceAnswer::NotTaken:
      LogWarn("sdkhost: the service did not take the extender reset ({}); its next import "
              "applies it",
              error.empty() ? "no detail" : error);
      break;
  }
  return true;
}

// ---- VLESS ------------------------------------------------------------------
//
// Nothing here logs a link or a field of the settings: the user id IS the
// credential of the user's server.

// The error-id calls here and below (setVlessSettings, validateVlessSettings,
// setControlDohUrls) answer URNET_ERROR_ID_INTERNAL when the call could not
// run, and the sheets know it by the app's one copy of it (SdkErrorId.h). This
// file includes the C header, so the two are held equal here; a header from
// before the define has nothing to hold it to.
#if defined(URNET_ERROR_ID_INTERNAL)
static_assert(std::string_view{URNET_ERROR_ID_INTERNAL} == kSdkErrorIdInternal,
              "SdkErrorId.h no longer mirrors urnetwork_sdk.h's URNET_ERROR_ID_INTERNAL");
#endif

std::optional<urnet::VlessSettings> SdkHost::CurrentVlessSettings() {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    return networkSpace_->getVlessSettings();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get vless settings failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: get vless settings failed");
  }
  return std::nullopt;
}

std::optional<std::string> SdkHost::SetVlessSettings(const urnet::VlessSettings& settings) {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    // The sdk persists the change through the space's manager and applies it
    // in place (network_space.go updateInPlaceValues): the client strategy's
    // VLESS dialer is replaced and this handle stays the same space, so there
    // is nothing to re-take.
    std::string errorId = networkSpace_->setVlessSettings(settings);
    if (errorId.empty()) {
      LogInfo("sdkhost: vless settings saved (enabled={})", settings.enabled.value_or(false));
      // No session: the provider-only device reaches the platform through the
      // space it was built from; the reconcile rebuilds it on this one.
      if (!device_) RequestProviderReconcile("vless settings saved");
    }
    return errorId;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: set vless settings failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: set vless settings failed");
  }
  return std::nullopt;
}

std::optional<urnet::VlessLinkResult> SdkHost::ParseVlessLink(const std::string& link) {
  try {
    return urnet::parseVlessLink(link);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: parse vless link failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: parse vless link failed");
  }
  return std::nullopt;
}

std::string SdkHost::VlessSettingsLink(const urnet::VlessSettings& settings) {
  try {
    return urnet::vlessSettingsLink(settings);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: vless settings link failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: vless settings link failed");
  }
  return {};
}

std::optional<std::string> SdkHost::ValidateVlessSettings(const urnet::VlessSettings& settings) {
  try {
    return urnet::validateVlessSettings(settings);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: validate vless settings failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: validate vless settings failed");
  }
  return std::nullopt;
}

// ---- bootstrap DNS-over-HTTPS servers ---------------------------------------
//
// Nothing here logs the servers: which resolver a user can reach says where
// they are.

std::optional<std::vector<std::string>> SdkHost::CurrentControlDohUrls() {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    return networkSpace_->getControlDohUrls().value_or(urnet::StringList{});
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get control doh urls failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: get control doh urls failed");
  }
  return std::nullopt;
}

std::optional<std::string> SdkHost::SetControlDohUrls(const std::vector<std::string>& urls) {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    // Through the space's own setter, not a write of the values json: the
    // setter validates each line (an https url on an ip literal),
    // drops repeats, normalizes and answers the error id, which a whole-values
    // write would skip. It applies in place (network_space.go
    // updateInPlaceValues): the strategy's DoH cache is swapped and this handle
    // stays the same space, so there is nothing to re-take.
    std::string errorId = networkSpace_->setControlDohUrls(urnet::StringList(urls));
    if (errorId.empty()) {
      LogInfo("sdkhost: bootstrap doh servers saved");
      // The service's session and provider-only device resolve through the
      // space they imported at their start: the servers go to it now, where
      // they apply in place (Common/IngressDnsSync.h).
      QueueIngressDnsLocked("bootstrap doh servers saved");
      // No session: the provider-only device resolves the api through the
      // servers of the space it was built from, so in China it may never reach
      // it until it is rebuilt. The reconcile's request carries the saved
      // space, and a changed request builds a new device (start_provider).
      if (!device_) RequestProviderReconcile("bootstrap doh servers saved");
    }
    return errorId;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: set control doh urls failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: set control doh urls failed");
  }
  return std::nullopt;
}

std::vector<std::string> SdkHost::RegionalControlDohUrls(const std::string& countryCode) {
  try {
    return urnet::regionalControlDohUrls(countryCode).value_or(urnet::StringList{});
  } catch (const std::exception& e) {
    LogWarn("sdkhost: regional control doh urls failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: regional control doh urls failed");
  }
  return {};
}

// ---- the connection region (ingress country) --------------------------------
//
// Nothing here logs the region: where a user says they connect from is theirs.

std::optional<std::string> SdkHost::GetIngressCountryCode() {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    return networkSpace_->getIngressCountryCode();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get ingress country code failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: get ingress country code failed");
  }
  return std::nullopt;
}

std::optional<std::string> SdkHost::SetIngressCountryCode(const std::string& code) {
  std::scoped_lock lock(mutex_);
  if (!networkSpace_) return std::nullopt;
  try {
    // The space's own setter: it normalizes, stores in the space values and
    // swaps the strategy's ingress DoH settings in place (network_space.go
    // updateInPlaceValues), so api_ -- taken from this space, the login
    // screen's calls included -- resolves through it from the next lookup.
    std::string stored = networkSpace_->setIngressCountryCode(code);
    LogInfo("sdkhost: connection region saved");
    // The service's session resolves URnetwork's names through the space it
    // imported when it started, so a region chosen from the "Can't reach
    // URnetwork" prompt over that stalled session would reach it only at the
    // next connect. It goes to the service now, where it applies in place
    // (Common/IngressDnsSync.h), as it does for an in-process tunnel.
    QueueIngressDnsLocked("connection region saved");
    // As for the bootstrap DoH servers: the provider-only device resolves the
    // api through the space it was built from.
    if (!device_) RequestProviderReconcile("connection region saved");
    return stored;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: set ingress country code failed: {}", e.what());
  } catch (...) {
    LogWarn("sdkhost: set ingress country code failed");
  }
  return std::nullopt;
}

namespace {
template <class Read>
std::vector<std::string> ReadIngressList(const char* what, Read read) {
  try {
    return read().value_or(urnet::StringList{});
  } catch (const std::exception& e) {
    LogWarn("sdkhost: {} failed: {}", what, e.what());
  } catch (...) {
    LogWarn("sdkhost: {} failed", what);
  }
  return {};
}
}  // namespace

std::vector<std::string> SdkHost::IngressCountryCodes() {
  return ReadIngressList("ingress country codes", [] { return urnet::ingressCountryCodes(); });
}

std::vector<std::string> SdkHost::ConnectionRegionOrder(const std::vector<std::string>& codes,
                                                        const std::vector<std::string>& names,
                                                        const std::string& languageTag) {
  return ReadIngressList("connection region order", [&] {
    return urnet::connectionRegionOrder(codes, names, languageTag);
  });
}

std::vector<std::string> SdkHost::IngressDohUrls(const std::string& code) {
  return ReadIngressList("ingress doh urls", [&code] { return urnet::ingressDohUrls(code); });
}

std::vector<std::string> SdkHost::IngressPlainDnsServers(const std::string& code) {
  return ReadIngressList("ingress plain dns servers",
                         [&code] { return urnet::ingressPlainDnsServers(code); });
}

std::optional<urnet::TransportSettings> SdkHost::CurrentTransportSettings(
    TransportSettingsKind kind) {
  try {
    if (device_) {
      return kind == TransportSettingsKind::Provider ? device_->getProviderTransportSettings()
                                                     : device_->getTransportSettings();
    }
    // no session: the app-side mirror is what the next bootstrap will seed the
    // device with, so it is the truth the editor and the unused footer should
    // show meanwhile (nullopt when never edited here)
    if (localState_) {
      return kind == TransportSettingsKind::Provider
                 ? localState_->getProviderTransportSettings()
                 : localState_->getTransportSettings();
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get transport settings failed: {}", e.what());
  }
  return std::nullopt;
}

std::optional<urnet::TransportStatus> SdkHost::CurrentTransportStatus(
    TransportSettingsKind kind) {
  try {
    if (device_) {
      return kind == TransportSettingsKind::Provider ? device_->getProviderTransportStatus()
                                                     : device_->getTransportStatus();
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get transport status failed: {}", e.what());
  }
  return std::nullopt;
}

namespace {
// A profile in the drawer's terms. No profile is the SDK's default profile:
// window type auto, direct off and post-quantum on
// (urnet::defaultPerformanceProfile; macOS loadPerformanceProfileFromDevice
// parity).
PerformanceSettings PerformanceSettingsFrom(
    const std::optional<urnet::PerformanceProfile>& savedProfile) {
  PerformanceSettings s;
  const std::optional<urnet::PerformanceProfile> profile =
      savedProfile ? savedProfile : urnet::defaultPerformanceProfile();
  if (!profile) return s;
  if (profile->window_type == urnet::WindowTypeQuality) {
    s.mode = ConnectionMode::Web;
  } else if (profile->window_type == urnet::WindowTypeSpeed) {
    s.mode = ConnectionMode::Streaming;
  } else {
    s.mode = ConnectionMode::Auto;
  }
  s.allowDirect = profile->allow_direct;
  s.postQuantum = profile->post_quantum_encryption;
  // the sdk's reading of its own profile: a fewest above one no longer reads
  // as a window pinned to one
  s.fixedIp = urnet::isFixedIpPerformanceProfile(profile);
  return s;
}
}  // namespace

std::string WindowTypeFor(ConnectionMode mode) {
  switch (mode) {
    case ConnectionMode::Web:
      return urnet::WindowTypeQuality;
    case ConnectionMode::Streaming:
      return urnet::WindowTypeSpeed;
    case ConnectionMode::Auto:
      break;
  }
  return urnet::WindowTypeAuto;
}

bool CanUseFixedIp(ConnectionMode mode) {
  // a pure sdk function: no device, no lock, safe on the UI thread
  return urnet::canUseFixedIp(WindowTypeFor(mode));
}

PerformanceSettings SdkHost::CurrentPerformanceSettings() {
  std::optional<urnet::PerformanceProfile> profile;
  try {
    if (device_) {
      profile = device_->getPerformanceProfile();
    } else if (localState_) {
      profile = localState_->getPerformanceProfile();
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get performance profile failed: {}", e.what());
  }
  return PerformanceSettingsFrom(profile);
}

SdkHost::StoredSettings SdkHost::ReadStoredSettingsFrom(const urnet::LocalState& localState) {
  // each as its getter read it, a failure as its getter answered one
  StoredSettings read;
  try {
    // kill switch == !routeLocal (SdkHost.h)
    read.killSwitch = !localState.getRouteLocal();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get the stored route local failed: {}", e.what());
  }
  try {
    read.provideControlMode = localState.getProvideControlMode();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get the stored provide control mode failed: {}", e.what());
  }
  try {
    read.performanceProfile = localState.getPerformanceProfile();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get the stored performance profile failed: {}", e.what());
  }
  try {
    read.blockActionOverrides = localState.getBlockActionOverrides();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: current app rules failed: {}", e.what());
  }
  try {
    if (auto favorites = localState.getFavoriteLocations()) read.favoriteLocations = *favorites;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read favorites failed: {}", e.what());
  }
  try {
    if (auto excluded = localState.getExcludedExitLocations()) read.excludedExitLocations = *excluded;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read excluded exit locations failed: {}", e.what());
  }
  return read;
}

std::uint64_t SdkHost::BeginStoredSettingsRead() {
  std::scoped_lock lock(storedSettingsMutex_);
  return ++storedSettingsBegun_;
}

namespace {

// Whether a read found the places a page shows already: the same ids, names
// and kinds, in the same order (SetExitLocationPreferencesHandler).
bool SamePlaces(std::vector<urnet::ConnectLocation> const& a,
                std::vector<urnet::ConnectLocation> const& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                    [](urnet::ConnectLocation const& x, urnet::ConnectLocation const& y) {
                      if (x.name != y.name || x.location_type != y.location_type) return false;
                      if (x.connect_location_id.has_value() != y.connect_location_id.has_value()) {
                        return false;
                      }
                      if (!x.connect_location_id) return true;
                      auto const& p = *x.connect_location_id;
                      auto const& q = *y.connect_location_id;
                      return p.client_id == q.client_id && p.location_id == q.location_id &&
                             p.location_group_id == q.location_group_id &&
                             p.best_available == q.best_available;
                    });
}

}  // namespace

void SdkHost::PublishStoredSettings(std::uint64_t revision, StoredSettings read) {
  std::function<void()> changed;
  // the kill switch notice's, with the kill switch read, when it changed
  std::function<void(bool killSwitch)> killSwitchChanged;
  bool killSwitch = false;
  {
    std::scoped_lock lock(storedSettingsMutex_);
    // a read begun after this one has shown what it found: this one is older
    if (revision <= storedSettingsPublished_) return;
    storedSettingsPublished_ = revision;
    if (!SamePlaces(read.favoriteLocations, storedSettings_.favoriteLocations) ||
        !SamePlaces(read.excludedExitLocations, storedSettings_.excludedExitLocations)) {
      changed = onExitLocationPreferences_;
    }
    if (read.killSwitch != storedSettings_.killSwitch) {
      killSwitchChanged = storedSettingsKillSwitchHandler_;
      killSwitch = read.killSwitch;
    }
    // the value it replaces goes with `read`, after the lock
    std::swap(storedSettings_, read);
  }
  // the page marshals; never under the leaf lock
  if (changed) changed();
  if (killSwitchChanged) killSwitchChanged(killSwitch);
}

void SdkHost::SetExitLocationPreferencesHandler(std::function<void()> handler) {
  std::scoped_lock lock(storedSettingsMutex_);
  onExitLocationPreferences_ = std::move(handler);
}

void SdkHost::SetServiceSystemStoppedHandler(std::function<void(bool systemStopped)> handler) {
  std::scoped_lock lock(systemStoppedHandlerMutex_);
  onServiceSystemStopped_ = std::move(handler);
}

void SdkHost::SetStoredKillSwitchHandler(std::function<void(bool killSwitch)> handler) {
  std::scoped_lock lock(storedSettingsMutex_);
  storedSettingsKillSwitchHandler_ = std::move(handler);
}

void SdkHost::ReadStoredSettings() {
  // the revision before the handle (BeginStoredSettingsRead)
  const std::uint64_t revision = BeginStoredSettingsRead();
  StoredSettings read;
  if (const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead()) {
    read = ReadStoredSettingsFrom(*localState);
  }
  PublishStoredSettings(revision, std::move(read));
}

PerformanceSettings SdkHost::StoredPerformanceSettings() {
  storedSettingsReader_.Request();
  std::optional<urnet::PerformanceProfile> profile;
  {
    std::scoped_lock lock(storedSettingsMutex_);
    profile = storedSettings_.performanceProfile;
  }
  return PerformanceSettingsFrom(profile);
}

bool SdkHost::StoredKillSwitch() {
  storedSettingsReader_.Request();
  std::scoped_lock lock(storedSettingsMutex_);
  return storedSettings_.killSwitch;
}

std::string SdkHost::StoredProvideControlMode() {
  storedSettingsReader_.Request();
  std::scoped_lock lock(storedSettingsMutex_);
  return storedSettings_.provideControlMode;
}

void SdkHost::ReadDrawerSeedOnWorker() {
  try {
    DrawerSeed seed;
    seed.dns = CurrentDnsSettings();
    seed.dnsStatus = CurrentDnsStatus();
    seed.clientTransport = CurrentTransportSettings(TransportSettingsKind::Client);
    seed.providerTransport = CurrentTransportSettings(TransportSettingsKind::Provider);
    seed.blockerEnabled = CurrentBlockerEnabled();
    seed.alwaysUseExtenders = CurrentAlwaysUseExtenders();
    if (onDrawerSeed_) onDrawerSeed_(std::move(seed));
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reading the drawer's settings failed: {}", e.what());
  }
}

void SdkHost::SetPerformanceSettings(const PerformanceSettings& settings) {
  PostWrite("set performance settings", [this, settings] {
    std::scoped_lock lock(mutex_);
    WritePerformanceProfileLocked(settings);
    // the no-device location list lists under the stored post-quantum
    // setting, which its arming tells it (EnsureApiLocationsLocked)
    locationsOpener_.Request();
  });
}

void SdkHost::WritePerformanceProfileLocked(const PerformanceSettings& settings) {
  // caller holds mutex_. Always a profile, even for window type auto, so the
  // orthogonal settings (allow direct, post quantum encryption) persist and
  // apply in every mode (macOS DeviceManager createPerformanceProfile parity).
  // The sdk builds it: the window's sizes, Auto's most, residential exits only,
  // the carrier and Fixed IP's backup come from the Advanced settings it keeps.
  if (!localState_) return;
  const std::string windowType = WindowTypeFor(settings.mode);
  try {
    const std::optional<urnet::PerformanceProfile> profile = localState_->buildPerformanceProfile(
        windowType, settings.fixedIp, settings.allowDirect, settings.postQuantum);
    localState_->setPerformanceProfile(profile);   // persistence
    if (device_) device_->setPerformanceProfile(profile);  // live device
  } catch (const std::exception& e) {
    LogWarn("sdkhost: set performance profile failed: {}", e.what());
  }
  // what StoredPerformanceSettings shows now
  ReadStoredSettings();
}

void SdkHost::RebuildPerformanceProfile() {
  PostWrite("rebuild the performance profile", [this] {
    std::scoped_lock lock(mutex_);
    if (!localState_) return;
    std::optional<urnet::PerformanceProfile> stored;
    try {
      stored = localState_->getPerformanceProfile();
    } catch (const std::exception& e) {
      LogWarn("sdkhost: get the stored performance profile failed: {}", e.what());
      return;
    }
    // the same choices, built again with the Advanced settings as they are now
    WritePerformanceProfileLocked(PerformanceSettingsFrom(stored));
  });
}

void SdkHost::SetBlockerEnabled(bool on) {
  PostWrite("set blocker", [this, on] {
    std::scoped_lock lock(mutex_);
    if (!device_) return;
    try {
      device_->setBlockerEnabled(on);  // the device persists and restores this
    } catch (const std::exception& e) {
      LogWarn("sdkhost: set blocker failed: {}", e.what());
    }
  });
}

void SdkHost::SetAlwaysUseExtenders(bool on) {
  PostWrite("set always use extenders", [this, on] {
    // under mutex_, which a session's bootstrap holds throughout: the write
    // lands before the session's DeviceRemote reads the saved setting, or
    // after, on its device
    std::scoped_lock lock(mutex_);
    try {
      if (device_) {
        // the device applies it; the DeviceRemote keeps it in this app's local
        // state and replays it to the next session's device
        device_->setAlwaysUseExtenders(on);
      } else if (localState_) {
        // no session: saved with the account, and the next session's
        // DeviceRemote queues it for its device
        localState_->setAlwaysUseExtenders(on);
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: set always use extenders failed: {}", e.what());
    }
  });
}

bool SdkHost::CurrentKillSwitch() {
  try {
    // kill switch == !routeLocal (SdkHost.h)
    if (device_) return !device_->getRouteLocal();
    // tunnel down: the persisted preference is still the truth
    if (localState_) return !localState_->getRouteLocal();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get route local failed: {}", e.what());
  }
  return false;  // no state at all: claim the permissive default, not the strict one
}

void SdkHost::SetKillSwitch(bool on, std::function<void(bool applied, bool actual)> done) {
  PostWrite("set kill switch", [this, on, done = std::move(done)] {
    bool applied = true;
    bool actual = false;
    {
      std::scoped_lock lock(mutex_);
      // A kill switch stuck in the WRONG state is a privacy failure, not a cosmetic
      // one, so this reports whether it took instead of swallowing the throw.
      //
      // The order is deliberate too. LocalState is the persistent truth the session
      // bootstrap restores from, so it is written FIRST: if the device write then
      // throws, the two disagree only until the next session and the value that
      // survives is the one the user asked for. Writing the device first lost the
      // LocalState write entirely whenever it threw, leaving device and LocalState
      // silently disagreeing with nothing to notice it.
      bool ok = true;
      try {
        if (localState_) localState_->setRouteLocal(!on);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: persist route local failed: {}", e.what());
        ok = false;
      }
      // what StoredKillSwitch shows now
      ReadStoredSettings();
      try {
        if (device_) device_->setRouteLocal(!on);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: set route local on device failed: {}", e.what());
        ok = false;
      }
      // ...and the leg that actually enforces it. routeLocal is a branch DOWNSTREAM
      // of the OS routing decision — it only sees packets the kernel already routed
      // into the tun — so it cannot cover IPv6, the LAN, another adapter's
      // resolver, a split-tunnel exclusion, or a dead service, which is the case a
      // kill switch exists for. The service's WFP policy is what covers those. Kept
      // alongside rather than instead of: the two legs disagreeing is a privacy
      // failure, so both are written and both report.
      if (service_.IsConnected() && !service_.SetKillSwitch(on)) {
        LogWarn("sdkhost: the service did not accept the kill-switch change; the "
                "firewall policy may not match the setting");
        ok = false;
      }
      // Turning it off with no session lifts the armed floor, the one state that
      // holds the provider-only device off (ProvideLifecycle.h): providing resumes.
      if (!on && !device_) RequestProviderReconcile("kill switch turned off");
      applied = ok;
      // read back on the same worker, after the write: what the caller shows
      actual = CurrentKillSwitch();
    }
    if (done) done(applied, actual);
  });
}

std::string SdkHost::CurrentProvideControlMode() {
  try {
    if (device_) return device_->getProvideControlMode();
    // tunnel down: the persisted preference is still the truth
    if (localState_) return localState_->getProvideControlMode();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get provide control mode failed: {}", e.what());
  }
  return "never";
}

void SdkHost::SetProvideControlMode(const std::string& mode) {
  PostWrite("set provide control mode", [this, mode] {
    std::scoped_lock lock(mutex_);
    try {
      if (device_) device_->setProvideControlMode(mode);
      // Persist alongside the device write (macOS handleProvideControlModeUpdate
      // parity) â€” DeviceLocal.SetProvideControlMode alone does not persist, and
      // the session bootstrap restores the persisted mode.
      if (localState_) localState_->setProvideControlMode(mode);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: set provide control mode failed: {}", e.what());
    }
    // what StoredProvideControlMode shows now
    ReadStoredSettings();
    // No session: the provider-only device follows the new mode — started for a
    // mode that provides while disconnected, stopped for one that does not. On
    // the session worker: starting one builds a DeviceLocal in the service.
    if (!device_) RequestProviderReconcile("provide mode changed");
  });
}

void SdkHost::SetProvideExtender(bool on) {
  PostWrite("set provide extender", [this, on] {
    std::scoped_lock lock(mutex_);
    ExtenderProvideStatusView shown;
    {
      std::scoped_lock drawerLock(drawerMutex_);
      shown = lastExtenderProvideStatus_;
    }
    switch (ExtenderProvideWriteRouteFor(device_.has_value(), shown)) {
      case ExtenderProvideWriteRoute::Device:
        break;
      case ExtenderProvideWriteRoute::Service:
        // Not on this worker: the pipe serializes calls, and this one can
        // wait behind a start_tunnel.
        QueueProviderOnlyExtenderWrite(on);
        return;
      case ExtenderProvideWriteRoute::None:
        return;
    }
    // The device persists it in its space and applies it at once (N4); detached,
    // the DeviceRemote queues it for the next sync, and a device process with no
    // setter drops it rather than replaying it on every reconnect.
    device_->setProvideExtender(on);
    // The row paints its guess after this returns (N7). The device emits a status
    // for the write within its one-second epoch, but two flips inside one epoch
    // can land on the status already published, which the dedup would drop and so
    // leave the guess standing.
    std::scoped_lock drawerLock(drawerMutex_);
    extenderProvideRepublish_ = true;
  });
}

void SdkHost::SetMeasurementsEnabled(bool on) {
  PostWrite("set measurements", [this, on] {
    std::scoped_lock lock(mutex_);
    ExtenderProvideStatusView shown;
    {
      std::scoped_lock drawerLock(drawerMutex_);
      shown = lastExtenderProvideStatus_;
    }
    switch (SpeedTestsWriteRouteFor(device_.has_value(), shown)) {
      case ExtenderProvideWriteRoute::Device:
        break;
      case ExtenderProvideWriteRoute::Service:
        // Not on this worker either, as the Extender switch's write.
        QueueProviderOnlyMeasurementsWrite(on);
        return;
      case ExtenderProvideWriteRoute::None:
        return;
    }
    // The device persists it in its space and applies it at once; detached, the
    // DeviceRemote queues it for the next sync.
    device_->setMeasurementsEnabled(on);
    // The switch paints its guess after this returns; the device's next status
    // replaces it, even one equal to the last published.
    std::scoped_lock drawerLock(drawerMutex_);
    extenderProvideRepublish_ = true;
  });
}

void SdkHost::SetProvideExtenderPortMapping(bool on) {
  PostWrite("set provide extender port mapping", [this, on] {
    std::scoped_lock lock(mutex_);
    ExtenderProvideStatusView shown;
    {
      std::scoped_lock drawerLock(drawerMutex_);
      shown = lastExtenderProvideStatus_;
    }
    switch (PortMappingWriteRouteFor(device_.has_value(), shown)) {
      case ExtenderProvideWriteRoute::Device:
        break;
      case ExtenderProvideWriteRoute::Service:
        // Not on this worker either, as the Extender switch's write.
        QueueProviderOnlyPortMappingWrite(on);
        return;
      case ExtenderProvideWriteRoute::None:
        return;
    }
    // The device persists it in its space and applies it at once: a running
    // role is replaced by one that asks the router to forward its ports, or
    // that removes what the router forwards. Detached, the DeviceRemote queues
    // it for the next sync.
    device_->setProvideExtenderPortMapping(on);
    // The switch paints its guess after this returns; the device's next status
    // replaces it, even one equal to the last published.
    std::scoped_lock drawerLock(drawerMutex_);
    extenderProvideRepublish_ = true;
  });
}

void SdkHost::BeginProvideShare(std::uint64_t generation) {
  std::scoped_lock lock(provideShareMutex_);
  provideShareFeed_.Begin(generation);
}

void SdkHost::NoteProvideShareStatus(std::uint64_t generation,
                                     std::optional<urnet::ProvideShareStatus> status) {
  std::scoped_lock lock(provideShareMutex_);
  if (!provideShareFeed_.Tell(generation, std::move(status))) return;
  if (onProvideShareStatus_) onProvideShareStatus_(provideShareFeed_.Told());
}

void SdkHost::NoteProvideShareRemote(std::uint64_t generation, bool remoteConnected) {
  if (!remoteConnected) return;
  std::scoped_lock lock(provideShareMutex_);
  if (!provideShareFeed_.Synced(generation)) return;
  if (onProvideShareStatus_) onProvideShareStatus_(provideShareFeed_.Told());
}

void SdkHost::SetProvideShareLimits(std::optional<int64_t> maxBytesPerSecond,
                                    std::optional<int64_t> monthlyByteCount) {
  PostWrite("set provide share limits", [this, maxBytesPerSecond, monthlyByteCount] {
    std::scoped_lock lock(mutex_);
    // no session, no device to keep them: the pickers are hidden then
    if (!device_) return;
    try {
      // The one not chosen stays as the device has it. It keeps them in its
      // space and applies them at once, and its status listener tells the page;
      // detached, the DeviceRemote holds the change for the next sync.
      if (maxBytesPerSecond) device_->setProvideShareMaxBytesPerSecond(*maxBytesPerSecond);
      if (monthlyByteCount) device_->setProvideShareMonthlyByteCount(*monthlyByteCount);
      LogInfo("sdkhost: provide share limit set: {} {}",
              maxBytesPerSecond.value_or(monthlyByteCount.value_or(0)),
              maxBytesPerSecond ? "bytes per second" : "bytes a month");
    } catch (const std::exception& e) {
      LogWarn("sdkhost: set provide share limits failed: {}", e.what());
    }
  });
}

// ---- the Hotspot proxy sheet (sdk hotspot_proxy.go, PROXY-DEVICES.md) -------
//
// The sheet's ProxyViewController, the DNS editor's lookups' twin: open while
// the sheet shows and the window presents with a session (SetProxyDevicesShown,
// SubscribeDrawer), closed with the sheet, a hide (ClosePresentationLocked) or
// the session. Every decision is the sdk's: the devices, their order and
// usage, the blocks, the labels and the setting. This opens it, hands its
// snapshots to the sheet, and passes the sheet's writes to it on the write
// worker. Nothing here logs a device's address or name.

void SdkHost::SetProxyDevicesShown(bool shown) {
  proxyDevicesShown_.store(shown);
  // a link waits only for the sheet it opens
  if (!shown) TakeProxyDevicesLink();
  proxyDevicesOpener_.Request();
}

void SdkHost::OpenHotspotProxyLink(const std::string& link) {
  {
    std::scoped_lock lock(proxyDevicesLinkMutex_);
    proxyDevicesLink_ = link;
  }
  // the opener hands it over, to the controller it opens or the open one
  proxyDevicesOpener_.Request();
}

std::string SdkHost::TakeProxyDevicesLink() {
  std::scoped_lock lock(proxyDevicesLinkMutex_);
  return std::exchange(proxyDevicesLink_, std::string());
}

void SdkHost::ReportHotspotProxyNotificationsAllowed() {
  // two registry reads: the switches Windows keeps for the app's toasts
  const bool allowed = ReengageNotificationsPermitted();
  PostProxyWrite("report the hotspot proxy's notification permission",
                 [allowed](urnet::ProxyViewController& controller) {
                   controller.setSystemNotificationsAllowed(allowed);
                 });
}

void SdkHost::ApplyProxyDevicesShownOnWorker() {
  try {
    std::scoped_lock lock(mutex_);
    // the DNS editor's gate: a presenting window with a session
    if (proxyDevicesShown_.load() && presentationActive_ && device_) {
      OpenProxyDevicesLocked();
    } else {
      CloseProxyDevicesLocked(/*noSession=*/!device_);
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the hotspot proxy devices feed failed: {}", e.what());
  }
}

void SdkHost::OpenProxyDevicesLocked() {
  // caller holds mutex_
  if (!device_) return;
  // Windows' answer for the app's toasts, and a link the sheet waits on, to
  // the controller before its snapshot: each tells its listener of a change
  const bool notificationsAllowed = ReengageNotificationsPermitted();
  const std::string link = TakeProxyDevicesLink();
  if (const auto open = ProxyController()) {
    open->setSystemNotificationsAllowed(notificationsAllowed);
    if (!link.empty()) open->openLink(link);
    // the sheet shows again over the open controller: its snapshot again
    PublishProxyDevices(*open, proxyDevicesGeneration_.load());
    return;
  }
  const std::uint64_t generation = proxyDevicesGeneration_.fetch_add(1) + 1;
  try {
    auto controller =
        std::make_shared<urnet::ProxyViewController>(device_->openProxyViewController());
    // held before anything else can throw, so a close always finds it
    {
      std::scoped_lock lock(drawerMutex_);
      proxyVc_ = controller;
    }
    std::weak_ptr<urnet::ProxyViewController> weak = controller;
    proxyDevicesSub_ = controller->addProxyDevicesListener([this, weak, generation] {
      if (auto live = weak.lock()) PublishProxyDevices(*live, generation);
    });
    // live usage: the device pushes it about once a second while started
    controller->start();
    controller->setSystemNotificationsAllowed(notificationsAllowed);
    // a join notification's link: its device first (GetFocusDeviceId)
    if (!link.empty()) controller->openLink(link);
    // the listener fires on later changes only
    PublishProxyDevices(*controller, generation);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the hotspot proxy devices feed failed: {}", e.what());
  }
}

void SdkHost::CloseProxyDevicesLocked(bool noSession) {
  // caller holds mutex_
  // a read in flight of the controller closing here is not pushed
  proxyDevicesGeneration_.fetch_add(1);
  proxyDevicesSub_.reset();
  std::shared_ptr<urnet::ProxyViewController> controller;
  {
    std::scoped_lock lock(drawerMutex_);
    controller = std::move(proxyVc_);
    proxyVc_.reset();
  }
  // D4: the close is a courtesy to the service, paid only while its control
  // channel is up; the handle drops either way, and a write still holding a
  // reference keeps it until it returns (ProxyController)
  if (controller && device_ && service_.IsConnected()) {
    try {
      device_->closeProxyViewController(*controller);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: closing the hotspot proxy devices feed failed: {}", e.what());
    }
  }
  if (!noSession || !proxyDevicesShown_.load()) return;
  // the sheet shows with no session: no device to run a proxy
  std::scoped_lock publishLock(proxyDevicesPublishMutex_);
  if (onProxyDevices_) onProxyDevices_(std::nullopt);
}

void SdkHost::PublishProxyDevices(urnet::ProxyViewController const& controller,
                                  std::uint64_t generation) {
  // one read and its push at a time
  std::scoped_lock publishLock(proxyDevicesPublishMutex_);
  if (generation != proxyDevicesGeneration_.load()) return;
  ProxyDevicesSnapshot snapshot;
  try {
    // the controller's copy: none of these is a call into the device
    if (auto status = controller.getStatus()) snapshot.status = std::move(*status);
    snapshot.devices.connected = controller.getDevices();
    snapshot.devices.blocked = controller.getBlockedDevices();
    snapshot.devices.total_bytes_up = controller.getTotalBytesUp();
    snapshot.devices.total_bytes_down = controller.getTotalBytesDown();
    snapshot.devices.total_rate_up = controller.getTotalRateUp();
    snapshot.devices.total_rate_down = controller.getTotalRateDown();
    snapshot.devices.max_device_count = controller.getMaxDeviceCount();
    snapshot.devices.notify_on_join = controller.getNotifyOnJoin();
    snapshot.focusDeviceId = controller.getFocusDeviceId();
    snapshot.notificationsBlocked = controller.getNotificationsBlocked();
  } catch (const std::exception& e) {
    // ReadSdkList's rule: a malformed answer never takes the listener's thread
    // down; logged once
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) {
      LogWarn("sdkhost: reading the hotspot proxy devices failed (logged once): {}", e.what());
    }
    return;
  }
  // closed while it was read
  if (generation != proxyDevicesGeneration_.load()) return;
  if (onProxyDevices_) onProxyDevices_(std::move(snapshot));
}

std::shared_ptr<urnet::ProxyViewController> SdkHost::ProxyController() {
  std::scoped_lock lock(drawerMutex_);
  return proxyVc_;
}

void SdkHost::PostProxyWrite(const char* what,
                             std::function<void(urnet::ProxyViewController&)> write) {
  PostWrite(what, [this, what, write = std::move(write)] {
    // through a reference, so a close that drops the host's cannot release the
    // handle under the call; the controller returns at once and runs its
    // actions in call order
    const auto controller = ProxyController();
    if (!controller) {
      LogInfo("sdkhost: '{}' dropped: the hotspot proxy sheet's controller is closed", what);
      return;
    }
    try {
      write(*controller);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: {} failed: {}", what, e.what());
    }
  });
}

void SdkHost::SetHotspotProxyEnabled(bool enabled) {
  PostProxyWrite("set hotspot proxy enabled", [enabled](urnet::ProxyViewController& controller) {
    controller.setEnabled(enabled);
    LogInfo("sdkhost: hotspot proxy turned {}", enabled ? "on" : "off");
  });
}

void SdkHost::RegenerateHotspotProxyCredentials() {
  PostProxyWrite("regenerate hotspot proxy credentials", [](urnet::ProxyViewController& controller) {
    // the devices signed in with the old credentials are disconnected
    controller.regenerateCredentials();
    LogInfo("sdkhost: hotspot proxy credentials renewed");
  });
}

void SdkHost::SetHotspotProxyNotifyOnJoin(bool notifyOnJoin) {
  PostProxyWrite("set hotspot proxy notify on join",
                 [notifyOnJoin](urnet::ProxyViewController& controller) {
                   controller.setNotifyOnJoin(notifyOnJoin);
                   LogInfo("sdkhost: hotspot proxy join notifications turned {}",
                           notifyOnJoin ? "on" : "off");
                 });
}

void SdkHost::DisconnectHotspotProxyDevice(const std::string& deviceId) {
  if (deviceId.empty()) return;
  PostProxyWrite("disconnect hotspot proxy device", [deviceId](urnet::ProxyViewController& controller) {
    // its connections close and its address is blocked until Allow
    controller.disconnectDevice(deviceId);
    LogInfo("sdkhost: a hotspot proxy device was disconnected and blocked");
  });
}

void SdkHost::AllowHotspotProxyDevice(const std::string& deviceId) {
  if (deviceId.empty()) return;
  PostProxyWrite("allow hotspot proxy device", [deviceId](urnet::ProxyViewController& controller) {
    controller.allowDevice(deviceId);
    LogInfo("sdkhost: a blocked hotspot proxy device was allowed");
  });
}

void SdkHost::SetHotspotProxyDeviceLabel(const std::string& deviceId, const std::string& label) {
  if (deviceId.empty()) return;
  PostProxyWrite("set hotspot proxy device label",
                 [deviceId, label](urnet::ProxyViewController& controller) {
                   controller.setDeviceLabel(deviceId, label);
                   LogInfo("sdkhost: a hotspot proxy device was {}",
                           label.empty() ? "unnamed" : "named");
                 });
}

// ---- the hotspot proxy's join notification (SetProxyDeviceJoinedHandler) ----

void SdkHost::BeginProxyDeviceEvents(std::uint64_t generation) {
  std::scoped_lock lock(proxyDeviceEventMutex_);
  proxyDeviceEventGeneration_ = generation;
  proxyDeviceJoins_.Reset();
}

void SdkHost::EndProxyDeviceEvents() {
  std::scoped_lock lock(proxyDeviceEventMutex_);
  proxyDeviceEventGeneration_ = 0;
  proxyDeviceJoins_.Reset();
}

void SdkHost::NoteProxyDeviceEvent(std::uint64_t generation,
                                   urnet::HotspotProxyDeviceEvent const& event) {
  std::scoped_lock lock(proxyDeviceEventMutex_);
  // a session that ended or was replaced since tells nothing
  if (generation == 0 || generation != proxyDeviceEventGeneration_) return;
  // a join with the setting on, once: a leave, the setting off, or a join told
  // again posts nothing
  std::optional<hotspotproxy::JoinNotice> notice = proxyDeviceJoins_.Take(event);
  if (!notice) return;
  if (onProxyDeviceJoined_) onProxyDeviceJoined_(std::move(*notice));
}

void SdkHost::ApplyDnsSettings(const std::optional<urnet::DnsResolverSettings>& opened,
                               const urnet::DnsResolverSettings& settings) {
  PostWrite("apply dns settings", [this, opened, settings] {
    std::scoped_lock lock(mutex_);
    if (!device_) return;
    // compare and set (EditorApply.h): only over the reading the editor opened
    // on, still the device's now
    const std::optional<urnet::DnsResolverSettings> current = CurrentDnsSettings();
    bool write = false;
    try {
      write = editorapply::Decide(opened, current, editorapply::DnsReadingKnown(current),
                                  [](const urnet::DnsResolverSettings& a,
                                     const urnet::DnsResolverSettings& b) {
                                    return nlohmann::json(a) == nlohmann::json(b);
                                  }) == editorapply::Step::Write;
    } catch (const std::exception& e) {
      LogWarn("sdkhost: comparing dns settings failed: {}", e.what());
    }
    if (write) {
      try {
        device_->setDnsResolverSettings(settings);
      } catch (const std::exception& e) {
        LogWarn("sdkhost: set dns settings failed: {}", e.what());
      }
    } else {
      LogWarn("sdkhost: dns settings not written: they changed since the editor opened, "
              "or are unknown");
    }
    // the views take the device's reading either way, the editor's next seed
    if (onDnsSettings_) onDnsSettings_(CurrentDnsSettings());
  });
}

namespace {
// A transport policy as its log line names it: the mode, then the Auto
// priorities as written, "mode=auto auto=h1:1,h3:2,dns:3,dnspump:4", the form
// of the sdk's "[device]transport policy" lines. Only mode names and numbers.
std::string TransportSettingsLogText(const urnet::TransportSettings& settings) {
  std::string text = "mode=" + settings.mode + " auto=";
  if (settings.auto_mode_priorities) {
    bool first = true;
    for (const urnet::TransportModePriority& item : *settings.auto_mode_priorities) {
      if (!first) text += ",";
      first = false;
      text += item.mode + ":" + std::to_string(item.priority);
    }
  }
  return text;
}
}  // namespace

void SdkHost::ApplyTransportSettings(TransportSettingsKind kind,
                                     const std::optional<urnet::TransportSettings>& opened,
                                     const urnet::TransportSettings& settings) {
  PostWrite("apply transport settings", [this, kind, opened, settings] {
    std::scoped_lock lock(mutex_);
    const bool provider = kind == TransportSettingsKind::Provider;
    // Compare and set (EditorApply.h): only over the reading the editor opened
    // on, still the policy in force now. None is the default in force when the
    // device says so over an attached rpc, or the mirror does with no session;
    // from a detached device it is a fallback, and a write over it would be
    // queued and replayed over the service's real policy.
    bool write = false;
    try {
      std::optional<urnet::TransportSettings> current;
      bool known = false;
      if (device_) {
        current = provider ? device_->getProviderTransportSettings()
                           : device_->getTransportSettings();
        known = current.has_value() || device_->getRemoteConnected();
      } else if (localState_) {
        current = provider ? localState_->getProviderTransportSettings()
                           : localState_->getTransportSettings();
        known = true;
      }
      write = editorapply::Decide(opened, current, known,
                                  [](const urnet::TransportSettings& a,
                                     const urnet::TransportSettings& b) {
                                    return urnet::transportSettingsEqual(a, b);
                                  }) == editorapply::Step::Write;
    } catch (const std::exception& e) {
      LogWarn("sdkhost: reading the {} transport settings failed: {}",
              provider ? "provider" : "client", e.what());
    }
    if (!write) {
      LogWarn("sdkhost: {} transport settings not written: they changed since the editor "
              "opened, or are unknown",
              provider ? "provider" : "client");
      // the editor's next seed
      if (onTransportSettings_) onTransportSettings_(kind, CurrentTransportSettings(kind));
      return;
    }
    // What the write reached, which the line after the writes says (support
    // inbox 8667). With no session a client policy reaches only the app's
    // saved copy, which seeds the service at its next connect, and a provider
    // policy reaches the service by the reconcile below.
    const char* serviceReach = provider ? "gets it in the provider reconcile"
                                        : "gets it at its next connect";
    // the device first: attached, the service applies it (make-before-break
    // migration of the live window) and persists it; detached, the DeviceRemote
    // queues it for the next sync. Both fire the change listener.
    if (device_) {
      try {
        const bool attached = device_->getRemoteConnected();
        if (provider) {
          device_->setProviderTransportSettings(settings);
        } else {
          device_->setTransportSettings(settings);
        }
        serviceReach = attached ? "applied it" : "gets it at the next sync";
      } catch (const std::exception& e) {
        LogWarn("sdkhost: set {} transport settings failed: {}",
                provider ? "provider" : "client", e.what());
        serviceReach = "did not get it";
      }
    }
    // then the app-side mirror, with or without a device: it seeds the device on
    // the next bootstrap and answers the offline reads (see the header note)
    const char* copyReach = "is not open";
    if (localState_) {
      try {
        if (provider) {
          localState_->setProviderTransportSettings(settings);
        } else {
          localState_->setTransportSettings(settings);
        }
        copyReach = "took it";
      } catch (const std::exception& e) {
        LogWarn("sdkhost: persist {} transport settings failed: {}",
                provider ? "provider" : "client", e.what());
        copyReach = "did not take it";
      }
    }
    // No session: a provider-only device runs on the policy it was built with.
    // The reconcile's request now carries the new one, so the service builds a
    // new device for it.
    if (provider && !device_) RequestProviderReconcile("provider transport policy changed");
    // one line a write: the policy, and whether it reached the service or only
    // the app's saved copy
    LogInfo("sdkhost: {} transport settings written ({}): the service {}; the app's saved copy {}",
            provider ? "provider" : "client", TransportSettingsLogText(settings), serviceReach,
            copyReach);
    if (onTransportSettings_) onTransportSettings_(kind, CurrentTransportSettings(kind));
  });
}

void SdkHost::PostWrite(const char* what, std::function<void()> job) {
  // refused only once the quit or the destructor stopped the worker
  if (!writer_.Post(std::move(job))) LogInfo("sdkhost: '{}' dropped: the app is quitting", what);
}

void SdkHost::PostFileWork(const char* what, std::function<void()> job) {
  // refused only once the quit or the destructor stopped the worker
  if (!fileWorker_.Post(std::move(job))) LogInfo("sdkhost: '{}' dropped: the app is quitting", what);
}

std::shared_ptr<urnet::SplitRulesViewController> SdkHost::SplitRulesController() {
  std::scoped_lock lock(drawerMutex_);
  // the session's while it runs, the stored rules' otherwise
  return splitRulesVc_ ? splitRulesVc_ : storedSplitRulesVc_;
}

std::shared_ptr<urnet::AppSplitViewController> SdkHost::AppSplitController() {
  std::scoped_lock lock(drawerMutex_);
  return appSplitVc_ ? appSplitVc_ : storedAppSplitVc_;
}

std::optional<urnet::BlockAction> SdkHost::BlockActionFor(const std::string& actionId) {
  std::scoped_lock lock(drawerMutex_);
  if (auto it = lastBlockActionsById_.find(actionId); it != lastBlockActionsById_.end())
    return it->second;
  return std::nullopt;
}

SplitQuickActionsState SdkHost::QuickActionsFor(const std::string& actionId) {
  SplitQuickActionsState out;
  const auto controller = SplitRulesController();
  const auto action = BlockActionFor(actionId);
  if (!controller || !action) return out;
  try {
    const auto actions = controller->quickActionsFor(*action);
    if (!actions) return out;
    auto read = [](const std::optional<urnet::SplitQuickAction>& a) {
      SplitQuickActionState state;
      if (!a) return state;
      state.enabled = a->Enabled;
      state.active = a->Active;
      state.label = a->Label;
      return state;
    };
    out.block = read(actions->Block);
    out.route = read(actions->Route);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read quick actions failed: {}", e.what());
  }
  return out;
}

std::shared_ptr<std::string> SdkHost::RunQuickAction(const std::string& actionId, bool blockKind) {
  auto created = std::make_shared<std::string>();
  // the action as the feed shows it now: the next push may age it out
  const std::optional<urnet::BlockAction> action = BlockActionFor(actionId);
  PostWrite("split quick action", [this, created, action, blockKind] {
    const auto controller = SplitRulesController();
    if (!controller || !action) return;
    try {
      *created = controller->runQuickAction(
          *action, blockKind ? urnet::SplitQuickKindBlock : urnet::SplitQuickKindRoute);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: split quick action failed: {}", e.what());
    }
  });
  return created;
}

void SdkHost::UndoSplitRule(std::shared_ptr<std::string> createdRuleId) {
  // after the create on the same ordered worker, so its id is there
  PostWrite("undo split rule", [this, createdRuleId] {
    const auto controller = SplitRulesController();
    if (!controller || !createdRuleId || createdRuleId->empty()) return;
    try {
      controller->removeRule(*createdRuleId);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: undo split rule failed: {}", e.what());
    }
  });
}

SplitEditorChoicesState SdkHost::EditorChoicesFor(const std::string& actionId) {
  SplitEditorChoicesState out;
  const auto controller = SplitRulesController();
  const auto action = BlockActionFor(actionId);
  if (!controller || !action) return out;
  try {
    if (auto choices = controller->editorChoicesFor(*action)) {
      // the exact hosts, then the "*." choices the sdk offers beside them
      if (choices->Hosts) out.hosts = *choices->Hosts;
      if (choices->WildcardChoices) {
        for (const auto& wildcard : *choices->WildcardChoices) {
          if (std::find(out.hosts.begin(), out.hosts.end(), wildcard) == out.hosts.end())
            out.hosts.push_back(wildcard);
        }
      }
      if (choices->Selected) out.selected = *choices->Selected;
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read editor choices failed: {}", e.what());
  }
  return out;
}

void SdkHost::CreateHostRule(const std::vector<std::string>& hosts, const std::string& mode) {
  PostWrite("create split rule", [this, hosts, mode] {
    const auto controller = SplitRulesController();
    if (!controller || hosts.empty()) return;
    try {
      controller->createHostRule(urnet::StringList(hosts.begin(), hosts.end()), mode);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: create split rule failed: {}", e.what());
    }
  });
}

void SdkHost::UpdateHostRule(const std::string& ruleId, const std::vector<std::string>& hosts,
                             const std::string& mode) {
  PostWrite("update split rule", [this, ruleId, hosts, mode] {
    const auto controller = SplitRulesController();
    if (!controller) return;
    try {
      // empty hosts remove the rule (the sdk's)
      controller->updateHostRule(ruleId, urnet::StringList(hosts.begin(), hosts.end()), mode);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: update split rule failed: {}", e.what());
    }
  });
}

void SdkHost::RemoveSplitRule(const std::string& ruleId) {
  PostWrite("remove split rule", [this, ruleId] {
    const auto controller = SplitRulesController();
    if (!controller) return;
    try {
      controller->removeRule(ruleId);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: remove split rule failed: {}", e.what());
    }
  });
}

void SdkHost::SetAppMode(const std::string& imagePath, const std::string& mode) {
  PostWrite("set app mode", [this, imagePath, mode] {
    if (imagePath.empty()) return;
    // the sdk's controller writes the rule (and refuses a mode not offered or
    // an own image): the session's, which the DeviceRemote saves to the
    // LocalState, or the stored rules' with no session, whose change sends
    // their plan to the service (OnStoredSplitRulesChanged)
    const auto controller = AppSplitController();
    if (!controller) return;
    try {
      controller->setAppMode(imagePath, mode);
    } catch (const std::exception& e) {
      LogWarn("sdkhost: set app mode failed: {}", e.what());
    }
    // what CurrentAppRules shows now
    ReadStoredSettings();
  });
}

std::vector<AppRule> SdkHost::CurrentAppRules() {
  storedSettingsReader_.Request();
  // the offline source of truth, so the sheet works while disconnected, as
  // the stored settings last read it
  std::optional<urnet::BlockActionOverrideList> list;
  {
    std::scoped_lock lock(storedSettingsMutex_);
    list = storedSettings_.blockActionOverrides;
  }
  std::vector<AppRule> rules;
  if (list) {
    for (const auto& over : *list) {
      if (!over.AppIds || over.AppIds->empty()) continue;  // app rules only
      AppRule rule;
      rule.imagePath = over.AppIds->front();
      rule.mode = urnet::splitRuleModeOf(over);
      rules.push_back(std::move(rule));
    }
  }
  return rules;
}

AppSplitSheetState SdkHost::CurrentAppSplitSheet() {
  // the sdk's controller's snapshot: the session's, or the stored rules' with
  // no session
  AppSplitSheetState state;
  const auto controller = AppSplitController();
  if (!controller) return state;
  try {
    if (auto snapshot = controller->getSnapshot()) {
      state.appMode = snapshot->AppMode;
      state.includeNotice = snapshot->IncludeNotice;
      state.canAddRule = snapshot->CanAddRule;
      if (snapshot->Modes) state.modes = *snapshot->Modes;
      if (snapshot->Rows) {
        for (const auto& row : *snapshot->Rows) {
          if (row.Mode.empty()) continue;
          AppSplitRowState rowState;
          rowState.mode = row.Mode;
          rowState.active = row.Active;
          if (row.Modes) rowState.modes = *row.Modes;
          state.rows.emplace_back(row.AppId, std::move(rowState));
        }
      }
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: read app split failed: {}", e.what());
  }
  return state;
}

// ---- reliability / developer surface ---------------------------------------
//
// The bridge ported for iOS (sdk#135) hangs off DeviceRemote, so every one of
// these works over the rpc with no tunnel — which is the whole point of the
// rpc-only mode.
//
// There used to be a "reachability holes" note here claiming dropExit,
// stallExit, shuffleExits and the probe-suite getters were DeviceLocal-only
// with NO DeviceRemote equivalent, so this app could not offer them. That was
// true when it was written and stopped being true when S1 landed — and it then
// sat here long enough to cost a later agent a scoping decision. All seven are
// declared on DeviceRemote (urnetwork_sdk.hpp:10114-10150) and exported
// (urnetwork_sdk.def:334-370). They are bridged below, under D6.

ReliabilitySnapshot SdkHost::ReadReliability() {
  // One lock hold for seven rpcs, deliberately: the alternative is seven holds,
  // and then the settings, the metrics and the two exit lists can come from
  // either side of a session teardown and disagree about which session they
  // describe. The cost is that a slow or unreachable service holds mutex_ for
  // the whole batch, and mutex_ is taken by UI-thread readers (RemoteConnected,
  // SelectedLocation, ...). That is the shape the rest of this
  // class already has — those readers hold it across rpcs too — but this is the
  // biggest single hold in it, so it is the first thing to revisit if the
  // window is ever seen to stall while the developer screen is open.
  std::scoped_lock lock(mutex_);
  ReliabilitySnapshot snap;
  if (!device_) return snap;
  snap.haveDevice = true;
  try {
    snap.remoteConnected = device_->getRemoteConnected();
    snap.settings = device_->getReliabilitySettings();
    snap.metrics = device_->getReliabilityMetrics();
  } catch (const std::exception& e) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true))
      LogWarn("sdkhost: read reliability state failed (logged once): {}", e.what());
  }
  // The two list-shaped getters: same null-unwrap hazard as everywhere else.
  {
    static std::atomic<bool> logged{false};
    if (auto exits = ReadSdkList(logged, "getExits", [&] { return device_->getExits(); }))
      snap.exits = std::move(*exits);
  }
  {
    static std::atomic<bool> logged{false};
    if (auto dst = ReadSdkList(logged, "getDestinationExits",
                            [&] { return device_->getDestinationExits(); }))
      snap.destinationExits = std::move(*dst);
  }
  // D6: probe-suite state, read in the SAME hold as the exits table it is shown
  // beside. probeSuiteRunning is a plain bool over the abi; getProbeResults is
  // list-shaped and gets the ReadSdkList guard like every other list here — a
  // suite that has never run returns a nil slice, which is the exact case that
  // marshals as the document `null` and throws type_error.302 on unwrap.
  try {
    snap.probeSuiteRunning = device_->probeSuiteRunning();
  } catch (const std::exception& e) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true))
      LogWarn("sdkhost: probeSuiteRunning failed (logged once): {}", e.what());
  }
  {
    static std::atomic<bool> logged{false};
    if (auto results =
            ReadSdkList(logged, "getProbeResults", [&] { return device_->getProbeResults(); }))
      snap.probeResults = std::move(*results);
  }
  return snap;
}

std::optional<urnet::ReliabilitySettings> SdkHost::UpdateReliabilitySettings(
    const std::function<void(urnet::ReliabilitySettings&)>& mutate) {
  std::scoped_lock lock(mutex_);
  if (!device_ || !mutate) {
    // Say it. This is the path a developer-screen edit takes with no session,
    // and a silent nullopt here is indistinguishable from a write that landed.
    LogWarn("sdkhost: reliability settings write skipped: no device");
    return std::nullopt;
  }
  try {
    // FRESH read, every time. Not the snapshot the view is rendering: the whole
    // struct goes back, so anything the poll has not seen yet would be reverted.
    auto current = device_->getReliabilitySettings();
    if (!current) {
      // Nothing is in force — there is no multi client to override. Writing a
      // default-constructed struct here would install an all-zero override that
      // turns the entire reliability stack off, and sync() re-applies it. Do
      // nothing and say so.
      LogWarn("sdkhost: reliability settings write skipped: nothing in force "
              "(no multi client). Writing a zeroed struct here would disable "
              "the reliability stack.");
      return std::nullopt;
    }
    mutate(*current);
    device_->setReliabilitySettings(current);
    // Report what the device APPLIED, not what was asked for.
    return device_->getReliabilitySettings();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reliability settings write failed: {}", e.what());
    return std::nullopt;
  }
}

ReliabilityActionResult SdkHost::RunReliabilityAction(ReliabilityAction action,
                                                      const std::string& exitClientId) {
  ReliabilityActionResult result;
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: reliability action skipped: no device");
    return result;
  }
  try {
    switch (action) {
      case ReliabilityAction::ResetMetrics:
        device_->resetReliabilityMetrics();
        LogInfo("sdkhost: reliability action: reset metrics");
        break;
      case ReliabilityAction::ResetSettings:
        device_->resetReliabilitySettings();
        LogInfo("sdkhost: reliability action: reset settings to shipped defaults");
        break;
      case ReliabilityAction::ProbeAllExits:
        // D6: the count DOES survive. DeviceRemote::probeAllExits is declared
        // int64_t (urnetwork_sdk.hpp:10140); the old comment here claimed the
        // export was void and dropped the number on the floor.
        result.count = device_->probeAllExits();
        result.hasCount = 0 <= result.count;
        result.declined = !result.hasCount;
        LogInfo("sdkhost: reliability action: probe all exits: {}",
                result.hasCount ? std::format("probed {}", result.count)
                                : std::format("declined by sdk (returned {})", result.count));
        break;
      case ReliabilityAction::SimulateNetworkChange:
        device_->simulateNetworkChange();
        LogInfo("sdkhost: reliability action: simulate network change");
        break;
      case ReliabilityAction::Sync:
        device_->sync();
        LogInfo("sdkhost: reliability action: sync");
        break;
      case ReliabilityAction::MigrateExit:
        if (exitClientId.empty()) {
          LogWarn("sdkhost: migrate exit skipped: no exit client id");
          return result;
        }
        // Same correction as probeAllExits: DeviceRemote::migrateExit is
        // int64_t (urnetwork_sdk.hpp:10122) and the count is the number of
        // flows moved off the exit, which is exactly what the view wanted.
        //
        // But a NEGATIVE return is the not-found sentinel, not a count. Against
        // an exit that is not in the window this returns -1, and reporting that
        // as "moved -1 flows" is a nonsense number presented as a measurement.
        // Observed live, against a real DeviceRemote. 0 stays a real answer.
        result.count = device_->migrateExit(exitClientId);
        result.hasCount = 0 <= result.count;
        result.declined = !result.hasCount;
        LogInfo("sdkhost: reliability action: migrate exit {}: {}", exitClientId,
                result.hasCount ? std::format("moved {} flows", result.count)
                                : std::format("declined by sdk (returned {})", result.count));
        break;
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: reliability action failed: {}", e.what());
    return result;
  }
  result.issued = true;
  return result;
}

// ---- D6: fault injection + the probe suite ---------------------------------
//
// Every one of these is ONE call under the lock with no retry and no queueing.
// See the contract on the declarations in SdkHost.h: a fault-injection action
// replayed after an RPC reconnect hits a different, healthy exit, which is the
// bug S1 fixed. If the rpc throws, that is reported and the action is over.
//
// Each logs the exit it acted on. Advanced Mode does not put a modal in front
// of these, so this log line is the record of what was done.

bool SdkHost::DropExit(const std::string& exitClientId) {
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: drop exit skipped: no device");
    return false;
  }
  if (exitClientId.empty()) {
    LogWarn("sdkhost: drop exit skipped: no exit client id");
    return false;
  }
  try {
    // The SDK's own bool: false means it declined (no such exit in the window,
    // or no multi client). That is NOT the same as "the rpc failed", but both
    // mean the exit was not dropped, so both report false to the caller.
    const bool dropped = device_->dropExit(exitClientId);
    LogInfo("sdkhost: fault injection: drop exit {}: {}", exitClientId,
            dropped ? "dropped" : "declined by sdk");
    return dropped;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: drop exit {} failed: {}", exitClientId, e.what());
    return false;
  }
}

bool SdkHost::StallExit(const std::string& exitClientId, bool stalled) {
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: stall exit skipped: no device");
    return false;
  }
  if (exitClientId.empty()) {
    LogWarn("sdkhost: stall exit skipped: no exit client id");
    return false;
  }
  try {
    const bool applied = device_->stallExit(exitClientId, stalled);
    LogInfo("sdkhost: fault injection: {} exit {}: {}", stalled ? "stall" : "unstall", exitClientId,
            applied ? "applied" : "declined by sdk");
    return applied;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: stall exit {} ({}) failed: {}", exitClientId, stalled, e.what());
    return false;
  }
}

void SdkHost::ShuffleExits() {
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: shuffle exits skipped: no device");
    return;
  }
  try {
    device_->shuffleExits();
    LogInfo("sdkhost: fault injection: shuffle exits (whole window)");
  } catch (const std::exception& e) {
    LogWarn("sdkhost: shuffle exits failed: {}", e.what());
  }
}

bool SdkHost::StartProbeSuite(const std::optional<urnet::ProbeSuiteConfig>& config) {
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: start probe suite skipped: no device");
    return false;
  }
  try {
    // A nullopt config means "use the SDK's default", and the SDK has a getter
    // for exactly that. Passing a default-CONSTRUCTED ProbeSuiteConfig instead
    // would be a suite with Concurrency 0 and TimeoutMillis 0 — the same class
    // of mistake as writing a zeroed ReliabilitySettings, which shipped once.
    auto effective = config ? config : urnet::getDefaultProbeSuiteConfig();
    const bool started = device_->startProbeSuite(effective);
    if (effective)
      LogInfo("sdkhost: probe suite start: {} (concurrency {}, timeout {}ms, dns {}, http {}, "
              "download {})",
              started ? "started" : "declined by sdk", effective->Concurrency,
              effective->TimeoutMillis, effective->IncludeDns, effective->IncludeHttp,
              effective->IncludeDownload);
    else
      LogInfo("sdkhost: probe suite start: {} (no config available)",
              started ? "started" : "declined by sdk");
    return started;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: start probe suite failed: {}", e.what());
    return false;
  }
}

void SdkHost::StopProbeSuite() {
  std::scoped_lock lock(mutex_);
  if (!device_) {
    LogWarn("sdkhost: stop probe suite skipped: no device");
    return;
  }
  try {
    device_->stopProbeSuite();
    LogInfo("sdkhost: probe suite stop");
  } catch (const std::exception& e) {
    LogWarn("sdkhost: stop probe suite failed: {}", e.what());
  }
}

bool SdkHost::ProbeSuiteRunning() {
  std::scoped_lock lock(mutex_);
  if (!device_) return false;
  try {
    return device_->probeSuiteRunning();
  } catch (const std::exception& e) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true))
      LogWarn("sdkhost: probeSuiteRunning failed (logged once): {}", e.what());
    return false;
  }
}

std::vector<urnet::ProbeResult> SdkHost::GetProbeResults() {
  std::scoped_lock lock(mutex_);
  if (!device_) return {};
  static std::atomic<bool> logged{false};
  if (auto results =
          ReadSdkList(logged, "getProbeResults", [&] { return device_->getProbeResults(); }))
    return std::move(*results);
  return {};
}

// ---- location/provider chooser --------------------------------------------
// The bucketed location feed + the connected, provide-enabled peers pinned atop
// the chooser. The listeners fire on SDK callback threads and only marshal
// (never re-enter SdkHost), so pushing the initial snapshot under mutex_ here is
// safe.
//
// start() kicks the initial load (filterLocations("")) ON A GOROUTINE, so the
// seed read below ALWAYS comes back empty - measured against the shipped dll:
// getFilteredLocations() returns a NULL char* (-> std::nullopt) for ~1.2s, then
// the listener pushes LOCATIONS_LOADING with the document `null`, then
// LOCATIONS_LOADED with the buckets. NOTHING but the listener ever fills this
// pane. That is why every teardown of this feed MUST be paired with a re-open:
// a consumer that only reads the snapshot sees nothing, for good.
//
// The pairing is: ClosePresentationLocked() tears the feed down (window hidden
// OR DEACTIVATED - WindowPresentationShouldRun is `shown && activated`), and
// SetPresentationActive(true) + BootstrapSession put it back. Before that
// pairing existed, alt-tabbing away from the Network destination emptied the
// provider list permanently, because the only opener was a navigation change.
//
// ---- and the list does NOT need any of that ------------------------------
//
// Everything above is about the DEVICE feed, and the device feed is an
// OPTIMISATION, not the requirement. A provider list is not privileged
// information: GET /network/provider-locations answers 200 with no
// authorization, no device and no tunnel (measured: api.beta-test.net 1180
// bytes, api.bringyour.com 25939 bytes). Gating the pane on `device_` meant a
// user with no service running - the exact user who most wants to see what they
// could connect to - got one synthetic row and a sentence explaining that the
// list was unavailable. It was never unavailable.
//
// So `!device_` is no longer a reason to stop; it is a reason to use the OTHER
// source. api_ is built in Initialize() from the NetworkSpace and is alive from
// launch whether or not anything else is, and the sdk opens the same
// LocationsViewController on it (Api::openLocationsViewController), which
// delivers the same FilteredLocations document through the same listener, so
// the whole UI below is unchanged.
//
// WHICH SOURCE WINS: the device's view controller, always, whenever it exists.
// deviceFeedOpen_ is the gate, checked by the api path before every push.
void SdkHost::EnsureLocations() { locationsOpener_.Request(); }

void SdkHost::EnsureLocationsOnWorker() {
  try {
    std::scoped_lock lock(mutex_);
    EnsureLocationsLocked();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: opening the locations feeds failed: {}", e.what());
  }
}

void SdkHost::EnsureLocationsLocked() {
  // caller holds mutex_
  if (!presentationActive_) return;
  if (!device_) {
    // No session. Not "no list" - see the block above.
    EnsureApiLocationsLocked();
    return;
  }
  if (locationsVc_) {
    // The controller asks when the query moved or its last answer failed
    // (setQuery): the sdk schedules no retry, so each arming is one.
    locationsVc_->setQuery(WantedLocationQuery());
    return;
  }
  locationsVc_ = std::make_shared<urnet::LocationsViewController>(
      device_->openLocationsViewController());
  // Before the first request, so the very first listener push cannot be
  // preceded by a stray api push landing on top of it.
  deviceFeedOpen_.store(true, std::memory_order_release);
  // Each push carries the controller's snapshot as it is then: the rows that
  // show and the notice over them. A weak handle, as the push can run on an
  // sdk thread while the presentation closes under mutex_.
  presentationSubs_.push_back(locationsVc_->addFilteredLocationsListener(
      [this, controller = std::weak_ptr<urnet::LocationsViewController>(locationsVc_)](
          std::optional<urnet::FilteredLocations>, std::string) {
        if (auto vc = controller.lock()) PublishLocationsSnapshot(*vc);
      }));
  // The held query, asked at once: its LOADING push is the chooser's seed.
  locationsVc_->setQuery(WantedLocationQuery());
  // PeerViewController: connected AND provide-enabled peers only (SDK filters).
  peerVc_ = device_->openPeerViewController();
  presentationSubs_.push_back(peerVc_->addPeersListener(
      // by its handle, which answers nothing once a teardown has released it
      [this, peerVc = peerVc_->handle()](std::optional<urnet::NetworkPeerList> peers) {
        peersListOff_.store(urnet_peer_view_controller_get_list_off(peerVc));
        if (onPeersObserver_) onPeersObserver_(peers);
        if (onPeers_) onPeers_(std::move(peers));
      }));
  peerVc_->start();
  peersListOff_.store(peerVc_->getListOff());
  // seed the chooser's peers + the drawer's peer-count sub-label (the
  // listener only fires on later changes)
  if (onPeers_ || onPeersObserver_) {
    static std::atomic<bool> logged{false};
    auto seedPeers = ReadSdkList(logged, "getPeers (seed)", [&] { return peerVc_->getPeers(); });
    if (onPeersObserver_) onPeersObserver_(seedPeers);
    if (onPeers_) onPeers_(std::move(seedPeers));
  }
}

// ---- the no-device provider list ------------------------------------------
//
// The sdk's LocationsViewController, opened on the in-process Api
// (Api::openLocationsViewController): the same controller the device feed is,
// with no device. It trims the query, fences the requests, keeps its rows
// through a failed request and, while the stored profile has post-quantum
// encryption on, lists only the locations with post-quantum supply, so the list
// without a session is the list a session's connect can reach.
//
// It is deliberately NOT closed when the presentation closes: alt-tabbing away
// and back must not empty the pane. Each arming tells it the stored profile's
// post-quantum setting (a change asks again) and runs its filter when the query
// moved or its last answer failed: the sdk schedules no retry, so the arming is
// the retry.
void SdkHost::EnsureApiLocationsLocked() {
  // caller holds mutex_ (and must not hold apiLocationsMutex_)
  if (!api_) return;
  // the profile a connect would apply (the device takes the stored one)
  bool postQuantum = PerformanceSettingsFrom(std::nullopt).postQuantum;
  try {
    if (localState_) postQuantum = PerformanceSettingsFrom(localState_->getPerformanceProfile()).postQuantum;
  } catch (const std::exception& e) {
    LogWarn("sdkhost: get the stored performance profile failed: {}", e.what());
  }
  std::shared_ptr<urnet::LocationsViewController> controller;
  bool opened = false;
  {
    std::scoped_lock lock(apiLocationsMutex_);
    if (!apiLocationsVc_) {
      apiLocationsVc_ =
          std::make_shared<urnet::LocationsViewController>(api_->openLocationsViewController());
      opened = true;
    }
    controller = apiLocationsVc_;
  }
  // The sdk calls below run without the leaf lock: setQuery pushes its
  // LOADING through the listener on this thread.
  controller->setPostQuantumEncryption(postQuantum);
  if (opened) {
    // Before the first request, so its LOADING reaches the handlers.
    auto sub = controller->addFilteredLocationsListener(
        [this, weak = std::weak_ptr<urnet::LocationsViewController>(controller)](
            std::optional<urnet::FilteredLocations>, std::string) {
          if (deviceFeedOpen_.load(std::memory_order_acquire)) return;
          if (auto vc = weak.lock()) PublishLocationsSnapshot(*vc);
        });
    std::scoped_lock lock(apiLocationsMutex_);
    apiLocationsSub_.emplace(std::move(sub));
  }
  // The controller asks when the query moved or its last answer failed.
  controller->setQuery(WantedLocationQuery());
  // Pushed, not assumed: a closing device feed pushed its consumers an empty
  // feed (ClearDrawer) and this controller's rows are the only thing that can
  // refill them.
  if (!deviceFeedOpen_.load(std::memory_order_acquire)) PublishLocationsSnapshot(*controller);
}

std::shared_ptr<urnet::LocationsViewController> SdkHost::ApiLocationsController() {
  std::scoped_lock lock(apiLocationsMutex_);
  return apiLocationsVc_;
}

void SdkHost::CloseApiLocationsLocked() {
  // caller holds mutex_
  std::shared_ptr<urnet::LocationsViewController> controller;
  std::optional<urnet::Sub> sub;
  {
    std::scoped_lock lock(apiLocationsMutex_);
    controller = std::move(apiLocationsVc_);
    sub = std::move(apiLocationsSub_);
    apiLocationsSub_.reset();
  }
  sub.reset();
  if (controller) controller->close();
}

void SdkHost::PublishLocationsSnapshot(const urnet::LocationsViewController& controller) {
  // LocationsSnapshot is struct-shaped, but its rows are a FilteredLocations
  // whose fields are `*List`s: guarded like every sibling getter.
  static std::atomic<bool> logged{false};
  auto snapshot = ReadSdkList(logged, "getSnapshot", [&] { return controller.getSnapshot(); });
  // Handlers are invoked with no leaf lock held: they marshal to the UI thread.
  if (onLocationsObserver_) onLocationsObserver_(snapshot);
  if (onLocations_) onLocations_(std::move(snapshot));
}

void SdkHost::SetLocationFilter(const std::string& query) {
  // Called per keystroke on the UI thread, and mutex_ is held through a whole
  // connect: record the query and let the worker run the latest one. The
  // controller trims it and asks only when it moved (setQuery).
  {
    std::scoped_lock lock(apiLocationsMutex_);
    apiLocationsQuery_ = query;
  }
  locationsOpener_.Request();
}

std::string SdkHost::WantedLocationQuery() {
  std::scoped_lock lock(apiLocationsMutex_);
  return apiLocationsQuery_;
}

std::optional<urnet::NetworkPeerList> SdkHost::ConnectedProvidePeers() {
  std::scoped_lock lock(mutex_);
  if (peerVc_) {
    static std::atomic<bool> logged{false};
    return ReadSdkList(logged, "getPeers", [&] { return peerVc_->getPeers(); });
  }
  return std::nullopt;
}

int64_t SdkHost::ConnectedPeerCount() {
  std::scoped_lock lock(mutex_);
  // ALL connected peers, whether or not they provide â€” the "You have {n}
  // other devices online" count (connecting still requires provide, which is
  // what ConnectedProvidePeers captures)
  if (peerVc_) return static_cast<int64_t>(peerVc_->getConnectedCount());
  return 0;
}

bool SdkHost::RemoteConnected() {
  std::scoped_lock lock(mutex_);
  if (device_) return device_->getRemoteConnected();
  return false;
}

std::optional<urnet::ConnectLocation> SdkHost::SelectedLocation() {
  std::scoped_lock lock(selectedLocationMutex_);
  return selectedLocation_;
}

void SdkHost::KeepSelectedLocation(std::optional<urnet::ConnectLocation> location) {
  std::scoped_lock lock(selectedLocationMutex_);
  selectedLocation_ = std::move(location);
}

// ---- exit location preferences ---------------------------------------------

std::vector<urnet::ConnectLocation> SdkHost::FavoriteLocations() {
  storedSettingsReader_.Request();
  std::scoped_lock lock(storedSettingsMutex_);
  return storedSettings_.favoriteLocations;
}

std::vector<urnet::ConnectLocation> SdkHost::ExcludedExitLocations() {
  storedSettingsReader_.Request();
  std::scoped_lock lock(storedSettingsMutex_);
  return storedSettings_.excludedExitLocations;
}

void SdkHost::SetFavoriteLocation(const urnet::ConnectLocation& location, bool favorite,
                                  std::function<void()> done) {
  // the sdk writes the favorites under its auth lock: on the file worker,
  // through the LocalState in use as this is asked
  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
  PostFileWork("change a favorite", [this, localState, location, favorite, done = std::move(done)] {
    try {
      if (localState) {
        if (favorite) {
          localState->addFavoriteLocation(location);
        } else {
          localState->removeFavoriteLocation(location);
        }
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: change a favorite failed: {}", e.what());
    }
    // what FavoriteLocations shows now
    ReadStoredSettings();
    if (done) done();
  });
}

void SdkHost::SetExcludedExitLocation(const urnet::ConnectLocation& location, bool excluded,
                                      std::function<void()> done) {
  // as SetFavoriteLocation
  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();
  PostFileWork("change an excluded exit location",
               [this, localState, location, excluded, done = std::move(done)] {
    bool changed = false;
    try {
      if (localState) {
        if (excluded) {
          localState->addExcludedExitLocation(location);
        } else {
          localState->removeExcludedExitLocation(location);
        }
        changed = true;
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: change an excluded exit location failed: {}", e.what());
    }
    // what ExcludedExitLocations shows now
    ReadStoredSettings();
    if (done) done();
    if (!changed) return;
    // a connection the change affects reconnects with the new list; the
    // controller's device calls run behind the session's lock, on writer_,
    // after the write (the file worker stops before writer_ does)
    PostWrite("excluded exit locations changed", [this] {
      std::scoped_lock lock(mutex_);
      try {
        if (connectVc_) connectVc_->excludedExitLocationsChanged();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: apply the excluded exit locations failed: {}", e.what());
      }
    });
  });
}

// ---- selection identity (shared: sheet, Network pane, row coalescer) -------
// Declared in SdkHost.h; the narrative is there. The bodies moved verbatim
// from LocationSheets.cpp's anonymous namespace.

bool SameId(std::optional<std::string> const& a, std::optional<std::string> const& b) {
  return a && b && !a->empty() && *a == *b;
}

bool IsBestAvailableSelected(std::optional<urnet::ConnectLocation> const& selected) {
  return !selected || (selected->connect_location_id &&
                       selected->connect_location_id->best_available.value_or(false));
}

bool IsLocationSelected(std::optional<urnet::ConnectLocation> const& selected,
                        urnet::ConnectLocation const& loc) {
  if (!selected || !selected->connect_location_id || !loc.connect_location_id) return false;
  const auto& a = *selected->connect_location_id;
  const auto& b = *loc.connect_location_id;
  return SameId(a.location_id, b.location_id) || SameId(a.client_id, b.client_id) ||
         SameId(a.location_group_id, b.location_group_id);
}

// ---- connect: bring the tunnel up, then pick providers ---------------------
//
// See the block on these three in SdkHost.h. Each records an intent and returns
// immediately; the session worker below does the work.

std::shared_ptr<urnet::ConnectStartGate> SdkHost::StartGate() const {
  std::scoped_lock lock(startGateMutex_);
  return startGate_;
}

void SdkHost::RenewStartGateLocked() {
  // requires mutex_ (networkSpace_). The space keeps one gate for its life, so
  // the same space gives the same gate back, and its latch outlives every
  // session's DeviceRemote.
  std::shared_ptr<urnet::ConnectStartGate> gate;
  if (networkSpace_) {
    try {
      gate = std::make_shared<urnet::ConnectStartGate>(networkSpace_->getConnectStartGate());
    } catch (const std::exception& e) {
      LogWarn("sdkhost: the sdk gave no start gate for this network space: {}", e.what());
    }
  }
  std::scoped_lock lock(startGateMutex_);
  startGate_ = std::move(gate);
}

bool SdkHost::AdmitStartConnect(const char* gesture, const char* what,
                                std::function<void()> again) {
  // the balance recovery's retry decided on a fresh balance already, and a
  // gesture the gate admitted after its balance read runs here: neither is a
  // new gesture, so the observer is not told either
  if (retryingRefusedConnect_) {
    TellStartWaitOutcome(/*admitted=*/true);
    return true;
  }
  const std::shared_ptr<urnet::ConnectStartGate> gate = StartGate();
  // no network space yet: nothing to gate
  if (!gate) {
    TellStartWaitOutcome(/*admitted=*/true);
    return true;
  }
  // The sdk answers at once, or reads a stale balance and answers on its own
  // thread, which runs on the UI thread for the start that waits. The token
  // is set below, on this thread, before the posted answer can run.
  auto token = std::make_shared<std::uint64_t>(0);
  std::string admission;
  try {
    admission = gate->admitConnect(gesture, [this, token](std::string answer) {
      if (!startConnectPost_) return;
      startConnectPost_([this, token, answer] { StartGateAnswered(*token, answer); });
    });
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the start gate did not answer '{}' ({}); admitting", what, e.what());
    admission = urnet::ConnectAdmissionAdmitted;
  }
  if (admission == urnet::ConnectAdmissionWaiting) {
    LogInfo("sdkhost: '{}' waits for a fresh balance", what);
    // held while it waits, before the wait is shown
    HoldForStartWait(what);
    *token = WaitForGate(what, std::move(again));
    return false;
  }
  if (admission == urnet::ConnectAdmissionBlocked) {
    BlockedByBalance(what, std::move(again));
    return false;
  }
  // a start that waited keeps its connecting state into the connect
  TellStartWaitOutcome(/*admitted=*/true);
  if (connectAdmitted_) connectAdmitted_();
  return true;
}

std::uint64_t SdkHost::WaitForGate(const char* what, std::function<void()> again) {
  // One wait at a time: a repeated tap's older wait, and one a disconnect or a
  // sign-out ended, must not connect (the sdk ends it too).
  const std::uint64_t token = startWait_.Begin();
  startWaitAgain_ = std::move(again);
  startWaitWhat_ = what;
  if (onStartWait_) onStartWait_(StartWaitChange::Waiting);
  return token;
}

void SdkHost::StartGateAnswered(std::uint64_t token, const std::string& admission) {
  if (!startWait_.Settle(token)) {
    LogInfo("sdkhost: a start that waited for its balance was replaced or cancelled");
    return;
  }
  std::function<void()> again = std::move(startWaitAgain_);
  startWaitAgain_ = nullptr;
  if (admission == urnet::ConnectAdmissionAdmitted) {
    LogInfo("sdkhost: '{}' admitted after its balance read", startWaitWhat_);
    // its start takes the hold over (StartLocked); one that never sends
    // start_tunnel leaves it to the service's expiry
    startWaitHeld_ = false;
    if (connectAdmitted_) connectAdmitted_();
    // past the gate, which has answered it; its entry point tells the views
    RetryRefusedConnect(again);
    // the gesture returned before the gate (a no-op re-click)
    StartWaitChange change = StartWaitChange::Ended;
    if (startWait_.TakeUnanswered(change) && onStartWait_) onStartWait_(change);
    return;
  }
  if (admission == urnet::ConnectAdmissionBlocked) {
    BlockedByBalance(startWaitWhat_, std::move(again));
    return;
  }
  // ended unanswered: back to the reported status, and the traffic as it was
  ReleaseStartWaitHold("the start's wait ended unanswered");
  TellStartWaitOutcome(/*admitted=*/false);
}

void SdkHost::BlockedByBalance(const char* what, std::function<void()> again) {
  LogInfo("sdkhost: '{}' blocked: out of balance, showing the upgrade path", what);
  // a start that waited gives its hold back: the machine as it was before
  // Connect, nothing new armed (this is not the user's Disconnect)
  ReleaseStartWaitHold("refused by the balance gate");
  // a start that waited goes back to the reported status before the upgrade
  // path opens
  TellStartWaitOutcome(/*admitted=*/false);
  // the refused gesture goes along: it waits on the balance to run again
  if (startConnectUpgrade_) startConnectUpgrade_(std::move(again));
}

void SdkHost::HoldForStartWait(const char* what) {
  startWaitHeld_ = true;
  PostWrite("hold the waiting connect", [this, what] {
    if (!service_.IsConnected()) return;
    if (!service_.HoldStart())
      LogWarn("sdkhost: the service did not hold '{}' while it waits for its balance; "
              "its traffic goes the ordinary way until the start captures it",
              what);
  });
}

void SdkHost::ReleaseStartWaitHold(const char* why) {
  if (!startWaitHeld_) return;
  startWaitHeld_ = false;
  PostWrite("release the waiting connect's hold", [this, why] {
    if (!service_.IsConnected()) return;
    if (!service_.ReleaseStartHold())
      LogWarn("sdkhost: the service did not give back the waiting connect's hold ({}); "
              "it gives it back by itself shortly",
              why);
  });
}

void SdkHost::TellStartWaitOutcome(bool admitted) {
  StartWaitChange change = StartWaitChange::Ended;
  if (startWait_.TakeOutcome(admitted, change) && onStartWait_) onStartWait_(change);
}

void SdkHost::CancelStartWait(const char* why) {
  // the sdk's read goes on for the balance, and starts nothing
  if (const std::shared_ptr<urnet::ConnectStartGate> gate = StartGate()) {
    try {
      gate->cancelStartWait();
    } catch (const std::exception& e) {
      LogWarn("sdkhost: the start gate could not end the wait: {}", e.what());
    }
  }
  // the disconnect or the sign-out that ended the wait ends its hold in the
  // service by its own rule
  startWaitHeld_ = false;
  // an answer already posted is stopped by the wait's token (Settle)
  if (!startWait_.Cancel()) return;
  LogInfo("sdkhost: the start waiting for its balance is cancelled ({})", why);
  if (onStartWait_) onStartWait_(StartWaitChange::Ended);
}

void SdkHost::RetryRefusedConnect(const std::function<void()>& connect) {
  if (!connect) return;
  retryingRefusedConnect_ = true;
  connect();
  retryingRefusedConnect_ = false;
}

void SdkHost::ConnectBestAvailable() {
  if (!AdmitStartConnect(urnet::ConnectGestureTray, "connect (best available)",
                         [this] { ConnectBestAvailable(); })) {
    return;
  }
  SessionRequest r;
  r.kind = ConnectKind::BestAvailable;
  r.reason = "connect (best available)";
  RequestSession(std::move(r));
}

void SdkHost::ConnectSelected() {
  if (!AdmitStartConnect(urnet::ConnectGestureConnectButton, "connect (selection)",
                         [this] { ConnectSelected(); })) {
    return;
  }
  SessionRequest r;
  r.kind = HasSession() ? ConnectKind::Selected : ConnectKind::BestAvailable;
  r.reason = "connect (selection)";
  RequestSession(std::move(r));
}

void SdkHost::Connect(const std::string& connectLocationJson) {
  if (!AdmitStartConnect(urnet::ConnectGestureLocation, "connect (location)",
                         [this, connectLocationJson] { Connect(connectLocationJson); })) {
    return;
  }
  SessionRequest r;
  try {
    r.location =
        nlohmann::json::parse(connectLocationJson).get<urnet::ConnectLocation>();
  } catch (const std::exception& e) {
    // A press that cannot even name a destination is not a session problem, and
    // must not start one. Reported rather than swallowed: the button has already
    // flipped to "Connecting" by the time this runs.
    LogWarn("sdkhost: connect parse failed: {}", e.what());
    std::scoped_lock lock(mutex_);
    PublishSessionFailure("that provider location could not be read");
    // read on the publish worker: this is the caller's thread, the UI's
    RepublishStats();
    return;
  }
  r.kind = ConnectKind::Location;
  r.reason = "connect (location)";
  RequestSession(std::move(r));
}

// Connect to an SDK-supplied ConnectLocation as-is (the chooser already holds
// the typed struct; skip the json round-trip). connect() takes an optional.
void SdkHost::Connect(const urnet::ConnectLocation& location) {
  if (!AdmitStartConnect(urnet::ConnectGestureLocation, "connect (location)",
                         [this, location] { Connect(location); })) {
    return;
  }
  SessionRequest r;
  r.kind = ConnectKind::Location;
  r.location = location;
  r.reason = "connect (location)";
  RequestSession(std::move(r));
}

// ---- row clicks: the same connects, coalesced ------------------------------
// The rules and the reason are on the declarations in SdkHost.h. In short: a
// row click's intent settles for kRowClickSettle before the worker acts, a
// later click replaces it, re-clicking the current target is a no-op, and any
// immediate request (Disconnect, the connect button, the tray) supersedes a
// settling intent through the ordinary last-request-wins slot.

namespace {
// ~1.2s: long enough to absorb a scroll-and-click hunt through the location
// list, short enough that a single deliberate click still feels acted on. The
// SDK charges 100ms-1s of shared dial budget per provider dial and refunds
// nothing on cancellation, so every click this absorbs is up to ~10s of
// staircase debt (one window's worth of dials) that never gets incurred.
constexpr auto kRowClickSettle = std::chrono::milliseconds(1200);
}  // namespace

bool SdkHost::RowClickIsCurrent(
    const std::function<bool(const std::optional<urnet::ConnectLocation>&)>& matches) {
  // No session, or no presentation-scoped controller: nothing can be current.
  // (Lock-free by design — see the declaration. The same unguarded connectVc_
  // read ReadStats has always done from these threads.)
  if (!connectVc_) return false;
  // Active means the SDK is driving at the selection NOW. A re-click during
  // CONNECTING must coalesce away just like one during CONNECTED — the whole
  // point is not to restart a window build that is already in progress — but
  // after a Disconnect the selection survives as a preference, and clicking it
  // then is a genuine "connect me again".
  const std::string status = connectVc_->getConnectionStatus();
  const bool active =
      status == "CONNECTED" || status == "CONNECTING" || status == "DESTINATION_SET";
  if (!active) return false;
  return matches(connectVc_->getSelectedLocation());
}

void SdkHost::CancelPendingRowConnect(const char* why) {
  std::scoped_lock lock(pendingMutex_);
  if (pendingRequested_ && pending_.coalesced) {
    LogInfo("sdkhost: pending '{}' cancelled ({})", pending_.reason, why);
    pending_ = SessionRequest{};
    pendingRequested_ = false;
    // A worker may be sleeping toward the cancelled intent's deadline; wake it
    // so it sees the empty slot and exits instead of oversleeping.
    pendingCv_.notify_all();
  }
}

void SdkHost::ConnectFromRow(const urnet::ConnectLocation& location) {
  // Current means the same location reached the same way: a device picked from
  // the peer list before peer rows set network_peer is still a public exit, and
  // tapping it again reconnects it as a network peer (PeerLocation.h).
  if (RowClickIsCurrent(
          [&](const std::optional<urnet::ConnectLocation>& sel) {
            return IsLocationSelected(sel, location) && SameNetworkPeer(sel, location);
          })) {
    // Already there. The only work left is un-queuing a newer intent, so a
    // "click B, regret it, click A again" round trip ends with zero rebuilds.
    CancelPendingRowConnect("re-selected the current location");
    return;
  }
  if (!AdmitStartConnect(urnet::ConnectGestureLocation, "connect (row click)",
                         [this, location] { ConnectFromRow(location); })) {
    return;
  }
  SessionRequest r;
  r.kind = ConnectKind::Location;
  r.location = location;
  r.reason = "connect (row click)";
  r.coalesced = true;
  r.notBefore = std::chrono::steady_clock::now() + kRowClickSettle;
  RequestSession(std::move(r));
}

void SdkHost::ConnectBestAvailableFromRow() {
  if (RowClickIsCurrent([](const std::optional<urnet::ConnectLocation>& sel) {
        return IsBestAvailableSelected(sel);
      })) {
    CancelPendingRowConnect("re-selected best available");
    return;
  }
  if (!AdmitStartConnect(urnet::ConnectGestureLocation, "connect (row click, best available)",
                         [this] { ConnectBestAvailableFromRow(); })) {
    return;
  }
  SessionRequest r;
  r.kind = ConnectKind::BestAvailable;
  r.reason = "connect (row click, best available)";
  r.coalesced = true;
  r.notBefore = std::chrono::steady_clock::now() + kRowClickSettle;
  RequestSession(std::move(r));
}

void SdkHost::EnsureSession(const char* reason, bool automaticRecovery) {
  SessionRequest r;
  r.kind = ConnectKind::None;
  r.reason = reason;
  r.automaticRecovery = automaticRecovery;
  RequestSession(std::move(r));
}

bool SdkHost::UserConnectedTunnelLocked() const {
  return !userDisconnected_.load() && sessionMode_.load() == proto::StartMode::Tunnel &&
         proto::IsSessionLive(lastServiceState_.load());
}

void SdkHost::ReconnectHeldSession(const char* reason) {
  // The user's last word was Disconnect: their stop lifts the floor, and
  // nothing comes back.
  if (userDisconnected_.load()) {
    LogInfo("sdkhost: '{}' not run: the user disconnected", reason);
    return;
  }
  std::optional<urnet::ConnectLocation> location;
  {
    std::scoped_lock lock(selectedLocationMutex_);
    location = lastConnectLocation_;
  }
  SessionRequest r;
  if (location && !IsBestAvailableSelected(location)) {
    r.kind = ConnectKind::Location;
    r.location = std::move(location);
  } else {
    r.kind = ConnectKind::BestAvailable;
  }
  r.reason = reason;
  r.automaticRecovery = true;
  const std::size_t attempt = heldReconnectAttempt_.fetch_add(1);
  const auto delay = recovery::ServiceRetryDelay(attempt);
  r.notBefore = std::chrono::steady_clock::now() + delay;
  LogInfo("sdkhost: '{}': the service holds this machine's traffic; reconnecting in "
          "{}s (attempt {})",
          reason, static_cast<long long>(delay.count()), attempt + 1);
  RequestSession(std::move(r));
}

// ---- the session worker ----------------------------------------------------

void SdkHost::RequestSession(SessionRequest request) {
  // The gesture the slot records, told to the views below, outside the lock.
  const taphold::Kind tapKind = request.kind == ConnectKind::Disconnect
                                    ? taphold::Kind::Disconnect
                                    : taphold::Kind::Connect;
  std::uint64_t recordedGesture = 0;
  [&] {
    // ONLY pendingMutex_ HERE. This runs on the UI thread (a Connect press) and
    // mutex_ is held by the worker across a whole BootstrapSession — service
    // connect, hello, start_tunnel, up to the 30 s pipe timeout. A press that
    // waited on that is a frozen window, which is the failure this app has
    // already paid for twice (see IsLoggedIn's comment).
    std::scoped_lock lock(pendingMutex_);
    // The tray's Quit closed the slot (Quit). What it stopped in the service
    // must not be started again by a request that lands after it: the failsafe
    // edge, a pipe drop's recovery, a setting saved on the way out.
    if (quitting_.load()) {
      LogInfo("sdkhost: '{}' dropped: the app is quitting", request.reason);
      return;
    }
    // Signing out or signed out: no connect of that account reaches the sdk
    // (SignOutConnectFence.h). The next sign-in sets the flag again.
    if (!signoutfence::Admits(FenceWorkOf(request.kind),
                              loggedIn_.load(std::memory_order_acquire))) {
      LogInfo("sdkhost: '{}' dropped: signed out", request.reason);
      return;
    }
    // LAST REQUEST WINS. Two presses in a row, or a press while a bootstrap is
    // running, must not queue two start_tunnels — they must land on one session
    // and the destination the user chose most recently.
    //
    // ONE exception, born with the row-click settle window: a bare "make sure a
    // session exists" (kind None — the resume path, a network-server change, the
    // service watchdog) must not REPLACE a pending connect. Every connect
    // creates the session it needs, so the ensure is already implied by what is
    // sitting in the slot, and replacing would throw the user's destination
    // choice away for a request that wanted strictly less. Before the settle
    // window this race was microseconds wide; at 1.2s of deliberate delay it
    // would be a click the watchdog eats.
    //
    // A provider reconcile (kind Provider) wants less still, and is covered by
    // any pending request: every pass that leaves no session ends with the same
    // reconcile, and a pass that builds one hands providing to its device. It
    // never covers anything itself — an ensure replaces it.
    const bool covered =
        pendingRequested_ &&
        ((request.kind == ConnectKind::None && pending_.kind != ConnectKind::None &&
          pending_.kind != ConnectKind::Provider) ||
         (request.kind == ConnectKind::Provider && pending_.kind != ConnectKind::Provider));
    if (covered) {
      LogInfo("sdkhost: '{}' is covered by the pending '{}'", request.reason,
              pending_.reason);
    } else {
      // A tap holds its state until the pass that runs it, or a newer one, has
      // published (TapHold.h); the request it replaces goes with it.
      if (IsGesture(request.kind)) recordedGesture = request.gesture = ++gestureIssued_;
      pending_ = std::move(request);
    }
    pendingRequested_ = true;
    // Wake a worker that is sleeping out a settle deadline: the replacement may
    // be IMMEDIATE (a Disconnect, an explicit connect) and must not wait behind
    // the deadline of the row click it just superseded.
    pendingCv_.notify_all();
    // sessionWorkerAlive_ is read and written ONLY under this lock, by both the
    // producer here and the worker as it exits, so a request that arrives while
    // the worker is finishing cannot fall between them.
    if (sessionWorkerAlive_) {
      if (!covered) {
        LogInfo("sdkhost: '{}' folded into the session start already in flight",
                pending_.reason);
      }
      return;
    }
    sessionWorkerAlive_ = true;
    std::thread([this] { SessionWorkerLoop(); }).detach();
  }();
  if (recordedGesture != 0 && onGesture_) onGesture_(recordedGesture, tapKind);
}

void SdkHost::SessionWorkerLoop() {
  for (;;) {
    SessionRequest req;
    {
      std::unique_lock<std::mutex> lock(pendingMutex_);
      // The row-click settle: a coalesced request is not consumed before its
      // deadline. Loop rather than a single wait — a replacement can land with
      // a LATER deadline (the next click of a burst) or an earlier one (an
      // immediate Disconnect), and a cancel can empty the slot entirely, so
      // every wakeup re-reads the slot from scratch. Immediate requests carry
      // an epoch deadline and fall straight through.
      while (pendingRequested_ &&
             std::chrono::steady_clock::now() < pending_.notBefore) {
        pendingCv_.wait_until(lock, pending_.notBefore);
      }
      if (!pendingRequested_) {
        sessionWorkerAlive_ = false;
        // an ending waits for this (SettleCommandsForExit)
        pendingCv_.notify_all();
        return;
      }
      req = std::move(pending_);
      pending_ = SessionRequest{};
      pendingRequested_ = false;
      // the tap it carries stays held until this pass has published (TapHold.h)
      gestureInFlight_ = req.gesture;
    }

    // Not a session request: keep the provider-only device in step and nothing
    // else — no gesture, no bootstrap, no attach (ReconcileProviderLocked).
    if (req.kind == ConnectKind::Provider) {
      {
        std::scoped_lock lock(mutex_);
        // An owed sign-out first, in every pass (SignOut.h).
        SettleSignOutLocked(req.reason);
        ReconcileProviderLocked(req.reason);
      }
      PublishStats();
      continue;
    }

    bool ok = false;
    {
      std::scoped_lock lock(mutex_);
      // An owed sign-out first, before the pass reads or changes anything: the
      // bootstrap and the reconcile below start nothing while it is owed.
      SettleSignOutLocked(req.reason);
      // "Is there a session" is device_ AND a live control channel, not device_
      // alone. A DeviceRemote whose service process has exited still exists and
      // still answers its cached getters — connecting into one is the "hero
      // stays green over a tunnel that is gone" failure, from the other side.
      // Drop it and build a real one.
      //
      // Kept ahead of the decision below rather than folded into it: with the
      // pipe gone there is nothing left to stop (the adapter and the dynamic
      // WFP session died with the process that held them), so this is the one
      // teardown that must NOT try to send a stop_tunnel down a dead channel.
      if (device_ && !service_.IsConnected()) {
        LogWarn("sdkhost: the session's service is gone; tearing the dead "
                "DeviceRemote down before starting a new session ({})",
                req.reason);
        try {
          TeardownSessionLocked();
        } catch (const std::exception& e) {
          LogWarn("sdkhost: teardown of the dead session failed: {}", e.what());
        }
      }

      // ---- WHAT THIS GESTURE ACTUALLY HAS TO DO ------------------------------
      //
      // This block used to be `if (device_) { ok = true; }` — a pointer standing
      // in for "there is a tunnel". It is not one: the tray escape hatch and any
      // service-side stop destroy the service's DeviceLocal and its mTLS
      // listener while leaving this side's DeviceRemote perfectly constructed,
      // so Connect re-issued connectBestAvailable() into a listener that no
      // longer existed and never sent start_tunnel. Ask the SERVICE instead —
      // once per gesture, one rpc — and let the pure table in
      // Common/ConnectAction.h say what follows. Every row of that table is
      // pinned by the service selftest.
      bool answered = false;
      const proto::TunnelStatus svc = CurrentServiceStatusLocked(answered);
      gesture::ServiceFacts facts;
      facts.pipeUp = service_.IsConnected();
      // FROM THE TRANSPORT, NEVER FROM A PAYLOAD FIELD. This was
      // `!svc.service_version.empty()`, and that field is urnet::version(),
      // which is EMPTY in this SDK build — the service's own startup line logs
      // `sdk=` with nothing after it. So `known` was false on every gesture,
      // every Connect took the unknown-fallback ("keep the session we have"),
      // and a Connect after a tray force-stop still never sent start_tunnel.
      // The fallback is a good fallback; it just must not be the normal path.
      facts.known = facts.pipeUp && answered;
      facts.state = svc.state;
      facts.mode = svc.mode;
      facts.routesInstalled = svc.routes_installed;
      facts.wfpState = svc.wfp_state;
      facts.stopReason = svc.stop_reason;
      facts.heldForReconnect = svc.held_for_reconnect;
      if (facts.known) AdoptServiceFacts(svc);

      gesture::AppFacts app;
      app.haveDevice = device_.has_value();
      // The PERSISTED preference, read locally — deliberately NOT
      // CurrentKillSwitch(), which prefers the DeviceRemote and would put an
      // rpc to a possibly-dead listener on the one path that must not block.
      // Decide never reads this field (the SERVICE owns the arming decision,
      // and the table pins that no arming intent lives on this side); it is
      // carried so a plan can be explained against the setting the user chose.
      try {
        if (localState_) app.killSwitch = !localState_->getRouteLocal();
      } catch (const std::exception&) {
        app.killSwitch = false;  // no state at all: the permissive default
      }
      app.wantsTunnel = requestedMode_ == proto::StartMode::Tunnel;
      // RECORDED BEFORE THE DECISION, from the gesture itself, because the
      // decision is what consumes it. A Connect of either shape IS the user
      // asking, so it clears the flag ahead of its own Decide; a Disconnect
      // (including the one the tray's escape hatch queues) sets it.
      // EnsureSession leaves it alone — "make sure a session exists" is the
      // resume path, a network-space change and the service-reconnect watchdog,
      // none of which is anybody asking for a tunnel.
      const gesture::Gesture g = GestureOf(req.kind);
      if (g == gesture::Gesture::Connect || g == gesture::Gesture::ConnectRow)
        userDisconnected_.store(false);
      else if (g == gesture::Gesture::Disconnect)
        userDisconnected_.store(true);
      app.userDisconnected = userDisconnected_.load();
      {
        // mutex_ -> healthMutex_, the order ConnectLocked already establishes.
        std::scoped_lock healthLock(healthMutex_);
        app.health = healthTracker_.Current();
      }

      const gesture::Plan plan = gesture::Decide(g, facts, app);
      LogInfo("sdkhost: '{}' -> {} (service: state={} routes={} wfp={}{}; app: "
              "device={})",
              req.reason, plan.why, proto::ToString(facts.state),
              facts.routesInstalled ? "yes" : "no", svc.wfp_state,
              facts.known ? "" : " — NOT READ, the service did not answer",
              app.haveDevice ? "yes" : "no");

      // PHASE 1, AND IT IS FIRST FOR THE REASON THE SERVICE'S OWN TEARDOWN IS
      // ORDERED THIS WAY. Giving the machine back — routes, dns, resolver
      // cache, firewall policy — is local, cheap and the only part the user
      // experiences as "my internet is back". Everything below it can block on
      // the SDK. This single call is the whole of the owner's bug A: the
      // service has had a correct two-phase stop all along and the app simply
      // never invoked it from Disconnect.
      if (plan.stopTunnel) {
        const proto::TunnelStatus stopped = service_.StopTunnel();
        AdoptServiceFacts(stopped);
        LogInfo("sdkhost: the service tunnel is stopped (state={} routes={} "
                "wfp={}) — this machine's routes, dns and firewall policy are "
                "back",
                proto::ToString(stopped.state),
                stopped.routes_installed ? "STILL INSTALLED" : "reverted",
                stopped.wfp_state);
      }
      // The SDK side, second. ConnectLocked is where #27's NoteNewAttempt lives,
      // so a deliberate disconnect still ends the health attempt exactly as it
      // always did.
      if (plan.sdkDisconnect && device_) {
        SessionRequest stop;
        stop.kind = ConnectKind::Disconnect;
        stop.reason = req.reason;
        ConnectLocked(stop);
      }
      // stopTunnel=false: either we just sent the stop ourselves (above), or
      // this is a Connect dropping a stale DeviceRemote, where a deliberate stop
      // would drop the firewall policy to Off for the length of the bring-up
      // that follows — the exact gap a kill switch exists to cover.
      if (plan.tearDownDevice && device_) {
        try {
          TeardownSessionLocked(/*stopTunnel=*/false);
        } catch (const std::exception& e) {
          LogWarn("sdkhost: teardown of the stale session failed: {}", e.what());
        }
      }

      if (plan.startTunnel) {
        // D8: a bare "make sure a session exists" (resume, a network-server
        // change, the service watchdog) may only ATTACH to a session that is
        // already running — nobody gestured, so nobody gets a tunnel. The
        // decision table still routes EnsureSession into the bootstrap
        // (deliberately: the bootstrap is what dials the pipe, adopts the
        // service's facts and reports "service unreachable" — see the pinned
        // "CONNECT still runs the bootstrap with the pipe down" row), and the
        // bootstrap itself declines the cold start. The "starting a session"
        // line now lives at the ONE start_tunnel site inside it, so a start
        // that logs no reason cannot exist.
        const bool attachOnly = g == gesture::Gesture::EnsureSession;
        ok = BootstrapSession(req.reason, attachOnly);
      } else {
        ok = device_.has_value();
      }

      const bool connecting = req.kind == ConnectKind::BestAvailable ||
                              req.kind == ConnectKind::Location ||
                              req.kind == ConnectKind::Selected;
      if (ok) {
        serviceRecoveryNeeded_.store(false, std::memory_order_release);
        watchdogCv_.notify_all();
        // A sign-out that began after this pass took its request: the pass
        // still ends what it built, but connects nothing for the account.
        if (plan.sdkConnect && req.kind != ConnectKind::None &&
            signoutfence::Admits(FenceWorkOf(req.kind),
                                 loggedIn_.load(std::memory_order_acquire))) {
          ConnectLocked(req);
        }
        // An rpc-only session is live and driveable and carries NOTHING. On a
        // Connect press that is the answer to "why did pressing this change
        // nothing", so re-raise the standing notice rather than let the press
        // land in silence. PublishModeNotice wants mutex_, which we hold.
        if (connecting && sessionMode_.load() == proto::StartMode::RpcOnly) {
          PublishModeNotice();
        }
      } else if (!plan.startTunnel) {
        // Nothing was attempted and nothing failed — a disconnect that found
        // nothing to disconnect from, which is a legitimate outcome, not an
        // error. Fall through to the stats push, which is what puts the button
        // back to its idle label.
      } else if (bootstrapDeclined_) {
        serviceRecoveryNeeded_.store(false, std::memory_order_release);
        watchdogCv_.notify_all();
        // D8: the attach-only bootstrap found nothing to reattach to and, by
        // the click-only rule, started nothing. NOT a failure and NOT a
        // notice: the machine is exactly as the user left it, the app renders
        // Disconnected honestly (the stats push below), and the next Connect
        // press is what changes it. The bootstrap already logged the decline
        // with its reason.
      } else {
        // EVERY failing path says why, on the channel built for it. Under the
        // lock: PublishSessionFailure writes sessionFailure_, which mutex_
        // guards, and the handlers it invokes only marshal (see the threading
        // note on SetModeNoticeHandler).
        const std::string why = bootstrapError_;
        if (req.automaticRecovery) {
          LogWarn("sdkhost: quiet automatic recovery attempt failed: {}",
                  why.empty() ? "unknown" : why);
        } else {
          LogError("sdkhost: '{}' could not start a session: {}", req.reason,
                   why.empty() ? "unknown" : why);
          PublishSessionFailure(why);
        }
        // ...and start watching, if the reason was that there is no service to
        // talk to. THE WATCHDOG CANNOT ONLY ARM ON A DROP: the commonest way
        // into this state is a launch that found no service at all, which is
        // never a "drop" because there was never a connection. That is the
        // state this machine boots into every time (the service is started by
        // hand), and without this the app would sit signed-in and sessionless
        // until something asked it again.
        //
        // A missing pipe and a listening-but-incompatible pipe are both
        // recoverable during an installer swap. The watchdog is quiet and
        // exponentially backed off, so keeping it alive cannot spam the user.
        if (bootstrapServiceRetryable_) {
          ScheduleServiceRetry();
        } else {
          serviceRecoveryNeeded_.store(false, std::memory_order_release);
          watchdogCv_.notify_all();
        }
      }

      // Keep providing while disconnected. A pass that leaves no session — a
      // Disconnect (whose stop_tunnel took the provider down with the tunnel),
      // a launch, network-server change or service recovery that found nothing
      // to reattach to, a Connect that failed — hands providing to the
      // service's provider-only device, which installs nothing on this machine
      // (ReconcileProviderLocked). With a session, its own device provides.
      if (!device_) ReconcileProviderLocked(req.reason);
    }
    // The pass's gesture has settled, so the read below, which begins after
    // this, carries what it left and ends the views' hold (TapHold.h).
    {
      std::scoped_lock lock(pendingMutex_);
      gestureInFlight_ = 0;
    }
    // OUTSIDE the lock. On failure this is what takes the connect button off
    // "Connecting": with no session there is no listener to push a correcting
    // status, so without it the hero says Connecting for the life of the window.
    // On success it seeds the first snapshot for a window that is not presenting
    // (SubscribeStats only runs when it is).
    PublishStats();
  }
}

// See the contract in the header. ONE rpc, and it is the only admissible answer
// to "is there a tunnel right now" — not device_, not sessionMode_, not the
// cached mirror the tray reads. It cannot lie, because every field of the reply
// is read off the object that OWNS the machine state, inside the process that
// holds it (TunnelController::Status).
proto::TunnelStatus SdkHost::CurrentServiceStatusLocked(bool& answered) {
  answered = false;
  if (!service_.IsConnected()) return {};
  const proto::TunnelStatus st = service_.GetState(&answered);
  if (!answered) {
    // ServiceClient::CallStatus swallows the throw and hands back a default
    // status, which reads as "nothing is running" — and acting on that would
    // tear a healthy tunnel down over one dropped reply. Say so; the decision
    // treats it as unknown and keeps whatever it has.
    //
    // Read off the TRANSPORT, not off a field of the reply: every payload
    // field has a legitimate default that is indistinguishable from silence.
    LogWarn("sdkhost: get_state did not answer ({}). Treating the service's "
            "state as UNKNOWN rather than as 'nothing is installed'.",
            st.error.empty() ? "no error reported" : st.error);
  }
  return st;
}

// ---- keep providing while disconnected --------------------------------------
//
// See the contract in the header and Common/ProvideLifecycle.h.

void SdkHost::RequestProviderReconcile(const char* reason) {
  SessionRequest r;
  r.kind = ConnectKind::Provider;
  r.reason = reason;
  RequestSession(std::move(r));
}

void SdkHost::ReconcileProviderLocked(const char* reason) {
  // caller holds mutex_
  //
  // A session's own device provides — the tunnel's, or an rpc-only one's — and
  // a DeviceRemote whose session the service no longer runs is the next
  // gesture's to drop (gesture::Decide), not this function's.
  if (device_ || !localState_) return;
  // Quitting: Quit stops the provider-only device next, under this same lock,
  // and a pass that was already running when it began must not start one first.
  if (quitting_.load()) return;
  std::string clientJwt;
  std::string instanceId;
  // Signed out, nothing provides: a provider an earlier run left for another
  // space's account is stopped like any mode that does not provide. Signed out
  // is loggedIn_, not only an empty stored jwt: a sign-out's local logout lands
  // asynchronously (Logout), and a pass in that gap must not start a provider
  // for the account that just left.
  const bool signedIn = loggedIn_.load(std::memory_order_acquire);
  std::string mode = "never";
  try {
    clientJwt = localState_->getByClientJwt();
    instanceId = localState_->getInstanceId();
    if (signedIn && !clientJwt.empty() && !instanceId.empty())
      mode = localState_->getProvideControlMode();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: provide: reading the stored provide mode failed: {}", e.what());
    return;
  }
  const provide::ControlMode controlMode = provide::ControlModeFrom(mode);
  // Nothing runs and nothing should: ask the service nothing.
  if (!provide::ProviderRuns(controlMode, /*connected=*/false) &&
      serviceProviderKnown_.load() && !serviceProviderRunning_.load()) {
    return;
  }
  // No service, no provider: it died with the process, and the watchdog's
  // recovery pass comes back through here.
  if (!service_.IsConnected()) return;
  bool answered = false;
  const proto::TunnelStatus st = CurrentServiceStatusLocked(answered);
  if (!answered) return;
  AdoptServiceFacts(st);
  const provide::DisconnectedStep step =
      provide::DisconnectedProviderStep(mode, proto::ProviderFactsFrom(st, answered));
  if (step == provide::DisconnectedStep::None) return;

  std::optional<proto::TunnelStatus> after;
  std::string error;
  if (step == provide::DisconnectedStep::Stop) {
    const bool stopped = service_.StopProvider(&after, &error);
    if (after) AdoptServiceFacts(*after);
    if (stopped) {
      LogInfo("sdkhost: provide: stopped the provider-only device ({}, mode {})", reason,
              provide::ToString(controlMode));
    } else {
      LogWarn("sdkhost: provide: stop_provider failed ({}): {}", reason,
              error.empty() ? "no detail" : error);
    }
    return;
  }

  // A sign-out the service has not done yet: its device identity may still be
  // the old account's, or the old account may still be providing on it. The
  // pass delivered what it could; the watchdog keeps trying (SignOut.h).
  if (signOut_.Owed()) {
    LogWarn("sdkhost: provide: not starting the provider-only device ({}): a sign-out "
            "is still owed to the service",
            reason);
    return;
  }
  // Start, with the whole request every time: the service keeps the device it
  // runs for an identical request and only applies the mode, and builds a new
  // one for a changed jwt, space or provider transport policy.
  proto::StartProvider request;
  request.by_jwt = clientJwt;
  request.instance_id = instanceId;
  request.device_description = DeviceDescription();
  request.device_spec = DeviceSpec();
  request.app_version = appVersion_;
  request.provide_mode = mode;
  // Applied by the service in place for a device it keeps, and before one it
  // builds.
  const netcountry::Reading networkCountry = CurrentNetworkCountry();
  request.network_country_code = networkCountry.code;
  request.network_country_source = networkCountry.source;
  try {
    request.network_space_json = networkSpace_->toJson();
    // The mirror BootstrapSession seeds a tunnel session's device from, sent
    // only when there is one, for the same reason.
    if (auto settings = localState_->getProviderTransportSettings()) {
      request.provider_transport_settings_json = nlohmann::json(*settings).dump();
    }
  } catch (const std::exception& e) {
    LogWarn("sdkhost: provide: building the provider request failed: {}", e.what());
    return;
  }
  const bool started = service_.StartProvider(request, &after, &error);
  if (after) AdoptServiceFacts(*after);
  // As after start_tunnel: the request's country may be older than one the
  // watch pushed while it was built.
  PushNetworkCountryIfMoved(networkCountry, "start_provider");
  if (started) {
    LogInfo("sdkhost: provide: providing without a tunnel ({}, mode {}, tier {})", reason,
            provide::ToString(controlMode), serviceProviderMode_.load());
  } else {
    LogWarn("sdkhost: provide: the service did not run the provider-only device ({}): {}",
            reason, error.empty() ? "no detail" : error);
  }
}

// ---- send feedback with logs ------------------------------------------------
//
// See the contract in the header, App/FeedbackLogUpload.h and Common/LogUpload.h.

namespace {

// The DeviceRemote's upload callback (urnet_upload_logs_cb): an sdk whose
// DeviceRemote reports the upload's result calls it, and it is logged.
void OnDeviceRemoteLogUploadResult(void*, const char* resultJson, const char* error) {
  if (error != nullptr) {
    LogWarn("sdkhost: log attach failed: {}", error);
    return;
  }
  if (resultJson == nullptr) return;
  try {
    const auto result = nlohmann::json::parse(resultJson).get<urnet::UploadLogsResult>();
    if (result.error) LogWarn("sdkhost: log attach failed: {}", result.error->message);
  } catch (const std::exception& e) {
    LogWarn("sdkhost: the log attach's answer did not parse: {}", e.what());
  }
}

// The old path's upload, through the c abi by the DeviceRemote's handle, so
// that it touches nothing of SdkHost: with a service that predates upload_logs
// it answers only after the device's zip, and FeedbackLogUpload leaves it
// running past the app's exit budget.
void UploadLogsThroughDeviceRemote(uint64_t deviceHandle, const std::string& feedbackId) {
  char* error = nullptr;
  if (urnet_device_upload_logs(deviceHandle, feedbackId.c_str(), &OnDeviceRemoteLogUploadResult,
                               nullptr, &error)) {
    return;
  }
  LogWarn("sdkhost: log attach failed: {}", error != nullptr ? error : "the device is gone");
  if (error != nullptr) urnet_free_string(error);
}

}  // namespace

void SdkHost::UploadFeedbackLogs(const std::string& feedbackId) {
  if (feedbackId.empty()) {
    LogWarn("sdkhost: log attach skipped (no feedback id)");
    return;
  }
  if (!feedbackLogUpload_ || !feedbackLogUpload_->Send(feedbackId)) {
    LogWarn("sdkhost: log attach skipped (a log upload request is still being sent)");
  }
}

logupload::ServiceAnswer SdkHost::AskServiceToUploadLogs(const std::string& feedbackId) {
  // The request start_provider sends, so a service with no device builds the
  // same one. Read under the lock; the pipe call is made without it.
  proto::UploadLogs request;
  request.feedback_id = feedbackId;
  bool haveRequest = false;
  {
    std::scoped_lock lock(mutex_);
    try {
      if (localState_ && networkSpace_) {
        request.by_jwt = localState_->getByClientJwt();
        request.instance_id = localState_->getInstanceId();
        request.device_description = DeviceDescription();
        request.device_spec = DeviceSpec();
        request.app_version = appVersion_;
        request.network_space_json = networkSpace_->toJson();
        haveRequest = true;
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: building the log upload request failed: {}", e.what());
    }
  }
  if (!haveRequest || !service_.IsConnected()) return logupload::ServiceAnswer::NotTaken;
  // This app's own log files ride in the service's zip, under app/: the
  // service opens them in the directory named here while acting as this app
  // (Common/AppLogFiles.h). Flushed first, so the lines written up to the
  // feedback are on disk when it does.
  try {
    urnet::flushGlog();
    request.app_log_dir = urnet::getLogDir();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: this app's log directory is left out of the log upload: {}", e.what());
  }
  std::string carrier;
  int64_t uploadId = 0;
  std::string error;
  const logupload::ServiceAnswer answer = service_.UploadLogs(request, &carrier, &uploadId, &error);
  switch (answer) {
    case logupload::ServiceAnswer::Accepted:
      // its outcome comes in the service's status (FollowServiceLogUpload)
      pendingLogUploadId_.store(uploadId);
      LogInfo("sdkhost: the service took the log upload ({} device)", carrier);
      break;
    case logupload::ServiceAnswer::Busy:
      LogInfo("sdkhost: the service is uploading its logs for an earlier feedback already");
      break;
    case logupload::ServiceAnswer::NotTaken:
      // "unknown request type" from a service that predates the verb
      LogWarn("sdkhost: the service did not upload its logs: {}",
              error.empty() ? "no detail" : error);
      break;
  }
  return answer;
}

std::function<void()> SdkHost::PrepareDeviceRemoteLogUpload(const std::string& feedbackId) {
  std::scoped_lock lock(mutex_);
  if (!device_.has_value()) {
    LogWarn("sdkhost: log attach skipped (the service did not take it and no device is bound)");
    return {};
  }
  const uint64_t deviceHandle = device_->handle();
  return [deviceHandle, feedbackId] { UploadLogsThroughDeviceRemote(deviceHandle, feedbackId); };
}

void SdkHost::FollowServiceLogUpload(const proto::TunnelStatus& st) {
  int64_t pendingUploadId = pendingLogUploadId_.load();
  const std::optional<logupload::FlightState> outcome = logupload::CompletionFor(
      pendingUploadId, st.log_upload_id, logupload::FlightStateFromString(st.log_upload_state));
  if (!outcome) return;
  // once: a later status that names the same outcome finds nothing pending
  if (!pendingLogUploadId_.compare_exchange_strong(pendingUploadId, 0)) return;
  if (*outcome == logupload::FlightState::Uploaded) {
    LogInfo("sdkhost: the service uploaded its logs ({} device)", st.log_upload_carrier);
  } else {
    LogWarn("sdkhost: the service's log upload ended {} ({} device)", st.log_upload_state,
            st.log_upload_carrier);
  }
}

void SdkHost::ConnectLocked(const SessionRequest& requested) {
  // caller holds mutex_
  //
  // The connect button's selection is read here, on the worker: the
  // presented controller's own selection, else the device's location
  // (ConnectSelected).
  SessionRequest request = requested;
  if (request.kind == ConnectKind::Selected) {
    std::optional<urnet::ConnectLocation> selected;
    try {
      if (connectVc_) {
        selected = connectVc_->getSelectedLocation();
      } else if (device_) {
        selected = device_->getConnectLocation();
      }
    } catch (const std::exception& e) {
      LogWarn("sdkhost: reading the selection for '{}' failed: {}", request.reason, e.what());
    }
    if (IsBestAvailableSelected(selected)) {
      request.kind = ConnectKind::BestAvailable;
    } else {
      request.kind = ConnectKind::Location;
      request.location = std::move(selected);
    }
  }
  //
  // #27: a DELIBERATE connect/disconnect starts a new health attempt. What
  // the controller showed for the previous target must not stand for the new
  // one while the window is hidden (see Tracker::NoteNewAttempt); the SDK's
  // controller starts its own degrade hold over for the same gesture, so a
  // chosen location change never renders as "Degraded". Here, at the single
  // point every connect surface funnels through (button, tray, coalesced row
  // clicks), not at the entry points, so a settling row intent that is
  // superseded never resets anything.
  {
    std::scoped_lock healthLock(healthMutex_);
    healthTracker_.NoteNewAttempt();
  }
  try {
    if (connectVc_) {
      if (request.kind == ConnectKind::Disconnect) {
        connectVc_->disconnect();
      } else if (request.kind == ConnectKind::BestAvailable) {
        connectVc_->connectBestAvailable();
      } else if (request.location) {
        connectVc_->connect(*request.location);
      }
      return;
    }
    if (!device_) return;
    // No presentation, so no long-lived controller: open one for the call. This
    // is the tray "Connect" path and the path a Connect press takes when the
    // session was built by this very worker with the window hidden.
    auto controller = device_->openConnectViewController();
    if (request.kind == ConnectKind::Disconnect) {
      controller.disconnect();
    } else if (request.kind == ConnectKind::BestAvailable) {
      controller.connectBestAvailable();
    } else if (request.location) {
      controller.connect(*request.location);
    }
    device_->closeConnectViewController(controller);
  } catch (const std::exception& e) {
    LogError("sdkhost: '{}' failed against a live session: {}", request.reason,
             e.what());
    // Only a CONNECT gets a notice. A failed disconnect leaves the user
    // connected, which every surface already says; "nothing is connected" over
    // it would be the opposite of true.
    if (request.kind != ConnectKind::Disconnect) {
      PublishSessionFailure("the connection request was refused by the SDK");
    }
  }
}

// ---- the service-reconnect watchdog ----------------------------------------

void SdkHost::ScheduleServiceRetry() {
  serviceRecoveryNeeded_.store(true, std::memory_order_release);
  {
    std::scoped_lock lock(watchdogMutex_);
    if (watchdogStop_) return;
    if (watchdogRunning_) {
      watchdogCv_.notify_all();  // already waiting; nothing more to do
      return;
    }
    watchdogRunning_ = true;
    // A previous watchdog that has already returned still leaves a joinable
    // thread object behind; joining it here (it is not running) is what keeps
    // the move-assign below from calling std::terminate. Same trap PipeClient's
    // Close() documents.
    if (watchdog_.joinable()) watchdog_.join();
    watchdog_ = std::thread([this] { ServiceWatchdogLoop(); });
  }
}

void SdkHost::ServiceWatchdogLoop() {
  LogInfo("sdkhost: watching for a recoverable URnetwork service/session");
  std::size_t attempt = 0;
  // Nothing to recover and no sign-out owed. An owed sign-out keeps the watch
  // whatever a pass decided about recovery: the service has to be told
  // (SignOut.h).
  const auto idle = [this] {
    return !serviceRecoveryNeeded_.load(std::memory_order_acquire) && !signOut_.Owed();
  };
  for (;;) {
    const auto delay = recovery::ServiceRetryDelay(attempt);
    {
      std::unique_lock<std::mutex> lock(watchdogMutex_);
      watchdogCv_.wait_for(lock, delay, [this, &idle] { return watchdogStop_ || idle(); });
      if (watchdogStop_ || idle()) {
        watchdogRunning_ = false;
        return;
      }
    }
    const bool signedIn = loggedIn_.load(std::memory_order_acquire);
    if (!signedIn && !signOut_.Owed()) {
      serviceRecoveryNeeded_.store(false, std::memory_order_release);
      break;
    }
    const bool pipeAvailable =
        service_.IsConnected() ||
        ::WaitNamedPipeW(ids::kControlPipeName, NMPWAIT_NOWAIT);
    if (!pipeAvailable) {
      ++attempt;
      continue;
    }
    LogInfo("sdkhost: automatic service recovery attempt {} (next backoff {}s)",
            attempt + 1, static_cast<long long>(delay.count()));
    // Only a signed-in client has a session to restore. A signed-out one gets
    // its session from the sign-in itself (RegisterNetworkClient), and is
    // here only for the sign-out it owes the service: a provider pass delivers
    // it first, and a signed-out reconcile can only stop a provider.
    if (signedIn) {
      EnsureSession("automatic service recovery", /*automaticRecovery=*/true);
    } else {
      RequestProviderReconcile("automatic service recovery, sign-out owed");
    }
    ++attempt;
  }
  std::scoped_lock lock(watchdogMutex_);
  watchdogRunning_ = false;
}

void SdkHost::StopServiceWatchdog() {
  {
    std::scoped_lock lock(watchdogMutex_);
    watchdogStop_ = true;
    serviceRecoveryNeeded_.store(false, std::memory_order_release);
  }
  watchdogCv_.notify_all();
  if (watchdog_.joinable()) watchdog_.join();
}

// ---- the rpc-sync watchdog -------------------------------------------------
//
// See the block comment on the members in SdkHost.h for why a bootstrap that
// "succeeded" proves nothing about whether the service will talk to us.

void SdkHost::ArmSyncWatchdogLocked(std::uint64_t generation, bool reattached) {
  // caller holds mutex_
  std::scoped_lock lock(syncMutex_);
  if (syncStop_) return;
  syncGeneration_ = generation;
  syncReattached_ = reattached;
  syncPendingSince_ = std::chrono::steady_clock::now();
  syncPendingWarned_ = false;
  syncPendingFailurePublished_ = false;
  // Inspect immediately. A permanent instance/certificate refusal may already
  // be present after setRpcServer; waiting five seconds adds no information.
  syncDeadline_ = std::chrono::steady_clock::now();
  if (syncRunning_) {
    // A check for an older session is still pending. Do NOT start a second
    // thread — wake the one that exists so it re-reads the new generation and
    // deadline. Its old generation is already stale, so it has nothing to say.
    syncCv_.notify_all();
    return;
  }
  syncRunning_ = true;
  // Joining here is safe ONLY because syncRunning_ is false, which the loop
  // clears as its last act under this same lock — so the thread is past every
  // line that could want mutex_, which THIS thread is holding. Reversing that
  // order would be a deadlock, not a race. (Same joinable-but-finished trap
  // ScheduleServiceRetry documents.)
  if (syncWatchdog_.joinable()) syncWatchdog_.join();
  syncWatchdog_ = std::thread([this] { SyncWatchdogLoop(); });
}

void SdkHost::SyncWatchdogLoop() {
  for (;;) {
    std::uint64_t generation = 0;
    bool reattached = false;
    {
      std::unique_lock<std::mutex> lock(syncMutex_);
      // Re-read the deadline on every wake: a re-arm can push it later, and a
      // shutdown can end the wait early. wait_until with a predicate would hide
      // the re-arm, which is the one thing this loop must notice.
      while (!syncStop_ && std::chrono::steady_clock::now() < syncDeadline_) {
        syncCv_.wait_until(lock, syncDeadline_);
      }
      if (syncStop_) {
        syncRunning_ = false;
        return;
      }
      generation = syncGeneration_;
      reattached = syncReattached_;
    }

    const RpcSyncState state = CheckSessionSync(generation, reattached);

    bool publishPendingFailure = false;
    {
      std::scoped_lock lock(syncMutex_);
      // A bootstrap that landed while the check was running re-armed us; go
      // round again rather than exit and leave that session unwatched.
      if (!syncStop_ && syncGeneration_ != generation) continue;
      if (syncStop_ || state == RpcSyncState::Stale ||
          state == RpcSyncState::Refused) {
        syncRunning_ = false;
        return;
      }

      const auto now = std::chrono::steady_clock::now();
      if (state == RpcSyncState::Healthy) {
        syncPendingSince_ = now;
        syncPendingWarned_ = false;
        syncPendingFailurePublished_ = false;
        syncDeadline_ = now + kSyncHealthyPoll;
      } else {
        if (!syncPendingWarned_ && now - syncPendingSince_ >= kSyncSettleDeadline) {
          syncPendingWarned_ = true;
          LogWarn("sdkhost: the device rpc has not synced within {}ms and the "
                  "service has refused nothing. The sdk is still retrying and "
                  "this watchdog will keep observing the session.",
                  static_cast<long long>(kSyncSettleDeadline.count()));
        }
        if (!syncPendingFailurePublished_ &&
            now - syncPendingSince_ >= kSyncFailureDeadline) {
          syncPendingFailurePublished_ = true;
          publishPendingFailure = true;
        }
        syncDeadline_ = now + kSyncPendingPoll;
      }
    }
    if (publishPendingFailure) PublishPendingSyncFailure(generation);
  }
}

void SdkHost::PublishPendingSyncFailure(std::uint64_t generation) {
  // Non-destructive by design. A pending sync has not been refused, and a
  // reattached tunnel may still be carrying traffic for the machine. Publish
  // the loss of app control, keep observing, and clear this standing notice as
  // soon as the same generation reaches the connected level.
  std::scoped_lock lock(mutex_);
  if (generation != sessionGeneration_ || !device_) return;
  try {
    if (device_->getRemoteConnected() || !device_->getSyncError().empty()) return;
  } catch (const std::exception&) {
    // An unreadable pending level is exactly the state the bounded notice is
    // meant to expose; the watchdog will keep retrying the observation.
  }
  syncPendingFailureGeneration_ = generation;
  sessionFailure_ =
      "The VPN service is running, but this app has not completed its secure "
      "control connection. The tunnel was left running while recovery "
      "continues; use the tray emergency stop if traffic is unavailable.";
  ModeNotice notice;
  notice.active = true;
  notice.kind = ModeNotice::Kind::SessionFailed;
  notice.message = sessionFailure_;
  DeliverModeNotice(notice);
}

SdkHost::RpcSyncState SdkHost::CheckSessionSync(std::uint64_t generation,
                                               bool reattached) {
  // Must not be called holding mutex_. The check and any resulting teardown are
  // serialized with bootstrap so a stale generation cannot affect a new one.
  std::scoped_lock lock(mutex_);
  if (generation != sessionGeneration_ || !device_) return RpcSyncState::Stale;

  std::string syncError;
  bool remoteConnected = false;
  try {
    // Error first: a permanent refusal is actionable even if a remote-change
    // edge was missed.
    syncError = device_->getSyncError();
    remoteConnected = device_->getRemoteConnected();
  } catch (const std::exception& e) {
    LogWarn("sdkhost: could not read the rpc sync state: {}", e.what());
    return RpcSyncState::Pending;
  }

  if (remoteConnected) {
    if (syncPendingFailureGeneration_ == generation) {
      syncPendingFailureGeneration_ = 0;
      sessionFailure_.clear();
      PublishModeNotice();
    }
    return RpcSyncState::Healthy;
  }
  if (syncError.empty()) return RpcSyncState::Pending;

  LogWarn("sdkhost: THE SERVICE REFUSED THIS SESSION'S DEVICE RPC — '{}'. "
          "The app will not keep presenting empty remote state as a working "
          "control session.",
          syncError);
  try {
    // A reattached tunnel may still be carrying traffic for other processes;
    // never destroy it merely because adoption failed. A fresh session belongs
    // to this process and is stopped because it cannot be controlled safely,
    // by this app, with the user still connected: the stop holds the floor,
    // kill switch on or off (owner rule, 2026-12-16), until the user presses
    // Connect again or Disconnect.
    TeardownSessionLocked(/*stopTunnel=*/!reattached, /*hold=*/!reattached);
  } catch (const std::exception& e) {
    LogError("sdkhost: teardown of the refused rpc session failed: {}", e.what());
  }
  PublishSessionFailure(
      reattached
          ? "The running tunnel rejected this app's saved control credentials. "
            "It was left running and was not restarted. Press Connect to replace "
            "it with a new session."
          : "The URnetwork service refused this app's control connection. The "
            "new tunnel was stopped; restart the service, then try again.");
  return RpcSyncState::Refused;
}

void SdkHost::StopSyncWatchdog() {
  {
    std::scoped_lock lock(syncMutex_);
    syncStop_ = true;
  }
  syncCv_.notify_all();
  if (syncWatchdog_.joinable()) syncWatchdog_.join();
}

// Through the SAME worker as Connect, and for the same reason: the button is one
// control with two labels, so if one half cannot block the UI thread neither can
// the other. It used to take mutex_ inline, which was harmless while nothing but
// launch ever held that lock for seconds — and stopped being harmless the moment
// a Connect press could start a bootstrap. A Disconnect that arrives mid-start
// is applied after it, which is also the right order.
//
// A Disconnect NEVER starts a session (see the worker): with no session there is
// nothing connected and nothing to do.
void SdkHost::Disconnect() {
  // the user's disconnect: a start waiting on its balance fetch never connects,
  // and a connect waiting on the balance is not run after it
  CancelStartWait("disconnect");
  if (onUserDisconnect_) onUserDisconnect_();
  SessionRequest r;
  r.kind = ConnectKind::Disconnect;
  r.reason = "disconnect";
  RequestSession(std::move(r));
}

// See the contract in the header. Deliberately NOT routed through the session
// worker: this is the escape hatch, and an escape hatch that queues behind a
// bootstrap holding mutex_ for up to the pipe timeout is not one. It talks to
// the service directly, and the service's Stop() is itself bounded.
proto::TunnelStatus SdkHost::StopServiceTunnel() {
  if (!service_.IsConnected()) {
    LogWarn("sdkhost: stop-tunnel asked for with no control channel to the "
            "service. Nothing here can revert a tunnel this process does not "
            "own — if routes are still installed, the service is gone and its "
            "death already took them (the adapter dies with the process).");
    return {};
  }
  LogInfo("sdkhost: stopping the SERVICE tunnel (routes, dns and the firewall "
          "policy all come back) — this is the escape hatch, not a connect "
          "controller disconnect");
  proto::TunnelStatus st = service_.StopTunnel();
  AdoptServiceFacts(st);
  // The SDK side follows, so the app does not sit rendering Connecting against
  // a tunnel that no longer exists. Queued rather than inline: the point above
  // was to avoid waiting on the session worker, not to avoid using it at all.
  //
  // AND IT IS WHAT DROPS THE DEVICE. The stop above destroyed the SERVICE's
  // DeviceLocal and its mTLS listener; this side's DeviceRemote survived it and
  // used to be left in place, so the next Connect drove a handle to something
  // that no longer existed and never sent start_tunnel — the hatch fixed the
  // machine and broke the app. The queued Disconnect now runs through the same
  // decision table as every other gesture, sees no session on the service side,
  // and tears the stale DeviceRemote down. Doing it here instead would mean
  // taking mutex_ on the one path that must never wait for it.
  Disconnect();
  return st;
}

void SdkHost::ClosePresentationLocked(bool sessionEnding) {
  presentationSubs_.clear();
  // The DNS editor's live lookups close with the block actions, on both exit
  // paths below; SubscribeDrawer reopens them while the editor still shows.
  CloseDnsLookupsLocked();
  // The Hotspot proxy sheet's controller the same way, before the session's
  // device goes (a teardown drops it after this); a sheet still showing at the
  // session's end is told there is no session.
  CloseProxyDevicesLocked(/*noSession=*/sessionEnding || !device_);
  // And the Advanced panel's controller, which the drawer opens again; the
  // page hears it gone with the session.
  CloseAdvancedSettingsLocked(/*tellPage=*/sessionEnding || !device_);
  // A hide keeps the selection for the window that comes back; the session's
  // end takes it with the session.
  if (sessionEnding || !device_) KeepSelectedLocation(std::nullopt);
  // Released here rather than beside each locationsVc_.reset() below, so the two
  // exit paths cannot disagree. Once it is clear the api path may write again.
  deviceFeedOpen_.store(false, std::memory_order_release);
  // the split rules controller's handle drops on both paths, after the close
  // below when the service is still there (D4)
  auto splitRulesVc = [this] {
    std::scoped_lock drawerLock(drawerMutex_);
    lastBlockActionsById_.clear();
    appSplitVc_.reset();
    return std::move(splitRulesVc_);
  };
  if (!device_) {
    splitRulesVc();
    // the stored rules' screen is the source again
    PublishSplitRules();
    connectVc_.reset();
    contractVc_.reset();
    contractDetailsVc_.reset();
    blockVc_.reset();
    splitEnforcement_.reset();
    locationsVc_.reset();
    peerVc_.reset();
    {
      std::scoped_lock drawerLock(drawerMutex_);
      providerLocationsVc_.reset();
      extenderVc_.reset();
      pqiVc_.reset();
    }
    return;
  }
  // D4: the close calls below are courtesies to the SERVICE — they detach
  // listeners and window monitors on the hosted device, over the session rpc.
  // With the control channel down, the process those courtesies would reach is
  // gone and its mTLS listener with it; each call would only spend an rpc
  // timeout proving that (the presentationSubs_ clear above already pays one
  // such timeout at worst — the first failed call detaches the transport and
  // everything after it is local). Skip them and just drop this side's
  // handles: every pipe-down path ends in TeardownSessionLocked, whose
  // device close is what cleans the Go side up.
  const bool remoteUsable = service_.IsConnected();
  if (remoteUsable) {
    // The provider-locations controller closes FIRST, mirroring the order it is
    // opened in (it is opened before the connected-provider listener registers).
    // It is INSIDE the guard with every other close, which is the whole point of
    // this branch: it is an rpc to the service like the rest, so exempting it
    // would reintroduce exactly the blocking call the D4 note above describes.
    if (providerLocationsVc_) {
      device_->closeProviderLocationsViewController(*providerLocationsVc_);
    }
    if (peerVc_) device_->closePeerViewController(*peerVc_);
    peersListOff_.store(false);
    if (locationsVc_) device_->closeLocationsViewController(*locationsVc_);
    if (contractDetailsVc_) {
      device_->closeContractDetailsViewController(*contractDetailsVc_);
    }
    if (blockVc_) device_->closeBlockActionViewController(*blockVc_);
    if (splitEnforcement_) splitEnforcement_->close();
    if (auto rulesVc = SplitRulesController()) rulesVc->close();
    {
      std::shared_ptr<urnet::AppSplitViewController> appVc;
      {
        std::scoped_lock drawerLock(drawerMutex_);
        appVc = appSplitVc_;
      }
      if (appVc) appVc->close();
    }
    if (pqiVc_) device_->closePostQuantumIdentityViewController(*pqiVc_);
    if (contractVc_) device_->closeContractViewController(*contractVc_);
    if (connectVc_) device_->closeConnectViewController(*connectVc_);
    // The extender controller closes ITSELF (the SDK gives it no
    // Device::closeExtenderViewController), but it is the same rpc courtesy as
    // the rest, so it lives inside the same guard. close() stops it too, and it
    // is what makes dropping the reference below safe while a background call
    // still holds one: the Go side is cancelled, the C handle survives until
    // that last reference goes.
    if (auto controller = ExtenderController()) controller->close();
  }
  // ...but the handles drop UNCONDITIONALLY, whether or not the courtesy was
  // paid. That asymmetry is the D4 contract, and the provider controller joins
  // it rather than being reset early inside the branch. A UI-thread call or the
  // write worker's removal that still holds a reference keeps its handle until
  // it returns (ProviderLocationsController).
  {
    std::scoped_lock drawerLock(drawerMutex_);
    providerLocationsVc_.reset();
  }
  peerVc_.reset();
  locationsVc_.reset();
  contractDetailsVc_.reset();
  blockVc_.reset();
  splitEnforcement_.reset();
  splitRulesVc();
  contractVc_.reset();
  connectVc_.reset();
  {
    std::scoped_lock drawerLock(drawerMutex_);
    extenderVc_.reset();
    pqiVc_.reset();
  }
  ClearDrawer(sessionEnding);
  // the stored rules' screen is the source again
  PublishSplitRules();
}

// D4: RECORD AND RETURN — the caller is the XAML thread, and this used to be
// the app's kill. It took mutex_ inline (a lock the session worker holds for
// whole bootstraps) and then ran ClosePresentationLocked, whose teardown is
// ~ten listener unsubscribes and six view-controller closes, EACH of which is
// a synchronous DeviceLocalRpc call while the rpc transport thinks it is
// attached (device_rpc.go addListener's unsub: `if service != nil {
// rpcCallVoid(...Remove...Listener...) }`, RpcCallTimeout 60s). Against a
// service that is DYING — socket open, process gone — the first of those
// blocks until the mux write timeout tears the transport down, which is
// seconds. Windows killed this app three times for exactly that, AppHangB1,
// 4-5s after each daemon death, last app-log line "presentation stopped" —
// the line ReconcileWindowPresentation prints immediately before calling
// here. The UI thread must never wait on rpc completion; the presentation
// worker does the waiting instead.
void SdkHost::SetPresentationActive(bool active) {
  {
    std::scoped_lock lock(presentationMutex_);
    if (presentationStop_) return;
    presentationDesired_ = active;
    presentationDirty_ = true;
    // A running worker re-checks dirty before exiting.
    if (!presentationWorkerRunning_) {
      presentationWorkerRunning_ = true;
      // A previous worker that has already returned still leaves a joinable
      // thread object behind; joining it here (it is not running) is what keeps
      // the move-assign below from calling std::terminate. Same trap
      // ScheduleServiceRetry documents.
      if (presentationWorker_.joinable()) presentationWorker_.join();
      presentationWorker_ = std::thread([this] { PresentationWorkerLoop(); });
    }
  }
  // The provider-only statistics follow the window at once, not at the next
  // tick; the loop reads presentationDesired_, written above.
  KickProviderOnlyStats();
}

void SdkHost::PresentationWorkerLoop() {
  for (;;) {
    bool active = false;
    {
      std::scoped_lock lock(presentationMutex_);
      // Exit when there is nothing left to apply. The flag-clear and the
      // running-flag are under the same lock the producer holds, so a toggle
      // that lands as this worker is finishing either sets dirty before the
      // check here (we go round again) or finds running=false and starts a
      // fresh worker — never dropped.
      if (presentationStop_ || !presentationDirty_) {
        presentationWorkerRunning_ = false;
        return;
      }
      active = presentationDesired_;
      presentationDirty_ = false;
    }
    {
      std::scoped_lock lock(mutex_);
      if (presentationActive_ == active) continue;
      presentationActive_ = active;
      if (!active) {
        // The teardown that used to hang the XAML thread. On this worker a
        // dying service costs one rpc timeout at worst (the first failed call
        // detaches the transport and the rest are local), and nobody on the
        // UI thread waits for any of it.
        try {
          // a hide, not a teardown: the provider extender status and the
          // provider-stats reading stay for the window that comes back (O8)
          ClosePresentationLocked(/*sessionEnding=*/false);
        } catch (const std::exception& e) {
          LogWarn("sdkhost: presentation close failed: {}", e.what());
        }
        continue;
      }
      try {
        // Stats and the drawer are genuinely device-scoped; the provider list
        // is not, so the `if (!device_) return;` that used to sit here has
        // been narrowed to the two things it is actually true of. Returning
        // early on no-device meant alt-tabbing back with no service running
        // re-armed NOTHING - which is the same bug the block below describes,
        // one source further down.
        if (device_) {
          SubscribeStats();
          SubscribeDrawer();
        }
        // The other half of ClosePresentationLocked. That function closes FOUR
        // feeds (stats, drawer, locations, peers) and this one used to put
        // back only two - so the locations/peers view controllers, their
        // listeners and the snapshot they hold were destroyed by any window
        // DEACTIVATION and never rebuilt. Nothing else rebuilt them either:
        // the only openers were a chooser-sheet open and
        // NetworkPage::SetSelected, which runs on a navigation CHANGE, so a
        // window that came back to the destination it left on stayed empty.
        //
        // Now unconditional, so it re-arms the api source too: the cache
        // normally makes it a no-op, and a failed previous fetch is retried
        // here.
        EnsureLocationsLocked();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: presentation open failed: {}", e.what());
      }
    }
  }
}

void SdkHost::StopPresentationWorker() {
  {
    std::scoped_lock lock(presentationMutex_);
    presentationStop_ = true;
    presentationDirty_ = false;
  }
  // Joined, not detached: a detached worker touching a destroyed SdkHost from
  // inside a cgo call would turn an orderly exit into a WER record. The join
  // is bounded in practice — the worker only blocks inside rpc teardown, the
  // pipe-down guard in ClosePresentationLocked skips exactly the calls that
  // could wait on a dead peer, and against a live service the closes are
  // loopback round-trips.
  if (presentationWorker_.joinable()) presentationWorker_.join();
}

void SdkHost::TeardownSessionLocked(bool stopTunnel, bool hold) {
  // FIRST, AND THIS ORDER IS THE POINT. Session teardown only: stop the tunnel
  // but keep the service-persisted device identity (key material). The identity
  // is device-scoped, not session-scoped — RegisterNetworkClient's
  // re-registration under a new jwt (guest upgrade, verify after an upgrade)
  // must not rotate the key peers use to verify this device. Only the explicit
  // Logout() severs it.
  //
  // It used to sit at the BOTTOM of this function, below device_->close(). That
  // is the app-side copy of exactly the ordering bug StopBudget.h fixed in the
  // service: the cheap, local, safety-critical half (routes, dns, firewall —
  // 133 ms, measured four times) sequenced behind the half that can block
  // indefinitely. A DeviceRemote::close() that wedges must not be able to hold
  // this machine's routes hostage.
  if (stopTunnel && service_.IsConnected()) {
    service_.StopTunnel(nullptr, hold);
  }
  // the claim runs on with no device: it lets go of this one before it goes
  Top200Claim::Shared().ClearDevice();
  // D4: with the control channel gone, close the DEVICE first. Its close
  // cancels the rpc transport, which turns every courtesy unsubscribe below —
  // presentationSubs_, subs_, the view-controller closes — from "one rpc
  // timeout against a peer that died" into a local no-op. With the channel
  // up the order stays listeners-then-device, so the removals actually reach
  // the hosted device. close() is once-guarded on the Go side, so the
  // unconditional close further down stays correct in both orders.
  if (device_ && !service_.IsConnected()) {
    try {
      device_->close();
    } catch (const std::exception& e) {
      LogWarn("sdkhost: early close of the dead session's device failed: {}",
              e.what());
    }
  }
  // Invalidate persistence callbacks before removing listeners. A callback
  // already in flight can then finish without rewriting a record this teardown
  // is about to remove.
  activeRpcPersistenceGeneration_.store(0, std::memory_order_release);
  confirmedRpcPersistenceGeneration_.store(0, std::memory_order_release);
  ClosePresentationLocked(/*sessionEnding=*/true);
  // The slow-internet feed ends with the session, and says so: unavailable,
  // never the level it last had. A listener or a read still in flight finds
  // its session gone and is dropped.
  EndTransportDelay();
  // The client limit feed the same way: no session, no hold to show.
  EndClientLimit();
  // nor any sharing limits: a status still in flight finds its session gone
  BeginProvideShare(0);
  // the exit filter status the same: no session, nothing to say of its exits
  EndExitFilterStatus();
  // and the join notification: a join still in flight finds its session gone
  EndProxyDeviceEvents();
  // and the device's no post-quantum exits notice: a listener still in flight
  // finds its session gone
  {
    std::scoped_lock lock(devicePostQuantumMutex_);
    devicePostQuantumGeneration_ = 0;
    devicePostQuantumUnavailable_.reset();
  }
  // The blocked count reads nothing more, and drops a read still in flight: no
  // session, no count.
  {
    std::scoped_lock lock(dnsBlockedCountMutex_);
    dnsBlockedCountDevice_ = 0;
    dnsBlockedCountGeneration_ = 0;
  }
  // A device list open on this device closes with it, through it, and opens
  // again on the api, so the sheet keeps a list (signed out, it stays closed).
  ReopenManageDevicesOffDeviceLocked();
  subs_.clear();
  if (device_) { device_->close(); device_.reset(); }
  // The close took the Api's credential with it: the stored one again, for the calls
  // that need no session. A sign-out clears it after this, with the store.
  if (networkSpace_) networkSpace_->restoreApiAuthorization();
  // A pending rpc-sync check must not act on the session that is ending — its
  // generation stops matching here, which is the whole point of the counter.
  ++sessionGeneration_;
  syncPendingFailureGeneration_ = 0;
  hasSession_.store(false, std::memory_order_release);
  {
    std::scoped_lock lock(wfpStateMutex_);
    sessionRpcHostPort_.clear();
  }
  provideHasNetworkKey_ = false;
  // No session, so no tunnel â€” reset to the mode that claims less, not to
  // Tunnel. A status built between this teardown and the next bootstrap must
  // not be able to render "connected".
  sessionMode_.store(proto::StartMode::RpcOnly);
  {
    std::scoped_lock persistenceLock(rpcPersistenceMutex_);
    ClearRpcSession();
  }
  // Not a failure — a deliberate teardown. Clearing this BEFORE the publish
  // below is what makes that publish a retraction instead of a re-raise of
  // whatever the last failure was.
  sessionFailure_.clear();
  // Retract the persistent notice. It is deliberately non-dismissible and lives
  // at window level, so without this a user who saw "Could not start a session
  // with the URnetwork service. Nothing is connected." and then signed out is
  // left staring at that sentence on the SIGN-IN screen, where it is meaningless
  // and there is no control to remove it. device_ is already cleared above, so
  // this publishes an INACTIVE notice — which is the retraction.
  PublishModeNotice();
}

// Past the sdk's own 2 s bound for its sign-out: the tail's local half runs at
// the latest this long after it starts the server half.
constexpr std::chrono::milliseconds kServerSignOutWait{2500};

void SdkHost::ServerSignOutLocked() {
  // caller holds mutex_; the sdk answers on its own thread, which takes no lock of ours
  if (!api_) return;
  auto answered = std::make_shared<std::promise<void>>();
  std::future<void> answer = answered->get_future();
  auto once = std::make_shared<std::once_flag>();
  try {
    api_->signOut([answered, once](urnet::SessionSignOutResult, std::optional<std::string> err) {
      if (err) LogInfo("sdkhost: sign-out: the server sign-out answered: {}", *err);
      std::call_once(*once, [&answered] { answered->set_value(); });
    });
  } catch (const std::exception& e) {
    LogWarn("sdkhost: sign-out: the server sign-out did not start: {}", e.what());
    return;
  }
  if (answer.wait_for(kServerSignOutWait) != std::future_status::ready) {
    LogWarn("sdkhost: sign-out: the server sign-out did not answer within {} ms; the local "
            "sign-out goes on",
            kServerSignOutWait.count());
  }
}

void SdkHost::RemoveAbandonedClientLocked(const std::optional<std::string>& clientId) {
  // caller holds mutex_. Best effort: the answer is only logged.
  if (!api_ || !clientId || clientId->empty()) return;
  try {
    urnet::RemoveNetworkClientArgs args;
    args.client_id = *clientId;
    api_->removeNetworkClient(args, [id = *clientId](std::optional<urnet::RemoveNetworkClientResult> result,
                                                     std::optional<std::string> err) {
      if (err) {
        LogInfo("sdkhost: sign-in: the abandoned client {} was not removed: {}", id, *err);
      } else if (result && result->error) {
        LogInfo("sdkhost: sign-in: the abandoned client {} was not removed: {}", id,
                result->error->message);
      }
    });
  } catch (const std::exception& e) {
    LogWarn("sdkhost: sign-in: removing the abandoned client failed: {}", e.what());
  }
}

// See the contract in the header.
void SdkHost::DismissAccountSignInNotice() {
  PostWrite("dismiss the account sign-in notice", [this] {
    std::lock_guard<std::mutex> lock(mutex_);
    if (api_) api_->dismissAccountSignInNotice();
  });
}

void SdkHost::Logout() {
  // One sign-out at a time: a click while one runs joins it (SignOutRun.h).
  // Its sign-out controls are disabled meanwhile, so this is a second sign-out
  // from elsewhere (the server's rejection, the sign-in page's action).
  if (!signOutRun_.Begin()) {
    LogInfo("sdkhost: sign-out: one is already running; this one joins it");
    return;
  }
  // 0. A browser or wallet flow the account started is answered and forgotten
  // (each network starts fresh, owner decision 2026-10-05): an add-sign-in
  // attempt's late return would otherwise add that sign-in method to the next
  // account signed in. On the UI thread, as every caller of it, and before
  // mutex_: it answers the flows' callbacks.
  CancelPendingWalletFlows("superseded by signing out");
  // A start waiting on its balance never connects: the balance store settles
  // its waiters when the sign-out stops it (StartConnectWait.h).
  CancelStartWait("signing out");
  // 1. The signed-out account's queued work goes: a connect, a row click still
  // settling, a reconcile. A worker sleeping out a settle wakes to the empty
  // slot and exits.
  {
    std::scoped_lock lock(pendingMutex_);
    pending_ = SessionRequest{};
    pendingRequested_ = false;
  }
  pendingCv_.notify_all();
  // The account's last destination goes with it: a held reconnect never
  // returns another account's place (ReconnectHeldSession).
  {
    std::scoped_lock lock(selectedLocationMutex_);
    lastConnectLocation_.reset();
  }
  // A sign-in the client limit refused is forgotten with the account: its
  // device list never runs it again. So is one whose client step failed.
  {
    std::scoped_lock lock(refusedSignInMutex_);
    refusedSignIn_.reset();
    unregisteredSignIn_.reset();
  }
  // and a new account's saved sign-in, its file with it (owner decision 10)
  ClearNewAccountSignIn();
  // 2. Signed out from here, before the lock: a pass that takes mutex_ ahead of
  // this one reads it and starts nothing for the account that is leaving
  // (BootstrapSession, ReconcileProviderLocked). Also before SetAuthState in the
  // tail, whose handler asks IsLoggedIn().
  loggedIn_.store(false, std::memory_order_release);
  // The tray menu's network rows go with the account. Their own lock, never
  // mutex_, so this does not wait on a pass.
  CloseNetworkMenu();
  // So does the earnings email row's controller, the same way.
  CloseEarningsEmail();
  // 3 and 4 wait on mutex_, which a pass in flight holds through its rpcs up to
  // the sdk's 60 s rpc timeout, and on the pipe: on the tail's own thread, with
  // the window showing the sign-out running until it ends.
  if (onSignOutProgress_) onSignOutProgress_(true);
  signOutWorker_.Request();
}

void SdkHost::SwitchNetwork(const std::string& byJwt, std::function<void(AuthResult)> done) {
  Logout();
  // The sign-out's own epoch, so the sign-in waits for its tail and another sign-out
  // ends it. The registration takes mutex_ where the tail has ended already: on the
  // write worker, never on the ui thread. Nothing says Authenticating: ahead of the
  // tail's LoggedOut that would hide the sign-out from the account's stores.
  const std::uint64_t authEpoch = signOutRun_.Epoch();
  PostWrite("sign in to the chosen network", [this, byJwt, authEpoch, done = std::move(done)] {
    if (!ContinueAuthAttempt(authEpoch, done)) return;
    LogInfo("sdkhost: switching to another of the account's networks");
    RegisterNetworkClient(byJwt, done, authEpoch);
  });
}

void SdkHost::SignOutTail() {
  {
    std::scoped_lock lock(mutex_);
    SignOutTailLocked();
  }
  // Signed out: the sign-in that waited for this tail, if any, runs now, with
  // nothing of the signed-out account left for it to meet.
  std::optional<DeferredSignIn> next = signOutRun_.Finish();
  if (onSignOutProgress_) onSignOutProgress_(false);
  if (next) {
    LogInfo("sdkhost: sign-in: the sign-out has ended; the sign-in that waited for it runs");
    RegisterNetworkClient(next->byJwt, std::move(next->done), next->epoch);
  }
}

void SdkHost::SignOutTailLocked() {
  // caller holds mutex_
  try {
    pendingWalletAuth_.reset();
    pendingAuthJwt_.reset();
    pendingAuthJwtType_.clear();
    // A pending instant network belongs to whoever was mid-signup, not to the
    // session being ended; dropping it here means a later Confirm cannot
    // register a device against a stale jwt.
    pendingInstantJwt_.reset();
    // so does a create step's kept request
    {
      std::scoped_lock keptLock(refusedSignInMutex_);
      keptSignUp_.reset();
    }
    if (events_) events_->NewSession();  // the next sign-in is a new session
    // The server half before the local credentials, which clear the network
    // credential it needs: the sdk removes this device's client and revokes the
    // session, within its own 2 s bound, and the wait ends at kServerSignOutWait,
    // so an offline sign-out still ends.
    ServerSignOutLocked();
    // The local credentials next, because nothing can hold them up: the app
    // is signed out on disk even if it is ended while the service half below
    // waits on the pipe.
    // This tail already runs off the UI thread. Queueing the destructive
    // write would let Finish release a new sign-in before the old logout
    // erased its freshly stored credentials.
    if (localState_) localState_->logout();
    // the wiped sign-in, shown before the LoggedOut push below; a read begun
    // before the wipe that lands after this one is dropped
    ReadStoredSignIn();
    // the wipe took the account's saved settings too: their defaults, shown
    // the same way
    ReadStoredSettings();
    // and the credential the api attaches to its calls, which the next
    // sign-in's own calls would otherwise carry until it installs its own
    if (api_) api_->setByJwt("");
    // 3. The service, as Quit stops it, then the logout, which severs the
    // device identity and clears what the service's sdk stored for the
    // account. Owed until all three succeed (SignOut.h).
    const signout::Delivery delivery = signOut_.Begin(SignOutServiceLocked());
    if (delivery == signout::Delivery::Delivered) {
      LogInfo("sdkhost: sign-out: the service is stopped and has forgotten the account "
              "(stop_tunnel, stop_provider, logout)");
      serviceRecoveryNeeded_.store(false, std::memory_order_release);
      watchdogCv_.notify_all();
    } else {
      LogWarn("sdkhost: sign-out: {}; the sign-out stays owed to the service, which is "
              "told as soon as it can be, and nothing starts until it has been",
              signout::ToString(delivery));
      ScheduleServiceRetry();
    }
    // 4. This side of the session: the DeviceRemote, its feeds and the saved
    // rpc session. The device first, as Quit closes it: the DeviceLocal it
    // talks to is gone, so its close turns the courtesy unsubscribes that
    // follow into local no-ops. stopTunnel=false: sent above.
    if (device_) {
      try {
        device_->close();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: sign-out: closing the DeviceRemote failed: {}", e.what());
      }
    }
    TeardownSessionLocked(/*stopTunnel=*/false);
    // The stop_tunnel and the stop_provider above retired the provider-only
    // device: nothing provides for a signed-out app.
    serviceProviderRunning_.store(false);
    serviceProviderMode_.store(0);
    serviceProviderNetworkKey_.store(false);
    serviceProviderClients_.store(-1);
    sessionFailure_.clear();  // belongs to the session that just ended
    SetAuthState(AuthState::LoggedOut);
    LogInfo("sdkhost: logged out");
  } catch (const std::exception& e) {
    LogError("sdkhost: logout failed: {}", e.what());
  }
}

signout::Service SdkHost::SignOutServiceLocked() {
  // caller holds mutex_, across the calls the delivery makes
  signout::Service service;
  service.reach = [this] {
    // A dropped channel is not a stopped service (Quit's rule): one that is
    // still running still runs what it ran, so dial it. Dialling a service
    // that is not running fails at once.
    if (!service_.IsConnected()) service_.Connect();
    return service_.IsConnected();
  };
  service.send = [this](signout::Request request) {
    switch (request) {
      case signout::Request::StopTunnel: {
        bool answered = false;
        const proto::TunnelStatus stopped = service_.StopTunnel(&answered);
        if (!answered) {
          LogWarn("sdkhost: sign-out: stop_tunnel did not answer: {}",
                  stopped.error.empty() ? "no detail" : stopped.error);
          return false;
        }
        AdoptServiceFacts(stopped);
        // Quit's warning, for the same reason: the kill switch's lock-free
        // escape keeps the policy when the session lock is wedged.
        if (!stopped.wfp_state.empty() && stopped.wfp_state != "off") {
          LogError("sdkhost: sign-out: a firewall policy is still in force after the "
                   "stop (wfp={}); restarting the urnetworkd service lifts it",
                   stopped.wfp_state);
        }
        return true;
      }
      case signout::Request::StopProvider: {
        std::optional<proto::TunnelStatus> after;
        std::string error;
        const bool stopped = service_.StopProvider(&after, &error);
        if (after) AdoptServiceFacts(*after);
        // A service older than stop_provider runs no provider-only device, and
        // its stop_tunnel ended everything it did run.
        if (stopped || IsUnknownRequestReply(error)) return true;
        LogWarn("sdkhost: sign-out: stop_provider failed: {}",
                error.empty() ? "no detail" : error);
        return false;
      }
      case signout::Request::Logout: {
        proto::Logout logout;
        try {
          // The account's space, whose sdk state the service clears.
          if (networkSpace_) logout.network_space_json = networkSpace_->toJson();
        } catch (const std::exception& e) {
          LogWarn("sdkhost: sign-out: the network space for the logout: {}", e.what());
        }
        const bool done = service_.Logout(logout);
        if (!done) LogWarn("sdkhost: sign-out: the service's logout did not complete");
        return done;
      }
    }
    return false;
  };
  return service;
}

void SdkHost::SettleSignOutLocked(const char* reason) {
  // caller holds mutex_
  if (!signOut_.Owed()) return;
  const signout::Delivery delivery = signOut_.Settle(SignOutServiceLocked());
  if (delivery == signout::Delivery::Delivered) {
    LogInfo("sdkhost: the owed sign-out is delivered ({}): stop_tunnel, stop_provider "
            "and logout",
            reason);
    // A signed-out app watched the service for this alone.
    if (!loggedIn_.load(std::memory_order_acquire)) {
      serviceRecoveryNeeded_.store(false, std::memory_order_release);
      watchdogCv_.notify_all();
    }
    return;
  }
  LogWarn("sdkhost: the sign-out is still owed ({}): {}; nothing starts until it is "
          "delivered",
          reason, signout::ToString(delivery));
  ScheduleServiceRetry();
}

signout::Marker SdkHost::SignOutMarker() {
  signout::Marker marker;
  marker.read = [] {
    std::error_code ec;
    return std::filesystem::exists(SignOutOwedFile(), ec);
  };
  marker.write = [](bool owed) {
    std::error_code ec;
    if (!owed) {
      // One left behind is delivered again at the next launch, which stops
      // whatever runs then; logged, as that is the one way it can surprise.
      std::filesystem::remove(SignOutOwedFile(), ec);
      if (ec) LogError("sdkhost: sign-out: the owed marker could not be removed: {}", ec.message());
      return;
    }
    std::ofstream file(SignOutOwedFile(), std::ios::trunc);
    file << "a sign-out the URnetwork service has not done yet\n";
    if (!file) LogError("sdkhost: sign-out: the owed marker could not be written");
  };
  return marker;
}

// See the contract in the header.
void SdkHost::Quit() {
  const auto start = std::chrono::steady_clock::now();
  // 1. Nothing new from here: RequestSession records nothing once the latch is
  // set, so the slot holds at most what was queued before (QuitInOrder keeps
  // only the user's Disconnect of it).
  {
    std::scoped_lock lock(pendingMutex_);
    quitting_.store(true);
  }
  // The steps wait on the session worker, its lock and the pipe, each of which
  // a pass inside an rpc can hold far longer than a sign-out of Windows may
  // wait, so they run on a thread of their own and this waits at most the
  // quit's cap (ExitDrain.h). What is still running then is left to the
  // process exit, which ExitSettled tells the app.
  auto completion = std::make_shared<exitdrain::Completion>();
  quitCompletion_ = completion;
  std::thread([this, completion, start] {
    try {
      QuitInOrder(start);
    } catch (const std::exception& e) {
      LogError("sdkhost: quit failed: {}", e.what());
    }
    completion->Finish();
  }).detach();
  if (!completion->WaitUntil(start + exitdrain::kQuitCap)) {
    LogWarn("sdkhost: quit: still stopping after {}ms; the rest is left to the process exit",
            static_cast<long long>(exitdrain::kQuitCap.count()));
  }
}

bool SdkHost::SettleCommandsForExit(std::chrono::steady_clock::time_point deadline) {
  // The slot under its own lock, as RequestSession and the worker see it.
  struct Slot {
    SdkHost& host;
    bool Requested() { return host.pendingRequested_; }
    exitdrain::Queued Kind() { return QueuedOf(host.pending_.kind); }
    void Drop() {
      LogInfo("sdkhost: exit: '{}' dropped: the app is exiting", host.pending_.reason);
      host.pending_ = SessionRequest{};
      host.pendingRequested_ = false;
    }
    bool WorkerAlive() { return host.sessionWorkerAlive_; }
  } slot{*this};
  std::unique_lock<std::mutex> lock(pendingMutex_);
  if (pendingRequested_ && exitdrain::KeepsQueued(QueuedOf(pending_.kind))) {
    LogInfo("sdkhost: exit: '{}' runs before the app exits", pending_.reason);
  }
  const bool settled = exitdrain::SettleQueued(slot, lock, pendingCv_, deadline);
  if (!settled) {
    LogWarn("sdkhost: exit: the session worker is still in a pass at the cap; what it "
            "holds is left to the process exit");
  }
  return settled;
}

bool SdkHost::ExitSettled() {
  bool workerIdle = false;
  {
    std::scoped_lock lock(pendingMutex_);
    workerIdle = !sessionWorkerAlive_;
  }
  // a sign-out's tail inside an rpc runs inside this host like a pass
  if (signOutRun_.Running()) workerIdle = false;
  const bool quitFinished = !quitCompletion_ || quitCompletion_->Finished();
  return exitdrain::HostDestroyableAtExit(workerIdle, quitFinished);
}

void SdkHost::StopServiceWithoutLock() {
  // Not dialled when down: the pass may be dialling it itself, and a dropped
  // channel is the pass's to find. The locked stop below dials it.
  if (!service_.IsConnected()) {
    LogWarn("sdkhost: quit: a pass holds the session lock and there is no control "
            "channel; the stop waits for the lock");
    return;
  }
  LogWarn("sdkhost: quit: a pass still holds the session lock inside an rpc; stopping "
          "the service without it");
  const proto::TunnelStatus stopped = service_.StopTunnel();
  AdoptServiceFacts(stopped);
  std::optional<proto::TunnelStatus> after;
  std::string error;
  if (!service_.StopProvider(&after, &error)) {
    LogWarn("sdkhost: quit: stop_provider failed: {}", error.empty() ? "no detail" : error);
  }
  if (after) AdoptServiceFacts(*after);
}

void SdkHost::QuitInOrder(std::chrono::steady_clock::time_point start) {
  // 1. The user's Disconnect still queued runs first, so it is saved, and
  // everything else queued goes; a worker sleeping out a row click's settle
  // wakes to the empty slot and exits. Bounded: a pass inside an rpc the
  // service does not answer is not waited out.
  const bool settled = SettleCommandsForExit(start + exitdrain::kCommandsCap);
  // 2. That pass holds mutex_, and the machine comes first.
  if (exitdrain::StopRouteFor(settled) == exitdrain::StopRoute::Unlocked) {
    StopServiceWithoutLock();
  }
  // 3. The threads that act on their own, joined outside mutex_ because each
  // of them takes it (the destructor's rule; its own calls then find them
  // stopped). The watchdog first: its recovery pass is the one that dials the
  // service and ends in a provider reconcile.
  StopServiceWatchdog();
  StopPresentationWorker();
  StopSyncWatchdog();
  StopProviderOnlyStats();
  // they read the device the teardown below closes
  statsPublisher_.Stop();
  locationsOpener_.Stop();
  drawerSeedReader_.Stop();
  dnsBlockedCountReader_.Stop();
  dnsLookupsOpener_.Stop();
  proxyDevicesOpener_.Stop();
  transportDelayReader_.Stop();
  storedSignInReader_.Stop();
  lowDataDecider_.Stop();
  storedSettingsReader_.Stop();
  // the exit filter status's reader: it reads the sdk the teardown below
  // closes
  exitFilterReader_.Stop();
  // the small files' jobs still posted run first
  fileWorker_.Stop();
  clientLimitReader_.Stop();
  clientLimitRetrier_.Stop();
  clientLimitChangeRetrier_.Stop();
  // a call into the sdk; nothing follows it
  sdkNetworkKick_.Stop();
  // the user's writes still queued run first; each takes mutex_
  writer_.Stop();
  // a sign-out's tail in flight ends first, under mutex_ (SignOutRun.h)
  signOutWorker_.Stop();
  // 4. The service, under mutex_: after any pass in flight (a Connect's
  // bootstrap, a reconcile, the user's Disconnect), and with none able to
  // follow it.
  std::scoped_lock lock(mutex_);
  try {
    // A dropped channel is not a stopped service, and one that is still
    // running still runs what it ran. Dialling a service that is not running
    // fails at once, and then nothing runs: the session, its firewall policy
    // and the provider-only device all ended with its process.
    if (!service_.IsConnected()) service_.Connect();
    if (service_.IsConnected()) {
      // The machine first, as in every teardown here. stop_tunnel ends the
      // session whatever its mode (Disconnect keeps an rpc-only one; a quit
      // keeps nothing), lifts any firewall policy, the armed floor included
      // (StopLocked, finalDisarm), and retires the provider-only device with
      // it. stop_provider then asks for that by name: it costs one round trip
      // and ends a provider-only device whatever the stop above did with it.
      const proto::TunnelStatus stopped = service_.StopTunnel();
      AdoptServiceFacts(stopped);
      if (stopped.state == proto::TunnelState::Error && !stopped.error.empty()) {
        LogError("sdkhost: quit: stop_tunnel failed: {}", stopped.error);
      }
      std::optional<proto::TunnelStatus> after;
      std::string error;
      if (!service_.StopProvider(&after, &error)) {
        LogWarn("sdkhost: quit: stop_provider failed: {}",
                error.empty() ? "no detail" : error);
      }
      if (after) AdoptServiceFacts(*after);
      const proto::TunnelStatus& last = after ? *after : stopped;
      LogInfo("sdkhost: quit: the service is stopped (state={} routes={} wfp={} "
              "provider={}); nothing here starts either again",
              proto::ToString(last.state),
              last.routes_installed ? "STILL INSTALLED" : "reverted", last.wfp_state,
              last.provider_running ? "STILL RUNNING" : "retired");
      if (!last.wfp_state.empty() && last.wfp_state != "off") {
        LogError("sdkhost: quit: a firewall policy is STILL IN FORCE after the "
                 "stop (wfp={}), so this machine may stay blocked with the app "
                 "gone. The service log says why; restarting the urnetworkd "
                 "service lifts it (the policy dies with its process).",
                 last.wfp_state);
      }
    } else {
      LogInfo("sdkhost: quit: no URnetwork service is running, so it runs no "
              "session and no provider");
    }
    // This side of the session: the DeviceRemote, its feeds, and the saved
    // rpc session, which names a listener the stop just destroyed, so the
    // next launch does not try to adopt it. stopTunnel=false: sent above.
    //
    // The device is closed first, as TeardownSessionLocked closes it for a
    // dead control channel: the DeviceLocal it talks to is gone, so its close
    // cancels the rpc transport and turns the courtesy unsubscribes that follow
    // into local no-ops, instead of rpcs to a listener that no longer exists
    // holding the exit up. close() is once-guarded on the Go side.
    if (device_) {
      try {
        device_->close();
      } catch (const std::exception& e) {
        LogWarn("sdkhost: quit: closing the DeviceRemote failed: {}", e.what());
      }
    }
    TeardownSessionLocked(/*stopTunnel=*/false);
  } catch (const std::exception& e) {
    LogError("sdkhost: quit: stopping the service failed: {}", e.what());
  }
  // As Logout leaves them: nothing provides now.
  serviceProviderRunning_.store(false);
  serviceProviderMode_.store(0);
  serviceProviderNetworkKey_.store(false);
  serviceProviderClients_.store(-1);
}

}  // namespace urnw
