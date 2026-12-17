// Executable spec for the connection health while the window is hidden
// (Common/ConnectionHealth.h, owner report 2026-10-16; Apple 2f00a56c and
// 64cd2c1b): with no presented controller ReadStats reports the device's
// location alone as DESTINATION_SET, and a set location over a tunnel that is
// up reads as connected, as connecting while the tunnel is still preparing;
// the window's evidence holds across a hide, the SDK's failed verdict stands
// while it lasts, and the presented controller's display state takes over
// when the window shows again (the sdk's verdict, owner 2026-12-08: "Extras
// for all apps"). Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -I ../src/Common hidden-tunnel-health-tests.cpp -o /tmp/hth && /tmp/hth
//
// ReadStats' hidden branch and its fold into the tracker are pinned by
// tests/hidden_tunnel_health_test.go. The tray reads the health this yields
// (AppController::OnStats, TrayConnectionState.h). There is no clock: the
// degrade hold is the sdk's.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "ConnectionHealth.h"

namespace health = urnw::health;
using health::Activity;
using health::CaptureSignals;
using health::Signals;
using health::State;
using health::Tracker;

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

std::string Name(State state) { return health::ToString(state); }

// A hidden snapshot: service up, no controller presented, the location set or
// not.
Signals Hidden(bool locationSet, bool windowFailed = false) {
  Signals s;
  s.serviceConnected = true;
  s.activity = locationSet ? Activity::Connecting : Activity::Inactive;
  s.displayKnown = false;
  s.statusFromLocation = locationSet;
  s.windowFailed = windowFailed;
  return s;
}

// A presented snapshot: the controller's status and its display state.
Signals Shown(Activity activity, const char* displayState) {
  Signals s;
  s.serviceConnected = true;
  s.activity = activity;
  s.displayKnown = true;
  s.display = health::FromDisplayState(displayState);
  return s;
}

constexpr CaptureSignals kTunnelUp{.serviceConnected = true, .preparing = false, .active = true,
                                   .failed = false};
constexpr CaptureSignals kPreparing{.serviceConnected = true, .preparing = true, .active = false,
                                    .failed = false};
constexpr CaptureSignals kTunnelDown{.serviceConnected = true, .preparing = false,
                                     .active = false, .failed = false};

void TestAReattachOverAnUpTunnelReadsConnected() {
  // an autostart, or a recovery, attaches to a session whose window never showed
  Tracker t;
  const State tracked = t.Update(Hidden(true));
  Check(health::WithCapture(tracked, kTunnelUp) == State::Connected,
        "a location set while hidden reads connected once the tunnel is up: read " +
            Name(health::WithCapture(tracked, kTunnelUp)));
  Check(health::WithCapture(tracked, kPreparing) == State::Connecting,
        "and connecting while the tunnel is still preparing");
  Check(health::WithCapture(tracked, kTunnelDown) == State::Disconnected,
        "and not connected with the tunnel down");
}

void TestAConnectMadeWhileHiddenReadsConnectedOnceUp() {
  // the tray's Connect with the window hidden: a deliberate new attempt
  Tracker t;
  t.Update(Hidden(false));
  t.NoteNewAttempt();
  const State tracked = t.Update(Hidden(true));
  Check(health::WithCapture(tracked, kPreparing) == State::Connecting,
        "a hidden connect reads connecting while its tunnel prepares");
  Check(health::WithCapture(t.Update(Hidden(true)), kTunnelUp) == State::Connected,
        "and connected once the tunnel is up");
}

void TestAConnectInProgressWhenTheWindowHidReadsConnectedOnceUp() {
  Tracker t;
  t.Update(Shown(Activity::Connecting, "CONNECTING"));  // no provider active yet
  Check(health::WithCapture(t.Update(Hidden(true)), kTunnelUp) == State::Connected,
        "connect in the window, then hide: connected once the tunnel is up");
}

void TestTheWindowsEvidenceHoldsAcrossAHide() {
  Tracker t;
  Check(t.Update(Shown(Activity::Connecting, "FINDING_PROVIDERS")) == State::Evaluating,
        "the sdk's finding providers is the evaluating state");
  Check(t.Update(Hidden(true)) == State::Evaluating,
        "the window's last evidence-based claim holds while hidden");
  Tracker degraded;
  degraded.Update(Shown(Activity::Active, "CONNECTED"));
  Check(degraded.Update(Shown(Activity::Connecting, "DEGRADED")) == State::Degraded,
        "the sdk's degraded, past its hold, is the degraded state");
  Check(degraded.Update(Hidden(true)) == State::Degraded,
        "a degraded connection stays degraded while hidden, not connected");
  Tracker held;
  // the sdk's degrade hold: its status says connecting, its display connected
  Check(held.Update(Shown(Activity::Connecting, "CONNECTED")) == State::Connected,
        "the sdk's hold reads connected over a connecting status");
  Check(held.Update(Hidden(true)) == State::Connected, "and stays connected while hidden");
}

void TestAFailedAttemptStaysFailedWhileHidden() {
  Tracker t;
  Check(t.Update(Shown(Activity::Connecting, "CONNECTING")) == State::Connecting,
        "a connect begins");
  // the controller's CONNECT_FAILED is no activity at all; its display says
  // failed
  Check(t.Update(Shown(Activity::Inactive, "FAILED")) == State::Failed,
        "the sdk's failed display is the failed state, whatever the status folds to");
  const State hidden = t.Update(Hidden(true, /*windowFailed=*/true));
  Check(hidden == State::Failed,
        "the SDK's failed verdict stands while hidden, not connected: read " + Name(hidden));
  Check(t.Update(Hidden(true, /*windowFailed=*/false)) == State::Connected,
        "once the SDK clears it, the set location reads as the connection again");
  Tracker wasConnected;
  wasConnected.Update(Shown(Activity::Active, "CONNECTED"));
  Check(wasConnected.Update(Hidden(true, /*windowFailed=*/true)) == State::Connected,
        "an attempt that connected is not failed while hidden: its connection holds");
}

void TestNoLocationReadsDisconnected() {
  Tracker t;
  t.Update(Shown(Activity::Active, "CONNECTED"));
  Check(t.Update(Hidden(false)) == State::Disconnected,
        "no location while hidden is disconnected");
  Tracker gone;
  gone.Update(Shown(Activity::Active, "CONNECTED"));
  Check(gone.Update(Shown(Activity::Inactive, "DISCONNECTED")) == State::Disconnected,
        "the controller's disconnected is disconnected");
  Check(gone.Update(Hidden(true)) == State::Connected,
        "and keeps nothing for a hide: the next location is a claim of its own");
}

void TestATransitionalStatusNotFromTheLocationStillConnects() {
  // the tracker's old rule for a status that is not the location's alone
  Tracker t;
  Signals s = Hidden(true);
  s.statusFromLocation = false;
  Check(t.Update(s) == State::Connecting,
        "a transitional status no location stands for still reads connecting");
}

// The presented controller's display state is the answer the moment the
// window shows: this app keeps no Connected rule and no hold of its own, so a
// location claim never outranks the sdk's word.
void TestTheControllersDisplayStateTakesOverWhenItShows() {
  Tracker t;
  t.Update(Hidden(true));  // connected from the location
  Check(t.Update(Shown(Activity::Connecting, "FINDING_PROVIDERS")) == State::Evaluating,
        "the controller's finding providers, not the location's claim");
  Check(t.Update(Shown(Activity::Active, "CONNECTED")) == State::Connected,
        "then its connected");
  Tracker connecting;
  connecting.Update(Hidden(true));
  Check(connecting.Update(Shown(Activity::Connecting, "CONNECTING")) == State::Connecting,
        "and its connecting, over a claim");
}

// The state this app renders, in the sdk's display vocabulary for the sdk's
// dot tone, names every state the way FromDisplayState reads it back.
void TestTheRenderedStateInTheSdksVocabulary() {
  for (const char* displayState :
       {"CONNECTED", "FINDING_PROVIDERS", "DEGRADED", "FAILED", "CONNECTING", "DISCONNECTED"}) {
    Check(health::ToDisplayState(health::FromDisplayState(displayState)) == displayState,
          std::string("the sdk's ") + displayState + " reads back as itself");
  }
  Check(health::ToDisplayState(State::NoService) == "DISCONNECTED",
        "no service is disconnected in the sdk's vocabulary");
}

}  // namespace

int main() {
  TestAReattachOverAnUpTunnelReadsConnected();
  TestAConnectMadeWhileHiddenReadsConnectedOnceUp();
  TestAConnectInProgressWhenTheWindowHidReadsConnectedOnceUp();
  TestTheWindowsEvidenceHoldsAcrossAHide();
  TestAFailedAttemptStaysFailedWhileHidden();
  TestNoLocationReadsDisconnected();
  TestATransitionalStatusNotFromTheLocationStillConnects();
  TestTheControllersDisplayStateTakesOverWhenItShows();
  TestTheRenderedStateInTheSdksVocabulary();
  std::cout << (gCases - gFailures) << "/" << gCases << " hidden tunnel health checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
