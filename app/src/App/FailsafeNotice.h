// The balloon for the one stop nobody asked for: the service's failsafe turned
// the tunnel off by itself. It is said once for each stop. The service repeats
// its reason in every status until the next start or stop, and answers it again
// after the app restarts or the control pipe reconnects, where the same stop is
// not news. Every start comes from the app, so a status that no longer carries a
// failsafe reason is seen before the next stop.
//
// Only the service knows the reason. A status the app makes itself, when the
// pipe drops or a session's location changes, says nothing of it.
//
// Pure standard C++ (tools/failsafe-notice-tests.cpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

namespace urnw {

class FailsafeNotice {
 public:
  // `announced`: the last stop has been said, kept across a restart of the app.
  explicit FailsafeNotice(bool announced = false) : announced_(announced) {}

  // A status, the service's own or the app's, and whether its reason is a
  // failsafe's. True when the stop is to be said now.
  bool Observe(bool fromService, bool failsafe) {
    if (!fromService) return false;
    const bool says = failsafe && !announced_;
    announced_ = failsafe;
    return says;
  }

  bool announced() const { return announced_; }

 private:
  bool announced_;
};

}  // namespace urnw
