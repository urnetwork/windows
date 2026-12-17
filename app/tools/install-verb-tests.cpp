// Executable spec for the service's restart-on-failure policy (Service/
// InstallVerb.h): the handle the self-restart opens before re-applying the
// failure actions must carry SERVICE_START whenever an action is a restart,
// or ChangeServiceConfig2W refuses the write and the self-restart never arms;
// and the scm restarts a service that keeps stopping at the sdk's tunnel
// restart pace (TunnelStartBackoff: 5 s doubling to 5 min), not at a fixed
// minute forever. Runs against the SAME header the service compiles, on any
// C++20 host.
//
//   c++ -std=c++20 -I ../src/Service install-verb-tests.cpp -o /tmp/install-verb-tests && /tmp/install-verb-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <iostream>
#include <iterator>
#include <string>

#include "InstallVerb.h"

using namespace urnw::install;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

}  // namespace

int main() {
  // winsvc.h values (main.cpp static_asserts the same pair)
  Check(kServiceChangeConfigAccess == 0x0002, "SERVICE_CHANGE_CONFIG value");
  Check(kServiceStartAccess == 0x0010, "SERVICE_START value");

  Check(RestartsIndefinitely(), "the last failure action restarts");
  Check(AnyFailureActionRestarts(), "a failure action restarts");
  Check((FailureActionsAccess() & kServiceChangeConfigAccess) != 0,
        "failure-action access includes SERVICE_CHANGE_CONFIG");
  Check((FailureActionsAccess() & kServiceStartAccess) != 0,
        "failure-action access includes SERVICE_START, which "
        "ChangeServiceConfig2W requires for SC_ACTION_RESTART");

  // The sdk's TunnelStartBackoff defaults (sdk tunnel_start_backoff.go): the
  // first wait 5 s, each failure in a row doubles it, up to 5 min; a run that
  // stays up 5 min starts over. The service's selftest checks the same table
  // against the sdk itself; this pins the literal schedule on any host.
  {
    const unsigned long expectedDelayMs[] = {5000, 10000, 20000, 40000,
                                             80000, 160000, 300000};
    bool same = std::size(kFailureActions) == std::size(expectedDelayMs);
    for (std::size_t i = 0; same && i < std::size(expectedDelayMs); ++i)
      same = kFailureActions[i].restart &&
             kFailureActions[i].delayMs == expectedDelayMs[i];
    Check(same, "the failure actions are the sdk's restart schedule: 5, 10, "
                "20, 40, 80, 160, 300 s, the last repeated");
    Check(kFailureResetPeriodSeconds == 300 + 300,
          "the scm's count resets after the sdk's stable uptime (5 min) past "
          "its longest wait (5 min), so a run after the longest wait must stay "
          "up 5 min to start the schedule over");
  }

  // A service that stops 2 s after every start, as the 2026-12-15 iOS tunnel
  // did: the scm's restarts in 12 minutes, its count reset only after the reset
  // period with no failure. At a fixed minute (the old 5, 10, 60 s table) the
  // loop never slows past one start a minute.
  {
    const unsigned long long windowMs = 12ULL * 60 * 1000;
    const unsigned long long runMs = 2000;
    unsigned long long nowMs = 0;
    unsigned long long lastFailureMs = 0;
    bool anyFailure = false;
    std::size_t failureCount = 0;
    int starts = 0;
    while (nowMs < windowMs) {
      ++starts;
      nowMs += runMs;
      if (anyFailure &&
          kFailureResetPeriodSeconds * 1000ULL <= nowMs - lastFailureMs) {
        failureCount = 0;
      }
      anyFailure = true;
      lastFailureMs = nowMs;
      const std::size_t slot = failureCount < std::size(kFailureActions)
                                   ? failureCount
                                   : std::size(kFailureActions) - 1;
      ++failureCount;
      nowMs += kFailureActions[slot].delayMs;
    }
    Check(starts == 8,
          "a service that stops as it starts is started 8 times in 12 minutes, "
          "the sdk's pace, got " + std::to_string(starts));
  }

  std::cout << (gCases - gFailures) << "/" << gCases << " passed\n";
  return gFailures == 0 ? 0 : 1;
}
