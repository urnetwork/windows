// The ONE aggregate connection state every user-facing surface renders — the
// connect page's status line, the window status strip, and the tray icon.
//
// WHY THIS EXISTS. The app used to say "Connected" from the tunnel state alone
// (AppController) or from the SDK's four-value connection status (ConnectPage),
// and NOTHING watched whether any exit was actually proven and carrying bytes.
// The two failure modes the owner hit are both silences of that design:
// "Connected but nothing works" (RECOVERY.md documents it as a known gap: the
// transport died, the WFP policy fails closed, and no surface can say so) and
// "yellow forever" (every provider stuck InEvaluation while the headline reads
// Connected). The evidence to say better already reaches the app — the
// provider grid over the device RPC carries a per-provider state, and "Added"
// is the SDK accepting a provider the way the service log's `[rel] proven=M`
// counts them — it was only ever rendered as decorative dots.
//
// WHO DECIDES NOW. Connected, "Finding providers…", the degrade hold and
// "Connection degraded" are the sdk's: ConnectViewController's snapshot
// carries one display state that android, apple, linux and this app all draw
// (owner, 2026-12-08: "Extras for all apps"). Connected is the sdk's count-based
// rule, no longer one Added provider; the 7 s hold is the sdk's setting, and
// its controller tells its listeners when it runs out. What is left here is
// this platform's own: the control pipe, the service's capture, the clamp
// sentinels, and what to say while no controller is presented (the window is
// hidden, so its presentation-scoped controller is closed).
//
// The derivation is PURE and lives here, in Common, for the VersionGrammar
// reason: the service selftest links this header and pins the whole table, so
// "which word does the UI say for these facts" is a tested claim, not a hope.
// No Windows headers, no allocation, no clock.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string_view>

namespace urnw::health {

// The five states a user can be told, plus Disconnected. Ordered roughly by
// how much they claim; nothing here maps to protocol values and the order is
// NOT load-bearing.
enum class State {
  // The control pipe is down: no service, so certainly no tunnel. This is also
  // the signed-out launch state (the pipe is only dialled by a bootstrap), so
  // signed-out can never render a false Connected.
  NoService,
  // A service is reachable but nothing is connected or connecting — including
  // an rpc-only session, which deliberately carries nothing.
  Disconnected,
  // A connect is in flight and no provider is active yet (the sdk's
  // CONNECTING).
  Connecting,
  // Providers are active and the window is short of its minimum (the sdk's
  // FINDING_PROVIDERS). With the tunnel up this is a fails-closed state:
  // traffic is routed into the tunnel and held, and the UI must say so.
  Evaluating,
  // The sdk says connected, its degrade hold included, or — with no
  // controller presented — the tunnel's own unverified claim (see Tracker).
  Connected,
  // Was connected and the sdk's degrade hold has run out (the sdk's
  // DEGRADED). Same fails-closed consequence as Evaluating; the different word
  // is the difference between "still working on it" and "this was working and
  // stopped", which is exactly what the owner could not see.
  Degraded,
  // The SDK's window honesty layer declared the attempt failed: zero providers
  // Added past BOTH outcome deadlines (45s to an automatic silent window
  // rebuild, 45s more to this). Terminal until the user retries — the page
  // renders a failure line with the stall reason and a Retry action — or the
  // SDK clears it because a provider finally landed (proven recovery is
  // immediate and one-sided, like everywhere else in this table). This is the
  // "no infinite yellow" state: it can only be entered on the SDK's explicit
  // word (WindowStatus.Failed), never inferred locally from elapsed time.
  Failed,
};

// For logs and tests only — never user-facing (the UI renders store strings).
inline constexpr const char* ToString(State s) {
  switch (s) {
    case State::NoService: return "no_service";
    case State::Disconnected: return "disconnected";
    case State::Connecting: return "connecting";
    case State::Evaluating: return "evaluating";
    case State::Connected: return "connected";
    case State::Degraded: return "degraded";
    case State::Failed: return "failed";
  }
  return "unknown";
}

// Service-owned capture facts constrain SDK evidence. A stale provider grid
// cannot advertise a tunnel after activation failed while the control pipe lives.
struct CaptureSignals {
  bool serviceConnected = false;
  // The service is starting or Preparing: since capture at Connect (owner rule,
  // 2026-12-16) Preparing is a captured session holding its traffic for its
  // first proven provider, so it reads as connecting, finding providers or
  // failed, never as connected.
  bool preparing = false;
  bool active = false;
  bool failed = false;
};

inline constexpr State WithCapture(State provider, CaptureSignals capture) {
  if (!capture.serviceConnected) return State::NoService;
  if (capture.failed) return State::Failed;
  if (capture.preparing) {
    if (provider == State::Failed || provider == State::Evaluating) return provider;
    return State::Connecting;
  }
  return capture.active ? provider : State::Disconnected;
}

// What the SDK's connection status contributes: is anything being attempted at
// all. The four live values plus this app's two clamp sentinels (RPC_ONLY,
// SERVICE_DOWN — see SdkHost::ReadStats) fold into three answers; anything
// unrecognised is Inactive, for the ParseConnectStatus reason — an unknown
// status must not leave any surface claiming a connection the SDK never made.
enum class Activity {
  Inactive,    // DISCONNECTED / RPC_ONLY / SERVICE_DOWN / empty / unknown
  Connecting,  // CONNECTING or DESTINATION_SET (android folds these too)
  Active,      // CONNECTED
};

// ASCII-only case fold, matching android's ConnectStatus.fromString. The SDK
// emits exact uppercase; folding is tolerance, not a requirement.
inline constexpr bool EqualsIgnoreAsciiCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if ('a' <= ca && ca <= 'z') ca = static_cast<char>(ca - ('a' - 'A'));
    if ('a' <= cb && cb <= 'z') cb = static_cast<char>(cb - ('a' - 'A'));
    if (ca != cb) return false;
  }
  return true;
}

inline constexpr Activity ActivityFromStatus(std::string_view status) {
  if (EqualsIgnoreAsciiCase(status, "CONNECTED")) return Activity::Active;
  if (EqualsIgnoreAsciiCase(status, "CONNECTING") ||
      EqualsIgnoreAsciiCase(status, "DESTINATION_SET"))
    return Activity::Connecting;
  return Activity::Inactive;
}

// The sdk's display state (ConnectSnapshot.DisplayState, a ConnectDisplay*
// value) as the state this app renders. The sdk decides it; this only names
// it. DISCONNECTED, empty and a value this build does not know read as
// Disconnected, for the ParseConnectStatus reason.
inline constexpr State FromDisplayState(std::string_view display) {
  if (display == "CONNECTED") return State::Connected;
  if (display == "FINDING_PROVIDERS") return State::Evaluating;
  if (display == "DEGRADED") return State::Degraded;
  if (display == "FAILED") return State::Failed;
  if (display == "CONNECTING") return State::Connecting;
  return State::Disconnected;
}

// The state this app renders in the sdk's display vocabulary, for the sdk's
// rules that take one (urnet::connectDotToneFor): a state this platform
// derives itself (a failed capture, a preparing tunnel, no service) reads as
// the display state it looks like, so its dot is the sdk's tone for it.
inline constexpr std::string_view ToDisplayState(State state) {
  switch (state) {
    case State::Connected: return "CONNECTED";
    case State::Evaluating: return "FINDING_PROVIDERS";
    case State::Degraded: return "DEGRADED";
    case State::Failed: return "FAILED";
    case State::Connecting: return "CONNECTING";
    case State::NoService:
    case State::Disconnected: return "DISCONNECTED";
  }
  return "DISCONNECTED";
}

// One snapshot of everything the derivation consumes. The caller (ReadStats)
// fills it from facts it already holds; nothing here issues a call.
struct Signals {
  // The control pipe is up (ServiceClient::IsConnected).
  bool serviceConnected = false;
  // The SDK connection status, folded (ActivityFromStatus over the CLAMPED
  // LiveStats value, so rpc-only and service-down already read as Inactive).
  Activity activity = Activity::Inactive;
  // A presented controller's snapshot produced this reading (the
  // ConnectViewController is open). False while the window is hidden — the
  // presentation-scoped controller is closed then, so there is no display
  // state, which is absence of evidence, not evidence of anything.
  bool displayKnown = false;
  // The presented controller's display state (FromDisplayState over
  // ConnectSnapshot.DisplayState). Only meaningful with displayKnown.
  State display = State::Disconnected;
  // The SDK's own terminal verdict on this attempt (WindowStatus.Failed over
  // the device RPC): zero Added past both of the window's outcome deadlines.
  // Read here only while no controller is presented; a presented one says
  // FAILED itself. Cleared by the rpc-only and service-down clamps like every
  // other claim.
  bool windowFailed = false;
  // The status is the device's connect location alone (LiveStats::
  // statusFromLocation): no presented controller reports how far the
  // connection got, so a set location reads as the connection the user asked
  // for. Only with no controller; WithCapture then holds it to the tunnel.
  bool statusFromLocation = false;
};

// What the app renders, from one snapshot. While a controller is presented
// its display state is the answer, as it is on every other app: this adds no
// Connected rule and no hold of its own. While none is (the window hidden),
// there is no fresh word, so the last connected, finding-providers or degraded
// state the controller showed this session stands, and otherwise the session's
// own claim. One instance lives in SdkHost behind its own small lock;
// everything else reads the result off LiveStats.
class Tracker {
 public:
  State Update(const Signals& in) {
    if (!in.serviceConnected) {
      ResetAttempt();
      return state_ = State::NoService;
    }
    if (in.displayKnown) {
      // the sdk's verdict, carried through; a controller that says
      // disconnected leaves a hidden window nothing to keep
      if (in.display == State::Disconnected) {
        ResetAttempt();
      } else {
        shown_ = in.display;
        if (in.display == State::Connected || in.display == State::Degraded) connected_ = true;
      }
      return state_ = in.display;
    }
    if (in.activity == Activity::Inactive) {
      ResetAttempt();
      return state_ = State::Disconnected;
    }
    // No controller presented: no fresh word either way. The SDK's failed
    // verdict reaches this process over the device rpc with no controller
    // open, and it stands while it lasts for an attempt that has not
    // connected: a window that hid on a failed attempt does not read as
    // connected meanwhile.
    if (in.windowFailed && !connected_) return state_ = State::Failed;
    // An evidence-based state the controller showed HOLDS (understating on
    // stale evidence beats overstating on none).
    if (shown_ == State::Connected || shown_ == State::Evaluating ||
        shown_ == State::Degraded) {
      return state_ = shown_;
    }
    // A destination set from the location alone, with no controller to
    // report on it (a hidden window: an autostart reattach, a recovery, a
    // tray connect, a connect still in progress when the window hid), is the
    // connection the user asked for, as a CONNECTED session is; the capture
    // clamp (WithCapture) keeps it connecting until the tunnel is up. Read as
    // connecting, the tray said "Connecting" over a working tunnel for as long
    // as the window stayed hidden.
    if (in.activity == Activity::Active ||
        (in.statusFromLocation && in.activity == Activity::Connecting)) {
      connected_ = true;
      return state_ = State::Connected;
    }
    return state_ = State::Connecting;
  }

  // The last answer, without folding anything in. For callers that need the
  // aggregate as an INPUT to a decision (the session worker deciding whether
  // the tray's one item is a connect or a disconnect) rather than as something
  // to render — those callers have no snapshot to fold and must not invent one.
  State Current() const { return state_; }

  // A DELIBERATE new connect or disconnect (the session worker applying a
  // user's intent). What the controller showed for the previous target must
  // not stand for the new one while the window is hidden. The sdk starts its
  // own degrade hold over for the same gesture.
  void NoteNewAttempt() {
    ResetAttempt();
    state_ = State::Connecting;
  }

 private:
  void ResetAttempt() {
    shown_ = State::Disconnected;
    connected_ = false;
  }

  State state_ = State::NoService;
  // The last state a presented controller showed this attempt (Disconnected
  // for none), and whether this attempt has been connected: shown connected or
  // degraded, or claimed from the location.
  State shown_ = State::Disconnected;
  bool connected_ = false;
};

}  // namespace urnw::health
