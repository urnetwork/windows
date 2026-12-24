// Per-app split tunneling's availability on this PC: whether the split-tunnel
// driver (SplitTunnel.sys) that applies per-app rules loads, and if it does
// not, why.
//
// The service decides it. Before any load it knows only whether the driver's
// image is installed (SplitTunnelClient::InstalledState, StateBeforeLoad
// below); each load a tunnel's start tries then says what happened
// (SplitTunnelClient::Open, StateAfterLoad), and every status carries the last
// answer (Protocol.h TunnelStatus app_split, app_split_reason,
// app_split_error). The app draws it on the App split rules sheet and its
// Settings row (App/AppSplitPresentation.h).
//
// Until the driver is Microsoft-signed (app/SIGNING.md), Windows refuses it:
// StartService fails with ERROR_INVALID_IMAGE_HASH (577) and Code Integrity
// logs event 3004 (windows#28). The service fails open, as a split tunnel
// must, and the tunnel still works. What it used to drop is the answer:
// excluded apps silently stayed in the tunnel while the sheet drew their rules
// as applied. Only per-app rules need the driver; route and site split rules
// are the sdk's, applied inside the tunnel, and work whatever this says.
//
// Pure (no Windows headers): the Win32 codes are spelled as numbers, so
// tools/app-split-tests.cpp runs this on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>

namespace urnw::appsplit {

// winerror.h values, as numbers.
inline constexpr std::uint32_t kErrorFileNotFound = 2;       // ERROR_FILE_NOT_FOUND
inline constexpr std::uint32_t kErrorInvalidImageHash = 577;  // ERROR_INVALID_IMAGE_HASH
inline constexpr std::uint32_t kErrorDriverBlocked = 1275;    // ERROR_DRIVER_BLOCKED
// ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION
inline constexpr std::uint32_t kErrorSystemIntegrityPolicyViolation = 4551;

enum class Availability : std::uint8_t {
  // Nothing says yet: no load was tried in this service's life and the
  // driver's image is installed, or a service too old to report it. Drawn as
  // before this existed: rules can be added.
  Unknown,
  // The driver loaded and its device opened.
  Available,
  // Per-app rules cannot take effect on this PC; the reason says why.
  Unavailable,
};

enum class Reason : std::uint8_t {
  None,
  // No SplitTunnel.sys beside urnetworkd.exe. The installer lays it down by
  // default only once a Microsoft-signed driver is staged
  // (installer/Package.wxs).
  NotInstalled,
  // Windows could not verify the driver's signature (ERROR_INVALID_IMAGE_HASH,
  // Code Integrity event 3004): a driver Microsoft has not signed, on a PC
  // without test signing.
  NotSigned,
  // A code integrity or application control policy refused it:
  // ERROR_DRIVER_BLOCKED (the vulnerable driver blocklist, Memory integrity)
  // or ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION (an App Control policy).
  Blocked,
  // Any other failure to register, start or open it; the error says which.
  LoadFailed,
};

// One byte each and the error, so std::atomic<State> is lock-free: the service
// overlays it on statuses served while a connect holds the session lock, and
// the app reads it on the UI thread.
struct State {
  Availability availability = Availability::Unknown;
  Reason reason = Reason::None;
  // The Windows error of the step that failed, 0 when none.
  std::uint32_t error = 0;
};

inline bool operator==(const State& a, const State& b) {
  return a.availability == b.availability && a.reason == b.reason && a.error == b.error;
}
inline bool operator!=(const State& a, const State& b) { return !(a == b); }

// Where a load stopped (SplitTunnelClient::Open).
enum class LoadStep : std::uint8_t {
  None,            // every step succeeded: the device is open
  Image,           // no SplitTunnel.sys beside urnetworkd.exe
  ServiceManager,  // OpenSCManager
  CreateService,   // registering the kernel service
  StartService,    // loading the driver, where Windows checks its signature
  OpenDevice,      // opening its device
};

struct LoadOutcome {
  LoadStep failedStep = LoadStep::None;
  // GetLastError() at the failed step, 0 when none failed.
  std::uint32_t error = 0;
};

// What a load says. A missing image is the installer's answer. Every other
// failure is read off its error first, whatever the step: a code integrity
// refusal means the same at any step, and anything else is a failure to load
// with its code.
inline State StateAfterLoad(LoadOutcome outcome) {
  if (outcome.failedStep == LoadStep::None) return {Availability::Available, Reason::None, 0};
  if (outcome.failedStep == LoadStep::Image) {
    return {Availability::Unavailable, Reason::NotInstalled, outcome.error};
  }
  switch (outcome.error) {
    case kErrorInvalidImageHash:
      return {Availability::Unavailable, Reason::NotSigned, outcome.error};
    case kErrorDriverBlocked:
    case kErrorSystemIntegrityPolicyViolation:
      return {Availability::Unavailable, Reason::Blocked, outcome.error};
    default:
      return {Availability::Unavailable, Reason::LoadFailed, outcome.error};
  }
}

// Before any load: a missing image is a definite answer, and an installed one
// says nothing until a load is tried.
inline State StateBeforeLoad(bool imageInstalled) {
  if (!imageInstalled) return StateAfterLoad({LoadStep::Image, kErrorFileNotFound});
  return {};
}

// ---- the wire (TunnelStatus app_split, app_split_reason, app_split_error) ----

inline const char* ToString(Availability availability) {
  switch (availability) {
    case Availability::Unknown: return "unknown";
    case Availability::Available: return "available";
    case Availability::Unavailable: return "unavailable";
  }
  return "unknown";
}

inline const char* ToString(Reason reason) {
  switch (reason) {
    case Reason::None: return "";
    case Reason::NotInstalled: return "driver_not_installed";
    case Reason::NotSigned: return "driver_not_signed";
    case Reason::Blocked: return "driver_blocked";
    case Reason::LoadFailed: return "driver_load_failed";
  }
  return "";
}

inline const char* ToString(LoadStep step) {
  switch (step) {
    case LoadStep::None: return "none";
    case LoadStep::Image: return "image";
    case LoadStep::ServiceManager: return "service_manager";
    case LoadStep::CreateService: return "create_service";
    case LoadStep::StartService: return "start_service";
    case LoadStep::OpenDevice: return "open_device";
  }
  return "none";
}

// A status's three fields read back. Absent, from a service too old to send
// them, or a spelling this build does not know, they read as unknown, which
// draws the sheet as before they existed. An unavailable answer always has a
// reason: one this build does not know reads as a failure to load, and an
// error outside the 32 bits Windows uses reads as none.
inline State FromWire(const std::string& availability, const std::string& reason,
                      std::int64_t error) {
  if (availability == ToString(Availability::Available)) {
    return {Availability::Available, Reason::None, 0};
  }
  if (availability != ToString(Availability::Unavailable)) return {};
  State state;
  state.availability = Availability::Unavailable;
  state.reason = Reason::LoadFailed;
  for (Reason known : {Reason::NotInstalled, Reason::NotSigned, Reason::Blocked}) {
    if (reason == ToString(known)) state.reason = known;
  }
  if (0 < error && error <= std::numeric_limits<std::uint32_t>::max()) {
    state.error = static_cast<std::uint32_t>(error);
  }
  return state;
}

// The availability a status reports (Protocol.h TunnelStatus), and the writer
// every status the service composes goes through. Templates over the status by
// its field names, so Protocol.h needs no part of this header.
template <class Status>
State FromStatus(const Status& status) {
  return FromWire(status.app_split, status.app_split_reason, status.app_split_error);
}
template <class Status>
void ReportInto(Status& status, const State& state) {
  status.app_split = ToString(state.availability);
  status.app_split_reason = ToString(state.reason);
  status.app_split_error = static_cast<std::int64_t>(state.error);
}

}  // namespace urnw::appsplit
