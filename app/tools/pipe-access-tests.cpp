// Executable spec for who may use the service's control pipe
// (Common/PipeAccess.h): the admission of every kind of client, the
// controller the service serves and when another Windows user may take it
// over, and that a check at connect never changes it. Plain data, no Windows:
//
//   c++ -std=c++20 -I ../src/Common pipe-access-tests.cpp -o /tmp/pipe-access-tests && /tmp/pipe-access-tests
//
// The SIDs are synthetic (S-1-5-21-1-2-3-*), not any machine's.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "PipeAccess.h"

using namespace urnw::pipeaccess;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "FAIL: " << what << "\n";
  }
}

void CheckAdmission(Admission got, Admission want, const std::string& what) {
  Check(got == want, what + ": got " + ToString(got) + ", want " + ToString(want));
}

constexpr const char* kUserA = "S-1-5-21-1-2-3-1001";
constexpr const char* kUserB = "S-1-5-21-1-2-3-1002";
constexpr const char* kAdmin = "S-1-5-21-1-2-3-500";
constexpr const char* kSystem = "S-1-5-18";
constexpr const char* kServiceAccount = "S-1-5-20";

// A standard user at the console or over remote desktop, unelevated.
ClientIdentity Interactive(const char* sid, uint32_t session) {
  ClientIdentity c;
  c.user_sid = sid;
  c.session_id = session;
  c.interactive = true;
  return c;
}

ClientIdentity System() {
  ClientIdentity c;
  c.user_sid = kSystem;
  c.session_id = 0;
  c.local_system = true;
  return c;
}

// An elevated administrator: over ssh, in session 0, not interactive.
ClientIdentity ElevatedAdminOverSsh() {
  ClientIdentity c;
  c.user_sid = kAdmin;
  c.session_id = 0;
  c.administrator = true;
  return c;
}

ServiceActivity Idle() { return {}; }

ServiceActivity Tunnel() {
  ServiceActivity a;
  a.tunnel_session = true;
  return a;
}

ServiceActivity Provider() {
  ServiceActivity a;
  a.provider_running = true;
  return a;
}

ServiceActivity Firewall() {
  ServiceActivity a;
  a.firewall_in_force = true;
  return a;
}

// The report's case: the user's app drives a live tunnel, and another standard
// user of the machine, signed in to their own session, connects and sends
// stop_tunnel, set_kill_switch and logout. Refused, whatever it sends.
void TestAnotherUserIsRefusedWhileTheControllersSessionRuns() {
  Gate gate;
  CheckAdmission(gate.Admit(Interactive(kUserA, 1), Idle()), Admission::Controller,
                 "the first interactive user");
  Check(gate.Controller() == kUserA, "the first interactive user becomes the controller");
  for (const ServiceActivity& held : {Tunnel(), Provider(), Firewall()}) {
    CheckAdmission(gate.Admit(Interactive(kUserB, 2), held), Admission::OtherUserInControl,
                   "another user while the controller's session, provider or floor is held");
    // the same user in the controller's own session (runas /user:B in A's desktop)
    CheckAdmission(gate.Admit(Interactive(kUserB, 1), held), Admission::OtherUserInControl,
                   "another user in the controller's own session");
    Check(gate.Controller() == kUserA, "a refused user does not take the service");
  }
  CheckAdmission(gate.Admit(Interactive(kUserA, 1), Tunnel()), Admission::Controller,
                 "the controller reconnecting to its own session");
}

// A service account, a batch job (a scheduled task run as another account) or
// a network logon is never served, idle or not, and never becomes the
// controller.
void TestNonInteractiveClientsAreRefused() {
  Gate gate;
  ClientIdentity service;
  service.user_sid = kServiceAccount;
  service.session_id = 0;
  CheckAdmission(gate.Admit(service, Idle()), Admission::NotInteractive, "a service account");
  ClientIdentity batch;
  batch.user_sid = kUserB;
  batch.session_id = 0;
  CheckAdmission(gate.Admit(batch, Idle()), Admission::NotInteractive,
                 "another account's batch logon in session 0");
  ClientIdentity sessionZero = Interactive(kUserB, 0);
  CheckAdmission(gate.Admit(sessionZero, Idle()), Admission::NotInteractive,
                 "an interactive token in session 0");
  ClientIdentity network;
  network.user_sid = kUserB;
  network.session_id = 3;
  CheckAdmission(gate.Admit(network, Idle()), Admission::NotInteractive,
                 "a logon without INTERACTIVE");
  Check(gate.Controller().empty(), "no refused client becomes the controller");
}

void TestUnidentifiedClientsAreRefused() {
  Gate gate;
  ClientIdentity nobody;
  nobody.interactive = true;
  nobody.session_id = 1;
  CheckAdmission(gate.Admit(nobody, Idle()), Admission::Unidentified, "a client with no user");
  // a token that claims everything but names no user is still no one
  nobody.local_system = true;
  nobody.administrator = true;
  CheckAdmission(gate.Admit(nobody, Idle()), Admission::Unidentified,
                 "a client with no user but privileged flags");
  Check(gate.Controller().empty(), "an unidentified client does not become the controller");
}

// LocalSystem and an elevated administrator are served whatever the service
// holds, and do not take the service from its user.
void TestPrivilegedClientsAreServedAndDoNotTakeOver() {
  Gate gate;
  gate.Admit(Interactive(kUserA, 1), Idle());
  CheckAdmission(gate.Admit(System(), Tunnel()), Admission::Privileged, "LocalSystem");
  CheckAdmission(gate.Admit(ElevatedAdminOverSsh(), Tunnel()), Admission::Privileged,
                 "an elevated administrator over ssh");
  ClientIdentity elevatedB = Interactive(kUserB, 2);
  elevatedB.administrator = true;
  CheckAdmission(gate.Admit(elevatedB, Firewall()), Admission::Privileged,
                 "another user's elevated app");
  Check(gate.Controller() == kUserA, "a privileged client leaves the controller as it was");
}

// An administrator's unelevated app is the interactive user it is: the token
// holds Administrators for deny only, which PipeServer reads as not enabled.
void TestUnelevatedAdministratorIsJudgedAsTheUser() {
  Gate gate;
  gate.Admit(Interactive(kUserA, 1), Idle());
  CheckAdmission(gate.Admit(Interactive(kAdmin, 2), Tunnel()), Admission::OtherUserInControl,
                 "an unelevated administrator while another user's tunnel runs");
}

// Another Windows user takes the service over only once it holds nothing for
// the controller; from then on it is that user's.
void TestAnIdleServicePassesToTheNextUser() {
  Gate gate;
  gate.Admit(Interactive(kUserA, 1), Tunnel());
  CheckAdmission(gate.Admit(Interactive(kUserB, 2), Idle()), Admission::Controller,
                 "another user once nothing is held");
  Check(gate.Controller() == kUserB, "the next user becomes the controller");
  CheckAdmission(gate.Admit(Interactive(kUserA, 1), Tunnel()), Admission::OtherUserInControl,
                 "the former controller while the new one's tunnel runs");
}

// The check at connect judges without binding: a client let through at
// connect has taken nothing until its first request is admitted.
void TestCheckDoesNotBind() {
  Gate gate;
  CheckAdmission(gate.Check(Interactive(kUserB, 2), Idle()), Admission::Controller,
                 "check on an empty gate");
  Check(gate.Controller().empty(), "a check leaves the gate empty");
  gate.Admit(Interactive(kUserA, 1), Idle());
  CheckAdmission(gate.Check(Interactive(kUserB, 2), Tunnel()), Admission::OtherUserInControl,
                 "check of another user while the controller's tunnel runs");
  CheckAdmission(gate.Check(Interactive(kUserB, 2), Idle()), Admission::Controller,
                 "check of another user on an idle service");
  Check(gate.Controller() == kUserA, "a passing check does not hand the service over");
}

void TestOnlyPrivilegedAndControllerAreAdmitted() {
  Check(Admitted(Admission::Privileged), "privileged is admitted");
  Check(Admitted(Admission::Controller), "the controller is admitted");
  for (Admission refused :
       {Admission::Unidentified, Admission::NotInteractive, Admission::OtherUserInControl}) {
    Check(!Admitted(refused), std::string(ToString(refused)) + " is refused");
    Check(std::string(RefusalText(refused)).starts_with("refused"),
          std::string(ToString(refused)) + " has a refusal text");
  }
  Check(!HoldsAnything(Idle()), "an idle service holds nothing");
  Check(HoldsAnything(Tunnel()) && HoldsAnything(Provider()) && HoldsAnything(Firewall()),
        "a session, a provider or a floor is held");
}

}  // namespace

int main() {
  TestAnotherUserIsRefusedWhileTheControllersSessionRuns();
  TestNonInteractiveClientsAreRefused();
  TestUnidentifiedClientsAreRefused();
  TestPrivilegedClientsAreServedAndDoNotTakeOver();
  TestUnelevatedAdministratorIsJudgedAsTheUser();
  TestAnIdleServicePassesToTheNextUser();
  TestCheckDoesNotBind();
  TestOnlyPrivilegedAndControllerAreAdmitted();
  std::cout << (gCases - gFailures) << "/" << gCases << " pipe access checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
