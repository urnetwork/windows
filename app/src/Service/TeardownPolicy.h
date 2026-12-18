// What the firewall is left at when a session ends, by who ended it. Pure C++
// with no Windows or SDK header, so tools/dead-tunnel-verdict-tests.cpp pins
// the table on any host and the selftest pins it on this one; TunnelController::
// RevertMachineStateLocked is its one caller.
//
// THE OWNER'S RULE (2026-12-16; connect/CODESTYLE.md "Connected apps hold
// traffic until a provider is available", "Restarts the app starts on its own
// keep traffic held"). A teardown, restart or recovery the app or service
// begins by itself while the user is connected keeps the floor: the armed
// policy, so the user's traffic stays blocked until the session reconnects,
// kill switch on or off. Only the user's Disconnect, quitting the app, and a
// crash of the whole service follow the kill switch.
//
//   Disconnect    the user's Disconnect, quitting the app, the service's own
//                 stop: LOCKDOWN (owner decision 2026-12-16, third round). With
//                 the kill switch on the floor holds (armed) until the user
//                 connects again or turns the switch off; with it off the
//                 policy is lifted. This replaces the soft kill switch, under
//                 which a deliberate stop lifted the policy whatever the
//                 switch said. Signing out turns the switch off first
//                 (TunnelController::Logout): the account and its preference
//                 leave together, and nobody is held offline signed out.
//   FailedStart   a start the user asked for failed: with the kill switch on
//                 the floor holds the gap (armed); off, it is lifted.
//   SelfInitiated a teardown the service or app began by itself while the user
//                 was connected (a wedged sdk, a restart over a live session,
//                 the app's own teardown for a new credential or a refused
//                 control link): the floor holds, kill switch on or off, and
//                 the session is held for its reconnect.
//
// A crash of the whole service is not in this table: the dynamic WFP session
// and the wintun adapter die with the process. With the kill switch on the
// persistent floor (WfpPolicy::ApplyPersistentFloor) is what holds then; with
// it off there is none, and the machine takes the ordinary route.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

namespace urnw {

enum class TeardownKind {
  Disconnect,
  FailedStart,
  SelfInitiated,
};

enum class TeardownFloor {
  // Lift the policy: the machine's traffic takes the ordinary route.
  Lift,
  // Hold the armed floor: everything but the service, the app, loopback, the
  // LAN, DHCP and NDP is blocked.
  Arm,
  // Nothing was in force and nothing was captured: leave it.
  Leave,
};

// The kill switch as every floor decision reads it (TunnelController::
// KillSwitchInForce): the user's switch, and no system stop holding it off.
// The system stop (owner decision 2026-12-18, "Yes, admin stop lifts it";
// ServiceStop.h): an administrator stopped the service, which lifts the floor
// and suspends the switch until the user connects, so each row below answers
// as for the switch off. The switch keeps its value.
inline constexpr bool KillSwitchInForce(bool killSwitchOn, bool systemStopped) {
  return killSwitchOn && !systemStopped;
}

// `policyInForce`: a firewall policy is installed now. `hadRoutes`: this
// teardown is giving a captured session's routes back.
inline constexpr TeardownFloor FloorAfterTeardown(TeardownKind kind, bool killSwitchOn,
                                                  bool policyInForce, bool hadRoutes) {
  switch (kind) {
    case TeardownKind::Disconnect:
      if (killSwitchOn && (policyInForce || hadRoutes)) return TeardownFloor::Arm;
      return TeardownFloor::Lift;
    case TeardownKind::FailedStart:
      if (killSwitchOn && (policyInForce || hadRoutes)) return TeardownFloor::Arm;
      return policyInForce ? TeardownFloor::Lift : TeardownFloor::Leave;
    case TeardownKind::SelfInitiated:
      return policyInForce || hadRoutes ? TeardownFloor::Arm : TeardownFloor::Leave;
  }
  // An unknown kind holds: never the clear for a teardown nobody named.
  return policyInForce || hadRoutes ? TeardownFloor::Arm : TeardownFloor::Leave;
}

// THE ORPHANED HOLD (owner decision, 2026-12-16). A floor held for a reconnect
// that no app reconnects within the settings' window is treated as the app
// having quit: the Disconnect row's answer with nothing captured (the routes
// went with the teardown), so the kill switch off lifts it and on keeps it
// armed (lockdown), the persistent floor following either way.
struct TeardownSettings {
  // How long a held floor waits for a reconnect, ms. Two minutes: the app
  // reconnects a held failsafe teardown after its recovery backoff (1 s, 2 s,
  // 4 s … 60 s; SdkHost::ReconnectHeldSession), and a hold nothing has
  // reconnected by then has nobody coming for it. A hold that is renewed
  // before any reconnect captured (a reconnect that failed and held again)
  // keeps the clock of the first. Zero or less: released at once.
  int64_t heldReconnectOrphanMillis = 120000;
};

// The hold that began at `heldSinceMillis` (steady ms; negative: none) has gone
// unreconnected for the settings' window by `nowMillis`.
inline constexpr bool HeldReconnectOrphaned(int64_t heldSinceMillis, int64_t nowMillis,
                                            const TeardownSettings& settings) {
  return heldSinceMillis >= 0 && nowMillis - heldSinceMillis >= settings.heldReconnectOrphanMillis;
}

// What an orphaned hold leaves: what the app quitting leaves. Nothing is
// captured any more, only the held policy is in force.
inline constexpr TeardownFloor FloorAfterOrphanedHold(bool killSwitchOn, bool policyInForce) {
  return FloorAfterTeardown(TeardownKind::Disconnect, killSwitchOn, policyInForce,
                            /*hadRoutes=*/false);
}

// The session is held for its reconnect: a self-initiated teardown left the
// floor in force. The app reads it (TunnelStatus::held_for_reconnect) to say it
// is reconnecting rather than that the kill switch blocked the machine, to
// offer Disconnect, and to reconnect.
inline constexpr bool HeldForReconnect(TeardownKind kind, TeardownFloor floor) {
  return kind == TeardownKind::SelfInitiated && floor == TeardownFloor::Arm;
}

}  // namespace urnw
