// When the dialog for a private input stands over the app, and when what is typed in it is
// thrown away. A value belongs to the one request it was typed for: another request, a
// locked session, a sign-out and another sidecar each end it. Whether a request still
// stands is its controller's to say.
//
// Pure and header-only: tools/sidecar-settings-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <utility>

namespace urnw::sidecar::settings {

class PrivateInputRules {
 public:
  // What the controller says: the request whose turn it is, or that the last one ended
  // without the person's word.
  struct Now {
    std::string requestId;
    bool hasEnded = false;
  };
  enum class Shows { Nothing, Request, Ended };

  // Each of these answers whether the fields are emptied.
  bool OnSnapshot(Now now) {
    const bool isOther = now.requestId != now_.requestId;
    now_ = std::move(now);
    if (isOther) answered_.clear();
    return isOther;
  }
  // The person signed in or out, or the daemon gave another sidecar.
  bool OnHost() {
    now_ = {};
    answered_.clear();
    return true;
  }
  bool SetLocked(bool locked) {
    locked_ = locked;
    return locked;
  }
  // Submit or Cancel: the request is off the screen before the controller says so.
  bool OnAnswered() {
    answered_ = now_.requestId;
    return true;
  }
  // The controller had no use for that answer: the request may have changed under it. It
  // comes back, and with nothing typed.
  void OnNotTaken(const std::string& requestId) {
    if (answered_ == requestId) answered_.clear();
  }

  Shows shows() const {
    if (locked_) return Shows::Nothing;
    if (!now_.requestId.empty()) return now_.requestId == answered_ ? Shows::Nothing : Shows::Request;
    return now_.hasEnded ? Shows::Ended : Shows::Nothing;
  }
  // Which dialog that is, "" for none. Each request has one of its own: a press meant for
  // the last one can't reach the next.
  std::string dialog() const {
    switch (shows()) {
      case Shows::Request:
        return "request " + now_.requestId;
      case Shows::Ended:
        return "ended";
      case Shows::Nothing:
        break;
    }
    return {};
  }

 private:
  Now now_;
  // the request that was answered, while the snapshot without it is still to come
  std::string answered_;
  bool locked_ = false;
};

}  // namespace urnw::sidecar::settings
