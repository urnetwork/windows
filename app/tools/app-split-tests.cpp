// Executable spec for per-app split tunneling's availability
// (Common/AppSplit.h): what a load of the split-tunnel driver says, what the
// service says before any load, and the three status fields that carry it to
// the app - run against the SAME header the service and the app compile, on
// any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/Common app-split-tests.cpp -o /tmp/app-split-tests && /tmp/app-split-tests
//
// The root cause it pins (windows#28): Windows refuses the unsigned driver
// (StartService fails with ERROR_INVALID_IMAGE_HASH, 577; Code Integrity logs
// 3004), the service failed open and kept only a log line, and the app drew
// per-app rules as applied. A load that fails that way is unavailable, with
// its reason, in every status.
//
// SPDX-License-Identifier: MPL-2.0

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "AppSplit.h"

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

std::string Describe(const State& state) {
  const std::string reason = ToString(state.reason);
  return std::string(ToString(state.availability)) + "/" + (reason.empty() ? "none" : reason) +
         "/" + std::to_string(state.error);
}

void CheckState(const State& got, const State& want, const std::string& what) {
  Check(got == want, what + ": got " + Describe(got) + ", want " + Describe(want));
}

// The status fields as Protocol.h's TunnelStatus names them, which the wire
// helpers are templates over.
struct Status {
  std::string app_split = "unknown";
  std::string app_split_reason;
  std::int64_t app_split_error = 0;
};

const State kUnknown{};
const State kAvailable{Availability::Available, Reason::None, 0};

void TheReportsLoad() {
  // The report: StartService refuses the unsigned driver.
  CheckState(StateAfterLoad({LoadStep::StartService, kErrorInvalidImageHash}),
             {Availability::Unavailable, Reason::NotSigned, 577},
             "StartService 577 (an unsigned driver, Code Integrity 3004) is unavailable, not signed");
  // a code integrity refusal reads the same at any step
  CheckState(StateAfterLoad({LoadStep::OpenDevice, kErrorInvalidImageHash}),
             {Availability::Unavailable, Reason::NotSigned, 577},
             "577 at another step is still the signature");
}

void CodeIntegrityPolicies() {
  CheckState(StateAfterLoad({LoadStep::StartService, kErrorDriverBlocked}),
             {Availability::Unavailable, Reason::Blocked, 1275},
             "ERROR_DRIVER_BLOCKED (blocklist, Memory integrity) is unavailable, blocked");
  CheckState(StateAfterLoad({LoadStep::StartService, kErrorSystemIntegrityPolicyViolation}),
             {Availability::Unavailable, Reason::Blocked, 4551},
             "ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION (App Control) is unavailable, blocked");
}

void NotInstalled() {
  // a release install until a Microsoft-signed driver ships (Package.wxs)
  CheckState(StateAfterLoad({LoadStep::Image, kErrorFileNotFound}),
             {Availability::Unavailable, Reason::NotInstalled, 2},
             "no SplitTunnel.sys beside the service is unavailable, not installed");
  CheckState(StateBeforeLoad(false), {Availability::Unavailable, Reason::NotInstalled, 2},
             "before any load, a missing image is already unavailable");
  CheckState(StateBeforeLoad(true), kUnknown,
             "before any load, an installed image says nothing yet");
}

void OtherFailures() {
  CheckState(StateAfterLoad({LoadStep::ServiceManager, 5}),
             {Availability::Unavailable, Reason::LoadFailed, 5},
             "OpenSCManager access denied is a failure to load, with its code");
  CheckState(StateAfterLoad({LoadStep::CreateService, 1072}),
             {Availability::Unavailable, Reason::LoadFailed, 1072},
             "a service marked for deletion is a failure to load, with its code");
  CheckState(StateAfterLoad({LoadStep::StartService, 193}),
             {Availability::Unavailable, Reason::LoadFailed, 193},
             "a driver for another architecture is a failure to load, with its code");
  CheckState(StateAfterLoad({LoadStep::OpenDevice, 2}),
             {Availability::Unavailable, Reason::LoadFailed, 2},
             "no device after the load is a failure to load, not a missing image");
}

void Loaded() {
  CheckState(StateAfterLoad({}), kAvailable, "every step succeeded: available");
  CheckState(StateAfterLoad({LoadStep::None, 0}), kAvailable, "LoadStep::None: available");
}

// Fail-open must still answer: every failed step, whatever its code, reads
// unavailable with a reason, never unknown and never available.
void EveryFailureIsUnavailable() {
  const std::vector<LoadStep> steps{LoadStep::Image, LoadStep::ServiceManager,
                                    LoadStep::CreateService, LoadStep::StartService,
                                    LoadStep::OpenDevice};
  const std::vector<std::uint32_t> errors{0, 2, 5, 193, 577, 1056, 1072, 1275, 4551, 0xE0000247u};
  for (LoadStep step : steps) {
    for (std::uint32_t error : errors) {
      const State state = StateAfterLoad({step, error});
      Check(state.availability == Availability::Unavailable && state.reason != Reason::None &&
                state.error == error,
            std::string("a load that failed at ") + ToString(step) + " with " +
                std::to_string(error) + " reads " + Describe(state));
    }
  }
}

void TheWire() {
  // every state the service reports reads back the same through the fields
  const std::vector<State> states{
      kUnknown,
      kAvailable,
      {Availability::Unavailable, Reason::NotInstalled, 2},
      {Availability::Unavailable, Reason::NotSigned, 577},
      {Availability::Unavailable, Reason::Blocked, 1275},
      {Availability::Unavailable, Reason::LoadFailed, 0xE0000247u},
  };
  for (const State& state : states) {
    Status status;
    ReportInto(status, state);
    CheckState(FromStatus(status), state, "round trip of " + Describe(state));
  }
  // the report's status on the wire
  Status reported;
  ReportInto(reported, StateAfterLoad({LoadStep::StartService, 577}));
  Check(reported.app_split == "unavailable", "the report's app_split is " + reported.app_split);
  Check(reported.app_split_reason == "driver_not_signed",
        "the report's app_split_reason is " + reported.app_split_reason);
  Check(reported.app_split_error == 577,
        "the report's app_split_error is " + std::to_string(reported.app_split_error));

  // a service too old to send the fields (TunnelStatus's defaults, or nothing)
  CheckState(FromStatus(Status{}), kUnknown, "the status defaults read as unknown");
  CheckState(FromWire("", "", 0), kUnknown, "absent fields read as unknown");
  // a spelling this build does not know draws the sheet as before
  CheckState(FromWire("degraded", "driver_not_signed", 577), kUnknown,
             "an unknown availability reads as unknown");
  // unavailable always has a reason
  CheckState(FromWire("unavailable", "driver_hvci", 577),
             {Availability::Unavailable, Reason::LoadFailed, 577},
             "an unknown reason reads as a failure to load");
  CheckState(FromWire("unavailable", "", 0), {Availability::Unavailable, Reason::LoadFailed, 0},
             "unavailable with no reason reads as a failure to load");
  // an error outside the 32 bits Windows uses reads as none
  CheckState(FromWire("unavailable", "driver_not_signed", -1),
             {Availability::Unavailable, Reason::NotSigned, 0}, "a negative error reads as none");
  CheckState(FromWire("unavailable", "driver_not_signed", 1LL << 40),
             {Availability::Unavailable, Reason::NotSigned, 0}, "a 41-bit error reads as none");
  // available carries nothing else
  CheckState(FromWire("available", "driver_not_signed", 577), kAvailable,
             "available drops a reason sent with it");

  // the spellings are the protocol's (Protocol.h TunnelStatus): pinned
  Check(std::string(ToString(Availability::Unknown)) == "unknown", "unknown's spelling");
  Check(std::string(ToString(Availability::Available)) == "available", "available's spelling");
  Check(std::string(ToString(Availability::Unavailable)) == "unavailable", "unavailable's spelling");
  Check(std::string(ToString(Reason::None)).empty(), "no reason is empty");
  Check(std::string(ToString(Reason::NotInstalled)) == "driver_not_installed",
        "not installed's spelling");
  Check(std::string(ToString(Reason::NotSigned)) == "driver_not_signed", "not signed's spelling");
  Check(std::string(ToString(Reason::Blocked)) == "driver_blocked", "blocked's spelling");
  Check(std::string(ToString(Reason::LoadFailed)) == "driver_load_failed",
        "load failed's spelling");
}

// The service overlays the state on statuses served while a connect holds the
// session lock, and the app reads it on the UI thread: both through
// std::atomic<State>, which must not take a lock of its own.
void LockFree() {
  Check(sizeof(State) == 8, "State is " + std::to_string(sizeof(State)) + " bytes, want 8");
  Check(std::atomic<State>::is_always_lock_free, "std::atomic<State> is not lock-free");
}

}  // namespace

int main() {
  TheReportsLoad();
  CodeIntegrityPolicies();
  NotInstalled();
  OtherFailures();
  Loaded();
  EveryFailureIsUnavailable();
  TheWire();
  LockFree();
  std::cout << (gFailures == 0 ? "PASS" : "FAIL") << " app-split-tests: " << gCases
            << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
