// Executable spec for the one connect a launch makes by itself
// (App/ConnectOnLaunch.h): once, on the service's first answer, and only for a
// signed-in launch with the switch on.
//
//   c++ -std=c++20 -I ../src/App connect-on-launch-tests.cpp -o /tmp/connect-on-launch-tests && /tmp/connect-on-launch-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "ConnectOnLaunch.h"

using urnw::ConnectOnLaunch;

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

constexpr std::int64_t kStart = 1000;

ConnectOnLaunch Launched(bool setting, bool signedIn) {
  ConnectOnLaunch launch;
  launch.Launched(setting, signedIn, kStart);
  return launch;
}

}  // namespace

int main() {
  {
    ConnectOnLaunch launch = Launched(true, true);
    Check(launch.Answered(false, kStart + 10), "the switch on and no session: the launch connects");
    Check(!launch.Answered(false, kStart + 20), "once: a later pass that finds none connects nothing");
  }
  {
    ConnectOnLaunch launch = Launched(false, true);
    Check(!launch.Answered(false, kStart + 10), "the switch off");
  }
  {
    // the sign-in that follows is not the launch
    ConnectOnLaunch launch = Launched(true, false);
    Check(!launch.Answered(false, kStart + 10), "signed out at the launch");
  }
  {
    ConnectOnLaunch launch = Launched(true, true);
    Check(!launch.Answered(true, kStart + 10), "a tunnel an earlier run left up stays as it is");
    Check(!launch.Answered(false, kStart + 20), "and when it ends later, nothing connects");
  }
  {
    ConnectOnLaunch launch = Launched(true, true);
    launch.Cancel();
    Check(!launch.Answered(false, kStart + 10), "the person connected, disconnected or signed out first");
  }
  {
    // the service came up a while after the app
    ConnectOnLaunch launch = Launched(true, true);
    Check(launch.Answered(false, kStart + ConnectOnLaunch::kLaunchMillis), "a slow service");
  }
  {
    ConnectOnLaunch launch = Launched(true, true);
    Check(!launch.Answered(false, kStart + ConnectOnLaunch::kLaunchMillis + 1),
          "an answer long after the launch, as after a sleep");
    Check(!launch.Answered(false, kStart + 10), "and none after it");
  }
  Check(!ConnectOnLaunch().Answered(false, 0), "nothing before the launch is told");
  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
