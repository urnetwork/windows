// What stopped the service: an administrator's stop, or anything else (owner
// decision 2026-12-18, "Yes, admin stop lifts it"; the sdk's
// ServiceStopIsSystemStop, vpn_system_stop.go).
//
// The administrator's stop is the system stop on windows, as Android's VPN
// settings are on android: the service manager's stop control (the Services
// console, `sc stop`, `net stop`, Stop-Service) with the kill switch on lifts
// the armed floor and the persistent floor, which the 12-16 lockdown otherwise
// keeps (TeardownPolicy.h), and the kill switch holds nothing until the user
// connects in the app (TunnelController::SystemStop). Every other way the
// service stops keeps the floor:
//   - the machine shutting down or restarting: the service manager's shutdown
//     control (or preshutdown, for a service that accepts it), or a stop while
//     the session is shutting down (GetSystemMetrics SM_SHUTTINGDOWN);
//   - an update: Windows Installer is running an install (its _MSIExecute
//     mutex is held for the whole InstallExecuteSequence), which is the
//     in-app updater's msiexec and an install by hand alike, and stops this
//     service from StopServices, or from the Restart Manager's shutdown in
//     InstallValidate; the new version's service adopts the floor;
//   - a crash, a kill or the service's own restart (SelfRestart): no control
//     at all, so no stop request;
//   - the console's ^C (a developer run): no service manager control either.
// The service manager has no restart control: a restart by hand
// (Restart-Service) is a stop and a start, and its stop is the
// administrator's.
//
// main.cpp records the control (HandlerEx), reads the session and the
// installer after the stop event, and asks the sdk's rule with InputsFor's
// answer. A fact it cannot read keeps the floor: no control is no request, and
// an installer mutex it cannot open for any reason but its absence counts as
// an installer running.
//
// Pure, header-only and free of Windows headers: tools/service-stop-tests.cpp
// pins it on any host (tests/system_stop_test.go), and the selftest on this
// one.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

namespace urnw::servicestop {

// The service manager's control codes this reads, restated without winsvc.h
// (as InstallVerb.h restates its states). main.cpp, which sees both, pins each
// against the real constant.
inline constexpr uint32_t kControlStop = 0x00000001;         // SERVICE_CONTROL_STOP
inline constexpr uint32_t kControlShutdown = 0x00000005;     // SERVICE_CONTROL_SHUTDOWN
inline constexpr uint32_t kControlPreshutdown = 0x0000000F;  // SERVICE_CONTROL_PRESHUTDOWN

// Windows Installer's mutex, held while an install runs its execute sequence.
inline constexpr wchar_t kInstallerMutexName[] = L"Global\\_MSIExecute";

// What the service manager, the session and Windows Installer say at the stop.
struct StopFacts {
  // The control that stopped the service; 0 for none (the console, a direct
  // call).
  uint32_t control = 0;
  // GetSystemMetrics(SM_SHUTTINGDOWN): the session is shutting down.
  bool sessionShuttingDown = false;
  // Windows Installer's mutex exists (kInstallerMutexName).
  bool installerRunning = false;
};

// The sdk rule's inputs (ServiceStopIsSystemStop).
struct StopInputs {
  bool stopRequested = false;
  bool systemShuttingDown = false;
  bool restarting = false;
  bool updating = false;
};

inline StopInputs InputsFor(const StopFacts& facts) {
  StopInputs inputs;
  inputs.stopRequested = facts.control == kControlStop;
  inputs.systemShuttingDown = facts.control == kControlShutdown ||
                              facts.control == kControlPreshutdown || facts.sessionShuttingDown;
  // no restart control on windows (above)
  inputs.restarting = false;
  inputs.updating = facts.installerRunning;
  return inputs;
}

inline const char* ControlName(uint32_t control) {
  switch (control) {
    case 0: return "none";
    case kControlStop: return "stop";
    case kControlShutdown: return "shutdown";
    case kControlPreshutdown: return "preshutdown";
  }
  return "other";
}

// One line for the log: every fact the decision read.
inline std::string Describe(const StopFacts& facts) {
  return std::string("control=") + ControlName(facts.control) +
         " session_shutting_down=" + (facts.sessionShuttingDown ? "1" : "0") +
         " installer_running=" + (facts.installerRunning ? "1" : "0");
}

}  // namespace urnw::servicestop
