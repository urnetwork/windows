// Executable spec for the insufficient-balance gate (Common/BalanceGate.h):
// the explicit connect button keeps a working Disconnect while the account is
// out of balance, the app never disconnects on its own, and the notice posts
// once per out-of-balance episode, never for a supporter or during a
// confirmation poll. Whether a connect gesture may start is the sdk's start
// gate (connect_start_gate.go, owner 2026-12-08: "Fix now, through the SDK"),
// tested there: the latch past the user's Disconnect, another location while
// held, the fresh balance and its read. Out of balance the banner says whether
// the data is reserved or used up, and a connect the balance blocked is
// retried by itself once data is back (BalanceRecovery): once per recovery, at
// most three in a row, never for a user who did not ask. Run against the same
// header the app compiles, on any host with a C++20 compiler. No clocks: the
// time is an explicit input.
//
//   c++ -std=c++20 -I ../src/Common -I ../src/App balance-gate-tests.cpp -o /tmp/balance-gate-tests && /tmp/balance-gate-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "BalanceGate.h"
#include "DataInfo.h"

using namespace urnw::balance;
using urnw::datainfo::AlertTitleKey;
using urnw::datainfo::TrafficLineKey;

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

const char* Name(ConnectButtonAction a) {
  switch (a) {
    case ConnectButtonAction::Connect:
      return "connect";
    case ConnectButtonAction::Disconnect:
      return "disconnect";
    case ConnectButtonAction::Retry:
      return "retry";
  }
  return "?";
}

// Counts what the reaction and the connect routing asked for.
struct FakeSinks {
  int notices = 0;
  int disconnects = 0;
  int connects = 0;
  int upgrades = 0;
  int dataLimitNotices = 0;
  // the sdk's quiet time: how often it was asked and told, and its answers in
  // turn, then that the notice alerts
  int quietTimeAsks = 0;
  int noticesEnded = 0;
  std::vector<bool> quietTimeAnswers;
  void Notice() { ++notices; }
  void DataLimitNotice() { ++dataLimitNotices; }
  bool QuietTimeAlerts() {
    const size_t at = static_cast<size_t>(quietTimeAsks++);
    return at < quietTimeAnswers.size() ? quietTimeAnswers[at] : true;
  }
  void NoticeEnded() { ++noticesEnded; }
  void Disconnect() { ++disconnects; }
  void Connect() { ++connects; }
  void Upgrade() { ++upgrades; }
};

constexpr long long kNow = 10'000'000;

// A balance read at `at` with `available` bytes left and nothing held.
AccountBalance Read(long long available, long long at = kNow, long long open = 0,
                    bool pro = false) {
  AccountBalance b;
  b.known = true;
  b.pro = pro;
  b.availableBytes = available;
  b.openTransferBytes = open;
  b.fetchedAtMs = at;
  return b;
}

void TestGate() {
  Check(OutOfBalance(true, false, false), "gate: insufficient, basic, not polling is gated");
  Check(!OutOfBalance(true, true, false), "gate: a supporter is never gated");
  Check(!OutOfBalance(true, false, true), "gate: a confirmation poll suspends the gate");
  Check(!OutOfBalance(false, false, false), "gate: a funded account is not gated");
}

// (a) the explicit Disconnect is offered and enabled in the gate
void TestConnectButton() {
  struct Case {
    const char* what;
    bool failed, actionIsDisconnect, confirming, outOfBalance, transitional, watchdogFired;
    ConnectButtonAction action;
    bool enabled;
  };
  const Case cases[] = {
      {"button: out of balance, connected: disconnect enabled", false, true, false, true,
       false, false, ConnectButtonAction::Disconnect, true},
      {"button: out of balance, connecting: disconnect enabled", false, true, false, true,
       true, false, ConnectButtonAction::Disconnect, true},
      {"button: out of balance, failed: disconnect, not a retry that cannot succeed", true,
       true, false, true, false, false, ConnectButtonAction::Disconnect, true},
      {"button: out of balance, disconnected: connect stays blocked", false, false, false,
       true, false, false, ConnectButtonAction::Connect, false},
      {"button: confirming, connected: disconnect enabled", false, true, true, false, false,
       false, ConnectButtonAction::Disconnect, true},
      {"button: confirming, disconnected: connect stays blocked", false, false, true, false,
       false, false, ConnectButtonAction::Connect, false},
      {"button: confirming, failed: retry stays blocked", true, true, true, false, false,
       false, ConnectButtonAction::Retry, false},
      // unchanged outside the gate
      {"button: funded, disconnected: connect", false, false, false, false, false, false,
       ConnectButtonAction::Connect, true},
      {"button: funded, connected: disconnect", false, true, false, false, false, false,
       ConnectButtonAction::Disconnect, true},
      {"button: funded, connecting: guarded until the watchdog", false, true, false, false,
       true, false, ConnectButtonAction::Disconnect, false},
      {"button: funded, connecting past the watchdog: enabled", false, true, false, false,
       true, true, ConnectButtonAction::Disconnect, true},
      {"button: funded, failed: retry", true, true, false, false, false, false,
       ConnectButtonAction::Retry, true},
  };
  for (const auto& c : cases) {
    const ConnectButton b = DecideConnectButton(c.failed, c.actionIsDisconnect, c.confirming,
                                                c.outOfBalance, c.transitional,
                                                c.watchdogFired);
    Check(b.action == c.action,
          std::string(c.what) + ": action " + Name(b.action) + ", want " + Name(c.action));
    Check(b.enabled == c.enabled, std::string(c.what) + ": enabled " +
                                      (b.enabled ? "true" : "false") + ", want " +
                                      (c.enabled ? "true" : "false"));
  }
}

// A failure over a standing session offers Disconnect beside Retry: Retry
// holds the traffic again, so with Retry alone the tray was the only way out.
void TestFailedOffersDisconnectBesideRetry() {
  struct Case {
    const char* what;
    bool failed, actionIsDisconnect, confirming, outOfBalance;
    ConnectButtonAction action;
    bool disconnectBeside;
  };
  const Case cases[] = {
      {"failed over a session: retry, disconnect beside", true, true, false, false,
       ConnectButtonAction::Retry, true},
      {"failed while confirming: retry waits, disconnect beside", true, true, true, false,
       ConnectButtonAction::Retry, true},
      {"failed with no destination: retry, nothing to disconnect", true, false, false, false,
       ConnectButtonAction::Retry, false},
      {"failed out of balance: the button disconnects, nothing beside", true, true, false,
       true, ConnectButtonAction::Disconnect, false},
      {"connected: the button disconnects, nothing beside", false, true, false, false,
       ConnectButtonAction::Disconnect, false},
      {"disconnected: connect, nothing beside", false, false, false, false,
       ConnectButtonAction::Connect, false},
  };
  for (const auto& c : cases) {
    for (const bool transitional : {false, true}) {
      const ConnectButton b = DecideConnectButton(c.failed, c.actionIsDisconnect, c.confirming,
                                                  c.outOfBalance, transitional, false);
      const std::string what = std::string("failed state: ") + c.what +
                               (transitional ? " (connecting)" : "");
      Check(b.action == c.action,
            what + ": action " + Name(b.action) + ", want " + Name(c.action));
      Check(b.disconnectBeside == c.disconnectBeside,
            what + ": disconnect beside " + (b.disconnectBeside ? "true" : "false") +
                ", want " + (c.disconnectBeside ? "true" : "false"));
    }
  }
}

// (b) no automatic disconnect, however long the gate holds
void TestNoAutoDisconnect() {
  GateNoticeTracker tracker;
  FakeSinks sinks;
  for (int push = 0; push < 1000; ++push) {
    ReactToBalancePush(tracker, true, false, false, sinks);
  }
  Check(sinks.disconnects == 0,
        "no auto-disconnect: 1000 out-of-balance pushes disconnected " +
            std::to_string(sinks.disconnects) + " times, want 0");
  // the gate clearing and re-entering does not disconnect either
  ReactToBalancePush(tracker, false, false, false, sinks);
  ReactToBalancePush(tracker, true, false, false, sinks);
  ReactToBalancePush(tracker, true, true, false, sinks);
  ReactToBalancePush(tracker, true, false, true, sinks);
  Check(sinks.disconnects == 0, "no auto-disconnect: across episodes, plan and poll changes");
}

// (c) the notice posts once per entry, re-arms after the episode ends, and
// never for a supporter or during a confirmation poll
void TestNotice() {
  {
    GateNoticeTracker tracker;
    FakeSinks sinks;
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 1, "notice: posted on entering the gate");
    for (int push = 0; push < 100; ++push) ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 1, "notice: never repeated within the episode");
    // a poll or a plan flip within the episode does not re-arm it
    ReactToBalancePush(tracker, true, false, true, sinks);
    ReactToBalancePush(tracker, true, false, false, sinks);
    ReactToBalancePush(tracker, true, true, false, sinks);
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 1, "notice: poll or plan changes within the episode do not repeat it");
    ReactToBalancePush(tracker, false, false, false, sinks);
    Check(sinks.notices == 1, "notice: not posted when the episode ends");
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 2, "notice: re-armed by the end of the episode");
  }
  {
    GateNoticeTracker tracker;
    FakeSinks sinks;
    for (int push = 0; push < 10; ++push) ReactToBalancePush(tracker, true, true, false, sinks);
    Check(sinks.notices == 0, "notice: never for a supporter");
    for (int push = 0; push < 10; ++push) ReactToBalancePush(tracker, true, false, true, sinks);
    Check(sinks.notices == 0, "notice: never during a confirmation poll");
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 1, "notice: posted once the gate holds within the same episode");
  }
  {
    GateNoticeTracker tracker;
    FakeSinks sinks;
    ReactToBalancePush(tracker, false, false, false, sinks);
    ReactToBalancePush(tracker, false, true, true, sinks);
    Check(sinks.notices == 0, "notice: never for a funded account");
  }
}

// (c2) the sdk's quiet time: near the end of the data, episodes come and go,
// and each new one popped up a balloon. A new notice asks the quiet time, and
// one it says is back too soon posts no balloon; the end of an episode that
// posted tells it. One quiet time serves both notices.
void TestNoticeQuietTime() {
  {
    GateNoticeTracker tracker;
    FakeSinks sinks;
    sinks.quietTimeAnswers = {true, false};
    ReactToBalancePush(tracker, true, false, false, sinks);
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.notices == 1 && sinks.quietTimeAsks == 1, "quiet time: asked once for the first notice");
    ReactToBalancePush(tracker, false, false, false, sinks);
    ReactToBalancePush(tracker, false, false, false, sinks);
    Check(sinks.noticesEnded == 1, "quiet time: told once when the episode ended");
    ReactToBalancePush(tracker, true, false, false, sinks);
    Check(sinks.quietTimeAsks == 2, "quiet time: asked for the next episode's notice");
    Check(sinks.notices == 1, "quiet time: a notice back too soon posts no balloon");
  }
  {
    // an episode that posted nothing ends without telling it
    GateNoticeTracker tracker;
    FakeSinks sinks;
    ReactToBalancePush(tracker, true, true, false, sinks);
    ReactToBalancePush(tracker, false, true, false, sinks);
    Check(sinks.quietTimeAsks == 0 && sinks.noticesEnded == 0,
          "quiet time: a supporter's episode neither asks nor tells");
  }
  {
    // the data limit notice asks and tells the same way
    GateNoticeTracker tracker;
    FakeSinks sinks;
    sinks.quietTimeAnswers = {false};
    ReactToDataLimitPush(tracker, true, true, sinks);
    Check(sinks.quietTimeAsks == 1 && sinks.dataLimitNotices == 0,
          "quiet time: a data limit notice back too soon posts no balloon");
    ReactToDataLimitPush(tracker, false, false, sinks);
    Check(sinks.noticesEnded == 1, "quiet time: told when the data limit episode ended");
  }
}

// ---- reserved or used up, and recovering by itself ----------------------

constexpr long long kMinute = 60'000;
constexpr long long kGib = 1024LL * 1024 * 1024;
constexpr long long kLow = kRecoveryThresholdBytes - 1;
constexpr long long kBack = kRecoveryThresholdBytes;

using Recovery = BalanceRecovery<std::string>;

RecoveryStepKind Held(Recovery& r, long long available, long long at) {
  return r.Observe(/*gate=*/true, /*connectRequested=*/true, Read(available, at), at).kind;
}

RecoveryStepKind Disconnected(Recovery& r, long long available, long long at, bool gate = false) {
  return r.Observe(gate, /*connectRequested=*/false, Read(available, at), at).kind;
}

// (m) the banner says whether the data is reserved or used up
void TestOutOfBalanceKind() {
  // the reported case: barely used, but open (or abandoned) connections hold
  // the balance as Pending
  Check(OutOfBalanceKindFor(Read(0, kNow, 30 * kGib)) == OutOfBalanceKind::Reserved,
        "kind: a balance held as Pending is reserved");
  Check(OutOfBalanceKindFor(Read(kLow, kNow, kBack)) == OutOfBalanceKind::Reserved,
        "kind: reserved from the threshold");
  Check(OutOfBalanceKindFor(Read(0, kNow, 0)) == OutOfBalanceKind::Exhausted,
        "kind: nothing held is used up");
  Check(OutOfBalanceKindFor(Read(0, kNow, kLow)) == OutOfBalanceKind::Exhausted,
        "kind: less than the threshold held is used up");
  Check(OutOfBalanceKindFor(AccountBalance{}) == OutOfBalanceKind::Unknown,
        "kind: an unknown balance says neither");
  Check(OutOfBalanceKindFor(Read(0, kNow, 0, /*pro=*/true)) == OutOfBalanceKind::Unknown,
        "kind: Pro says neither");
  Check(OutOfBalanceKindFor(Read(kBack, kNow, 30 * kGib)) == OutOfBalanceKind::Unknown,
        "kind: a balance that reads available says neither");
}

// (n) the balance running out and coming back never connects a user who did
// not ask to connect
void TestRecoveryNeverConnectsWithoutAnAsk() {
  Recovery r;
  long long t = kNow;
  bool any = false;
  for (int round = 0; round < 5; ++round) {
    for (bool gate : {true, false}) {
      t += kMinute;
      any |= Disconnected(r, 0, t, gate) != RecoveryStepKind::None;
      t += kMinute;
      any |= Disconnected(r, kBack, t, gate) != RecoveryStepKind::None;
    }
    t += kMinute;
    any |= r.Observe(false, true, Read(kBack, t), t).kind != RecoveryStepKind::None;
  }
  Check(!any && !r.State().startWaiting, "recovery: connected a user who did not ask");
}

// (o) a refused start runs again once, when data is back, to what was asked
void TestRecoveryRefusedStartOnce() {
  Recovery r;
  r.StartRefused("de", kNow);
  Check(r.State().startWaiting, "recovery: a refused start waits");
  Check(Disconnected(r, 0, kNow + kMinute, true) == RecoveryStepKind::None,
        "recovery: an empty reading waits");
  const RecoveryStep<std::string> step = r.Observe(false, false, Read(kBack, kNow + 2 * kMinute),
                                                   kNow + 2 * kMinute);
  Check(step.kind == RecoveryStepKind::Start && step.target == "de",
        "recovery: data back runs the refused start to its target");
  Check(!r.State().startWaiting, "recovery: the start no longer waits once run");
  Check(Disconnected(r, kBack, kNow + 3 * kMinute) == RecoveryStepKind::None,
        "recovery: the refused start runs once");
}

// (p) a balance read before the block, or at the start of a hold, never
// retries
void TestRecoveryStaleReadingsNeverRetry() {
  Recovery r;
  r.StartRefused("de", kNow);
  Check(Disconnected(r, kBack, kNow - kMinute) == RecoveryStepKind::None,
        "recovery: a reading from before the block retried");
  Check(Disconnected(r, kBack, kNow + kMinute) == RecoveryStepKind::Start,
        "recovery: a reading after the block decides");

  Recovery hold;
  Check(hold.Observe(true, true, Read(kBack, kNow - 10 * kMinute), kNow).kind ==
            RecoveryStepKind::None,
        "recovery: the reading from before a hold rebuilt it");
  Check(Held(hold, 0, kNow + kMinute) == RecoveryStepKind::None, "recovery: the hold waits");
  Check(Held(hold, kBack, kNow + 2 * kMinute) == RecoveryStepKind::Rebuild,
        "recovery: a held connection is rebuilt when reserved data returns");
}

// (q) one retry per recovery, at most three in a row
void TestRecoveryOncePerRecoveryAndBounded() {
  Recovery r;
  Held(r, 0, kNow);
  Check(Held(r, kBack, kNow + kMinute) == RecoveryStepKind::Rebuild, "recovery: first rebuild");
  Check(Held(r, kBack, kNow + 2 * kMinute) == RecoveryStepKind::None &&
            Held(r, kBack, kNow + 3 * kMinute) == RecoveryStepKind::None,
        "recovery: rebuilt again without the balance running out and coming back");
  Held(r, 0, kNow + 4 * kMinute);
  Check(Held(r, kBack, kNow + 5 * kMinute) == RecoveryStepKind::Rebuild,
        "recovery: a second recovery rebuilds again");

  Recovery bounded;
  int rebuilds = 0;
  long long t = kNow;
  for (int round = 0; round < 10; ++round) {
    t += kMinute;
    Held(bounded, 0, t);
    t += kMinute;
    rebuilds += Held(bounded, kBack, t) == RecoveryStepKind::Rebuild ? 1 : 0;
  }
  Check(rebuilds == kRecoveryMaxRetries, "recovery: " + std::to_string(rebuilds) +
                                             " rebuilds in a row, want " +
                                             std::to_string(kRecoveryMaxRetries));
  Check(!bounded.State().retriesLeft, "recovery: no retries left after the bound");

  // a new ask from the user refills them
  t += kMinute;
  bounded.StartRefused("fr", t);
  Check(bounded.State().retriesLeft, "recovery: a new ask refills the retries");
  t += kMinute;
  Check(Held(bounded, kBack, t) == RecoveryStepKind::Start, "recovery: the new ask runs");

  // and so does a retried connection that stays out of the block
  Recovery up;
  t = kNow;
  for (int round = 0; round < kRecoveryMaxRetries; ++round) {
    t += kMinute;
    Held(up, 0, t);
    t += kMinute;
    Held(up, kBack, t);
  }
  const long long lastRetry = t;
  up.Observe(false, true, Read(kBack, t + 1), lastRetry + kMinute);
  Check(!up.State().retriesLeft, "recovery: refilled before the connection stayed up long enough");
  up.Observe(false, true, Read(kBack, lastRetry + kRecoveryBudgetResetMs),
             lastRetry + kRecoveryBudgetResetMs);
  Check(up.State().retriesLeft, "recovery: a connection that stayed up did not refill the retries");
}

// (r) Cancel and the user's Disconnect end the wait; a hold that ends by itself
// is not rebuilt; data is back only at the threshold; the latest refused start
// wins over the held connection
void TestRecoveryEndsAndEdges() {
  Recovery cancelled;
  cancelled.StartRefused("de", kNow);
  cancelled.Clear();
  Check(!cancelled.State().startWaiting &&
            Disconnected(cancelled, 0, kNow + kMinute) == RecoveryStepKind::None &&
            Disconnected(cancelled, kBack, kNow + 2 * kMinute) == RecoveryStepKind::None,
        "recovery: a cancelled start ran");

  Recovery disconnected;
  Held(disconnected, 0, kNow);
  disconnected.Clear();
  Check(Disconnected(disconnected, 0, kNow + kMinute, true) == RecoveryStepKind::None &&
            Disconnected(disconnected, kBack, kNow + 2 * kMinute, true) == RecoveryStepKind::None,
        "recovery: a held connection the user disconnected was reconnected");

  Recovery recovered;
  Held(recovered, 0, kNow);
  recovered.Observe(false, true, Read(kBack, kNow + kMinute), kNow + kMinute);
  Check(recovered.Observe(false, true, Read(kBack, kNow + 2 * kMinute), kNow + 2 * kMinute).kind ==
            RecoveryStepKind::None,
        "recovery: a hold that ended by itself was rebuilt");

  Recovery threshold;
  threshold.StartRefused("", kNow);
  Check(Disconnected(threshold, kLow, kNow + kMinute) == RecoveryStepKind::None,
        "recovery: data counted back below the threshold");
  Check(threshold.Observe(true, false, AccountBalance{}, kNow + 2 * kMinute).kind ==
            RecoveryStepKind::None,
        "recovery: an unknown balance retried");
  Check(Disconnected(threshold, kBack, kNow + 3 * kMinute) == RecoveryStepKind::Start,
        "recovery: data back at the threshold");

  Recovery latest;
  Held(latest, 0, kNow);
  latest.StartRefused("jp", kNow + kMinute / 2);
  const RecoveryStep<std::string> step =
      latest.Observe(true, true, Read(kBack, kNow + kMinute), kNow + kMinute);
  Check(step.kind == RecoveryStepKind::Start && step.target == "jp",
        "recovery: the latest refused start wins over the held connection");
}

// (s) the app's wiring in miniature: the gate's refusal records the refused
// gesture, and the recovery runs it again past the gate once data is back. The
// gate here stands in for the sdk's, which refuses while the account is out of
// balance (SdkHost::AdmitStartConnect, SetStartConnectGate).
void TestRecoveryRunsTheRefusedGesturePastTheGate() {
  FakeSinks sinks;
  BalanceRecovery<std::function<void()>> recovery;
  bool outOfBalance = true;  // the sdk's start gate refuses
  bool bypass = false;       // SdkHost::RetryRefusedConnect
  int sessionRequests = 0;
  long long nowMs = kNow;
  std::function<void()> connect;
  connect = [&] {
    if (!bypass && outOfBalance) {
      sinks.Upgrade();
      recovery.StartRefused(connect, nowMs);
      return;
    }
    ++sessionRequests;
  };
  connect();
  Check(sinks.upgrades == 1 && sessionRequests == 0 && recovery.State().startWaiting,
        "wiring: the refused gesture does not wait on the balance");
  nowMs += kMinute;
  RecoveryStep<std::function<void()>> step = recovery.Observe(true, false, Read(0, nowMs), nowMs);
  Check(step.kind == RecoveryStepKind::None && sessionRequests == 0,
        "wiring: an empty balance ran the gesture");
  nowMs += kMinute;
  step = recovery.Observe(true, false, Read(30 * kGib, nowMs), nowMs);
  if (step.kind == RecoveryStepKind::Start && step.target) {
    bypass = true;
    step.target();
    bypass = false;
  }
  Check(sessionRequests == 1 && sinks.upgrades == 1,
        "wiring: data back did not run the refused gesture past the gate");
}

// (t) the banner's lines for the kind and the recovery, and when it opens
void TestRecoveryLines() {
  const RecoveryState waiting{false, true};
  const RecoveryState startWaiting{true, true};
  const RecoveryState spent{false, false};
  for (OutOfBalanceKind kind :
       {OutOfBalanceKind::Unknown, OutOfBalanceKind::Reserved, OutOfBalanceKind::Exhausted}) {
    Check(RecoveryLinesFor(true, true, kind, std::nullopt).kind == kind,
          "lines: the kind shows while out of balance");
    Check(RecoveryLinesFor(false, false, kind, std::nullopt).kind == OutOfBalanceKind::Unknown,
          "lines: the kind shows outside the gate");
  }
  Check(RecoveryLinesFor(true, true, OutOfBalanceKind::Reserved, waiting) ==
            RecoveryLines{OutOfBalanceKind::Reserved, true, false},
        "lines: a held connection is promised a reconnect, with no Cancel");
  Check(RecoveryLinesFor(false, false, OutOfBalanceKind::Unknown, startWaiting) ==
            RecoveryLines{OutOfBalanceKind::Unknown, true, true},
        "lines: a refused start waits with Cancel outside the gate");
  Check(!RecoveryLinesFor(true, false, OutOfBalanceKind::Exhausted, waiting).willReconnect,
        "lines: promised a reconnect with nothing waiting");
  Check(!RecoveryLinesFor(true, true, OutOfBalanceKind::Exhausted, spent).willReconnect &&
            !RecoveryLinesFor(true, true, OutOfBalanceKind::Exhausted, std::nullopt).willReconnect,
        "lines: promised a reconnect with no retries left");
  Check(BannerOpen(true, std::nullopt) && BannerOpen(false, startWaiting) &&
            !BannerOpen(false, waiting) && !BannerOpen(false, std::nullopt),
        "lines: the banner opens out of balance and for a waiting start only");
}

// What the alert says about the traffic is what the service reports: the routes
// decide whether anything is held, and with none the firewall decides whether
// the machine is blocked or out in the clear.
void TestTrafficLineSaysWhatTheServiceReports() {
  Check(TrafficLineFor(true, true, true) == TrafficLine::Held,
        "traffic line: captured with a firewall policy is held");
  Check(TrafficLineFor(true, true, false) == TrafficLine::Held,
        "traffic line: captured with no firewall policy is still held");
  Check(TrafficLineFor(true, false, false) == TrafficLine::NotProtected,
        "traffic line: a session with no capture and no policy is not protected");
  Check(TrafficLineFor(true, false, true) == TrafficLine::Blocked,
        "traffic line: a session with no capture under a policy is blocked");
  Check(TrafficLineFor(false, false, false) == TrafficLine::None,
        "traffic line: no session says nothing about the traffic");
  Check(TrafficLineFor(false, true, true) == TrafficLine::None,
        "traffic line: no session says nothing, whatever is left installed");
}

bool Same(const char* a, const std::string& b) { return a != nullptr && b == a; }

// The strings for those lines, one wording for each reason.
void TestTrafficLineStrings() {
  Check(Same(TrafficLineKey(false, TrafficLine::Held), "insufficient_balance_held_notice"),
        "strings: out of balance and held names the upgrade");
  Check(Same(TrafficLineKey(true, TrafficLine::Held), "data_limit_held_notice"),
        "strings: at a data limit and held offers no upgrade");
  for (bool dataLimit : {false, true}) {
    Check(Same(TrafficLineKey(dataLimit, TrafficLine::NotProtected), "conn_not_protected"),
          "strings: no capture and no policy says it is not protected");
    Check(Same(TrafficLineKey(dataLimit, TrafficLine::Blocked), "conn_traffic_blocked"),
          "strings: no capture under a policy says it is blocked, not exposed");
  }
  Check(Same(TrafficLineKey(false, TrafficLine::None), "insufficient_balance_message"),
        "strings: out of balance with no session asks for balance");
  Check(TrafficLineKey(true, TrafficLine::None) == nullptr,
        "strings: a data limit with no session has nothing to ask for");
  Check(Same(AlertTitleKey(false), "insufficient_balance"), "strings: the balance's title");
  Check(Same(AlertTitleKey(true), "data_limit_reached"), "strings: the data limit's title");
}

// The defect: a session that starts out of balance sits in Preparing, with no
// routes and no policy, and both surfaces told the user their traffic was held in
// the tunnel. The same decision serves both, so neither can say it now.
void TestSessionThatNeverCapturedIsNotToldItIsHeld() {
  const bool sessionUp = true;
  const bool routesInstalled = false;  // Preparing: no provider proof, no capture
  const bool firewallInForce = false;  // the kill switch is off
  FakeSinks sinks;
  GateNoticeTracker tracker;
  ReactToBalancePush(tracker, /*insufficientBalance=*/true, /*supporter=*/false,
                     /*confirming=*/false, sinks);
  Check(sinks.notices == 1, "never captured: the user is still told");
  const TrafficLine line = TrafficLineFor(sessionUp, routesInstalled, firewallInForce);
  Check(!Same(TrafficLineKey(false, line), "insufficient_balance_held_notice"),
        "never captured: the notice does not claim the traffic is held");
  Check(Same(TrafficLineKey(false, line), "conn_not_protected"),
        "never captured: the notice says the traffic is not protected");
  Check(Same(TrafficLineKey(false, TrafficLineFor(sessionUp, routesInstalled, true)),
             "conn_traffic_blocked"),
        "never captured, kill switch on: blocked, not unprotected");
  Check(sinks.disconnects == 0, "never captured: nothing disconnects");
}

void TestDataLimitIsAPayingAccountsRefusal() {
  {
    DataLimitGate gate;
    Check(gate.Observe(true, true, true, false), "data limit: Pro refused reads as the limit");
    Check(!OutOfBalance(true, true, false), "data limit: Pro stays outside the upgrade gate");
    Check(!gate.Observe(false, true, true, false), "data limit: ends with the refusal");
  }
  {
    DataLimitGate gate;
    Check(!gate.Observe(true, true, false, false), "data limit: not Pro is out of balance instead");
    Check(OutOfBalance(true, false, false), "data limit: not Pro is in the upgrade gate");
  }
  {
    DataLimitGate gate;
    Check(!gate.Observe(false, true, true, false), "data limit: Pro with no refusal is not one");
  }
  {
    DataLimitGate gate;
    Check(!gate.Observe(true, true, true, true), "data limit: a confirmation poll defers it");
    Check(gate.Observe(true, true, true, false), "data limit: and it reads as one after the poll");
  }
}

// The trap in the alert: a purchase while held turns the plan Pro with the old
// refusal still standing. That refusal was about the balance the purchase fixed.
void TestDataLimitIgnoresARefusalFromBeforePro() {
  DataLimitGate gate;
  Check(!gate.Observe(true, true, false, false), "upgrade: refused before Pro, no limit");
  Check(!gate.Observe(true, true, false, true), "upgrade: the confirmation poll, no limit");
  Check(!gate.Observe(true, true, true, true), "upgrade: Pro under the poll, no limit");
  Check(!gate.Observe(true, true, true, false),
        "upgrade: the old refusal after the purchase does not read as a limit");
  Check(!gate.Observe(true, true, true, false), "upgrade: nor on the next push");
  Check(!gate.Observe(false, true, true, false), "upgrade: the refusal clears");
  Check(gate.Observe(true, true, true, false),
        "upgrade: a refusal the Pro plan got is a limit, after the old one cleared");
}

// The plan not fetched yet is not a plan: the first balance of a launch is not
// an upgrade, whichever way it reads.
void TestDataLimitWaitsForTheFirstBalance() {
  {
    DataLimitGate gate;
    Check(!gate.Observe(true, false, false, false), "first balance: unknown plan, no limit yet");
    Check(gate.Observe(true, true, true, false),
          "first balance: Pro on the first reading is no upgrade, the refusal is a limit");
  }
  {
    DataLimitGate gate;
    Check(!gate.Observe(true, false, false, false), "first balance: unknown plan again");
    Check(!gate.Observe(true, true, false, false), "first balance: not Pro is out of balance");
    Check(!gate.Observe(true, true, true, false), "first balance: then a purchase, no limit");
  }
}

void TestDataLimitNoticeOncePerEpisodeAndNeverDisconnects() {
  FakeSinks sinks;
  GateNoticeTracker tracker;
  DataLimitGate gate;
  const auto push = [&](bool refused, bool known, bool pro, bool confirming) {
    ReactToDataLimitPush(tracker, refused, gate.Observe(refused, known, pro, confirming), sinks);
  };
  push(true, false, false, false);
  Check(sinks.dataLimitNotices == 0, "notice: not before the plan is known");
  push(true, true, true, true);
  Check(sinks.dataLimitNotices == 0, "notice: not during a confirmation poll");
  push(true, true, true, false);
  Check(sinks.dataLimitNotices == 1, "notice: posted for the limit");
  push(true, true, true, false);
  push(true, true, true, false);
  Check(sinks.dataLimitNotices == 1, "notice: once per episode");
  push(false, true, true, false);
  push(true, true, true, false);
  Check(sinks.dataLimitNotices == 2, "notice: a new refusal is a new episode");
  Check(sinks.notices == 0, "notice: the balance's notice stays out of it");
  Check(sinks.disconnects == 0, "notice: a data limit never disconnects");

  FakeSinks upgraded;
  GateNoticeTracker upgradedTracker;
  DataLimitGate upgradedGate;
  ReactToDataLimitPush(upgradedTracker, true, upgradedGate.Observe(true, true, false, false), upgraded);
  ReactToDataLimitPush(upgradedTracker, true, upgradedGate.Observe(true, true, true, false), upgraded);
  Check(upgraded.dataLimitNotices == 0, "notice: a purchase does not announce a data limit");
}

void TestDataLimitBannerHasNothingToBuy() {
  Check(!BannerOffersUpgrade(true), "banner: a data limit offers no upgrade");
  Check(BannerOffersUpgrade(false), "banner: out of balance keeps its upgrade");
  Check(BannerOpen(/*outOfBalance or data limit=*/true, RecoveryState{}), "banner: opens for the limit");
  const RecoveryLines lines = RecoveryLinesFor(/*outOfBalance=*/false, /*sessionUp=*/true,
                                               OutOfBalanceKind::Exhausted, RecoveryState{});
  Check(!lines.willReconnect, "banner: the limit promises no reconnect, nothing is waiting on it");
  Check(lines.kind == OutOfBalanceKind::Unknown, "banner: the limit says nothing about the balance");
}

}  // namespace

// Checkout is a page in another process, so the capture takes it and a firewall
// policy stops it: the banner says to disconnect first while either stands, and
// only then. With neither the page goes out the normal way, no session has nothing
// to disconnect from, and a data limit has nothing to pay for.
void TestBannerSaysDisconnectFirst() {
  for (TrafficLine line : {TrafficLine::Held, TrafficLine::Blocked}) {
    Check(BannerSaysDisconnectFirst(/*outOfBalance=*/true, line),
          "disconnect first: out of balance, and the traffic cannot get out");
    Check(!BannerSaysDisconnectFirst(/*outOfBalance=*/false, line),
          "disconnect first: not out of balance, nothing to pay for here");
  }
  for (bool outOfBalance : {false, true}) {
    Check(!BannerSaysDisconnectFirst(outOfBalance, TrafficLine::NotProtected),
          "disconnect first: no capture and no policy, the page goes out the normal way");
    Check(!BannerSaysDisconnectFirst(outOfBalance, TrafficLine::None),
          "disconnect first: no session, nothing to disconnect from");
  }
  // from what the service reports, the way the banner asks
  Check(BannerSaysDisconnectFirst(true, TrafficLineFor(true, true, false)),
        "disconnect first: routes in, held");
  Check(BannerSaysDisconnectFirst(true, TrafficLineFor(true, false, true)),
        "disconnect first: no routes under a policy, blocked");
  Check(!BannerSaysDisconnectFirst(true, TrafficLineFor(true, false, false)),
        "disconnect first: a session that never captured");
  Check(!BannerSaysDisconnectFirst(true, TrafficLineFor(false, true, true)),
        "disconnect first: no session, whatever is left installed");
}

// The banner tells the user to disconnect, so it has to offer it, for as long as
// the connect button would and only for the refusal: a refused start that waits
// keeps the banner open with no session to end.
void TestBannerOffersDisconnect() {
  Check(BannerOffersDisconnect(/*refused=*/true, /*sessionUp=*/true),
        "banner disconnect: a refused session can be ended from the banner");
  Check(!BannerOffersDisconnect(/*refused=*/true, /*sessionUp=*/false),
        "banner disconnect: no session, nothing to end");
  Check(!BannerOffersDisconnect(/*refused=*/false, /*sessionUp=*/true),
        "banner disconnect: open only for a waiting start, Cancel is its way out");
  Check(!BannerOffersDisconnect(/*refused=*/false, /*sessionUp=*/false),
        "banner disconnect: nothing refused and no session");
}

int main() {
  TestGate();
  TestConnectButton();
  TestFailedOffersDisconnectBesideRetry();
  TestNoAutoDisconnect();
  TestNotice();
  TestNoticeQuietTime();
  TestOutOfBalanceKind();
  TestRecoveryNeverConnectsWithoutAnAsk();
  TestRecoveryRefusedStartOnce();
  TestRecoveryStaleReadingsNeverRetry();
  TestRecoveryOncePerRecoveryAndBounded();
  TestRecoveryEndsAndEdges();
  TestRecoveryRunsTheRefusedGesturePastTheGate();
  TestRecoveryLines();
  TestTrafficLineSaysWhatTheServiceReports();
  TestTrafficLineStrings();
  TestSessionThatNeverCapturedIsNotToldItIsHeld();
  TestDataLimitIsAPayingAccountsRefusal();
  TestDataLimitIgnoresARefusalFromBeforePro();
  TestDataLimitWaitsForTheFirstBalance();
  TestDataLimitNoticeOncePerEpisodeAndNeverDisconnects();
  TestDataLimitBannerHasNothingToBuy();
  TestBannerSaysDisconnectFirst();
  TestBannerOffersDisconnect();
  std::cout << (gCases - gFailures) << "/" << gCases << " balance gate checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
