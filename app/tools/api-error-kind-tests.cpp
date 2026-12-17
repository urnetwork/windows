// Executable spec for how the app reads the sdk's kinds of a failed api call
// (App/ApiErrorKind.h): what a screen does about each kind, the lines every
// screen shares, the gate that holds a new attempt while a first copy may
// still run or the server asked to wait, and when a keyed call says it is
// still working. The kinds themselves are the sdk's (urnet::apiErrorKindFor),
// tested there. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App api-error-kind-tests.cpp -o /tmp/api-error-kind-tests && /tmp/api-error-kind-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <iostream>
#include <string>

#include "ApiErrorKind.h"

using namespace urnw::apierror;
using std::chrono::milliseconds;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

RetryGateSettings SpecGateSettings() {
  return RetryGateSettings{.inProgressWaitMillis = 5000, .retryShortlyFloorMillis = 1000};
}

void TestEachKindsReaction() {
  Check(ReactionFor("") == Reaction::None, "no failure: nothing to do");
  Check(ReactionFor(kOutcomeUnknown) == Reaction::Recheck,
        "outcome_unknown: re-check the state before saying anything failed");
  Check(ReactionFor(kInProgress) == Reaction::WaitThenRecheck,
        "in_progress: wait, then re-check; no new attempt at once");
  Check(ReactionFor(kNotSent) == Reaction::SignInAgain, "not_sent: sign in again");
  Check(ReactionFor(kRetryShortly) == Reaction::Busy, "retry_shortly: busy");
  Check(ReactionFor(kFailed) == Reaction::Failed, "failed: the screen's usual line");
  Check(ReactionFor("a_kind_from_a_newer_sdk") == Reaction::Failed,
        "a kind this build does not know: the screen's usual line");
  Check(MayHaveTakenEffect(kOutcomeUnknown) && MayHaveTakenEffect(kInProgress),
        "an unknown outcome and one in progress may have taken effect");
  Check(!MayHaveTakenEffect(kNotSent) && !MayHaveTakenEffect(kRetryShortly) &&
            !MayHaveTakenEffect(kFailed) && !MayHaveTakenEffect(""),
        "not_sent, retry_shortly, failed and none did not");
  Check(std::string(kRecheckUnknown) == kOutcomeUnknown,
        "a re-check's unknown outcome is the kind's value, as in the sdk");
}

void TestTheSharedLines() {
  Check(SharedKeyFor(kRetryShortly) == std::string("api_error_busy"), "busy");
  Check(SharedKeyFor(kNotSent) == std::string("api_error_sign_in_again"), "sign in again");
  Check(SharedKeyFor(kOutcomeUnknown) == nullptr && SharedKeyFor(kInProgress) == nullptr &&
            SharedKeyFor(kFailed) == nullptr && SharedKeyFor("") == nullptr,
        "every other kind: the screen's own line");
  Check(std::string(kStillWorkingKey) == "still_working", "still working, beside a keyed call's spinner");
}

void TestTheGateWaitsOutRetryShortly() {
  RetryGate gate(SpecGateSettings());
  const auto t0 = RetryGate::Clock::time_point{} + std::chrono::hours(1);
  Check(gate.IsOpen(t0), "a new gate is open");
  gate.Note(ApiFailure{.kind = kRetryShortly, .retryAfterMillis = 1500}, t0);
  Check(!gate.IsOpen(t0 + milliseconds(1499)), "retry_shortly with 1500 ms: closed at +1499 ms");
  Check(gate.IsOpen(t0 + milliseconds(1500)), "retry_shortly with 1500 ms: open at +1500 ms");
  gate.Note(ApiFailure{.kind = kRetryShortly, .retryAfterMillis = 0}, t0);
  Check(!gate.IsOpen(t0 + milliseconds(999)) && gate.IsOpen(t0 + milliseconds(1000)),
        "retry_shortly with no Retry-After: the floor");
  gate.Note(ApiFailure{.kind = kRetryShortly, .retryAfterMillis = 10}, t0);
  Check(!gate.IsOpen(t0 + milliseconds(999)), "a Retry-After under the floor: the floor");
}

void TestTheGateWaitsWhileAFirstCopyMayRun() {
  RetryGate gate(SpecGateSettings());
  const auto t0 = RetryGate::Clock::time_point{} + std::chrono::hours(1);
  gate.Note(ApiFailure{.kind = kInProgress, .retryAfterMillis = 0}, t0);
  Check(!gate.IsOpen(t0 + milliseconds(4999)), "in_progress: closed for the in-progress wait");
  Check(gate.IsOpen(t0 + milliseconds(5000)), "in_progress: open after it");
  Check(gate.RemainingMillis(t0 + milliseconds(1000)) == 4000, "the wait left counts down");
  gate.Note(ApiFailure{.kind = kInProgress, .retryAfterMillis = 8000}, t0);
  Check(!gate.IsOpen(t0 + milliseconds(7999)), "in_progress with a longer Retry-After waits it");
}

void TestTheGateNeverHoldsAnythingElse() {
  RetryGate gate(SpecGateSettings());
  const auto t0 = RetryGate::Clock::time_point{} + std::chrono::hours(1);
  for (const char* kind : {kFailed, kOutcomeUnknown, kNotSent, ""}) {
    gate.Note(ApiFailure{.kind = kInProgress, .retryAfterMillis = 0}, t0);
    gate.Note(ApiFailure{.kind = kind, .retryAfterMillis = 3000}, t0);
    Check(gate.IsOpen(t0), std::string("a later ") + (*kind ? kind : "answer") + " opens the gate");
  }
  gate.Note(ApiFailure{.kind = kInProgress, .retryAfterMillis = 0}, t0);
  gate.Clear();
  Check(gate.IsOpen(t0), "Clear opens it");
  RetryGate defaults;
  defaults.Note(ApiFailure{.kind = kInProgress, .retryAfterMillis = 0}, t0);
  Check(!defaults.IsOpen(t0 + milliseconds(4999)) && defaults.IsOpen(t0 + milliseconds(5000)),
        "the default in-progress wait is five seconds");
  Check(DefaultRetryGateSettings().retryShortlyFloorMillis == 1000,
        "the default floor is the server's one second");
}

void TestStillWorking() {
  const auto t0 = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
  const auto settings = DefaultKeyedCallProgressSettings();
  Check(settings.stillWorkingAfterMillis == 10000, "after about 10 s (owner decision 8)");
  Check(!ShowStillWorking(true, t0, t0 + milliseconds(9999), settings), "not before");
  Check(ShowStillWorking(true, t0, t0 + milliseconds(10000), settings), "at 10 s");
  Check(!ShowStillWorking(false, t0, t0 + milliseconds(60000), settings),
        "never once the call answered");
}

}  // namespace

int main() {
  TestEachKindsReaction();
  TestTheSharedLines();
  TestTheGateWaitsOutRetryShortly();
  TestTheGateWaitsWhileAFirstCopyMayRun();
  TestTheGateNeverHoldsAnythingElse();
  TestStillWorking();
  std::cout << (gCases - gFailures) << "/" << gCases << " api error kind checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
