// Executable spec for the failsafe stop's balloon (App/FailsafeNotice.h): once
// for each stop, whatever repeats it. Run against the header the app compiles,
// on any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App failsafe-notice-tests.cpp -o /tmp/failsafe && /tmp/failsafe
//
// tests/failsafe_notice_test.go runs it, with negative controls that rewrite a
// copy of the header, and pins AppController's use of it.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "FailsafeNotice.h"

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

constexpr bool kService = true;
constexpr bool kApp = false;
constexpr bool kFailsafe = true;
constexpr bool kOther = false;

// The reason is in every status until the next start.
void TestOnceAStop() {
  urnw::FailsafeNotice notice;
  Check(!notice.Observe(kService, kOther), "up");
  Check(notice.Observe(kService, kFailsafe), "stopping");
  Check(!notice.Observe(kService, kFailsafe), "stopped");
  Check(!notice.Observe(kService, kFailsafe), "and again");
}

// A start clears the reason, so the next stop is another.
void TestTheNextStopIsSaid() {
  urnw::FailsafeNotice notice;
  Check(notice.Observe(kService, kFailsafe), "stopped");
  Check(!notice.Observe(kService, kOther), "starting");
  Check(notice.Observe(kService, kFailsafe), "stopped again");
}

// The app's own statuses carry no reason: the pipe dropped and came back, with
// the service there all along.
void TestTheAppsOwnStatusSaysNothing() {
  urnw::FailsafeNotice notice;
  Check(notice.Observe(kService, kFailsafe), "stopped");
  Check(!notice.Observe(kApp, kOther), "the pipe dropped");
  Check(!notice.Observe(kService, kFailsafe), "the pipe is back: the same stop");
}

// The app restarted: the first status carries the reason of a stop it said.
void TestARestartOfTheAppSaysNothingAgain() {
  urnw::FailsafeNotice first;
  Check(first.Observe(kService, kFailsafe), "stopped");
  urnw::FailsafeNotice said(first.announced());
  Check(!said.Observe(kService, kFailsafe), "the app restarted");
  Check(!said.Observe(kService, kOther), "starting");
  Check(said.Observe(kService, kFailsafe), "the next stop");

  urnw::FailsafeNotice up;
  Check(!up.Observe(kService, kOther), "up");
  urnw::FailsafeNotice unsaid(up.announced());
  Check(unsaid.Observe(kService, kFailsafe), "stopped while the app was not running");

  // the service restarted too, and has no reason any more
  urnw::FailsafeNotice service(true);
  Check(!service.Observe(kService, kOther) && !service.announced(), "nothing to say");
}

}  // namespace

int main() {
  const struct {
    const char* name;
    void (*run)();
  } tests[] = {
      {"once a stop", TestOnceAStop},
      {"the next stop is said", TestTheNextStopIsSaid},
      {"the app's own status says nothing", TestTheAppsOwnStatusSaysNothing},
      {"a restart of the app says nothing again", TestARestartOfTheAppSaysNothingAgain},
  };
  for (const auto& test : tests) {
    const int before = gFailures;
    test.run();
    std::cout << (gFailures == before ? "ok   " : "FAIL ") << test.name << "\n";
  }
  std::cout << gCases << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
