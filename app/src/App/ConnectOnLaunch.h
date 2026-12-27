// "Connect automatically when the app starts" (Settings > General, off until the
// user turns it on): the one connect a launch makes by itself, and when.
//
// Once a launch. It waits for the service's first answer, because a tunnel that
// an earlier run left up is adopted as it is, and connecting again would move the
// person off it. Then it is a press of the Connect button, with everything one
// brings: the balance gate, the connecting state while there is no network yet,
// and the notice when it fails. Nothing repeats it: not a failure, not a sleep,
// not a sign-in later in the run, and never after the person connected or
// disconnected themselves.
//
// Pure, no Windows dependencies; app/tools/connect-on-launch-tests.cpp is the
// spec. UI thread only (AppController).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

namespace urnw {

class ConnectOnLaunch {
 public:
  // The service can be slow to start with the machine. An answer later than this
  // finds a person who has long been doing something else.
  static constexpr std::int64_t kLaunchMillis = 5 * 60 * 1000;

  // The app started: the setting as it was then, and whether it is signed in. A
  // clock that counts sleep, so a launch the machine slept through is over.
  void Launched(bool setting, bool signedIn, std::int64_t nowMillis) {
    waiting_ = setting && signedIn;
    launchedAtMillis_ = nowMillis;
  }

  // The person connected or disconnected themselves, or signed out: the launch
  // has nothing left to decide.
  void Cancel() { waiting_ = false; }

  // The service said whether a session runs. True when this launch connects now,
  // which it says once.
  bool Answered(bool sessionRuns, std::int64_t nowMillis) {
    if (!waiting_) return false;
    waiting_ = false;
    return !sessionRuns && nowMillis - launchedAtMillis_ <= kLaunchMillis;
  }

 private:
  bool waiting_ = false;
  std::int64_t launchedAtMillis_ = 0;
};

}  // namespace urnw
