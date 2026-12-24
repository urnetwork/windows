// The requests of one control pipe connection, framed, screened and answered:
// everything PipeServer::ServeConnection does that is not I/O, so it compiles
// and runs on any host (app/tools/pipe-lines-tests.cpp).
//
// Every request passes the screen before its handler runs (PipeAccess.h). A
// refused request is answered with the refusal, nothing else is served on the
// connection, and the caller closes it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <exception>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "PipeAccess.h"
#include "Protocol.h"

namespace urnw {

class PipeLines {
 public:
  // Handles a request JSON, returns the reply JSON (PipeServer::RequestHandler).
  using Handler = std::function<nlohmann::json(const nlohmann::json&)>;
  // The admission of the connection's client, asked before every request.
  using Screen = std::function<pipeaccess::Admission()>;
  // A reply that could not be serialized: what went wrong, for the log.
  using SerializeFailure = std::function<void(std::string_view)>;

  PipeLines(Handler handler, Screen screen, SerializeFailure onSerializeFailure = nullptr)
      : handler_(std::move(handler)),
        screen_(std::move(screen)),
        onSerializeFailure_(std::move(onSerializeFailure)) {}

  // The reply lines, each ending in '\n', for the requests `bytes` completes,
  // in order. Once a request is refused, Closed() is true and nothing more is
  // read or answered.
  std::vector<std::string> Take(std::string_view bytes) {
    std::vector<std::string> out;
    if (closed_) return out;
    buffer_.append(bytes);
    size_t nl;
    while (!closed_ && (nl = buffer_.find('\n')) != std::string::npos) {
      std::string line = buffer_.substr(0, nl);
      buffer_.erase(0, nl + 1);
      if (line.empty()) continue;
      out.push_back(Answer(line));
    }
    if (closed_) buffer_.clear();
    return out;
  }

  // A request was refused: the caller closes the connection.
  bool Closed() const { return closed_; }

 private:
  std::string Answer(const std::string& line) {
    // SERIALIZATION IS INSIDE THE TRY, AND THAT IS THE BUG FIX.
    //
    // reply.dump() used to sit below this block. It is the one call here most
    // likely to throw and it was the only one not covered: dump() raises
    // type_error.316 on invalid UTF-8, and `reply` carries SDK-supplied strings
    // verbatim (ControlServer.cpp: reply.error = st.error). The throw escaped
    // ServeConnection, escaped AcceptLoop, and — with no per-thread terminate
    // handler armed — ended the whole LocalSystem service without one line of
    // explanation and without the route revert. It is fixed twice over: the
    // dump is inside the try, and DumpForWire replaces bad bytes rather than
    // throwing on them (see Protocol.h for why replacing is right here).
    try {
      nlohmann::json reply;
      try {
        // The screen comes first, for every request, a read and a malformed
        // line included: the status names the session and the machine's
        // egress, which are the controller's, and a refused client gets no
        // answer but the refusal.
        // A screen that throws has identified no one.
        pipeaccess::Admission admission = pipeaccess::Admission::Unidentified;
        try {
          if (screen_) admission = screen_();
        } catch (...) {
          admission = pipeaccess::Admission::Unidentified;
        }
        if (!pipeaccess::Admitted(admission)) {
          closed_ = true;
          proto::Reply r;
          r.ok = false;
          r.in_reply_to = proto::TypeOf(nlohmann::json::parse(line, nullptr, false));
          r.error = pipeaccess::RefusalText(admission);
          reply = r;
        } else {
          const nlohmann::json request = nlohmann::json::parse(line);
          reply = handler_ ? handler_(request) : nlohmann::json::object();
        }
      } catch (const std::exception& e) {
        proto::Reply r;
        r.ok = false;
        r.error = e.what();
        reply = r;
      }
      reply["type"] = proto::msg::kReply;
      return proto::DumpForWire(reply) + "\n";
    } catch (const std::exception& e) {
      if (onSerializeFailure_) onSerializeFailure_(e.what());
    } catch (...) {
      if (onSerializeFailure_) onSerializeFailure_("non-std exception");
    }
    return std::string(proto::kUnserializableReplyJson) + "\n";
  }

  Handler handler_;
  Screen screen_;
  SerializeFailure onSerializeFailure_;
  std::string buffer_;
  bool closed_ = false;
};

}  // namespace urnw
