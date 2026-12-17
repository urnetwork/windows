// Server side of the control pipe, hosted by the service. Creates the named
// pipe with a restrictive security descriptor, accepts one client connection at
// a time (the tray app), identifies the client and serves it only once it is
// admitted (PipeAccess.h), dispatches its JSON requests to a handler, and can
// push unsolicited events (tunnel state changes) to an admitted client.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "PipeAccess.h"

namespace urnw {

class PipeServer {
 public:
  // Handles a request JSON, returns the reply JSON. Runs on the connection
  // thread. Must not block indefinitely.
  using RequestHandler = std::function<nlohmann::json(const nlohmann::json&)>;
  // Admits a client by who it is (pipeaccess::Gate). `bind` is false for the
  // check when the client connects, which must not change the controller, and
  // true at its first request, judged on the identity the client's own
  // impersonation token gives, which is the one that may. Runs on the accept
  // thread.
  using ClientAdmission =
      std::function<pipeaccess::Admission(const pipeaccess::ClientIdentity&, bool bind)>;

  PipeServer() = default;
  ~PipeServer();

  PipeServer(const PipeServer&) = delete;
  PipeServer& operator=(const PipeServer&) = delete;

  // Who is served. Set before Start(); with none set, every client is refused.
  void SetAdmission(ClientAdmission admission) { admission_ = std::move(admission); }

  // Start accepting connections. handler is invoked per request of an
  // admitted client.
  bool Start(RequestHandler handler);
  void Stop();

  // Push an unsolicited event to the connected client once it is admitted
  // (no-op if there is none, or it has not been admitted).
  void PushEvent(const nlohmann::json& event);

  // Runs `work` on this thread as the connected client (ImpersonateNamedPipeClient),
  // so that every file it opens is checked against the client's rights, not
  // this service's; then acts as the service again, whatever `work` does, and
  // ends the process if it cannot (a thread left acting as the client would
  // answer every later request as it). Only from inside the request handler,
  // where the connected client is the one being answered. False, without
  // running `work`, when there is no client or it cannot be acted as.
  // `work` must not log: the thread is not the service's own while it runs.
  bool RunAsClient(const std::function<void()>& work);

 private:
  void AcceptLoop();
  void ServeConnection(void* pipe);
  // One log line per refused client, the same refusal repeated within a minute
  // counted instead (a refused app retries).
  void NoteRefusal(uint32_t session, pipeaccess::Admission admission, const char* when);

  std::atomic<bool> stopping_{false};
  std::thread acceptThread_;
  RequestHandler handler_;
  ClientAdmission admission_;

  std::mutex writeMutex_;
  void* activePipe_ = nullptr;  // HANDLE of the connected client, or null
  // The connected client has been admitted: events go to it. Under writeMutex_.
  bool admitted_ = false;
  void* stopEvent_ = nullptr;   // manual-reset event to break the accept wait

  // NoteRefusal's last line, on the accept thread only.
  std::string lastRefusal_;
  std::chrono::steady_clock::time_point lastRefusalAt_{};
  int refusalsNotLogged_ = 0;
};

}  // namespace urnw
