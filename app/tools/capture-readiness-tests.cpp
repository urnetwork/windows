// Deterministic regression tests for the production capture transaction.
// All machine effects are injected; this executable never changes networking.
//
// Capture at Connect (owner rule, 2026-12-16; connect/CODESTYLE.md "Connected
// apps hold traffic until a provider is available"): the transaction runs with
// no provider proven, and proof only moves the session's report to Up. These
// cases used to pin the opposite (2026-09-21: an unproven start must not touch
// the machine); that design let the traffic out in the clear while preparing.
// SPDX-License-Identifier: MPL-2.0
#include "CaptureReadiness.h"
#include "ConnectionHealth.h"

#include <barrier>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace urnw;

namespace {

// The capture timing the service runs with, read from its defaults rather than
// restated, so a case follows them when they move.
const CaptureReadinessSettings kCapture;

void Check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void Qualify(CaptureReadiness& readiness, int64_t generation = 1,
             int64_t added = 1, int64_t proven = 1) {
  const CaptureWindow window{.generation = generation, .added = added};
  readiness.CompleteSample(readiness.BeginSample(), window, window, proven);
}

// The production transaction calls these effects in the same order as the
// native service. Writes are individually observable, including partial failure.
struct Machine {
  bool killSwitch = false;
  bool pump = false;
  bool routes = false;
  std::string dns = "native";
  std::string firewall = "off";
  std::vector<CaptureStage> stages;
  int rollbackCount = 0;
  std::function<void(CaptureStage)> after;

  bool Apply(CaptureStage stage) {
    stages.push_back(stage);
    if (stage == CaptureStage::Prepare) pump = true;
    else {
      Check(pump, "a capture effect ran before the packet consumer was ready");
      if (stage == CaptureStage::Firewall) firewall = "connecting";
      if (stage == CaptureStage::Network) {
        routes = true;
        dns = "192.0.2.53";
      }
      if (stage == CaptureStage::Connected) firewall = "connected";
    }
    if (after) after(stage);
    return true;
  }

  void Rollback() {
    ++rollbackCount;
    routes = false;
    dns = "native";
    firewall = killSwitch ? "armed" : "off";
  }

  CaptureResult Run(CaptureReadiness& readiness) {
    return ApplyCapture(readiness,
        [&](CaptureStage stage) { return Apply(stage); }, [&] { Rollback(); });
  }

  void CheckNative() const {
    Check(!routes && dns == "native", "cancelled/failed capture changed native route or DNS");
    Check(firewall == (killSwitch ? "armed" : "off"), "wrong rollback firewall policy");
  }

  void CheckCaptured() const {
    Check(pump && routes && dns == "192.0.2.53" && firewall == "connected",
          "capture did not commit all effects");
    Check(stages == std::vector<CaptureStage>{CaptureStage::Prepare, CaptureStage::Firewall,
          CaptureStage::Network, CaptureStage::Connected},
          "capture effects ran out of order");
  }
};

// The defect (2026-12-16): a fresh connect returned Preparing with no routes and
// waited for a proven provider, so the user's traffic took the ordinary route
// meanwhile, kill switch on or off. Connect captures with nothing proven.
void TestConnectCapturesWithNoProvider() {
  for (bool killSwitch : {false, true}) {
    CaptureReadiness readiness;
    Machine machine;
    machine.killSwitch = killSwitch;
    machine.firewall = killSwitch ? "armed" : "off";
    Check(!readiness.Ready(), "RPC/adapter construction is not provider proof");
    Check(machine.Run(readiness) == CaptureResult::Active,
          "connect did not capture without a proven provider");
    machine.CheckCaptured();
    // proof is still what reports Up, and still needs a usable provider
    Qualify(readiness, 1, 0, 0);
    Check(!readiness.Ready(), "no providers became ready");
    Qualify(readiness, 1, 1, 0);
    Check(!readiness.Ready(), "discovered/Added alone became ready");
  }
}

void TestQualifiedPartialWindowReportsUpOnce() {
  CaptureReadiness readiness;
  Machine machine;
  Check(machine.Run(readiness) == CaptureResult::Active, "connect did not capture");
  // Pool MinSatisfied and IPv6 availability are deliberately not prerequisites:
  // a single usable IPv4 provider is sufficient even while both are false.
  Qualify(readiness, 4, 1, 1);
  Check(readiness.Ready().has_value(), "a usable provider in a partial window was rejected");
  Check(readiness.Commit(*readiness.Ready()), "proved provider did not report Up");
  Check(!readiness.Ready(), "a session reported Up can be reported Up twice");
  machine.CheckCaptured();
  Check(machine.rollbackCount == 0, "the proof touched the machine");
}

// Health churn while the capture goes in is not a reason to give the machine
// back: proof now gates only the report of Up.
void TestProofChurnDuringCaptureKeepsTheCapture() {
  for (auto changedAt : {CaptureStage::Prepare, CaptureStage::Firewall,
                         CaptureStage::Network, CaptureStage::Connected}) {
    CaptureReadiness readiness;
    Machine machine;
    Qualify(readiness);
    machine.after = [&](CaptureStage stage) {
      if (stage == changedAt) {
        readiness.Invalidate(2);
        readiness.NetworkChanged(5000);
      }
    };
    Check(machine.Run(readiness) == CaptureResult::Active,
          "a destination or network change during capture rolled the capture back");
    Check(machine.rollbackCount == 0, "proof churn rolled the machine back");
    machine.CheckCaptured();
  }
}

void TestCancelledBeforeConnectTouchesNothing() {
  CaptureReadiness readiness;
  Machine machine;
  readiness.Cancel();
  Check(machine.Run(readiness) == CaptureResult::Cancelled, "a cancelled connect captured");
  Check(machine.stages.empty() && machine.rollbackCount == 0,
        "a connect cancelled before it began touched the machine");
  machine.CheckNative();
}

void TestOnlyUsableExitProofCounts() {
  const CaptureExit healthy{.proven = true, .probeAgeSeconds = 0};
  Check(CaptureExitIsUsable(healthy, 12000, 10000, kCapture), "usable exit rejected");
  std::vector<CaptureExit> excluded{
      {.proven = false, .probeAgeSeconds = 0},
      {.proven = true, .done = true, .probeAgeSeconds = 0},
      {.proven = true, .quarantined = true, .probeAgeSeconds = 0},
      {.proven = true, .warning = true, .probeAgeSeconds = 0},
      {.proven = true, .probeAgeSeconds = -1},
      {.proven = true, .probeAgeSeconds = 20}};
  for (const auto exit : excluded)
    Check(!CaptureExitIsUsable(exit, 12000, 10000, kCapture), "unusable exit authorized capture");
  Check(!CaptureExitIsUsable({.proven = true, .probeAgeSeconds = -1}, 12000, -1, kCapture),
        "negative proof age qualified before the first network event");
}

// A capture that fails is a failed start: the kill switch decides the gap
// (armed with it on, off without), never a half-captured machine.
void TestKillSwitchDecidesAFailedStart() {
  for (bool killSwitch : {false, true}) {
    CaptureReadiness readiness;
    Machine machine;
    machine.killSwitch = killSwitch;
    machine.firewall = killSwitch ? "armed" : "off";
    machine.after = [](CaptureStage stage) {
      if (stage == CaptureStage::Network) throw std::runtime_error("synthetic DNS failure");
    };
    bool threw = false;
    try { machine.Run(readiness); }
    catch (const std::runtime_error&) { threw = true; }
    Check(threw && machine.rollbackCount == 1, "partial capture failure was not rolled back");
    machine.CheckNative();
  }
}

void TestStaleAndAmbiguousDestinationSamplesRevokeProof() {
  CaptureReadiness readiness;
  Qualify(readiness, 1);
  const auto first = *readiness.Ready();
  readiness.CompleteSample(readiness.BeginSample(), {.generation = 1, .added = 1},
                          {.generation = 2, .added = 1}, 1);
  Check(!readiness.Ready() && !readiness.Current(first), "mixed-generation sample kept old proof");
  Qualify(readiness, 1);
  Check(!readiness.Ready(), "retired generation was revived");
  Qualify(readiness, 2);
  Check(readiness.Ready().has_value(), "new generation cannot qualify");
  const auto current = *readiness.Ready();
  readiness.Invalidate(1);
  Check(readiness.Current(current), "old callback invalidated a newer generation");
  readiness.CompleteSample(readiness.BeginSample(), {}, {}, 0);
  Check(!readiness.Ready(), "missing authoritative window retained earlier proof");
}

void TestHealthChurnCannotReviveAnOldTicket() {
  CaptureReadiness readiness;
  Qualify(readiness);
  const auto first = *readiness.Ready();
  const auto inFlight = readiness.BeginSample();
  readiness.Invalidate(1);
  readiness.CompleteSample(inFlight, {.generation = 1, .added = 1},
                          {.generation = 1, .added = 1}, 1);
  Check(!readiness.Ready(), "sample raced a health callback and still qualified");
  Qualify(readiness);
  Check(!readiness.Current(first), "same-generation recovery revived old permission");
  const auto recovered = *readiness.Ready();
  Qualify(readiness, 1, 1, 0);
  Qualify(readiness);
  Check(!readiness.Current(recovered), "negative then positive samples revived old permission");
}

// A Stop or Disconnect published while the capture goes in rolls it back,
// whichever step it lands after.
void TestCancellationAtEveryCaptureStage() {
  for (bool killSwitch : {false, true}) {
    for (auto changedAt : {CaptureStage::Prepare, CaptureStage::Firewall,
                           CaptureStage::Network, CaptureStage::Connected}) {
      CaptureReadiness readiness;
      Machine machine;
      machine.killSwitch = killSwitch;
      machine.firewall = killSwitch ? "armed" : "off";
      machine.after = [&](CaptureStage stage) {
        if (stage == changedAt) readiness.Cancel();
      };
      Check(machine.Run(readiness) == CaptureResult::Cancelled,
            "a cancelled capture committed");
      Check(!machine.stages.empty() && machine.stages.back() == changedAt,
            "a cancelled capture kept applying steps");
      Check(machine.rollbackCount == 1, "a cancelled capture did not roll back");
      machine.CheckNative();
      Qualify(readiness, 2);
      Check(!readiness.Ready().has_value(), "cancellation was reversible");
    }
  }
}

void TestPartialFailureAndHaltAtEveryCaptureStage() {
  for (auto failAt : {CaptureStage::Prepare, CaptureStage::Firewall,
                      CaptureStage::Network, CaptureStage::Connected}) {
    for (bool throws : {false, true}) {
      CaptureReadiness readiness;
      Machine machine;
      bool caught = false;
      try {
        const auto result = ApplyCapture(readiness,
            [&](CaptureStage stage) {
              machine.Apply(stage);
              if (stage != failAt) return true;
              if (throws) throw std::runtime_error("synthetic activation failure");
              return false;
            }, [&] { machine.Rollback(); });
        Check(result == CaptureResult::Halted, "explicit staged halt was ignored");
      } catch (const std::runtime_error&) { caught = true; }
      Check(caught == throws && machine.rollbackCount == 1, "failure/halt did not unwind exactly once");
      machine.CheckNative();
    }
  }
}

void TestStopDuringBlockedSampleAndOldSessionCallback() {
  CaptureReadiness oldSession;
  CaptureReadiness newSession;
  std::barrier barrier(2);
  std::thread worker([&] {
    const auto sample = oldSession.BeginSample();
    barrier.arrive_and_wait();
    barrier.arrive_and_wait();
    oldSession.CompleteSample(sample, {.generation = 7, .added = 1},
                             {.generation = 7, .added = 1}, 1);
  });
  barrier.arrive_and_wait();
  oldSession.Cancel();
  Qualify(newSession, 1);
  barrier.arrive_and_wait();
  worker.join();
  Check(!oldSession.Ready() && newSession.Ready().has_value(),
        "late old-session proof crossed the cancellation/session boundary");
}

void TestNetworkChangeAndResumeRequireFreshProof() {
  CaptureReadiness readiness;
  Qualify(readiness);
  const auto beforeSleep = *readiness.Ready();
  const auto oldSample = readiness.BeginSample();
  readiness.NetworkChanged(10000);  // resume/network event is an explicit barrier
  readiness.NetworkChanged(9000);  // an earlier event's callback arrived later
  Check(readiness.ProofSinceMillis() == 10000, "late notification moved the proof epoch backwards");
  Check(!readiness.Current(beforeSleep), "resume accepted pre-sleep readiness");
  readiness.CompleteSample(oldSample, {.generation = 1, .added = 1},
                          {.generation = 1, .added = 1}, 1);
  Check(!readiness.Ready(), "late callback restored a pre-network proof");
  const int64_t resolution = kCapture.probeAgeResolutionMillis;
  Check(!CaptureProofAfterNetworkChange(20, 12000, 10000, kCapture), "historical proof accepted");
  Check(!CaptureProofAfterNetworkChange(0, 10000 + resolution - 1, 10000, kCapture),
        "ambiguous rounded age accepted");
  Check(!CaptureProofAfterNetworkChange(-1, 12000, 10000, kCapture), "never-proven exit accepted");
  Check(CaptureProofAfterNetworkChange(0, 10000 + resolution, 10000, kCapture),
        "post-event proof rejected");
  Check(readiness.BeginSample().proofSinceMillis == 10000, "proof epoch lost on sample");
  Qualify(readiness);
  Check(readiness.Ready().has_value(), "fresh network proof cannot recover");
}

// Settings other than the defaults are the ones a readiness and the helpers
// keep: the timing is its settings', not a constant's.
void TestNonDefaultCaptureSettingsAreHonoured() {
  int64_t now = 1000;
  const CaptureReadinessSettings brief{.freshnessMillis = 2000};
  CaptureReadiness readiness([&] { return now; }, brief);
  Qualify(readiness);
  now = 1000 + brief.freshnessMillis + 500;
  Check(now - 1000 < kCapture.freshnessMillis && !readiness.Ready(),
        "a shorter freshness window in the settings was not the one kept");
  const CaptureReadinessSettings exact{.probeAgeResolutionMillis = 0};
  Check(CaptureProofAfterNetworkChange(0, 10000, 10000, exact) &&
            !CaptureProofAfterNetworkChange(0, 10000, 10000, kCapture),
        "a probe-age resolution of zero in the settings was not the one kept");
  const CaptureReadinessSettings quick{.sampleStallMillis = 5000};
  Check(CaptureSampleStalled(1000, -1, 6000, quick) &&
            !CaptureSampleStalled(1000, -1, 6000, kCapture),
        "a shorter stall diagnostic in the settings was not the one kept");
}

// A stall the watchdog measured that was too short to be a sleep holds a
// pending capture's proof as a resume does, and queues no network change for
// the device: nothing moved.
void TestStallBarrierHoldsProofWithoutANetworkChange() {
  CaptureReadiness readiness;
  Qualify(readiness);
  const auto beforeStall = *readiness.Ready();
  const auto oldSample = readiness.BeginSample();
  readiness.ProofBarrier(10000);
  Check(readiness.ProofSinceMillis() == 10000, "the stall did not move the proof epoch");
  Check(!readiness.Current(beforeStall) && !readiness.Ready(), "a stall kept pre-stall proof");
  Check(!readiness.PendingNetworkEvent().has_value(), "a stall queued a network change for the device");
  readiness.CompleteSample(oldSample, {.generation = 1, .added = 1},
                           {.generation = 1, .added = 1}, 1);
  Check(!readiness.Ready(), "a sample begun before the stall restored its proof");
  readiness.ProofBarrier(9000);
  Check(readiness.ProofSinceMillis() == 10000, "an earlier stall moved the proof epoch backwards");
  Qualify(readiness);
  Check(readiness.Ready().has_value(), "fresh proof after a stall cannot recover");
}

void TestPrivacySafeWaitingDiagnostics() {
  Check(std::string(CaptureWaitReason({}, 0, "")) == "waiting-selection", "selection stage missing");
  Check(std::string(CaptureWaitReason({.generation = 1}, 0,
        "https://fixture.example/?token=synthetic-token")) == "discovery-pending",
        "untrusted SDK reason leaked into diagnostic");
  Check(std::string(CaptureWaitReason({.generation = 1, .added = 1}, 0, "")) ==
        "qualification-pending", "provider presence was reported as proof");
  Check(std::string(CaptureWaitReason({.generation = 1}, 0, "platform-unreachable")) ==
        "platform-unreachable", "finite platform diagnosis not preserved");
  Check(std::string(CaptureWaitReason({.generation = 1}, 0, "device-clock-wrong")) ==
        "device-clock-wrong", "the device clock diagnosis not preserved");
  const int64_t stall = kCapture.sampleStallMillis;
  Check(!CaptureSampleStalled(1000, -1, 1000 + stall - 1, kCapture) &&
            CaptureSampleStalled(1000, -1, 1000 + stall, kCapture),
        "sample stall deadline is not based on session time");
  Check(!CaptureSampleStalled(1000 + stall, 2000, 1000 + stall, kCapture),
        "suspended time was diagnosed as a stall");
}

// The report of Up cannot ride a ticket from before a suspension: a resumed
// sampler issues a new one rather than renewing it. The capture was never
// waiting on it.
void TestSuspendedReportCannotCommitAnExpiredTicket() {
  int64_t now = 1000;
  CaptureReadiness readiness([&] { return now; });
  Machine machine;
  Check(machine.Run(readiness) == CaptureResult::Active, "connect did not capture");
  Qualify(readiness);
  const auto ticket = *readiness.Ready();
  now += kCapture.freshnessMillis + 1000;  // suspended between the proof and its report
  Qualify(readiness);  // a resumed sampler cannot renew the already-issued ticket
  Check(!readiness.Commit(ticket), "the report of Up used a ticket from before a suspension");
  Check(readiness.Ready().has_value() && readiness.Commit(*readiness.Ready()),
        "a fresh sample cannot report Up");
  machine.CheckCaptured();
}

// Captured packets wait for the device's destination (DestinationGate): the
// pump drops what it reads until the device reports one, so a device with no
// destination never sends a captured packet through its local route.
struct Pump {
  DestinationGate gate;
  int delivered = 0;
  int held = 0;
  void Read(int packets) {
    if (gate.Open()) delivered += packets;
    else held += packets;
  }
};

void TestCapturedPacketsWaitForTheDestination() {
  Pump pump;
  pump.Read(8);
  Check(pump.delivered == 0 && pump.held == 8,
        "the gate started open: captured packets reached a device with no destination");
  pump.gate.Level(false);
  pump.Read(8);
  Check(pump.delivered == 0, "a device that reports no destination was handed packets");
  pump.gate.Changed(true);
  pump.Read(8);
  Check(pump.delivered == 8, "the destination callback did not open the gate");
  pump.gate.Level(false);
  pump.Read(8);
  Check(pump.delivered == 16, "a level read overwrote a newer destination callback");
  pump.gate.Changed(false);
  pump.Read(8);
  Check(pump.delivered == 16 && pump.held == 24, "a removed destination did not close the gate");

  Pump early;
  early.gate.Level(true);
  early.Read(4);
  Check(early.delivered == 4, "a destination already set before the pump began was ignored");

  // The callback can arrive while the level read is in flight, on another
  // thread: the level read returns afterwards, older than the callback.
  Pump raced;
  std::barrier barrier(2);
  std::thread callback([&] {
    barrier.arrive_and_wait();
    raced.gate.Changed(true);
    barrier.arrive_and_wait();
  });
  barrier.arrive_and_wait();
  barrier.arrive_and_wait();
  raced.gate.Level(false);  // read before the callback, returned after it
  callback.join();
  raced.Read(4);
  Check(raced.delivered == 4, "a level read overwrote a newer destination callback");
}

void TestNetworkEventSurvivesWatcherReplacement() {
  int64_t now = 10000;
  auto session = std::make_shared<CaptureReadiness>([&] { return now; });
  std::shared_ptr<CaptureReadiness> listenerSession = session;
  std::vector<int64_t> notifications;
  const auto notify = [&](const auto& source, int64_t eventMillis) {
    if (!CaptureNetworkEventMatchesSession(listenerSession, source)) return false;
    notifications.push_back(eventMillis);
    return true;
  };
  const auto onNetworkEvent = CaptureNetworkEventHandler(session, notify);
  Qualify(*session);
  const auto oldTicket = *session->Ready();
  ReplayCaptureNetworkEvent(session, notify);
  Check(notifications.empty() && session->Current(oldTicket),
        "watcher attachment invented a network change or revoked healthy proof");

  // Force Stop -> replacement subscription/read -> publish, with an OS event
  // in the absent-listener interval. This is the actual production callback seam.
  listenerSession.reset();
  now = 12000;
  onNetworkEvent();
  Check(!session->Ready() && !session->Current(oldTicket),
        "network event without a watcher retained pre-event proof");
  Check(session->ProofSinceMillis() == now && notifications.empty(),
        "listener absence lost the session event or queued SDK work");
  const CaptureWindow window{.generation = 1, .added = 1};
  now = 15000;
  const bool historical = CaptureExitIsUsable(
      {.proven = true, .probeAgeSeconds = 4}, now, session->ProofSinceMillis(), kCapture);
  session->CompleteSample(session->BeginSample(), window, window, historical ? 1 : 0);
  Check(!session->Ready(), "replacement watcher accepted pre-change qualification");

  listenerSession = session;
  ReplayCaptureNetworkEvent(session, notify);
  Check(notifications == std::vector<int64_t>{12000},
        "replacement watcher did not receive the retained event for a bounded SDK kick");
  session->NetworkEventHandled(*session->PendingNetworkEvent());
  ReplayCaptureNetworkEvent(session, notify);
  Check(notifications.size() == 1 && !session->PendingNetworkEvent(),
        "watcher replacement replayed an already completed SDK notification");

  now = 16000;
  onNetworkEvent();
  const auto notifying = *session->PendingNetworkEvent();
  onNetworkEvent();  // a newer event in the same clock millisecond
  session->NetworkEventHandled(notifying);
  Check(session->PendingNetworkEvent().has_value(),
        "completing an older SDK notification consumed a newer network event");
  const auto beforeReplay = notifications.size();
  ReplayCaptureNetworkEvent(session, notify);
  Check(notifications.size() == beforeReplay + 1 && notifications.back() == now,
        "newer network event was not retained across listener replacement");
  session->NetworkEventHandled(*session->PendingNetworkEvent());
  ReplayCaptureNetworkEvent(session, notify);
  Check(notifications.size() == beforeReplay + 1,
        "completed event remained in the replay queue");
  now = 18000;
  const bool fresh = CaptureExitIsUsable(
      {.proven = true, .probeAgeSeconds = 0}, now, session->ProofSinceMillis(), kCapture);
  session->CompleteSample(session->BeginSample(), window, window, fresh ? 1 : 0);
  Check(session->Ready().has_value(), "fresh post-change provider proof could not recover");
  Check(session->Commit(*session->Ready()),
        "fresh proof after watcher replacement could not report Up");
}

void TestOldNetworkCallbackCannotNotifyReplacementSession() {
  int64_t now = 20000;
  auto oldSession = std::make_shared<CaptureReadiness>([&] { return now; });
  std::shared_ptr<CaptureReadiness> listenerSession = oldSession;
  std::barrier reachedListener(2);
  std::barrier resumeListener(2);
  int notifications = 0;
  auto onOldNetworkEvent = CaptureNetworkEventHandler(oldSession,
      [&](const auto& source, int64_t) {
        reachedListener.arrive_and_wait();
        resumeListener.arrive_and_wait();
        if (!CaptureNetworkEventMatchesSession(listenerSession, source)) return false;
        ++notifications;
        return true;
      });
  std::thread oldCallback(onOldNetworkEvent);
  reachedListener.arrive_and_wait();
  oldSession->Cancel();
  auto replacement = std::make_shared<CaptureReadiness>([&] { return now; });
  listenerSession = replacement;
  Qualify(*replacement);
  const auto replacementTicket = *replacement->Ready();
  resumeListener.arrive_and_wait();
  oldCallback.join();
  Check(notifications == 0 && replacement->Current(replacementTicket) &&
            replacement->ProofSinceMillis() == -1,
        "an in-flight old-session event contaminated the replacement watcher");
  // A callback invoked entirely after cancellation must not even reach notify.
  onOldNetworkEvent();
  Check(notifications == 0 && replacement->Current(replacementTicket),
        "cancelled session callback queued work or revoked replacement proof");
}

void TestServiceFailureClampsAStaleProvenProviderGrid() {
  using health::State;
  const auto staleProvider = State::Connected;
  Check(health::WithCapture(staleProvider, {.serviceConnected = true, .preparing = true}) ==
        State::Connecting, "provider proof advertised connected before capture");
  Check(health::WithCapture(staleProvider, {.serviceConnected = true, .failed = true}) ==
        State::Failed, "live pipe plus stale grid advertised connected after activation failed");
  Check(health::WithCapture(staleProvider, {.serviceConnected = true}) == State::Disconnected,
        "stopped service capture advertised connected");
  Check(health::WithCapture(staleProvider, {.serviceConnected = true, .active = true}) ==
        State::Connected, "active proven capture was not connected");
}

}  // namespace

int main() {
  try {
    TestConnectCapturesWithNoProvider();
    TestQualifiedPartialWindowReportsUpOnce();
    TestProofChurnDuringCaptureKeepsTheCapture();
    TestCancelledBeforeConnectTouchesNothing();
    TestOnlyUsableExitProofCounts();
    TestKillSwitchDecidesAFailedStart();
    TestStaleAndAmbiguousDestinationSamplesRevokeProof();
    TestHealthChurnCannotReviveAnOldTicket();
    TestCancellationAtEveryCaptureStage();
    TestPartialFailureAndHaltAtEveryCaptureStage();
    TestStopDuringBlockedSampleAndOldSessionCallback();
    TestNetworkChangeAndResumeRequireFreshProof();
    TestStallBarrierHoldsProofWithoutANetworkChange();
    TestNonDefaultCaptureSettingsAreHonoured();
    TestPrivacySafeWaitingDiagnostics();
    TestSuspendedReportCannotCommitAnExpiredTicket();
    TestCapturedPacketsWaitForTheDestination();
    TestNetworkEventSurvivesWatcherReplacement();
    TestOldNetworkCallbackCannotNotifyReplacementSession();
    TestServiceFailureClampsAStaleProvenProviderGrid();
    std::cout << "20 capture lifecycle tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "capture lifecycle failure: " << error.what() << '\n';
    return 1;
  }
}
