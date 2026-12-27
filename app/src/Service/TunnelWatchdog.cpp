// SPDX-License-Identifier: MPL-2.0
#include "TunnelWatchdog.h"

#include <chrono>
#include <string_view>
#include <utility>

#include "Heartbeat.h"    // PublishedTunnelState — the lock-free state mirror
#include "Log.h"
#include "StopBudget.h"   // NoteTeardownAbandoned, for an abandoned sampler
#include "ThreadGuard.h"

namespace urnw {
namespace {

// THE ONE CLOCK. Steady, because every threshold in this file is a duration and
// a wall clock that jumps — a laptop resuming, an NTP correction — would make
// them all wrong at once, in the direction of a spurious teardown.
int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The tunnel is CAPTURED right now — Up, or Preparing, which since capture at
// Connect (owner rule, 2026-12-16) is a captured session waiting for its first
// proven provider — read WITHOUT the session lock.
//
// The heartbeat's mirror is the only lock-free reading of the tunnel's state in
// this process, and it exists for exactly this reason: a connect attempt wedged
// inside the SDK holds TunnelController::mutex_ forever, and that is precisely
// the condition the failsafe most needs to be able to judge. Status() would
// block on the hang it is watching for.
//
// It answers `routes_installed` too, and that is not a shortcut. A tunnel
// session reaches Preparing only once StartLocked's capture transaction has
// installed the routes, this watchdog is started only after that, and it is
// cancelled at the TOP of StopLocked, before RevertMachineStateLocked runs — so
// for the whole of its life the two facts coincide by construction, and the
// state mirror leaving "up" or "preparing" is the first observable edge of
// either changing. An rpc-only session reports "rpc_only" and is never judged.
bool TunnelIsCaptured() {
  const char* state = PublishedTunnelState();
  if (state == nullptr) return false;
  const std::string_view published(state);
  return published == "up" || published == "preparing";
}

// Tells the device this computer's own addresses when a new reading waits; true
// when it called into the sdk.
bool TellLocalAddresses(WatchdogChannel& channel, urnet::DeviceLocal& device) {
  std::optional<std::vector<std::string>> addresses;
  {
    std::scoped_lock lock(channel.mutex);
    addresses = std::exchange(channel.localAddresses, std::nullopt);
  }
  if (!addresses) return false;
  LogInfo("watchdog: telling the sdk this device's own addresses ({})", addresses->size());
  try {
    device.setBridgeLocalAddresses(*addresses);
  } catch (const std::exception&) {
    LogWarn("watchdog: the sdk did not take this device's own addresses");
  }
  return true;
}

}  // namespace

TunnelWatchdog::~TunnelWatchdog() { Stop(); }

void TunnelWatchdog::Start(urnet::DeviceLocal* device,
                           std::shared_ptr<PacketCounters> counters,
                           DeadHandler onDead,
                           std::shared_ptr<CaptureReadiness> sessionReadiness,
                           std::function<void(CaptureTicket)> onReady) {
  if (device == nullptr) return;
  Stop();  // idempotent; also joins anything a previous session left

  auto channel = std::make_shared<WatchdogChannel>(settings_);
  channel->device.store(device);
  channel->onDead = std::move(onDead);
  channel->sessionReadiness = std::move(sessionReadiness);
  if (onReady) channel->captureReadiness = channel->sessionReadiness;
  channel->onReady = std::move(onReady);
  const int64_t upSince = NowMillis();

  // Subscribe BEFORE reading the level, so a destination rebuild in the gap
  // is either present in getWindowStatus() or delivered as an edge. The SDK
  // stamps both with one monotonic connection generation; the callback also
  // rejects a late event from an older, retired window.
  std::weak_ptr<WatchdogChannel> weakChannel = channel;
  auto publishWindowStatus =
      [weakChannel](std::optional<urnet::WindowStatus> status) {
        if (!status) return;
        auto channel = weakChannel.lock();
        if (!channel || channel->cancelled.load()) return;
        {
          std::scoped_lock lock(channel->mutex);
          if (channel->cancelled.load() ||
              status->ConnectionGeneration < channel->connectionGeneration)
            return;
          channel->connectionGeneration = status->ConnectionGeneration;
          channel->providerWindowMinSatisfied = status->MinSatisfied;
          if (channel->captureReadiness)
            channel->captureReadiness->Invalidate(status->ConnectionGeneration);
        }
        channel->wake.notify_all();
      };
  urnet::Sub windowStatusSub =
      device->addWindowStatusChangeListener(publishWindowStatus);
  publishWindowStatus(device->getWindowStatus());

  {
    std::scoped_lock lock(stateMutex_);
    channel_ = channel;
    windowStatusSub_ = std::move(windowStatusSub);
    // the network as the monitor last read it, before this session began
    channel->networkAvailable.store(networkAvailable_);
    channel->localAddresses = localAddresses_;
  }
  ReplayCaptureNetworkEvent(channel->sessionReadiness,
      [this](const auto& session, int64_t eventMillis) {
        return NoteNetworkEvent(session, eventMillis);
      });
  armed_.store(false, std::memory_order_relaxed);
  millisToFailsafe_.store(0, std::memory_order_relaxed);

  // Two threads, and the split is the design. The SAMPLER touches the SDK and
  // can therefore wedge; the EVALUATOR touches nothing that can block and is
  // the only thing that reaches a verdict. A single thread would have exactly
  // one failure mode — the wedge — and would be unable to report it.
  sampler_ = StartGuardedThread("tunnel-watchdog-sdk",
                                [this, channel] { RunSampler(channel); });
  evaluator_ = StartGuardedThread(
      "tunnel-watchdog", [this, channel, counters, upSince] {
        RunEvaluator(channel, counters, upSince);
      });

  LogInfo("watchdog: watching this tunnel — the sdk is sampled every {}ms, the "
          "verdict is recomputed every {}ms, and a network change is pushed to "
          "the sdk at most once per {}ms. A tunnel that carries nothing (no exit "
          "for {}s, or {}s of sending with nothing coming back) keeps its traffic "
          "captured and is reconnected, kill switch on or off; only the user's "
          "Disconnect ends it. {}s of sdk silence tears the session down with the "
          "floor held, kill switch on or off, for the app to reconnect. An account "
          "out of balance, or a device "
          "the platform holds off for its network's client limit, is not even "
          "reconnected: its traffic stays in the tunnel until the user acts.",
          settings_.sampleIntervalMillis, settings_.evaluateIntervalMillis,
          settings_.networkNotify.windowMillis, settings_.deadTunnel.deadSlowMillis / 1000,
          settings_.deadTunnel.deadFastMillis / 1000,
          settings_.deadTunnel.sdkUnresponsiveMillis / 1000);
}

void TunnelWatchdog::Cancel() {
  std::shared_ptr<WatchdogChannel> channel;
  {
    std::scoped_lock lock(stateMutex_);
    channel = channel_;
  }
  if (!channel) return;
  channel->cancelled.store(true);
  // Cleared BEFORE anything waits, so a sampler that wakes late finds nothing
  // to call rather than a device being torn down under it.
  channel->device.store(nullptr);
  {
    // The handler goes NOW, not at the join: a verdict reached in the gap must
    // not re-enter a teardown that is already running. Taking the lock is also
    // what publishes `cancelled` against the two waits.
    std::scoped_lock lock(channel->mutex);
    channel->onDead = nullptr;
    channel->onReady = nullptr;
  }
  channel->wake.notify_all();
  armed_.store(false, std::memory_order_relaxed);
  millisToFailsafe_.store(0, std::memory_order_relaxed);
}

void TunnelWatchdog::Stop() {
  std::shared_ptr<WatchdogChannel> channel;
  urnet::Sub windowStatusSub;
  {
    std::scoped_lock lock(stateMutex_);
    // Dropped HERE so NoteNetworkEvent — which runs on a system worker thread
    // that EgressMonitor::Stop() waits for — becomes a no-op immediately
    // instead of queueing behind the joins below.
    channel = std::move(channel_);
    channel_.reset();
    windowStatusSub = std::move(windowStatusSub_);
  }
  if (channel) {
    channel->cancelled.store(true);
    channel->device.store(nullptr);
    {
      std::scoped_lock lock(channel->mutex);
      channel->onDead = nullptr;
      channel->onReady = nullptr;
    }
    channel->wake.notify_all();
  }

  // CallbackList::Remove takes only its own leaf mutex and never waits for an
  // in-flight callback (which owns a weak share of `channel` anyway). Close it
  // now, before the caller can close DeviceLocal; unlike an SDK getter this
  // cannot be stranded behind the device state lock.
  windowStatusSub = urnet::Sub{};

  // ---- the evaluator ------------------------------------------------------
  //
  // MAY BE THIS VERY THREAD. The verdict is delivered on the evaluator, the
  // handler tears the session down, and the teardown stops the watchdog — so
  // joining unconditionally here would be a thread joining itself. Detaching is
  // sound because RunEvaluator invokes the handler as its LAST act and touches
  // neither this object nor the device afterwards; see the note there.
  //
  // AND IT IS BOUNDED EVEN WHEN IT IS NOT US. Picture the user pressing
  // Disconnect at the same instant the failsafe fires: the RPC thread takes the
  // session lock and arrives here to join, while the evaluator is inside the
  // failsafe handler waiting for that same lock.
  //
  // That is NOT a deadlock — the failsafe's own acquire is timed, so it gives up
  // after kStopLockBudget and this join returns. It is worse than it sounds
  // anyway: this join sits at the TOP of StopLocked, ahead of the route revert,
  // so an unbounded one would hold the machine's routes installed for that whole
  // second — in the exact scenario where somebody is pressing Disconnect because
  // their internet is already gone. Abandoning the evaluator instead lets the
  // revert start now; the teardown it is still trying to run is idempotent
  // against the one running here, and both converge on the same answer.
  if (evaluator_.joinable()) {
    if (evaluator_.get_id() == std::this_thread::get_id()) {
      evaluator_.detach();
    } else if (JoinWithin(channel, channel ? &channel->evaluatorDone : nullptr)) {
      evaluator_.join();
    } else {
      LogWarn("watchdog: the failsafe evaluator did not return within {}ms — it "
              "is inside its own teardown, waiting for the session lock THIS "
              "stop is holding. Letting it run rather than joining it: two "
              "teardowns of one session are idempotent, and a join here would "
              "deadlock the pair.",
              settings_.joinBudgetMillis);
      evaluator_.detach();
    }
  }

  // ---- the sampler, on a budget -------------------------------------------
  //
  // BOUNDED, for kSdkTeardownBudget's reason and by the same argument. A
  // healthy getExits() returns in microseconds, so this can only expire when
  // the SDK is wedged — and a stop that waits on a wedge is the exact failure
  // this whole area exists to remove. There is no way to cancel a thread inside
  // a cgo call, so an expired budget ABANDONS it.
  //
  // Why abandoning is safe rather than a use-after-free waiting to happen: the
  // sampler publishes only into the shared channel, of which it owns a share,
  // and it re-checks `cancelled` immediately on the far side of every SDK call
  // before touching the device again. The one object it could still be inside
  // is the DeviceLocal — and the wedge that stranded it here is the same lock
  // that will strand TearDownSessionLocked's own device->close(), so that
  // teardown is abandoned too and the device is never destroyed. The latch
  // below is what makes the process then leave by TerminateProcess rather than
  // by unwinding through it.
  //
  // UNLIKE the evaluator, this abandonment IS an escalation: the evaluator holds
  // nothing but our own state, while an abandoned sampler is a thread parked
  // inside the SDK forever.
  //
  // AND IT IS THE EXIT LATCH ONLY — IT MUST NOT REFUSE A LATER START. Both
  // questions used to be one bool (StopBudget.h says why they are now two), so
  // a detached sampler bricked every subsequent Connect for the life of the
  // process. It has no business doing that: it OWNS NOTHING. It reads through a
  // raw DeviceLocal* that channel->device was cleared of above, it holds no
  // wintun adapter, no packet pump and no device, and it cannot make wintun
  // issue a second adapter on the pinned guid — which is the entire hazard the
  // start refusal exists for. Nor is anything lost by not counting it: if the
  // wedge that stranded it is the SDK-wide one, TearDownSessionLocked's worker
  // is abandoned on the same lock moments later and registers itself as a real
  // device holder on its own account. A sampler that is merely slow, on a
  // teardown that then completes, is not a reason anybody should have to
  // restart a service.
  if (sampler_.joinable()) {
    if (JoinWithin(channel, channel ? &channel->samplerDone : nullptr)) {
      sampler_.join();
    } else {
      LogError("watchdog: the sdk sampler did not return within {}ms — it is "
               "wedged inside the sdk, so it is being ABANDONED rather than "
               "waited on. This machine's network is not affected by that "
               "(the revert runs ahead of it); what it does mean is that this "
               "process must now exit by TerminateProcess.",
               settings_.joinBudgetMillis);
      sampler_.detach();
      NoteTeardownAbandoned();
    }
  }

  armed_.store(false, std::memory_order_relaxed);
  millisToFailsafe_.store(0, std::memory_order_relaxed);
}

// True when `done` was set inside the budget, i.e. the thread has returned and
// joining it will not block. A null channel or flag means there is nothing to
// wait on, and the honest answer there is "go ahead and join" — a joinable
// thread with no channel cannot exist, and a plain join is the safe reading of
// an invariant that has somehow been broken rather than a null dereference in
// the teardown of a service holding this machine's routes.
bool TunnelWatchdog::JoinWithin(const std::shared_ptr<WatchdogChannel>& channel,
                                std::atomic<bool>* done) {
  if (!channel || !done) return true;
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(channel->settings.joinBudgetMillis);
  while (!done->load() && std::chrono::steady_clock::now() < deadline) {
    std::unique_lock lock(channel->mutex);
    channel->wake.wait_for(lock, std::chrono::milliseconds(channel->settings.joinPollMillis));
  }
  return done->load();
}

bool TunnelWatchdog::NoteNetworkEvent(
    const std::shared_ptr<CaptureReadiness>& session, int64_t eventMillis) {
  std::shared_ptr<WatchdogChannel> channel;
  {
    std::scoped_lock lock(stateMutex_);
    channel = channel_;
  }
  if (!channel || channel->cancelled.load() ||
      !CaptureNetworkEventMatchesSession(channel->sessionReadiness, session)) return false;
  {
    std::scoped_lock lock(channel->mutex);
    if (channel->cancelled.load()) return false;
    channel->coalescer.Observe(eventMillis);
  }
  channel->wake.notify_all();
  return true;
}

void TunnelWatchdog::NoteNetworkQualityEvent() {
  std::shared_ptr<WatchdogChannel> channel;
  {
    std::scoped_lock lock(stateMutex_);
    channel = channel_;
  }
  if (!channel || channel->cancelled.load()) return;
  {
    std::scoped_lock lock(channel->mutex);
    channel->qualityCoalescer.Observe(NowMillis());
  }
  channel->wake.notify_all();
}

void TunnelWatchdog::NoteNetworkAvailable(bool available) {
  std::shared_ptr<WatchdogChannel> channel;
  {
    std::scoped_lock lock(stateMutex_);
    networkAvailable_ = available ? 1 : 0;
    channel = channel_;
  }
  if (!channel || channel->cancelled.load()) return;
  channel->networkAvailable.store(available ? 1 : 0);
  channel->wake.notify_all();
}

void TunnelWatchdog::NoteLocalAddresses(std::optional<std::vector<std::string>> addresses) {
  std::shared_ptr<WatchdogChannel> channel;
  {
    std::scoped_lock lock(stateMutex_);
    if (localAddresses_ == addresses) return;
    localAddresses_ = addresses;
    channel = channel_;
  }
  if (!channel || channel->cancelled.load()) return;
  {
    std::scoped_lock lock(channel->mutex);
    channel->localAddresses = std::move(addresses);
  }
  channel->wake.notify_all();
}

void TunnelWatchdog::Fire(const std::shared_ptr<WatchdogChannel>& channel,
                          DeadTunnelReason reason) {
  DeadHandler handler;
  {
    std::scoped_lock lock(channel->mutex);
    handler = channel->onDead;
  }
  // Outside the lock, and copied first: the handler runs the whole teardown,
  // which calls back into Stop(), which wants this same lock — and which may
  // abandon this very thread partway through, so nothing here may hold anything
  // the stopping thread needs.
  if (handler) handler(reason);
}

// --- the sdk thread ---------------------------------------------------------
//
// Two jobs, both of them cgo calls that can block, which is why they share a
// thread and why that thread is the abandonable one:
//
//   * TELL THE SDK THE NETWORK MOVED, once per burst. networkChanged() is the
//     sdk's one seam for it (DeviceLocal.NetworkChanged): it rebases the uplink
//     staleness epoch, kicks every platform transport in the process so
//     connections bound to the old path re-dial now, and drops the pooled DoH
//     connections. notifyNetworkChange() is the same call under its mobile name,
//     so calling both, as this thread used to, kicked every transport twice per
//     burst, and a second kick cancels the dial the first one started.
//   * SAMPLE THE EXIT WINDOW, so the verdict has a proven-exit count and — more
//     importantly — so the ABSENCE of a completed sample becomes the wedge
//     detector that needs no cooperation from the SDK at all.
void TunnelWatchdog::RunSampler(std::shared_ptr<WatchdogChannel> channel) {
  // Set on EVERY exit path, including an exception unwinding through
  // RunGuarded, because Stop()'s budget is waiting on it and a missed set means
  // an abandoned thread that had actually finished.
  struct DoneLatch {
    std::shared_ptr<WatchdogChannel> ch;
    ~DoneLatch() {
      ch->samplerDone.store(true);
      ch->wake.notify_all();
    }
  } done{channel};

  // Latched, not per-tick: a device that cannot answer cannot answer every two
  // seconds, and an unlatched warning would bury the log it is meant to help
  // someone read.
  static std::atomic<bool> exitsLogged{false};
  static std::atomic<bool> contractStatusLogged{false};
  static std::atomic<bool> clientLimitLogged{false};
  bool windowLogged = false;
  int64_t probedNetworkMillis = -1;
  int64_t reportedGeneration = -1;
  int64_t reportedAdded = -1;
  int64_t reportedUsable = -1;
  std::string reportedReason;
  OfflineReport offlineReport;

  int64_t nextSampleMillis = NowMillis();
  for (;;) {
    bool notifyDue = false;
    bool qualityNotifyDue = false;
    bool reconnectDue = false;
    std::optional<CaptureNetworkEpoch> networkEvent;
    int64_t burst = 0;
    {
      std::unique_lock lock(channel->mutex);
      // Until the next sample or the soonest open window. A burst that begins
      // during the sleep ends it, so the device is told when that burst's window
      // closes and not at the next sample (PlanSamplerSleep): the sample period
      // is longer than the window, and ending the sleep only on cancellation
      // held the network change for up to that whole period.
      const SamplerSleep plan = PlanSamplerSleep(NowMillis(), nextSampleMillis, channel->coalescer,
                                                 channel->qualityCoalescer);
      if (plan.waitMillis > 0) {
        channel->wake.wait_for(lock, std::chrono::milliseconds(plan.waitMillis), [&] {
          return channel->cancelled.load() || channel->reconnectRequested ||
                 SamplerSleepInterrupted(plan, channel->coalescer, channel->qualityCoalescer);
        });
      }
      if (channel->cancelled.load()) return;
      reconnectDue = std::exchange(channel->reconnectRequested, false);
      notifyDue = channel->coalescer.TakeDue(NowMillis());
      if (notifyDue && channel->sessionReadiness) {
        networkEvent = channel->sessionReadiness->PendingNetworkEvent();
        notifyDue = networkEvent.has_value();
      }
      qualityNotifyDue = channel->qualityCoalescer.TakeDue(NowMillis());
      burst = channel->coalescer.lastBurstSize();
    }

    urnet::DeviceLocal* device = channel->device.load();
    if (device == nullptr) return;

    // Whether there is any network at all, first and on each change, before
    // the change it may come with: the sdk hides the slow internet notice
    // while there is none, and the app's connect screen retries a failed
    // connect when it comes back.
    if (const std::optional<bool> offline = offlineReport.Take(channel->networkAvailable.load())) {
      LogInfo("watchdog: telling the sdk the computer {} a network",
              *offline ? "has no" : "has");
      try {
        device->setOffline(*offline);
      } catch (const std::exception& e) {
        LogWarn("watchdog: the sdk network-availability notification failed: {}", e.what());
      }
      if (channel->cancelled.load()) return;
      device = channel->device.load();
      if (device == nullptr) return;
    }

    // This device's own addresses, before the change that brought them, so the
    // network's own routes already leave the new gateway out when transports
    // re-dial over it.
    if (TellLocalAddresses(*channel, *device)) {
      if (channel->cancelled.load()) return;
      device = channel->device.load();
      if (device == nullptr) return;
    }

    if (notifyDue) {
      LogInfo("watchdog: the os reported an ip/route change ({} event(s) "
              "coalesced) — telling the sdk the network moved, so transports "
              "bound to the path that just went away re-dial now instead of "
              "timing out against it",
              burst);
      try {
        device->networkChanged();
        // Handled as soon as the call has returned, cancelled or not: the device
        // was told. A replacement watchdog (capture activating, a superseded
        // capture) replays only what is still pending, and replaying this one
        // would kick the same device again.
        if (networkEvent) channel->sessionReadiness->NetworkEventHandled(*networkEvent);
      } catch (const std::exception& e) {
        LogWarn("watchdog: the sdk network-change notification failed: {}",
                e.what());
      }
      // The device may have been torn down while we were inside that call.
      if (channel->cancelled.load()) return;
      device = channel->device.load();
      if (device == nullptr) return;
    }
    if (qualityNotifyDue && !notifyDue) {
      LogInfo("watchdog: Wi-Fi signal quality changed — asking transfer pacing "
              "to remeasure without reconnecting transports");
      try {
        device->networkQualityChanged();
      } catch (const std::exception& e) {
        LogWarn("watchdog: the sdk network-quality notification failed: {}",
                e.what());
      }
      if (channel->cancelled.load()) return;
      device = channel->device.load();
      if (device == nullptr) return;
    }

    // A hold verdict's reconnect (DeadTunnelAction::HoldAndReconnect): the
    // session keeps its capture, and the device rebuilds its connection to the
    // destination it has, as the app's Retry does. Without a destination there
    // is nothing to reconnect, and the pump holds the captured traffic until
    // the app sets one (DestinationGate). With no network at all a rebuild
    // cannot reach anything; the device is told it is offline, and the network
    // coming back is a network change, which re-dials. Nothing from the sdk or
    // the location is logged: an exception's text and a place are the user's.
    if (reconnectDue) {
      if (channel->networkAvailable.load() == 0) {
        LogInfo("watchdog: hold: this computer has no network, so the traffic stays "
                "held and the device is not reconnected until one returns");
      } else {
        try {
          const std::optional<urnet::ConnectLocation> location = device->getConnectLocation();
          if (location) {
            LogInfo("watchdog: hold: the traffic stays captured; asking the sdk to "
                    "rebuild its connection to the same destination");
            device->reconnect(location);
          } else {
            LogInfo("watchdog: hold: no destination is set, so there is nothing to "
                    "reconnect; captured traffic stays held until the app sets one");
          }
        } catch (const std::exception&) {
          LogWarn("watchdog: hold: the sdk reconnect failed; the traffic stays "
                  "captured and the next hold asks again");
        }
      }
      if (channel->cancelled.load()) return;
      device = channel->device.load();
      if (device == nullptr) return;
    }

    if (NowMillis() < nextSampleMillis) continue;
    nextSampleMillis = NowMillis() + channel->settings.sampleIntervalMillis;

    // A count without its destination identity can qualify a replacement
    // window using the retired one's proof. Bracket the SDK read and reject
    // callbacks, cancellation, or network changes anywhere inside the sample.
    const auto readiness = channel->captureReadiness;
    const int64_t proofSinceMillis = readiness ? readiness->ProofSinceMillis() : -1;
    // Leave the probe age's resolution (a second, by default) after the event
    // before scheduling the bounded SDK probe pass. That makes a fresh result
    // provable even with truncated ages (CaptureProofAfterNetworkChange).
    if (readiness && proofSinceMillis >= 0 &&
        proofSinceMillis != probedNetworkMillis &&
        NowMillis() - proofSinceMillis >= channel->settings.capture.probeAgeResolutionMillis) {
      try {
        device->probeAllExits();
        probedNetworkMillis = proofSinceMillis;
        LogInfo("tunnel: stage=provider-proof outcome=reprobe network_changed=true");
      } catch (const std::exception&) {
        LogWarn("tunnel: stage=provider-proof outcome=reprobe-unavailable");
      }
      if (channel->cancelled.load()) return;
    }
    const auto captureSample = readiness ? readiness->BeginSample() : CaptureSample{};
    auto readWindow = [&]() -> std::optional<urnet::WindowStatus> {
      try {
        return device->getWindowStatus();
      } catch (const std::exception&) {
        if (!windowLogged) {
          windowLogged = true;
          LogWarn("tunnel: stage=provider-proof outcome=window-unavailable");
        }
        return std::nullopt;
      }
    };
    // The balance, for the hold (OutOfBalanceHold), off the device the app reads
    // it from: the contract status before the window status, because a
    // destination change resets the one and moves the other's generation, and in
    // this order a status it reset is never read with the generation before it.
    const auto contractStatus = ReadSdkList(contractStatusLogged, "getContractStatus",
                                            [&] { return device->getContractStatus(); });
    if (channel->cancelled.load()) return;
    const auto balanceWindow = readWindow();
    if (channel->cancelled.load()) return;
    // The client limit hold (ClientLimitHold), off the same device the app's
    // notice reads it from: whether the platform closed it for its network's
    // concurrent client limit and the sdk holds it off the platform.
    const auto clientLimitStatus = ReadSdkList(clientLimitLogged, "getClientLimitStatus",
                                               [&] { return device->getClientLimitStatus(); });
    if (channel->cancelled.load()) return;
    std::optional<urnet::WindowStatus> before;
    if (readiness) before = readWindow();
    if (channel->cancelled.load()) return;
    int64_t proven = 0;
    int64_t usableProven = 0;
    int64_t total = 0;
    const int64_t proofSampleMillis = NowMillis();
    if (auto exits = ReadSdkList(exitsLogged, "getExits",
                                 [&] { return device->getExits(); })) {
      for (const auto& e : *exits) {
        ++total;
        if (e.Proven) ++proven;
        if (CaptureExitIsUsable(
                {.proven = e.Proven, .done = e.Done, .quarantined = e.Quarantined,
                 .warning = e.Warning, .probeAgeSeconds = e.ProbeAgeSeconds},
                proofSampleMillis, captureSample.proofSinceMillis,
                channel->settings.capture)) ++usableProven;
      }
    }
    // Re-checked on the far side of the SDK call, BEFORE anything is published:
    // Stop() may have run while we were inside it, and a sample published after
    // the session ended would be evidence about a tunnel that no longer exists.
    if (channel->cancelled.load()) return;
    if (readiness) {
      const auto after = readWindow();
      if (channel->cancelled.load()) return;
      if (before && after) {
        readiness->CompleteSample(captureSample,
            {.generation = before->ConnectionGeneration,
             .added = before->ProviderStateAdded},
            {.generation = after->ConnectionGeneration,
             .added = after->ProviderStateAdded}, usableProven);
        const char* reason = CaptureWaitReason(
            {.generation = after->ConnectionGeneration,
             .added = after->ProviderStateAdded}, usableProven, after->StallReason);
        if (reportedGeneration != after->ConnectionGeneration ||
            reportedAdded != after->ProviderStateAdded ||
            reportedUsable != usableProven || reportedReason != reason) {
          reportedGeneration = after->ConnectionGeneration;
          reportedAdded = after->ProviderStateAdded;
          reportedUsable = usableProven;
          reportedReason = reason;
          LogInfo("tunnel: stage=provider-proof generation={} added={} usable_proven={} "
                  "pool_min_satisfied={} reason={} outcome={}", reportedGeneration,
                  reportedAdded, reportedUsable, after->MinSatisfied,
                  reason, readiness->Ready() ? "ready" : "pending");
        }
      } else {
        readiness->CompleteSample(captureSample, {}, {}, 0);
      }
    }

    if (contractStatus && balanceWindow) {
      std::scoped_lock lock(channel->mutex);
      channel->balance = BalanceReading{
          .sampled = true,
          .insufficientBalance = contractStatus->InsufficientBalance,
          .noPermission = contractStatus->NoPermission,
          .connectionGeneration = balanceWindow->ConnectionGeneration,
          .providerAddedCount = balanceWindow->ProviderStateAdded,
      };
    }
    if (clientLimitStatus) {
      std::scoped_lock lock(channel->mutex);
      channel->clientLimit = ClientLimitReading{
          .sampled = true,
          .exceeded = clientLimitStatus->Status == urnet::ClientLimitStatusExceeded,
      };
    }

    const int64_t now = NowMillis();
    channel->provenCount.store(proven);
    channel->exitCount.store(total);
    if (proven >= 1) channel->lastProvenMillis.store(now);
    // LAST, and that ordering is the wedge detector's whole contract: this
    // stamp means "a getExits() COMPLETED and its result is already published",
    // never "one was attempted".
    channel->lastSampleMillis.store(now);
  }
}

// --- the verdict thread -----------------------------------------------------
//
// TOUCHES NOTHING THAT CAN BLOCK. No SDK call, no session lock, no I/O but the
// log — which is one unbuffered WriteFile per line. That is what lets it reach
// a verdict about a wedge instead of joining it.
void TunnelWatchdog::RunEvaluator(std::shared_ptr<WatchdogChannel> channel,
                                  std::shared_ptr<PacketCounters> counters,
                                  int64_t upSinceMillis) {
  // Set on every exit path, including one through the failsafe handler, because
  // Stop()'s bounded join is reading it — and the whole reason that join is
  // bounded is the case where this flag is deliberately NOT set for a while.
  struct DoneLatch {
    std::shared_ptr<WatchdogChannel> ch;
    ~DoneLatch() {
      ch->evaluatorDone.store(true);
      ch->wake.notify_all();
    }
  } done{channel};

  TrafficTracker traffic;
  if (counters) {
    traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                  counters->inbound.load(std::memory_order_relaxed));
  }

  // The instant the SDK/sample windows below are measured from. It STARTS as
  // the tunnel session's start and is rebased when this process was not running
  // or the SDK installs a new destination generation. The traffic clock is
  // separate: a replacement window may honestly take longer than DEAD_FAST to
  // form, so that clock begins when the generation first becomes ready.
  int64_t sessionStartMillis = upSinceMillis;
  int64_t trafficStartMillis = upSinceMillis;
  int64_t lastTickMillis = NowMillis();
  bool captureStallReported = false;

  ConnectionEpochTracker connectionEpoch;
  {
    std::scoped_lock lock(channel->mutex);
    connectionEpoch.Observe(channel->connectionGeneration,
                            channel->providerWindowMinSatisfied);
  }
  // Kept across every rebase below, for the life of this watch.
  OutOfBalanceHold outOfBalance;
  ClientLimitHold clientLimit;

  for (;;) {
    int64_t connectionGeneration = 0;
    bool providerWindowMinSatisfied = true;
    BalanceReading balance;
    ClientLimitReading clientLimitReading;
    {
      std::unique_lock lock(channel->mutex);
      if (channel->wake.wait_for(lock,
                                 std::chrono::milliseconds(
                                     channel->settings.evaluateIntervalMillis),
                                 [&] { return channel->cancelled.load(); })) {
        return;
      }
      connectionGeneration = channel->connectionGeneration;
      providerWindowMinSatisfied = channel->providerWindowMinSatisfied;
      balance = channel->balance;
      clientLimitReading = channel->clientLimit;
    }
    if (channel->cancelled.load()) return;

    const int64_t now = NowMillis();

    // Ahead of the freeze below: a resume restarts the windows, and tells nothing
    // about the balance or the client limit.
    const ClientLimitStep clientLimitStep = clientLimit.Observe(clientLimitReading);
    if (clientLimitStep == ClientLimitStep::Entered) {
      LogWarn("watchdog: the platform holds this device off for its network's "
              "concurrent client limit. Its traffic stays in the tunnel, and the "
              "no-exit and no-inbound rules wait until the hold ends or the user "
              "disconnects: turning the tunnel off here would let this machine's "
              "traffic out in the clear, and the device that replaced this one "
              "would dial the platform at once, past the hold. The app tells the "
              "user.");
    }
    const BalanceStep balanceStep = outOfBalance.Observe(balance);
    if (balanceStep == BalanceStep::Entered) {
      LogWarn("watchdog: this account is out of balance. Its traffic stays in the "
              "tunnel, and the no-exit and no-inbound rules wait until a contract "
              "goes through or the user disconnects: turning the tunnel off here "
              "would let this machine's traffic out in the clear over a billing "
              "state. The app tells the user.");
    }

    // ---- was this process actually running for the interval it just waited? --
    //
    // Checked BEFORE anything is measured, because if the answer is no then
    // every age below is the length of a sleep rather than the length of a
    // failure. See the freeze bar in TunnelWatchdog.h for why this is not
    // hypothetical on the machine this ships to.
    const int64_t tickGap = now - lastTickMillis;
    lastTickMillis = now;
    const FreezeResponse freeze = FreezeResponseFor(tickGap, channel->settings.frozenMillis,
                                                    channel->settings.freezeNetworkChangeMillis);
    if (freeze.rebase) {
      if (freeze.networkChanged && channel->sessionReadiness) {
        // Long enough to have been a sleep: told here, in a live tunnel as well
        // as a pending capture. The os events a resume raises reach the device
        // only when they move what EgressMonitor compares (EgressChangeFilter),
        // and a laptop that slept on the same Wi-Fi comes back with the same
        // interface, address and gateway — over connections the far end has
        // long since dropped.
        channel->sessionReadiness->NetworkChanged(now);
        std::scoped_lock lock(channel->mutex);
        channel->coalescer.Observe(now);
        channel->wake.notify_all();
      } else if (channel->captureReadiness) {
        // A stall, which moved no network: nothing to tell the device, but a
        // pending capture still may not activate on proof sampled before it.
        channel->captureReadiness->ProofBarrier(now);
      }
      LogWarn("watchdog: this process did not run for {}ms (it asked to wait "
              "{}ms) — a modern-standby resume, a hibernate, a suspended vm or "
              "a machine that could not schedule this thread. Every failsafe "
              "window is a duration, so they are all rebased from now: this "
              "tunnel gets a full fresh grace period rather than being torn "
              "down for silence it was never awake to hear. {}",
              tickGap, channel->settings.evaluateIntervalMillis,
              freeze.networkChanged
                  ? "Long enough to have been a sleep, so the sdk is told the "
                    "network moved."
                  : "Too short to have been a sleep, so the sdk is not told the "
                    "network moved.");
      sessionStartMillis = now;
      trafficStartMillis = now;
      if (counters) {
        traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed));
      }
      armed_.store(false, std::memory_order_relaxed);
      millisToFailsafe_.store(0, std::memory_order_relaxed);
      // Accept the current connection generation/readiness as the resumed
      // baseline. Any edge after this tick is new evidence; anything before it
      // belongs to the unobserved interval that was just discarded.
      connectionEpoch.Observe(connectionGeneration,
                              providerWindowMinSatisfied);
      continue;
    }

    // Contracts are going through again. Everything measured while held was a
    // session meant to carry nothing, so it gets a fresh grace, as after a freeze:
    // otherwise the rule the hold kept back would fire on this tick.
    if (balanceStep == BalanceStep::Released) {
      LogInfo("watchdog: contracts are going through again, so every failsafe "
              "window starts again from now");
      sessionStartMillis = now;
      trafficStartMillis = now;
      if (counters) {
        traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed));
      }
      armed_.store(false, std::memory_order_relaxed);
      millisToFailsafe_.store(0, std::memory_order_relaxed);
      connectionEpoch.Observe(connectionGeneration,
                              providerWindowMinSatisfied);
      continue;
    }

    // The device's client limit hold ended: it dials the platform again. The
    // same fresh grace, for the same reason: nothing measured while it was held
    // off says anything about the tunnel, and a refusal holds it again within
    // seconds, inside the new windows.
    if (clientLimitStep == ClientLimitStep::Released) {
      LogInfo("watchdog: the device's client limit hold ended, so every failsafe "
              "window starts again from now");
      sessionStartMillis = now;
      trafficStartMillis = now;
      if (counters) {
        traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed));
      }
      armed_.store(false, std::memory_order_relaxed);
      millisToFailsafe_.store(0, std::memory_order_relaxed);
      connectionEpoch.Observe(connectionGeneration,
                              providerWindowMinSatisfied);
      continue;
    }

    // Terminal callback, exactly like the dead-tunnel verdict below. It may
    // replace this watchdog or tear the session down; nothing may touch this
    // object afterwards. A stale ticket starts a fresh preparing watcher.
    if (channel->captureReadiness) {
      if (const auto ticket = channel->captureReadiness->Ready()) {
        std::function<void(CaptureTicket)> handler;
        {
          std::scoped_lock lock(channel->mutex);
          handler = channel->onReady;
        }
        if (handler && !channel->cancelled.load()) {
          handler(*ticket);
          return;
        }
      }
    }

    if (channel->captureReadiness) {
      const bool stalled = CaptureSampleStalled(
          sessionStartMillis, channel->lastSampleMillis.load(), now, channel->settings.capture);
      if (stalled && !captureStallReported)
        LogWarn("tunnel: stage=provider-proof outcome=sample-stalled capture=false");
      captureStallReported = stalled;
    }

    const ConnectionEpochUpdate connectionUpdate = connectionEpoch.Observe(
        connectionGeneration, providerWindowMinSatisfied);
    if (connectionUpdate.verdictClockReset) {
      sessionStartMillis = now;
      LogInfo("watchdog: sdk destination generation {} replaced the provider "
              "window — every verdict starts fresh; DEAD_FAST remains paused "
              "until this generation first satisfies its window",
              connectionEpoch.connectionGeneration());
    }
    if (connectionUpdate.trafficClockReset) {
      trafficStartMillis = now;
      if (counters) {
        traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed));
      }
      if (!connectionUpdate.verdictClockReset) {
        LogInfo("watchdog: sdk destination generation {} first satisfied its "
                "provider window — the {}s no-inbound traffic clock starts now",
                connectionEpoch.connectionGeneration(),
                channel->settings.deadTunnel.deadFastMillis / 1000);
      }
    }
    if (connectionUpdate.verdictClockReset ||
        connectionUpdate.trafficClockReset) {
      armed_.store(false, std::memory_order_relaxed);
      millisToFailsafe_.store(0, std::memory_order_relaxed);
    }

    if (counters) {
      traffic.Observe(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed), now);
    }

    DeadTunnelSignals signals;
    signals.tunnelUp = TunnelIsCaptured();
    signals.routesInstalled = signals.tunnelUp;  // see TunnelIsCaptured
    signals.upSinceMillis = sessionStartMillis;
    signals.trafficStartMillis = trafficStartMillis;
    signals.providerWindowReady = connectionEpoch.FastVerdictEligible();
    signals.provenCount = channel->provenCount.load();
    // Folded to "never in this session" when they predate a rebase: the sampler
    // publishes across a freeze without knowing one happened, and a sample
    // completed before the machine went away says nothing about the sdk now.
    signals.lastProvenMillis =
        StampInSession(channel->lastProvenMillis.load(), sessionStartMillis);
    signals.lastSampleMillis =
        StampInSession(channel->lastSampleMillis.load(), sessionStartMillis);
    signals.lastInboundMillis = traffic.lastInboundMillis();
    signals.outboundSinceInbound = traffic.outboundSinceInbound();
    signals.outOfBalance = outOfBalance.held();
    signals.clientLimitHeld = clientLimit.held();

    const DeadTunnelVerdict verdict = Evaluate(signals, now, channel->settings.deadTunnel);
    armed_.store(verdict.armed, std::memory_order_relaxed);
    millisToFailsafe_.store(verdict.millisToFailsafe, std::memory_order_relaxed);
    if (verdict.reason == DeadTunnelReason::None) continue;

    // ---- the loud block ----------------------------------------------------
    //
    // Same register as "tunnel: this machine's network is BACK", because it is
    // the same kind of moment: the operator has to be able to read WHY off the
    // log without reconstructing it.
    LogError("watchdog: ======== THIS TUNNEL IS NOT CARRYING TRAFFIC ========");
    // Every age is measured from sessionStartMillis, not from the session's own
    // start: after a freeze rebase they are ages within the stretch this thread
    // was actually awake for, and those are the only ones the verdict used.
    LogError("watchdog: {} ({}). Session watched {}s, this stretch {}s; sdk last "
             "answered {}ms ago reporting {} exit(s), {} proven; last proven "
             "{}ms ago; last packet IN from the tunnel {}ms ago; {} packet(s) "
             "sent since then.",
             DescribeDeadTunnel(verdict.reason), StopReasonOf(verdict.reason),
             (now - upSinceMillis) / 1000, (now - sessionStartMillis) / 1000,
             detail::AgeSince(signals.lastSampleMillis, sessionStartMillis, now),
             channel->exitCount.load(), signals.provenCount,
             detail::AgeSince(signals.lastProvenMillis, sessionStartMillis, now),
             detail::AgeSince(signals.lastInboundMillis, trafficStartMillis, now),
             signals.outboundSinceInbound);

    // ---- a hold: the capture stays, the device reconnects ------------------
    //
    // The owner's rule (2026-12-16): a connected session holds its traffic until
    // a provider is available, kill switch on or off, and only the user's
    // Disconnect ends it. So the two traffic rules end here, not in a teardown:
    // the sampler is asked to reconnect the device (this thread never calls the
    // sdk), and every window starts again, as after a freeze. That rebase is
    // also the bound on how often it asks: NoExit cannot fire again for its
    // whole window, and NoInbound not until the rebuilt connection has formed
    // and then its own window has passed. The watchdog keeps watching, so a
    // wedged sdk is still turned off.
    if (DeadTunnelActionFor(verdict.reason) == DeadTunnelAction::HoldAndReconnect) {
      LogError("watchdog: HOLDING: the traffic stays in the tunnel, kill switch on or "
               "off, and the sdk is asked to reconnect; every window starts again. "
               "Only the user's Disconnect ends this session, and the app tells "
               "them they are waiting for a provider.");
      {
        std::scoped_lock lock(channel->mutex);
        channel->reconnectRequested = true;
      }
      channel->wake.notify_all();
      sessionStartMillis = now;
      trafficStartMillis = now;
      if (counters) {
        traffic.Reset(counters->outbound.load(std::memory_order_relaxed),
                      counters->inbound.load(std::memory_order_relaxed));
      }
      armed_.store(false, std::memory_order_relaxed);
      millisToFailsafe_.store(0, std::memory_order_relaxed);
      connectionEpoch.Observe(connectionGeneration, providerWindowMinSatisfied);
      continue;
    }

    LogError("watchdog: stopping the tunnel through the ORDINARY teardown: the sdk "
             "no longer answers, so no reconnect inside it can reach the tunnel. "
             "This teardown is the service's own, so the floor HOLDS (armed), kill "
             "switch on or off: this machine's traffic stays blocked until the app "
             "starts a new session or the user disconnects.");

    // THE LAST STATEMENT OF THIS THREAD, AND THAT IS A SAFETY PROPERTY.
    //
    // Fire() runs the teardown, which calls Stop(), which either recognises its
    // own thread and detaches this one, or gives up waiting for it and abandons
    // it. Both outcomes mean this thread may outlive the watchdog's interest in
    // it, so everything from here on must touch only the CHANNEL — of which it
    // owns a share — and never this object or the device. `return` and the
    // done-latch above satisfy that; nothing else may be added below.
    Fire(channel, verdict.reason);
    return;
  }
}

}  // namespace urnw
