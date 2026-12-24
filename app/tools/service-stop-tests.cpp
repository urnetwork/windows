// Executable spec for the system stop (owner decision 2026-12-18, "Yes, admin
// stop lifts it"; Service/ServiceStop.h, the sdk's ServiceStopIsSystemStop).
// An administrator's stop of the service (the service manager's stop control)
// lifts the kill switch's floor and suspends the switch until the user
// connects; a shutdown or restart of the machine, an update and a stop with no
// control keep the 12-16 lockdown floor (Service/TeardownPolicy.h).
//
// The root cause before: the service manager's stop and its shutdown were one
// case in HandlerEx, and every stop reached the teardown as the user's own
// (TeardownKind::Disconnect) with the kill switch as it was kept, so with the
// switch on an administrator who stopped the service to get the machine back
// on the network found it blocked, at once and again at every start, until
// `urnetworkd revert`. These pin how the service reads the stop into the sdk
// rule's inputs and what each stop leaves the firewall at;
// tests/system_stop_test.go compiles this and reads the call sites.
//
// SPDX-License-Identifier: MPL-2.0
#include <cstdint>
#include <iostream>
#include <string>

#include "ServiceStop.h"
#include "TeardownPolicy.h"

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    // flushed: a negative control may end the process before main returns
    std::cout << "  FAIL " << what << std::endl;
  }
}

servicestop::StopFacts AdministratorsStop() {
  servicestop::StopFacts facts;
  facts.control = servicestop::kControlStop;
  return facts;
}

// The floor the stop's teardown leaves a captured session with the kill switch
// on: the user's own stop's row (RevertMachineStateLocked's Disconnect), with
// the switch as a system stop leaves it in force.
TeardownFloor FloorAfterStop(bool systemStop) {
  return FloorAfterTeardown(TeardownKind::Disconnect,
                            KillSwitchInForce(/*killSwitchOn=*/true, systemStop),
                            /*policyInForce=*/true, /*hadRoutes=*/true);
}

// The administrator's stop reads as a stop request and nothing else, the inputs
// the sdk rule answers a system stop for (sdk vpn_system_stop_test.go
// TestServiceStopIsSystemStopOnlyForTheAdministratorsStop), and its teardown
// lifts the floor and the orphaned hold's with the kill switch on.
void TestTheAdministratorsStopLiftsTheFloor() {
  const servicestop::StopInputs inputs = servicestop::InputsFor(AdministratorsStop());
  Check(inputs.stopRequested, "the service manager's stop is a stop request");
  Check(!inputs.systemShuttingDown && !inputs.restarting && !inputs.updating,
        "the service manager's stop alone is no shutdown, restart or update");
  Check(FloorAfterStop(/*systemStop=*/true) == TeardownFloor::Lift,
        "the system stop lifts the floor with the kill switch on");
  Check(FloorAfterOrphanedHold(KillSwitchInForce(true, true), true) == TeardownFloor::Lift,
        "...and a floor it finds held is lifted too");
  Check(!KillSwitchInForce(true, true) && !KillSwitchInForce(false, true),
        "the kill switch holds nothing while the system stop holds");
  Check(KillSwitchInForce(true, false) && !KillSwitchInForce(false, false),
        "without a system stop the kill switch is the user's");
}

// The machine shutting down or restarting: the shutdown or preshutdown control,
// or the service manager's stop while the session shuts down. No system stop,
// so the lockdown floor holds across the restart.
void TestAShutdownOrRestartOfTheMachineKeepsTheFloor() {
  for (const uint32_t control : {servicestop::kControlShutdown, servicestop::kControlPreshutdown}) {
    servicestop::StopFacts facts;
    facts.control = control;
    const servicestop::StopInputs inputs = servicestop::InputsFor(facts);
    Check(!inputs.stopRequested && inputs.systemShuttingDown,
          std::string("the ") + servicestop::ControlName(control) +
              " control is the machine shutting down");
  }
  servicestop::StopFacts session = AdministratorsStop();
  session.sessionShuttingDown = true;
  Check(servicestop::InputsFor(session).systemShuttingDown,
        "a stop while the session shuts down is the machine shutting down");
  Check(FloorAfterStop(/*systemStop=*/false) == TeardownFloor::Arm,
        "a stop that is no system stop keeps the lockdown floor with the kill switch on");
}

// An update: Windows Installer runs (the in-app updater's msiexec, or one by
// hand) when its StopServices or the Restart Manager stops the service. No
// system stop: the new version's service adopts the floor.
void TestAnUpdateKeepsTheFloor() {
  servicestop::StopFacts update = AdministratorsStop();
  update.installerRunning = true;
  const servicestop::StopInputs inputs = servicestop::InputsFor(update);
  Check(inputs.stopRequested && inputs.updating,
        "the installer's stop is a stop request during an update");
  Check(std::wstring(servicestop::kInstallerMutexName) == L"Global\\_MSIExecute",
        "the installer is read from Windows Installer's _MSIExecute mutex");
}

// No control (the console's ^C, the service's own restart, a crash) is no stop
// request; and the service manager has no restart control.
void TestNoControlIsNoStopRequest() {
  const servicestop::StopInputs none = servicestop::InputsFor(servicestop::StopFacts{});
  Check(!none.stopRequested && !none.systemShuttingDown && !none.restarting && !none.updating,
        "no control is no stop request");
  servicestop::StopFacts other;
  other.control = 0x00000004;  // SERVICE_CONTROL_INTERROGATE
  Check(!servicestop::InputsFor(other).stopRequested, "another control is no stop request");
  Check(!servicestop::InputsFor(AdministratorsStop()).restarting,
        "a stop is never read as a restart on windows");
}

// The log line names every fact the decision read.
void TestTheLogLineNamesEveryFact() {
  Check(servicestop::Describe(AdministratorsStop()) ==
            "control=stop session_shutting_down=0 installer_running=0",
        "the administrator's stop's line");
  servicestop::StopFacts update = AdministratorsStop();
  update.installerRunning = true;
  Check(servicestop::Describe(update) == "control=stop session_shutting_down=0 installer_running=1",
        "an update's line");
}

}  // namespace

int main() {
  TestTheAdministratorsStopLiftsTheFloor();
  TestAShutdownOrRestartOfTheMachineKeepsTheFloor();
  TestAnUpdateKeepsTheFloor();
  TestNoControlIsNoStopRequest();
  TestTheLogLineNamesEveryFact();
  std::cout << (gCases - gFailures) << "/" << gCases << " service stop checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
