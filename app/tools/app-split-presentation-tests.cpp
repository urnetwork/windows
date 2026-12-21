// Executable spec for the App split rules sheet's and its Settings row's words
// for per-app split tunneling's availability (App/AppSplitPresentation.h) - run
// against the SAME header the app compiles, on any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App -I ../src/Common app-split-presentation-tests.cpp -o /tmp/app-split-presentation-tests && /tmp/app-split-presentation-tests
//
// The root cause it pins (windows#28): the sheet offered and drew per-app
// rules on a PC where the driver that applies them does not load, with no word
// of why. While per-app split tunneling is unavailable the summary says so, and
// why. What the rows offer and draw meanwhile is the sdk's
// (AppSplitViewController; sdk TestSplitTunnelWindowsUnavailableKeepsRules).
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "AppSplitPresentation.h"

using namespace urnw::appsplit;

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

std::string Str(const char* text) { return text ? std::string(text) : std::string("(none)"); }

const State kNotInstalled = StateBeforeLoad(false);
const State kNotSigned = StateAfterLoad({LoadStep::StartService, kErrorInvalidImageHash});
const State kBlocked = StateAfterLoad({LoadStep::StartService, kErrorDriverBlocked});
const State kLoadFailed = StateAfterLoad({LoadStep::CreateService, 5});

void TheSummarySaysWhy() {
  // not installed (a release install today) and refused for its signature say
  // it is coming once the driver is signed
  for (const State& state : {kNotInstalled, kNotSigned}) {
    const Notice notice = NoticeFor(state);
    Check(notice.shown, std::string(ToString(state.reason)) + ": no notice");
    Check(Str(notice.titleKey) == "app_split_unavailable",
          std::string(ToString(state.reason)) + ": title " + Str(notice.titleKey));
    Check(Str(notice.noteKey) == "app_split_unavailable_unsigned_note",
          std::string(ToString(state.reason)) + ": note " + Str(notice.noteKey));
  }
  // a policy or any other failure says Windows did not load it
  for (const State& state : {kBlocked, kLoadFailed}) {
    const Notice notice = NoticeFor(state);
    Check(notice.shown, std::string(ToString(state.reason)) + ": no notice");
    Check(Str(notice.titleKey) == "app_split_unavailable",
          std::string(ToString(state.reason)) + ": title " + Str(notice.titleKey));
    Check(Str(notice.noteKey) == "app_split_unavailable_blocked_note",
          std::string(ToString(state.reason)) + ": note " + Str(notice.noteKey));
  }
}

// Available, and unknown (no load tried yet, or a service too old to say),
// show no notice.
void AvailableAndUnknownSayNothing() {
  for (const State& state : {StateAfterLoad({}), State{}}) {
    Check(!NoticeFor(state).shown, std::string(ToString(state.availability)) + ": a notice shows");
  }
}

}  // namespace

int main() {
  TheSummarySaysWhy();
  AvailableAndUnknownSayNothing();
  std::cout << (gFailures == 0 ? "PASS" : "FAIL") << " app-split-presentation-tests: " << gCases
            << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
