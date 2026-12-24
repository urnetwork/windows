// Who may use the service's control pipe (\\.\pipe\urnetwork.control).
//
// The service runs as LocalSystem and every request on the pipe changes the
// machine: it starts and stops the tunnel, arms and lifts the kill switch,
// sets the split tunnel, signs the machine's device out, and starts the
// provider. So the pipe serves only:
//
//   * LocalSystem, and an elevated administrator (Privileged);
//   * the interactive user the service is serving (Controller): the user at
//     the machine whose app drives it. The first interactive user to connect
//     becomes it; another interactive user takes over only while the service
//     holds nothing for the first, no session, no provider and no firewall.
//
// Every other client is refused at its first request, before any request is
// served, and its connection is closed: a service account, a batch job, a
// network logon, a process that cannot be identified, and another Windows
// user while the service holds the controller's session.
//
// The pipe's security descriptor (kPipeSddl) is the outer wall, the kernel's:
// it opens the pipe only to SYSTEM, Administrators and interactive logons.
// Admission here is the rule. Plain data in this header, so the rule is
// compiled and tested on any host (app/tools/pipe-access-tests.cpp);
// PipeServer.cpp reads the client's token on Windows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace urnw::pipeaccess {

// SYSTEM and Administrators: full control. Interactive users (IU, the
// console's and remote desktop's logons): read/write, so the app of the user
// at the machine can open the pipe. Nothing for Authenticated Users, so a
// service account, a scheduled task run as another account or a network logon
// cannot open it at all.
inline constexpr wchar_t kPipeSddl[] = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)";

// Who a pipe client is, read off its token (PipeServer.cpp).
struct ClientIdentity {
  // The token's user, as SID text ("S-1-5-21-..."). Empty when it could not
  // be read.
  std::string user_sid;
  // The Windows session the client runs in. 0 is the session of services.
  uint32_t session_id = 0;
  // The token's user is LocalSystem.
  bool local_system = false;
  // BUILTIN\Administrators is enabled in the token: an elevated administrator.
  // An administrator's unelevated token holds the group for deny only, and is
  // judged as the interactive user it is.
  bool administrator = false;
  // INTERACTIVE is enabled in the token: a logon at the console or over
  // remote desktop, not a service, batch or network logon.
  bool interactive = false;
};

enum class Admission {
  // LocalSystem or an elevated administrator: every request.
  Privileged,
  // The interactive user the service is serving: every request.
  Controller,
  // No identity could be read off the client: refused.
  Unidentified,
  // A service, batch or network logon, or a process in session 0: refused.
  NotInteractive,
  // Another interactive user while the service holds the controller's
  // session: refused.
  OtherUserInControl,
};

inline bool Admitted(Admission admission) {
  return admission == Admission::Privileged || admission == Admission::Controller;
}

inline const char* ToString(Admission admission) {
  switch (admission) {
    case Admission::Privileged: return "privileged";
    case Admission::Controller: return "controller";
    case Admission::Unidentified: return "unidentified";
    case Admission::NotInteractive: return "not_interactive";
    case Admission::OtherUserInControl: return "other_user_in_control";
  }
  return "unidentified";
}

// The error a refused client's request is answered with.
inline const char* RefusalText(Admission admission) {
  switch (admission) {
    case Admission::OtherUserInControl:
      return "refused: URnetwork is in use by another Windows user on this computer. "
             "Sign in to Windows as that user, or run URnetwork as an administrator.";
    case Admission::NotInteractive:
      return "refused: only the user signed in at this computer, or an administrator, "
             "can control URnetwork";
    case Admission::Unidentified:
      return "refused: the client could not be identified";
    case Admission::Privileged:
    case Admission::Controller:
      break;
  }
  return "refused";
}

// What the service holds for its controller right now. While it holds
// anything, the controller stays the controller.
struct ServiceActivity {
  // A tunnel or rpc-only session, in any state from starting to stopping, or
  // routes still installed.
  bool tunnel_session = false;
  // The provider-only device.
  bool provider_running = false;
  // A firewall policy in force: the kill switch's floor, or the floor held for
  // a reconnect.
  bool firewall_in_force = false;
};

inline bool HoldsAnything(const ServiceActivity& activity) {
  return activity.tunnel_session || activity.provider_running || activity.firewall_in_force;
}

// The interactive user the service serves, and the rule that admits a client.
// Kept by the service for its life (ControlServer); used from the pipe's one
// accept thread only.
class Gate {
 public:
  // Judges `client` without changing who the controller is: the check when a
  // client connects, before it has sent anything.
  Admission Check(const ClientIdentity& client, const ServiceActivity& activity) const {
    if (client.user_sid.empty()) return Admission::Unidentified;
    if (client.local_system || client.administrator) return Admission::Privileged;
    if (!client.interactive || client.session_id == 0) return Admission::NotInteractive;
    if (controller_.empty() || controller_ == client.user_sid || !HoldsAnything(activity)) {
      return Admission::Controller;
    }
    return Admission::OtherUserInControl;
  }

  // Judges `client` and, when it is admitted as an interactive user, makes it
  // the controller. A privileged client changes nothing: an administrator
  // acting on the machine does not take it from its user.
  Admission Admit(const ClientIdentity& client, const ServiceActivity& activity) {
    const Admission admission = Check(client, activity);
    if (admission == Admission::Controller) controller_ = client.user_sid;
    return admission;
  }

  // The controller's SID text; empty before any interactive user connected.
  const std::string& Controller() const { return controller_; }

 private:
  std::string controller_;
};

}  // namespace urnw::pipeaccess
