// What the tray says about the connection: the status in its tooltip, whether
// its icon shows connected, and its one Connect/Disconnect menu item. Read from
// the service's last tunnel status and the health the last stats push carried
// (AppController holds both), so the tray never claims more of a connection
// than the connect page does (ConnectPage::ApplyConnectStatus).
//
// Connected, in words and in the icon, only with the tunnel up and the health
// connected. The health is held across a hide and dropped on every tunnel
// transition; with none since the last one (the stats feed is
// presentation-scoped) the tunnel's own claim stands, as it always has.
//
// A connect in progress, the service starting or preparing the tunnel, reads as
// the page's connecting line, not as the tunnel-down lines below, which named
// it idle (the kill switch off) or blocked (on). A start the service could not
// finish reads as the page's "Couldn't connect". With the tunnel otherwise
// down the machine's own state comes first (#41): routes still installed, the
// kill switch's armed policy, another policy left in force, then the service's
// own failsafe stop.
//
// The SDK's notice that the selected location has no post-quantum exits right
// now (LiveStats::postQuantumUnavailable, owner 2026-11-24) replaces the
// attempt's words, as it replaces the page's connecting line: never over a
// connection, never over the tunnel-down lines, and not over a held tap, which
// says what it asked for until it settles. It rides the same stats push as the
// health, the device's notice while the window is hidden, and is held until
// no session is live.
//
// The menu offers Connect or Disconnect only with a status to act on: signed in,
// and once the service has told this process its tunnel's state. Without one a
// Connect reached a bootstrap that declines it (signed out,
// SdkHost::BootstrapSession) or that finds no service to start a session on.
//
// Pure: no Windows headers, no clock, no allocation. The build host runs it
// (tools/tray-connection-state-tests.cpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string_view>

#include "ConnectionHealth.h"

namespace urnw::tray {

// The service's tunnel, as its last status said (proto::TunnelState folded).
enum class Tunnel {
  // Stopped, or an rpc-only session: nothing is carried.
  Down,
  // Starting or Preparing: a connect is in progress.
  Starting,
  Up,
  // Stopping: a disconnect is in progress.
  Stopping,
  // Error: the last start failed.
  Failed,
};

// proto::TunnelState folded into Tunnel. A template over the enum, so this
// header needs no Protocol.h and its json; tests/tray_connection_state_test.go
// holds the enumerators named here to Protocol.h's.
template <class TunnelState>
inline constexpr Tunnel TunnelOf(TunnelState state) {
  if (state == TunnelState::Up) return Tunnel::Up;
  if (state == TunnelState::Starting || state == TunnelState::Preparing) return Tunnel::Starting;
  if (state == TunnelState::Stopping) return Tunnel::Stopping;
  if (state == TunnelState::Error) return Tunnel::Failed;
  return Tunnel::Down;
}

// Everything the tray decides on.
struct Facts {
  bool signedIn = false;
  // the service has told this process its tunnel's state, pushed or answered
  bool statusKnown = false;
  Tunnel tunnel = Tunnel::Down;
  bool routesInstalled = false;
  // "off" | "armed" | "connecting" | "connected"; empty reads as off
  std::string_view wfpState = "off";
  // the last teardown was the service's own failsafe stop
  bool failsafeStop = false;
  // TunnelStatus::held_for_reconnect: a self-initiated teardown holds the floor
  // while the session reconnects (owner rule, 2026-12-16), which reads as the
  // connect in progress it is, not as the kill switch's block
  bool heldForReconnect = false;
  // the last stats push's health since the last tunnel transition
  std::optional<health::State> health;
  // gesture::ActionIsDisconnect over the same status and health, the rule the
  // connect page's button shares
  bool actionIsDisconnect = false;
  // a connect tap held until the pass that runs it has published (TapHold.h):
  // the tray says connecting from the tap on, as it does for a starting tunnel
  bool connectHeld = false;
  // the last stats push's SDK notice that the selected location has no
  // post-quantum exits right now, held until no session is live
  bool postQuantumUnavailable = false;
};

// The tooltip's status after the app name. Each one is a line the connect page
// or the tray already shows; AppController::UpdateTray names their strings.
enum class Status {
  // the app name alone: disconnected, or nothing known yet
  None,
  Connected,
  FindingProviders,
  Degraded,
  Connecting,
  Failed,
  // the SDK's notice: the selected location has no post-quantum exits right now
  PostQuantumUnavailable,
  // the routes are still installed with no tunnel up
  Disconnecting,
  // the kill switch's armed policy holds the machine
  BlockedKillSwitch,
  // another firewall policy is in force with no tunnel up
  BlockedNoTunnel,
  // the service stopped the tunnel by itself
  FailsafeStopped,
};

// The menu's Connect/Disconnect item.
enum class Action { None, Connect, Disconnect };

struct View {
  Status status = Status::None;
  bool connectedIcon = false;
};

// Empty reads as off, as gesture::WfpInForce reads it.
inline constexpr bool PolicyInForce(std::string_view wfpState) {
  return !wfpState.empty() && wfpState != "off";
}

// The tooltip's status and the icon.
inline constexpr View Decide(const Facts& facts) {
  View view;
  if (!facts.statusKnown) return view;
  if (facts.tunnel == Tunnel::Up) {
    // no stats since the tunnel came up: its own claim stands
    switch (facts.health.value_or(health::State::Connected)) {
      case health::State::Connected:
        view.status = Status::Connected;
        view.connectedIcon = true;
        break;
      case health::State::Evaluating:
        view.status = Status::FindingProviders;
        break;
      case health::State::Degraded:
        view.status = Status::Degraded;
        break;
      case health::State::Connecting:
        view.status = Status::Connecting;
        break;
      case health::State::Failed:
        view.status = Status::Failed;
        break;
      case health::State::NoService:
      case health::State::Disconnected:
        // a transient disagreement between the two feeds: claim nothing more
        break;
    }
    // the SDK's notice in place of the attempt's words
    if (facts.postQuantumUnavailable && !facts.connectHeld &&
        view.status != Status::Connected && view.status != Status::None) {
      view.status = Status::PostQuantumUnavailable;
    }
    return view;
  }
  // A floor held for a reconnect (owner rule, 2026-12-16) reads as the connect
  // in progress it is, never as the kill switch's block or the failsafe's stop.
  if (facts.heldForReconnect && facts.tunnel != Tunnel::Stopping &&
      facts.tunnel != Tunnel::Starting && !facts.connectHeld) {
    const health::State attempt = facts.health.value_or(health::State::Connecting);
    view.status = attempt == health::State::Evaluating ? Status::FindingProviders
                  : attempt == health::State::Failed   ? Status::Failed
                                                       : Status::Connecting;
    return view;
  }
  if (facts.tunnel == Tunnel::Starting || facts.connectHeld) {
    // the page's words for the same attempt: health::WithCapture keeps a
    // finding or failed window while preparing, and reads anything else as
    // connecting
    const health::State attempt = facts.health.value_or(health::State::Connecting);
    view.status = attempt == health::State::Evaluating ? Status::FindingProviders
                  : attempt == health::State::Failed   ? Status::Failed
                                                       : Status::Connecting;
    // and the SDK's notice in their place, unless a tap is held
    if (facts.postQuantumUnavailable && !facts.connectHeld) {
      view.status = Status::PostQuantumUnavailable;
    }
    return view;
  }
  if (facts.routesInstalled) {
    view.status = Status::Disconnecting;
  } else if (facts.wfpState == "armed") {
    view.status = Status::BlockedKillSwitch;
  } else if (PolicyInForce(facts.wfpState)) {
    view.status = Status::BlockedNoTunnel;
  } else if (facts.failsafeStop) {
    view.status = Status::FailsafeStopped;
  } else if (facts.tunnel == Tunnel::Failed) {
    view.status = Status::Failed;
  }
  return view;
}

// The menu's item: none without a status to act on.
inline constexpr Action ActionFor(const Facts& facts) {
  if (!facts.signedIn || !facts.statusKnown) return Action::None;
  return facts.actionIsDisconnect ? Action::Disconnect : Action::Connect;
}

}  // namespace urnw::tray
