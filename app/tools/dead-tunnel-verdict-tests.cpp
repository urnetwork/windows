// Executable spec for the dead-tunnel failsafe's decision
// (Service/DeadTunnelVerdict.h). A connected session is never stopped by a rule
// about traffic (owner rule, 2026-12-16; connect/CODESTYLE.md "Connected apps
// hold traffic until a provider is available"): NoExit and NoInbound hold the
// capture and reconnect, kill switch on or off, and only a wedged sdk is a
// teardown. On an account out of balance (owner decisions 2026-10-02 and
// 2026-11-02) the traffic rules do not even fire: its traffic stays captured,
// the banner and the tray notice tell the user, and Disconnect is theirs to
// press. The watchdog itself needs Windows and
// the sdk, so Session below takes the steps its evaluator takes on a tick
// (TunnelWatchdog::RunEvaluator; tests/dead_tunnel_verdict_test.go reads that they
// are the ones it takes) over the readings the sdk gives such a session: a window
// that never admits a provider, or one that loses its exits once its contracts run
// out, with the sampler answering all along. A device the platform holds off for
// its network's concurrent client limit (owner, 2026-11-08) is held the same way:
// its window never forms either, and a stop would let the traffic out and hand the
// session to a device that dials past the hold. Run against the same headers the
// service compiles, on any host with a C++20 compiler. No clocks: the time is an
// explicit input.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -pthread -I ../src/Service -I ../src/Common -I ../src/App dead-tunnel-verdict-tests.cpp -o /tmp/dead-tunnel-verdict-tests && /tmp/dead-tunnel-verdict-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>

#include "BalanceGate.h"
#include "DataInfo.h"
#include "DeadTunnelVerdict.h"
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

const TunnelWatchdogSettings kWatchdog;
const DeadTunnelSettings& kDead = kWatchdog.deadTunnel;

// What the sampler reads each interval, and what the pump's counters do between.
struct Readings {
  int64_t generation = 1;
  int64_t added = 0;
  int64_t proven = 0;
  bool minSatisfied = false;
  bool insufficientBalance = false;
  bool noPermission = false;
  bool balanceRead = true;
  // ClientLimitStatus: the platform closed the device for its network's client
  // limit; unread for a status that could not be read.
  bool clientLimitExceeded = false;
  bool clientLimitRead = true;
  bool answering = true;
  uint64_t outPerTick = 50;
  uint64_t inPerTick = 0;
};

struct Tick {
  DeadTunnelVerdict verdict;
  BalanceStep balanceStep = BalanceStep::None;
  bool outOfBalance = false;
  ClientLimitStep clientLimitStep = ClientLimitStep::None;
  bool clientLimitHeld = false;
};

// One watched Up session, ticked as RunEvaluator ticks it.
struct Session {
  Readings readings;
  int64_t now = 1000000;
  int64_t ticks = 0;
  bool armedEver = false;
  // the channel
  int64_t proven = 0;
  int64_t lastProvenMillis = -1;
  int64_t lastSampleMillis = -1;
  BalanceReading balance;
  ClientLimitReading clientLimitReading;
  int64_t connectionGeneration = 1;
  bool providerWindowMinSatisfied = false;
  // the pump
  uint64_t outbound = 0;
  uint64_t inbound = 0;
  // the evaluator
  int64_t sessionStartMillis = now;
  int64_t trafficStartMillis = now;
  TrafficTracker traffic;
  ConnectionEpochTracker connectionEpoch;
  OutOfBalanceHold outOfBalance;
  ClientLimitHold clientLimit;

  Session() { connectionEpoch.Observe(connectionGeneration, providerWindowMinSatisfied); }

  void Sample() {
    if (!readings.answering) return;
    // the reconnect a hold asked for (RunConnected): the device rebuilt its
    // connection, which the sample reads as a new generation
    if (reconnectRequested) {
      reconnectRequested = false;
      readings.generation += 1;
    }
    proven = readings.proven;
    if (readings.proven > 0) lastProvenMillis = now;
    lastSampleMillis = now;
    connectionGeneration = readings.generation;
    providerWindowMinSatisfied = readings.minSatisfied;
    if (readings.balanceRead) {
      balance = BalanceReading{.sampled = true,
                               .insufficientBalance = readings.insufficientBalance,
                               .noPermission = readings.noPermission,
                               .connectionGeneration = readings.generation,
                               .providerAddedCount = readings.added};
    }
    if (readings.clientLimitRead) {
      clientLimitReading =
          ClientLimitReading{.sampled = true, .exceeded = readings.clientLimitExceeded};
    }
  }

  void Rebase() {
    sessionStartMillis = now;
    trafficStartMillis = now;
    traffic.Reset(outbound, inbound);
    connectionEpoch.Observe(connectionGeneration, providerWindowMinSatisfied);
  }

  // A tick: `step` after the last, and a freeze if that is at the freeze bar.
  Tick Step(int64_t step = kWatchdog.evaluateIntervalMillis) {
    now += step;
    outbound += readings.outPerTick;
    inbound += readings.inPerTick;

    Tick tick;
    tick.clientLimitStep = clientLimit.Observe(clientLimitReading);
    tick.clientLimitHeld = clientLimit.held();
    tick.balanceStep = outOfBalance.Observe(balance);
    tick.outOfBalance = outOfBalance.held();
    if (step >= kWatchdog.frozenMillis || tick.balanceStep == BalanceStep::Released ||
        tick.clientLimitStep == ClientLimitStep::Released) {
      Rebase();
    } else {
      const ConnectionEpochUpdate update =
          connectionEpoch.Observe(connectionGeneration, providerWindowMinSatisfied);
      if (update.verdictClockReset) sessionStartMillis = now;
      if (update.trafficClockReset) {
        trafficStartMillis = now;
        traffic.Reset(outbound, inbound);
      }
      traffic.Observe(outbound, inbound, now);

      DeadTunnelSignals signals;
      signals.tunnelUp = true;
      signals.routesInstalled = true;
      signals.upSinceMillis = sessionStartMillis;
      signals.trafficStartMillis = trafficStartMillis;
      signals.providerWindowReady = connectionEpoch.FastVerdictEligible();
      signals.provenCount = proven;
      signals.lastProvenMillis = StampInSession(lastProvenMillis, sessionStartMillis);
      signals.lastSampleMillis = StampInSession(lastSampleMillis, sessionStartMillis);
      signals.lastInboundMillis = traffic.lastInboundMillis();
      signals.outboundSinceInbound = traffic.outboundSinceInbound();
      signals.outOfBalance = outOfBalance.held();
      signals.clientLimitHeld = clientLimit.held();
      tick.verdict = Evaluate(signals, now, kDead);
    }
    if (tick.verdict.armed) armedEver = true;
    if (++ticks % (kWatchdog.sampleIntervalMillis / kWatchdog.evaluateIntervalMillis) == 0) Sample();
    return tick;
  }

  // The elapsed time at the first verdict of either action and its reason, or
  // -1 for none in `millis`. A hold is a verdict too: it reconnects the device.
  int64_t RunUntilDead(int64_t millis, DeadTunnelReason* reason = nullptr) {
    for (int64_t elapsed = kWatchdog.evaluateIntervalMillis; elapsed <= millis;
         elapsed += kWatchdog.evaluateIntervalMillis) {
      const Tick tick = Step();
      if (tick.verdict.reason != DeadTunnelReason::None) {
        if (reason != nullptr) *reason = tick.verdict.reason;
        return elapsed;
      }
    }
    return -1;
  }

  void Run(int64_t millis) {
    for (int64_t elapsed = 0; elapsed < millis; elapsed += kWatchdog.evaluateIntervalMillis) Step();
  }

  // The watch over a connected session, as RunEvaluator keeps it: a verdict
  // whose action is a hold asks the sampler to reconnect the device (the next
  // sample reads the rebuilt connection's new generation) and starts every
  // window again; one whose action is Stop ends the watch. The elapsed time at
  // a stop and its reason, or -1 for none.
  int holds = 0;
  int64_t firstHoldAt = -1;
  int64_t shortestHoldGap = -1;
  DeadTunnelReason firstHoldReason = DeadTunnelReason::None;
  bool reconnectRequested = false;
  int64_t RunConnected(int64_t millis, DeadTunnelReason* stopReason = nullptr) {
    int64_t lastHoldAt = -1;
    for (int64_t elapsed = kWatchdog.evaluateIntervalMillis; elapsed <= millis;
         elapsed += kWatchdog.evaluateIntervalMillis) {
      const Tick tick = Step();
      const DeadTunnelAction action = DeadTunnelActionFor(tick.verdict.reason);
      if (action == DeadTunnelAction::HoldAndReconnect) {
        if (holds++ == 0) {
          firstHoldAt = elapsed;
          firstHoldReason = tick.verdict.reason;
        }
        if (lastHoldAt >= 0 && (shortestHoldGap < 0 || elapsed - lastHoldAt < shortestHoldGap))
          shortestHoldGap = elapsed - lastHoldAt;
        lastHoldAt = elapsed;
        reconnectRequested = true;
        Rebase();
        continue;
      }
      if (action == DeadTunnelAction::Stop) {
        if (stopReason != nullptr) *stopReason = tick.verdict.reason;
        return elapsed;
      }
    }
    return -1;
  }
};

void FormAndCarry(Session& session) {
  session.readings.added = 2;
  session.readings.proven = 2;
  session.readings.minSatisfied = true;
  session.readings.inPerTick = 40;
  session.Sample();
  session.Run(60000);
}

void LoseExits(Session& session) {
  session.readings.added = 0;
  session.readings.proven = 0;
  session.readings.inPerTick = 0;
}

const int64_t kLong = 10 * kDead.deadSlowMillis;

void TestOutOfBalanceIsNotStopped() {
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "a session that starts out of balance is not stopped past NoExit's window");
    Check(!session.armedEver, "...and no countdown ever said it would be");
  }
  {
    Session session;
    FormAndCarry(session);
    session.readings.insufficientBalance = true;
    LoseExits(session);
    Check(session.RunUntilDead(kLong) == -1,
          "a session that runs out while up is not stopped past NoInbound's window");
    Check(!session.armedEver, "...and no countdown ever said it would be");
  }
  {
    Session session;
    FormAndCarry(session);
    session.readings.insufficientBalance = true;
    session.readings.inPerTick = 0;
    Check(session.RunUntilDead(30 * 60000) == -1, "exits that still read proven after the refusal");
    LoseExits(session);
    Check(session.RunUntilDead(kLong) == -1, "...and that go later, are not stopped either");
  }
}

// In balance, the traffic rules fire at their windows; their action is a hold
// and a reconnect, never a teardown, and no countdown warns of one.
void TestInBalanceIsHeldAsDocumented() {
  {
    Session session;
    session.Sample();
    DeadTunnelReason reason = DeadTunnelReason::None;
    const int64_t at = session.RunUntilDead(kLong, &reason);
    Check(at == kDead.deadSlowMillis && reason == DeadTunnelReason::NoExit &&
              DeadTunnelActionFor(reason) == DeadTunnelAction::HoldAndReconnect,
          "the same session in balance is held with NoExit, at its window");
    Check(!session.armedEver, "...and no countdown warned of a teardown");
  }
  {
    Session session;
    FormAndCarry(session);
    LoseExits(session);
    DeadTunnelReason reason = DeadTunnelReason::None;
    const int64_t at = session.RunUntilDead(kLong, &reason);
    Check(reason == DeadTunnelReason::NoInbound && at >= kDead.deadFastMillis &&
              at <= kDead.deadFastMillis + kWatchdog.sampleIntervalMillis &&
              DeadTunnelActionFor(reason) == DeadTunnelAction::HoldAndReconnect,
          "the same session in balance that ran dead while up is held with NoInbound, at its window");
  }
}

// THE OWNER'S RULE (2026-12-16): a connected session with no provider is held
// for as long as it lasts and only reconnected, kill switch on or off. Before
// it, the first of these verdicts tore the session down: with the kill switch
// off to the ordinary route, with it on to Armed.
void TestAConnectedSessionWithNoProviderIsHeldNeverStopped() {
  {
    Session session;
    session.Sample();
    DeadTunnelReason stopped = DeadTunnelReason::None;
    Check(session.RunConnected(kLong, &stopped) == -1,
          "a connected session with no provider is held, never stopped");
    Check(session.firstHoldAt == kDead.deadSlowMillis &&
              session.firstHoldReason == DeadTunnelReason::NoExit,
          "...its first hold is NoExit's, at its window");
    Check(session.holds >= 5, "...and the device is reconnected again while it lasts");
    Check(session.shortestHoldGap >= kDead.deadSlowMillis,
          "...no sooner than a whole window after the last reconnect");
    Check(!session.armedEver, "...and no countdown ever warned of a teardown");
    Check(balance::TrafficLineFor(/*sessionUp=*/true, /*routesInstalled=*/true,
                                  /*firewallInForce=*/false) == balance::TrafficLine::Held,
          "...so the app keeps saying the traffic is held, with the kill switch off");
  }
  {
    Session session;
    FormAndCarry(session);
    LoseExits(session);
    DeadTunnelReason stopped = DeadTunnelReason::None;
    Check(session.RunConnected(kLong, &stopped) == -1,
          "a connected session that lost every provider is held, never stopped");
    Check(session.firstHoldReason == DeadTunnelReason::NoInbound,
          "...its first hold is NoInbound's");
    Check(session.holds >= 2 && session.shortestHoldGap >= kDead.deadFastMillis,
          "...and it is reconnected again, no sooner than a window apart");
  }
  {
    // the providers come back after a reconnect: nothing fires again
    Session session;
    session.Sample();
    Check(session.RunConnected(kDead.deadSlowMillis + kWatchdog.evaluateIntervalMillis) == -1 &&
              session.holds == 1,
          "the first hold reconnects");
    FormAndCarry(session);
    const int holds = session.holds;
    Check(session.RunConnected(kLong) == -1 && session.holds == holds,
          "a reconnect that found providers carrying is not held again");
  }
}

void TestTheBalanceReturning() {
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(5 * 60000);
    session.readings.insufficientBalance = false;
    session.Sample();
    const Tick released = session.Step();
    Check(released.balanceStep == BalanceStep::Released && !released.outOfBalance,
          "a contract granted on the refused destination ends the hold");
    Check(released.verdict.reason == DeadTunnelReason::None && !released.verdict.armed,
          "...and the rule it kept back does not fire on that tick");
    DeadTunnelReason reason = DeadTunnelReason::None;
    const int64_t at = session.RunUntilDead(kLong, &reason);
    Check(at == kDead.deadSlowMillis && reason == DeadTunnelReason::NoExit &&
              DeadTunnelActionFor(reason) == DeadTunnelAction::HoldAndReconnect,
          "...and a tunnel still dead a full window later is held and reconnected");
  }
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(5 * 60000);
    session.readings.insufficientBalance = false;
    session.readings.added = 2;
    session.readings.proven = 2;
    session.readings.minSatisfied = true;
    session.readings.inPerTick = 40;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1, "the exits coming back with the contracts stop nothing");
  }
  {
    Session session;
    bool neverStopped = true;
    for (int round = 0; round < 8; ++round) {
      session.readings.insufficientBalance = true;
      session.Sample();
      neverStopped = session.RunUntilDead(2 * kDead.deadSlowMillis) == -1 && neverStopped;
      session.readings.insufficientBalance = false;
      session.Sample();
      neverStopped = session.RunUntilDead(kDead.deadSlowMillis / 2) == -1 && neverStopped;
    }
    Check(neverStopped, "a small grant and a refusal taking turns near zero cost no stop");
  }
}

void TestAStaleOrMissingSignalKeepsTheHold() {
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(60000);
    session.readings.insufficientBalance = false;
    session.readings.generation = 2;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "a reset by a new destination, with nothing admitted, keeps the hold");
    Check(!session.armedEver, "...with no countdown");
    session.readings.added = 1;
    session.Sample();
    Check(session.Step().balanceStep == BalanceStep::Released,
          "a provider admitted past the reset ends it");
    DeadTunnelReason reason = DeadTunnelReason::None;
    Check(session.RunUntilDead(kLong, &reason) == kDead.deadSlowMillis &&
              reason == DeadTunnelReason::NoExit,
          "...and that provider going silent is a dead tunnel in balance, held and reconnected");
  }
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(60000);
    session.readings.balanceRead = false;
    session.readings.insufficientBalance = false;
    session.balance = BalanceReading{};
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1, "a status that can no longer be read keeps the hold");
    Check(!session.armedEver, "...with no countdown");
  }
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(60000);
    session.readings.insufficientBalance = false;
    session.readings.noPermission = true;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "no-permission results pushing the refusal out of the status keep the hold");
    session.readings.noPermission = false;
    session.Sample();
    Check(session.Step().balanceStep == BalanceStep::Released, "a grant, which clears both, ends it");
  }
  {
    Session session;
    FormAndCarry(session);
    session.readings.insufficientBalance = true;
    session.readings.proven = 0;
    session.readings.inPerTick = 0;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "providers admitted before the refusal, still counted Added, keep the hold");
  }
  {
    Session session;
    session.readings.insufficientBalance = true;
    session.Sample();
    session.Run(60000);
    const Tick frozen = session.Step(2 * kWatchdog.frozenMillis);
    Check(frozen.outOfBalance, "a resume restarts the windows and keeps the hold");
    Check(session.RunUntilDead(kLong) == -1, "...and nothing fires after it");
  }
}

void TestTheBalanceUnknown() {
  {
    Session session;
    session.readings.balanceRead = false;
    session.Sample();
    DeadTunnelReason reason = DeadTunnelReason::None;
    Check(session.RunUntilDead(kLong, &reason) == kDead.deadSlowMillis &&
              reason == DeadTunnelReason::NoExit,
          "a status never readable is judged by the rules: that is the dead tunnel this is for");
  }
  {
    Session session;
    session.Sample();
    Check(session.RunUntilDead(kDead.deadSlowMillis - 2 * kWatchdog.sampleIntervalMillis) == -1,
          "no verdict ahead of the window");
    session.readings.insufficientBalance = true;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1, "a refusal ahead of the window is in time");
  }
}

void TestAHungSdkStillStops() {
  for (const bool outOfBalance : {true, false}) {
    Session session;
    session.readings.insufficientBalance = outOfBalance;
    session.readings.proven = 2;
    session.readings.added = 2;
    session.readings.minSatisfied = true;
    session.Sample();
    session.Run(10000);
    session.readings.answering = false;
    DeadTunnelReason reason = DeadTunnelReason::None;
    const int64_t at = session.RunUntilDead(kLong, &reason);
    Check(reason == DeadTunnelReason::SdkUnresponsive &&
              at >= kDead.sdkUnresponsiveMillis - kWatchdog.sampleIntervalMillis &&
              at <= kDead.sdkUnresponsiveMillis,
          std::string("a wedged sdk stops the session, ") +
              (outOfBalance ? "out of balance" : "in balance"));
    Check(DeadTunnelActionFor(reason) == DeadTunnelAction::Stop,
          "...through the teardown: the tunnel is not running, and the kill switch decides");
    Check(session.armedEver, "...with its countdown");
    // and the watch over a connected session ends there, out of every hold
    Session connected;
    connected.readings.insufficientBalance = outOfBalance;
    connected.Sample();
    connected.Run(10000);
    connected.readings.answering = false;
    DeadTunnelReason stopped = DeadTunnelReason::None;
    Check(connected.RunConnected(kLong, &stopped) > 0 &&
              stopped == DeadTunnelReason::SdkUnresponsive,
          "a wedged sdk still ends a held session's watch in the teardown");
  }
}

// What each verdict does, table by table (DeadTunnelActionFor).
void TestTheActionTable() {
  Check(DeadTunnelActionFor(DeadTunnelReason::NoExit) == DeadTunnelAction::HoldAndReconnect,
        "NoExit holds and reconnects");
  Check(DeadTunnelActionFor(DeadTunnelReason::NoInbound) == DeadTunnelAction::HoldAndReconnect,
        "NoInbound holds and reconnects");
  Check(DeadTunnelActionFor(DeadTunnelReason::SdkUnresponsive) == DeadTunnelAction::Stop,
        "a wedged sdk stops the session");
  Check(DeadTunnelActionFor(DeadTunnelReason::None) == DeadTunnelAction::None, "no verdict, nothing");
  Check(DeadTunnelActionFor(static_cast<DeadTunnelReason>(99)) == DeadTunnelAction::HoldAndReconnect,
        "an unknown reason holds, never stops");
}

// A held floor no app reconnects within two minutes is treated as the app
// having quit (owner decision, 2026-12-16): kill switch off lifts it, on keeps
// it armed (lockdown), the persistent floor following either way.
void TestTheOrphanedHold() {
  const TeardownSettings settings;
  Check(settings.heldReconnectOrphanMillis == 120000, "the orphan window is two minutes");
  Check(!HeldReconnectOrphaned(1000, 1000 + 119999, settings) &&
            HeldReconnectOrphaned(1000, 1000 + 120000, settings),
        "a hold nothing reconnects is released after two minutes, and not before");
  Check(!HeldReconnectOrphaned(-1, 10'000'000, settings), "no hold is never orphaned");
  const TeardownSettings instant{.heldReconnectOrphanMillis = 0};
  Check(HeldReconnectOrphaned(5000, 5000, instant), "a zero window releases at once");
  Check(FloorAfterOrphanedHold(/*killSwitchOn=*/false, /*policyInForce=*/true) ==
            TeardownFloor::Lift,
        "kill switch off lifts an orphaned hold, as the app quitting would");
  Check(FloorAfterOrphanedHold(/*killSwitchOn=*/true, /*policyInForce=*/true) ==
            TeardownFloor::Arm,
        "kill switch on keeps an orphaned hold armed (lockdown)");
  Check(!HeldForReconnect(TeardownKind::Disconnect,
                          FloorAfterOrphanedHold(true, true)),
        "a released hold is held for nothing any more");
}

// What a teardown leaves the firewall at, by who began it (TeardownPolicy.h;
// owner rule, 2026-12-16: restarts the app or service starts on its own keep
// traffic held). The failsafe's teardown is self-initiated: before the rule,
// FailsafeFinalDisarm lifted the policy with the kill switch off.
void TestTheTeardownFloor() {
  for (const bool killSwitch : {false, true}) {
    const std::string sw = killSwitch ? " (kill switch on)" : " (kill switch off)";
    Check(FloorAfterTeardown(TeardownKind::SelfInitiated, killSwitch, true, true) ==
              TeardownFloor::Arm,
          "a self-initiated teardown of a captured session holds the floor" + sw);
    Check(FloorAfterTeardown(TeardownKind::SelfInitiated, killSwitch, false, true) ==
              TeardownFloor::Arm,
          "...even with no policy installed yet, as long as it was captured" + sw);
    Check(FloorAfterTeardown(TeardownKind::SelfInitiated, killSwitch, true, false) ==
              TeardownFloor::Arm,
          "...and with a policy but no routes" + sw);
    Check(HeldForReconnect(TeardownKind::SelfInitiated, TeardownFloor::Arm),
          "...and says the session is held for its reconnect" + sw);
    Check(!HeldForReconnect(TeardownKind::Disconnect, TeardownFloor::Lift) &&
              !HeldForReconnect(TeardownKind::Disconnect, TeardownFloor::Arm),
          "the user's Disconnect holds nothing for a reconnect" + sw);
  }
  // LOCKDOWN (owner decision 2026-12-16, third round): Disconnect or quit with
  // the switch on blocks until the user connects or turns the switch off.
  Check(FloorAfterTeardown(TeardownKind::Disconnect, true, true, true) == TeardownFloor::Arm &&
            FloorAfterTeardown(TeardownKind::Disconnect, true, false, true) == TeardownFloor::Arm,
        "the user's Disconnect with the kill switch on holds the floor (lockdown)");
  Check(FloorAfterTeardown(TeardownKind::Disconnect, false, true, true) == TeardownFloor::Lift,
        "the user's Disconnect with the kill switch off lifts the policy");
  Check(FloorAfterTeardown(TeardownKind::Disconnect, true, false, false) == TeardownFloor::Lift,
        "a Disconnect with nothing in force and nothing captured installs nothing");
  Check(FloorAfterTeardown(TeardownKind::FailedStart, true, true, true) == TeardownFloor::Arm &&
            FloorAfterTeardown(TeardownKind::FailedStart, true, false, true) == TeardownFloor::Arm,
        "a failed start with the kill switch on arms the gap");
  Check(FloorAfterTeardown(TeardownKind::FailedStart, false, true, true) == TeardownFloor::Lift,
        "a failed start with the kill switch off lifts it");
  Check(FloorAfterTeardown(TeardownKind::FailedStart, false, false, false) == TeardownFloor::Leave &&
            FloorAfterTeardown(TeardownKind::SelfInitiated, false, false, false) ==
                TeardownFloor::Leave,
        "nothing in force and nothing captured is left alone");
  Check(!HeldForReconnect(TeardownKind::FailedStart, TeardownFloor::Arm),
        "a failed start's armed gap is the kill switch's, not a held reconnect");
  Check(FloorAfterTeardown(static_cast<TeardownKind>(99), false, true, true) == TeardownFloor::Arm,
        "an unknown teardown holds, never the clear");
}

void TestTheVerdictAlone() {
  DeadTunnelSignals s;
  s.tunnelUp = true;
  s.routesInstalled = true;
  s.upSinceMillis = 1000;
  const int64_t now = 1000 + kDead.deadSlowMillis;
  s.lastSampleMillis = now;
  s.outboundSinceInbound = kDead.deadFastOutboundPackets;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::NoInbound, "in balance: NoInbound");
  s.outboundSinceInbound = 0;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::NoExit, "in balance: NoExit");
  s.outOfBalance = true;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::None && !Evaluate(s, now, kDead).armed,
        "out of balance: NoExit holds, with no countdown");
  s.outboundSinceInbound = kDead.deadFastOutboundPackets;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::None && !Evaluate(s, now, kDead).armed,
        "out of balance: NoInbound holds, with no countdown");
  s.lastSampleMillis = now - kDead.sdkUnresponsiveMillis;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::SdkUnresponsive,
        "out of balance: SdkUnresponsive fires");
  s.lastSampleMillis = now - kDead.sdkUnresponsiveArmMillis;
  const DeadTunnelVerdict armed = Evaluate(s, now, kDead);
  Check(armed.reason == DeadTunnelReason::None && armed.armed &&
            armed.millisToFailsafe == kDead.sdkUnresponsiveMillis - kDead.sdkUnresponsiveArmMillis,
        "out of balance: its countdown is the only one that runs");
}

// The notice's sinks. Disconnect is here only to prove it is never asked for.
// The sdk's quiet time lets every notice alert.
struct Sinks {
  int notices = 0;
  int disconnects = 0;
  void Notice() { ++notices; }
  bool QuietTimeAlerts() { return true; }
  void NoticeEnded() {}
  void Disconnect() { ++disconnects; }
};

// The whole of what the user is promised, for as long as the session is out of
// balance: the tray notice once, the banner saying the traffic is held, Disconnect
// on the button, and no warning that the tunnel is about to be turned off.
// Stopping the session would take all of it away and leave "held" untrue.
void TestTheAlertAndNoticeStayForTheWholeHold() {
  Session session;
  session.readings.insufficientBalance = true;
  session.Sample();
  balance::GateNoticeTracker tracker;
  Sinks sinks;
  bool sessionUp = true;
  bool warned = false;
  for (int64_t elapsed = 0; elapsed < kLong; elapsed += kWatchdog.evaluateIntervalMillis) {
    const Tick tick = session.Step();
    if (tick.verdict.reason != DeadTunnelReason::None) sessionUp = false;
    if (tick.verdict.armed) warned = true;
    balance::ReactToBalancePush(tracker, sessionUp, /*supporter=*/false, /*confirming=*/false, sinks);
  }
  Check(sinks.notices == 1, "the tray notice posts once");
  Check(sinks.disconnects == 0, "the reaction never disconnects");
  Check(sessionUp, "the session is still up for the banner to describe");
  Check(!warned, "no warning that the tunnel will be turned off");
  const bool outOfBalance = balance::OutOfBalance(sessionUp, false, false);
  Check(datainfo::BannerLinesFor(outOfBalance) == datainfo::BannerLines{true},
        "the banner leads with the refresh");
  Check(balance::TrafficLineFor(sessionUp, /*routesInstalled=*/true, /*firewallInForce=*/false) ==
            balance::TrafficLine::Held,
        "the banner says the traffic is held, while the capture stands");
  // the button's action, and that its press is taken, are the sdk's rule
  // (urnet::connectMainControlFor: out of balance a press that disconnects is
  // always taken; sdk TestConnectMainControlFor); the gesture it runs is the
  // Disconnect, which the sdk's start gate always admits (sdk
  // TestConnectStartGateDisconnectAlwaysAdmitted; the tray's toggle,
  // tests/tray_connection_state_test.go)
}

void TestTheHoldsTable() {
  const auto reading = [](bool insufficient, int64_t generation, int64_t added) {
    return BalanceReading{.sampled = true,
                          .insufficientBalance = insufficient,
                          .connectionGeneration = generation,
                          .providerAddedCount = added};
  };
  OutOfBalanceHold hold;
  Check(hold.Observe(BalanceReading{}) == BalanceStep::None &&
            hold.Observe(reading(false, 1, 0)) == BalanceStep::None &&
            hold.Observe(reading(false, 1, 3)) == BalanceStep::None && !hold.held(),
        "not told: an unread status and one that never rose hold nothing");
  Check(hold.Observe(reading(true, 1, 3)) == BalanceStep::Entered &&
            hold.Observe(reading(true, 1, 3)) == BalanceStep::None && hold.held(),
        "told, once");
  Check(hold.Observe(reading(false, 1, 0)) == BalanceStep::Released && !hold.held(),
        "a grant on the destination that was refused");
  Check(hold.Observe(reading(true, 1, 0)) == BalanceStep::Entered &&
            hold.Observe(reading(false, 2, 0)) == BalanceStep::None &&
            hold.Observe(BalanceReading{}) == BalanceStep::None && hold.held(),
        "a reset is not a grant, and an unreadable status is neither");
  BalanceReading noPermission = reading(false, 2, 1);
  noPermission.noPermission = true;
  Check(hold.Observe(noPermission) == BalanceStep::None && hold.held(),
        "nor is a refusal of another kind, even with a provider admitted");
  Check(hold.Observe(reading(false, 2, 1)) == BalanceStep::Released && !hold.held(),
        "a provider admitted past the reset is");
  Check(hold.Observe(reading(true, 2, 1)) == BalanceStep::Entered &&
            hold.Observe(reading(false, 3, 0)) == BalanceStep::None &&
            hold.Observe(reading(true, 3, 0)) == BalanceStep::None &&
            hold.Observe(reading(false, 3, 0)) == BalanceStep::Released,
        "a refusal on the newer destination moves the bar with it");
}

// ---- a device the client limit holds off ------------------------------------
//
// The platform closed the session's device for its network's concurrent client
// limit, and the sdk holds it off the platform for 15 to 20 minutes
// (ClientLimitStatus): the window never forms, or loses its exits, exactly as out
// of balance. Before the hold, NoExit stopped such a session at its window: the
// traffic went out in the clear, and the provider-only device the app reconciled
// after the drop, or the user's next Connect, dialed the platform at once, past
// the hold.

const int64_t kClientLimitHold = 15 * 60000;

void TestClientLimitHoldIsNotStopped() {
  {
    Session session;
    session.readings.clientLimitExceeded = true;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "a session the client limit holds from the start is not stopped past NoExit's window");
    Check(!session.armedEver, "...and no countdown ever said it would be");
  }
  {
    Session session;
    FormAndCarry(session);
    session.readings.clientLimitExceeded = true;
    LoseExits(session);
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1,
          "a session the client limit holds once up is not stopped past NoInbound's window");
    Check(!session.armedEver, "...and no countdown ever said it would be");
  }
  {
    Session session;
    session.readings.clientLimitExceeded = true;
    session.Sample();
    Check(session.RunUntilDead(kClientLimitHold) == -1, "a whole hold costs no stop");
    const Tick frozen = session.Step(2 * kWatchdog.frozenMillis);
    Check(frozen.clientLimitHeld, "a resume restarts the windows and keeps the hold");
    Check(session.RunUntilDead(kLong) == -1, "...and nothing fires after it");
  }
}

void TestTheClientLimitHoldEnding() {
  {
    Session session;
    session.readings.clientLimitExceeded = true;
    session.Sample();
    session.Run(kClientLimitHold);
    session.readings.clientLimitExceeded = false;
    session.Sample();
    const Tick released = session.Step();
    Check(released.clientLimitStep == ClientLimitStep::Released && !released.clientLimitHeld,
          "the end of the device's hold ends the hold");
    Check(released.verdict.reason == DeadTunnelReason::None && !released.verdict.armed,
          "...and the rule it kept back does not fire on that tick");
    DeadTunnelReason reason = DeadTunnelReason::None;
    const int64_t at = session.RunUntilDead(kLong, &reason);
    Check(at == kDead.deadSlowMillis && reason == DeadTunnelReason::NoExit,
          "...and a tunnel still dead a full window after the hold ended is held and reconnected");
  }
  {
    Session session;
    session.readings.clientLimitExceeded = true;
    session.Sample();
    session.Run(kClientLimitHold);
    session.readings.clientLimitExceeded = false;
    session.readings.added = 2;
    session.readings.proven = 2;
    session.readings.minSatisfied = true;
    session.readings.inPerTick = 40;
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1, "the window forming once the hold ends stops nothing");
  }
  {
    // The platform refuses the device again every time its hold ends: a few
    // seconds dialing out of every hold, round after round.
    Session session;
    bool neverStopped = true;
    for (int round = 0; round < 8; ++round) {
      session.readings.clientLimitExceeded = true;
      session.Sample();
      neverStopped = session.RunUntilDead(kClientLimitHold) == -1 && neverStopped;
      session.readings.clientLimitExceeded = false;
      session.Sample();
      neverStopped = session.RunUntilDead(5000) == -1 && neverStopped;
    }
    Check(neverStopped, "a hold that returns each time it ends costs no stop");
    Check(!session.armedEver, "...and no countdown");
  }
  {
    Session session;
    session.readings.clientLimitExceeded = true;
    session.Sample();
    session.Run(60000);
    session.readings.clientLimitRead = false;
    session.readings.clientLimitExceeded = false;
    session.clientLimitReading = ClientLimitReading{};
    session.Sample();
    Check(session.RunUntilDead(kLong) == -1, "an unreadable client limit status keeps the hold");
    Check(!session.armedEver, "...with no countdown");
  }
  {
    Session session;
    session.readings.clientLimitRead = false;
    session.Sample();
    DeadTunnelReason reason = DeadTunnelReason::None;
    Check(session.RunUntilDead(kLong, &reason) == kDead.deadSlowMillis &&
              reason == DeadTunnelReason::NoExit,
          "a client limit status never readable is judged by the rules");
  }
}

void TestAHungSdkStillStopsAHeldSession() {
  Session session;
  session.readings.clientLimitExceeded = true;
  session.Sample();
  session.Run(10000);
  session.readings.answering = false;
  DeadTunnelReason reason = DeadTunnelReason::None;
  const int64_t at = session.RunUntilDead(kLong, &reason);
  Check(reason == DeadTunnelReason::SdkUnresponsive &&
            at >= kDead.sdkUnresponsiveMillis - kWatchdog.sampleIntervalMillis &&
            at <= kDead.sdkUnresponsiveMillis,
        "a wedged sdk stops the session, held by the client limit");
  Check(session.armedEver, "...with its countdown");
}

void TestTheVerdictAloneUnderAClientLimitHold() {
  DeadTunnelSignals s;
  s.tunnelUp = true;
  s.routesInstalled = true;
  s.upSinceMillis = 1000;
  const int64_t now = 1000 + kDead.deadSlowMillis;
  s.lastSampleMillis = now;
  s.clientLimitHeld = true;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::None && !Evaluate(s, now, kDead).armed,
        "held: NoExit holds, with no countdown");
  s.outboundSinceInbound = kDead.deadFastOutboundPackets;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::None && !Evaluate(s, now, kDead).armed,
        "held: NoInbound holds, with no countdown");
  s.lastSampleMillis = now - kDead.sdkUnresponsiveMillis;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::SdkUnresponsive,
        "held: SdkUnresponsive fires");
  s.clientLimitHeld = false;
  s.lastSampleMillis = now;
  Check(Evaluate(s, now, kDead).reason == DeadTunnelReason::NoInbound,
        "the same signals not held: NoInbound");
}

void TestTheClientLimitHoldsTable() {
  const auto reading = [](bool exceeded) {
    return ClientLimitReading{.sampled = true, .exceeded = exceeded};
  };
  ClientLimitHold hold;
  Check(hold.Observe(ClientLimitReading{}) == ClientLimitStep::None &&
            hold.Observe(reading(false)) == ClientLimitStep::None && !hold.held(),
        "not told: an unread status and a device never closed hold nothing");
  Check(hold.Observe(reading(true)) == ClientLimitStep::Entered &&
            hold.Observe(reading(true)) == ClientLimitStep::None && hold.held(),
        "a client limit close holds, once");
  Check(hold.Observe(ClientLimitReading{}) == ClientLimitStep::None && hold.held(),
        "an unreadable status is not the end of the hold");
  Check(hold.Observe(reading(false)) == ClientLimitStep::Released && !hold.held(),
        "the end of the device's hold is");
  Check(hold.Observe(reading(true)) == ClientLimitStep::Entered && hold.held(),
        "and a new close holds again");
}

}  // namespace

int main() {
  TestOutOfBalanceIsNotStopped();
  TestInBalanceIsHeldAsDocumented();
  TestAConnectedSessionWithNoProviderIsHeldNeverStopped();
  TestTheActionTable();
  TestTheTeardownFloor();
  TestTheOrphanedHold();
  TestTheBalanceReturning();
  TestAStaleOrMissingSignalKeepsTheHold();
  TestTheBalanceUnknown();
  TestAHungSdkStillStops();
  TestTheVerdictAlone();
  TestTheAlertAndNoticeStayForTheWholeHold();
  TestTheHoldsTable();
  TestClientLimitHoldIsNotStopped();
  TestTheClientLimitHoldEnding();
  TestAHungSdkStillStopsAHeldSession();
  TestTheVerdictAloneUnderAClientLimitHold();
  TestTheClientLimitHoldsTable();
  std::cout << (gCases - gFailures) << "/" << gCases << " dead tunnel verdict checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
