// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SubscriptionBalance.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <string_view>

#include <winrt/Windows.Globalization.DateTimeFormatting.h>

#include "CheckoutSessionMode.h"  // kCardFormExperimentSurface
#include "CryptoPaySdk.h"
#include "FreeRefreshTicker.h"  // the low data body's refresh countdown
#include "GuestConversion.h"
#include "Localization.h"
#include "Log.h"
#include "ManageSubscription.h"
#include "Paths.h"
#include "StatsFormat.h"  // FormatByteCountCompact: the low data body's amount
#include "Strings.h"
#include "SubscriptionStateSdk.h"

namespace urnw {

// PlanView.h reads the sdk's plan values by their text
static_assert(std::string_view(urnet::ShownPlanPro) == planview::kShownPlanPro);
static_assert(std::string_view(urnet::ShownPlanFree) == planview::kShownPlanFree);
static_assert(std::string_view(urnet::ShownPlanUnknown) == planview::kShownPlanUnknown);
// ...and ManageSubscription.h a gift year's store family
static_assert(std::string_view(urnet::SubscriptionStoreGift) == kStoreFamilyGift);

namespace {

// Monotonic, not wall-clock: this feeds the confirmation budget
// (ConfirmationPollGate), which must never jump because the system clock was
// adjusted.
int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// the usage-bar background refresh (macOS backgroundPollingInterval)
constexpr auto kBackgroundInterval = std::chrono::seconds(30);
// the post-checkout confirmation poll (macOS pollingInterval). Its give-up
// budget (kConfirmationBudgetMillis) only burns while this poll actually runs:
// hiding, minimizing or focusing another app pauses both, so however long the
// user spends typing card details in the browser, they come back to a poll
// that still has its remaining budget.
constexpr auto kConfirmInterval = std::chrono::seconds(5);

}  // namespace

SubscriptionBalanceStore::~SubscriptionBalanceStore() {
  if (backgroundTimer_) backgroundTimer_.Stop();
  if (confirmTimer_) confirmTimer_.Stop();
  if (settleTimer_) settleTimer_.Stop();
  if (readDeadlineTimer_) readDeadlineTimer_.Stop();
}

void SubscriptionBalanceStore::Initialize(
    winrt::Microsoft::UI::Dispatching::DispatcherQueue queue) {
  queue_ = queue;
  proTracker_ = urnet::newSubscriptionProTracker();

  backgroundTimer_ = queue_.CreateTimer();
  backgroundTimer_.Interval(kBackgroundInterval);
  backgroundTimer_.Tick([this](auto const&, auto const&) {
    Fetch();
  });

  // a FetchThen waiter (the trial reminder's read) waits this long for the
  // fetch, then runs without it
  settleTimer_ = queue_.CreateTimer();
  settleTimer_.Interval(kFetchSettleTimeout);
  settleTimer_.IsRepeating(false);
  settleTimer_.Tick([this](auto const&, auto const&) {
    LogWarn("balance: fetch for a waiter timed out");
    Settle();
  });

  // a balance read's deadline: 20 s and then a verdict. An answer that never
  // comes back fails the read here, and the next poll or Try again starts
  // another (BalanceReadGate.h)
  readDeadlineTimer_ = queue_.CreateTimer();
  readDeadlineTimer_.Interval(std::chrono::milliseconds(kBalanceReadDeadlineMillis));
  readDeadlineTimer_.IsRepeating(false);
  readDeadlineTimer_.Tick([this](auto const&, auto const&) {
    ExpireRead(readDeadlineRead_);
  });

  confirmTimer_ = queue_.CreateTimer();
  confirmTimer_.Interval(kConfirmInterval);
  confirmTimer_.Tick([this](auto const&, auto const&) {
    // the server never confirmed within the window: stop hammering the api and
    // tell the user, rather than spinning for the rest of the session
    if (gate_.Tick(NowMillis())) {
      StopConfirmation(/*timedOut=*/true);
      EnsureBackgroundPolling();
      Publish();
      return;
    }
    Fetch();
  });
}

void SubscriptionBalanceStore::Start() {
  started_ = true;
  ++generation_;
  // the generation bump drops a read in flight; this session's first read
  // starts at once
  readGate_.Reset();
  if (readDeadlineTimer_) readDeadlineTimer_.Stop();
  timedOut_ = false;
  trialLoading_ = false;
  trialRead_ = false;
  stripePrices_.reset();
  paidTimeEnd_.reset();
  detailsLoading_ = false;
  detailsReadAtMillis_.reset();
  StopConfirmation(/*timedOut=*/false);
  snapshot_ = {};
  fetchSettledAtMillis_ = 0;
  // a refused card payment is the signed-in network's own
  cardRefusals_.Clear();
  // and so is the subscription state: a new tracker with this session's Api
  // (a repeated sign-in push may come with another server's), fed from the
  // first fetch on
  StartSubscriptionState();
  // and the referral program's controller, on this session's Api
  StartReferral();

  // Pro and guest are readable without any network call: they are claims baked
  // into the stored jwt. The sdk's decision reads the Pro claim until the
  // first fetch lands; a claim of Free shows Loading until then.
  serverGuest_ = false;
  proTracker_.reset();
  TrackStoredJwt();
  SyncPlan();
  if (auto jwt = sdk_.ParsedJwt()) {
    jwtGuest_ = jwt->GuestMode;
  } else {
    jwtGuest_ = false;
  }
  snapshot_.guest = IsGuestNetwork(jwtGuest_, serverGuest_);
  Publish();

  if (visible_) {
    Fetch();
  }
  EnsureBackgroundPolling();
}

void SubscriptionBalanceStore::Stop() {
  started_ = false;
  ++generation_;  // any fetch still in flight is dropped
  readGate_.Reset();
  if (readDeadlineTimer_) readDeadlineTimer_.Stop();
  trialLoading_ = false;
  trialRead_ = false;
  stripePrices_.reset();
  paidTimeEnd_.reset();
  detailsLoading_ = false;
  detailsReadAtMillis_.reset();
  StopConfirmation(/*timedOut=*/false);
  StopBackground();
  // the referral controller closes with the session, its snapshot with it
  StopReferral();
  timedOut_ = false;
  snapshot_ = {};
  fetchSettledAtMillis_ = 0;
  proTracker_.reset();
  jwtGuest_ = false;
  serverGuest_ = false;
  // signed out: the refused card payment was that network's (a report still
  // asking is dropped with the generation)
  cardRefusals_.Clear();
  // ...and so was the subscription state; its tracker closes
  StopSubscriptionState();
  Publish();
  // nothing left to wait for; the waiters ask again (and find no session)
  Settle();
}

void SubscriptionBalanceStore::Refresh() { Fetch(); }

void SubscriptionBalanceStore::FetchThen(std::function<void()> settled) {
  if (!started_ || !sdk_.IsLoggedIn()) {
    // no balance to fetch: decide without it
    fetchSettledAtMillis_ = NowMillis();
    if (settled) settled();
    return;
  }
  settleWaiters_.push_back(std::move(settled));
  if (settleTimer_ && !settleTimer_.IsRunning()) settleTimer_.Start();
  Fetch();  // joins a fetch already in flight
}

void SubscriptionBalanceStore::Settle() {
  fetchSettledAtMillis_ = NowMillis();
  if (settleTimer_) settleTimer_.Stop();
  auto waiters = std::move(settleWaiters_);
  settleWaiters_.clear();
  for (auto& waiter : waiters) {
    if (waiter) waiter();
  }
}

void SubscriptionBalanceStore::SetVisible(bool visible) {
  if (visible_ == visible) return;
  visible_ = visible;
  // the gate banks the confirmation budget on hide and re-arms it on show
  const bool resume = gate_.SetVisible(visible, NowMillis());
  if (!visible_) {
    StopBackground();
    // the referral poll pauses with the window (a read out still lands), and
    // so does a start connect's fetch timeout
    if (referralVc_) referralVc_.stop();
    if (settleTimer_) settleTimer_.Stop();
    if (confirmTimer_) confirmTimer_.Stop();
    return;
  }
  if (!started_) return;
  // the referral poll: a read now, then every 30 s while shown
  if (referralVc_) referralVc_.start();
  if (gate_.Confirming()) {
    if (resume) ResumeConfirmationPolling();
    return;
  }
  Fetch();
  EnsureBackgroundPolling();
}

void SubscriptionBalanceStore::SetFocused(bool focused) {
  const bool resume = gate_.SetFocused(focused, NowMillis());
  if (!gate_.Running()) {
    // focus loss: the confirmation poll and its budget pause (the background
    // poll is not confirming and keeps its visibility gate)
    if (confirmTimer_) confirmTimer_.Stop();
    return;
  }
  if (resume && started_) ResumeConfirmationPolling();
}

void SubscriptionBalanceStore::StartConfirmationPolling(bool card) {
  confirmingCard_ = card;
  if (gate_.Confirming()) return;
  StopBackground();
  // a fresh confirmation attempt: clear any previous give-up, arm a full budget
  timedOut_ = false;
  gate_.Start(NowMillis());
  Publish();
  ResumeConfirmationPolling();
}

uint64_t SubscriptionBalanceStore::BeginPurchaseAttempt(bool yearly, bool card) {
  const bool hadRefusal = cardRefusals_.Has();
  const uint64_t attempt = cardRefusals_.BeginAttempt(yearly, card && snapshot_.isPro);
  if (hadRefusal) Publish();
  return attempt;
}

uint64_t SubscriptionBalanceStore::BeginPaidAttempt(bool yearly, std::string const& storeId) {
  const uint64_t attempt = BeginPurchaseAttempt(yearly, /*card=*/true);
  cardRefusals_.Credit(attempt);
  cardReportAttempt_ = attempt;
  cardReportStoreId_ = storeId;
  return attempt;
}

void SubscriptionBalanceStore::ReportCardPayment(uint64_t attempt, std::string const& subscriptionId,
                                                 std::string const& sessionId) {
  if (!sdk_.IsLoggedIn()) return;
  // exactly one id: the payment sheet's subscription, else the checkout session
  urnet::VerifyStripeCheckoutArgs args;
  if (!subscriptionId.empty()) {
    args.subscription_id = subscriptionId;
  } else if (!sessionId.empty()) {
    args.session_id = sessionId;
  } else {
    return;
  }
  const uint32_t generation = generation_;
  auto queue = queue_;
  const std::string reportedId = !subscriptionId.empty() ? subscriptionId : sessionId;
  sdk_.api().reportStripePurchase(
      args, [this, queue, generation, attempt, reportedId](
                std::optional<urnet::VerifyStorePurchaseResult> result,
                std::optional<std::string> err) {
        // an sdk thread, once, after the sdk's retries (about 21 minutes for a
        // pending hosted checkout): only marshal (the store lives for the
        // process, owned by AppController)
        if (err) LogWarn("balance: card payment report failed: {}", *err);
        const std::string status = result ? result->status : std::string();
        const bool credited = status == urnet::PurchaseReportStatusCredited ||
                              status == urnet::PurchaseReportStatusAlreadyCredited;
        // a refusal says why: the server's code, and the words for it
        // (incorrect_cvc: the trial's card failed its CVC check; card_declined:
        // the bank declined the trial's card check; trial_used and
        // trial_needs_card: the free trial didn't start)
        const std::optional<PaymentRefusalText> text =
            result ? PurchaseReportRefusalFor(*result, kPaymentOutcomeUnknownKey,
                                              urnet::stripeTrialRefusalKey(result))
                   : std::nullopt;
        const std::string code = text ? result->error->code.value_or(std::string()) : std::string();
        if (text) {
          LogInfo("balance: card payment report: {}, refused: {}", status, code);
        } else if (!status.empty()) {
          LogInfo("balance: card payment report: {}", status);
        }
        // what the attempt's purchase events end with: the invoice the answer
        // names (the server's ledgers key the credit on it), else reportedId
        const std::string storeId =
            result ? urnet::purchaseReportStoreId(result, reportedId) : std::string();
        queue.TryEnqueue([this, generation, attempt, credited, text, code, storeId, result] {
          if (generation != generation_) return;  // a sign-out superseded the attempt
          if (!storeId.empty()) {
            cardReportAttempt_ = attempt;
            cardReportStoreId_ = storeId;
          }
          switch (CardReportOutcomeFor(credited, text.has_value())) {
            case CardReportOutcome::Credited:
              // the server holds the credit: read the balance now, which also
              // takes a timed-out wait to the success page
              cardRefusals_.Credit(attempt);
              ClearCardRefusal();
              Fetch();
              return;
            case CardReportOutcome::Refused:
              // a free trial that didn't start brings its question along
              cardRefusalReportAttempt_ = attempt;
              cardRefusalReport_ = result;
              KeepCardRefusal(attempt, code, *text);
              ReadTrialAgain();
              return;
            case CardReportOutcome::Confirming:
              return;  // the confirmation poll decides
          }
        });
      });
}

void SubscriptionBalanceStore::KeepCardRefusal(uint64_t attempt, std::string const& code,
                                               PaymentRefusalText const& text) {
  // an older attempt's, already kept, or Pro by this attempt: nothing to show
  if (!cardRefusals_.Keep(attempt, code, text, snapshot_.isPro)) return;
  // Nothing of the attempt will land: its confirmation ends, without the
  // give-up's "no need to buy again", and the background poll takes over. A
  // retry's StartConfirmationPolling starts a fresh one with the full budget.
  StopConfirmation(/*timedOut=*/false);
  timedOut_ = false;
  EnsureBackgroundPolling();
  Publish();
}

void SubscriptionBalanceStore::ClearCardRefusal() {
  if (cardRefusals_.Clear()) Publish();
}

void SubscriptionBalanceStore::MarkCardRefusalEventSent(uint64_t attempt) {
  cardRefusals_.MarkEventSent(attempt);
}

void SubscriptionBalanceStore::ResumeConfirmationPolling() {
  // hidden or unfocused: the gate holds the budget until it opens again
  if (!started_ || !gate_.Running()) return;
  if (gate_.ExpiredAt(NowMillis())) {
    StopConfirmation(/*timedOut=*/true);
    EnsureBackgroundPolling();
    Publish();
    return;
  }
  if (confirmTimer_ && !confirmTimer_.IsRunning()) confirmTimer_.Start();
  // an immediate poll, so a payment that completed while the window was
  // unfocused (the whole point of a hosted checkout) confirms on the first
  // frame back rather than after one more interval
  Fetch();
}

void SubscriptionBalanceStore::ClearTimeout() {
  if (!timedOut_) return;
  timedOut_ = false;
  Publish();
}

void SubscriptionBalanceStore::OnJwtRefreshed() {
  auto byJwt = sdk_.ParsedJwt();
  if (!byJwt) return;
  // The claim tracking advances only when a new jwt actually landed. The
  // refresh renewed the client token, so the stored jwt is usually the one
  // read before, and once a fetch answered Pro stays the server's: taking Pro
  // from the unchanged claim here flipped the plan back on every refresh
  // (support inbox 8211).
  TrackStoredJwt();
  // the plan moves only before the first fetch, or for another network
  const bool planChanged = SyncPlan();
  // a refresh signs the jwt without GuestMode; the server's guest still holds
  jwtGuest_ = byJwt->GuestMode;
  const bool guest = IsGuestNetwork(jwtGuest_, serverGuest_);
  const bool guestChanged = snapshot_.guest != guest;
  snapshot_.guest = guest;
  if (!planChanged) {
    if (guestChanged) Publish();
    return;
  }
  // a lapse back to free resumes the background poll; Pro stops it (Apply parity)
  if (!snapshot_.isPro) EnsureBackgroundPolling();
  Publish();
}

void SubscriptionBalanceStore::TrackStoredJwt() {
  if (const std::string byJwt = sdk_.StoredClaimsJwt(); !byJwt.empty()) {
    proTracker_.setJwt(byJwt);
  }
}

bool SubscriptionBalanceStore::SyncPlan() {
  const bool lastReadFailed = proTracker_.getLastReadFailed();
  const planview::PlanView planView =
      planview::PlanViewFor(proTracker_.getShownPlan(), lastReadFailed);
  const bool isPro = proTracker_.getIsPro();
  // the figures' failure too: a Pro claim's plan stays Pro through a failed
  // first read, and only the figures show it
  const bool changed = snapshot_.planView != planView || snapshot_.isPro != isPro ||
                       snapshot_.lastReadFailed != lastReadFailed;
  snapshot_.planView = planView;
  snapshot_.isPro = isPro;
  snapshot_.lastReadFailed = lastReadFailed;
  return changed;
}

void SubscriptionBalanceStore::Fetch() {
  // IsLoggedIn(), not apiReady(): apiReady is api_.has_value(), set at SDK INIT
  // rather than at login. subscriptionBalance is authenticated, and this call
  // site has a BACKGROUND POLLER behind it - so unguarded it was a repeating
  // unauthenticated request, not a one-off.
  if (!sdk_.IsLoggedIn()) return;
  // one read in flight: its answer, or its deadline, serves a caller meanwhile
  const uint64_t read = readGate_.Begin();
  if (read == 0) return;
  // the plan cards' trial, until the server has stated it this session
  FetchStripeTrial();
  // 20 s and then a verdict. An answer that never comes back (a callback the
  // sdk dropped, a TryEnqueue that did not queue) fails the read at its
  // deadline, and the next poll or Try again starts another
  readDeadlineRead_ = read;
  if (readDeadlineTimer_) {
    readDeadlineTimer_.Stop();
    readDeadlineTimer_.Start();
  }
  const uint32_t generation = generation_;
  auto queue = queue_;
  // the storefront variant of the balance call: the same balance plus the
  // price tier, the welcome offer and the experiment assignments. There is no
  // storefront on the desktop, so the server resolves the tier from billing
  // or the request's country (an estimate until the card's country is known).
  sdk_.api().subscriptionBalanceForStorefront(
      "", [this, queue, generation, read](std::optional<urnet::SubscriptionBalanceResult> result,
                                          std::optional<std::string> err) {
        // sdk callback thread: only marshal (the store lives for the process,
        // owned by AppController)
        queue.TryEnqueue([this, generation, read, result = std::move(result),
                          err = std::move(err)] {
          if (generation != generation_) return;  // logout superseded this fetch
          const bool ok = !err && result;
          if (err) LogWarn("balance: fetch failed: {}", *err);
          const BalanceReadGate::Answer answer = readGate_.Answered(read, ok);
          // the deadline is the read in flight's: it stops once that one answered
          if (!readGate_.InFlight() && readDeadlineTimer_) readDeadlineTimer_.Stop();
          // a failure its deadline reported already, or a balance older than
          // the one shown
          if (answer == BalanceReadGate::Answer::Drop) return;
          if (!ok) {
            NoteReadFailed();
            Settle();
            return;
          }
          Apply(*result);
          Settle();
        });
      });
}

void SubscriptionBalanceStore::ExpireRead(uint64_t read) {
  if (!readGate_.Expire(read)) return;
  LogWarn("balance: fetch failed: no answer after {}s", kBalanceReadDeadlineMillis / 1000);
  NoteReadFailed();
  Settle();
}

void SubscriptionBalanceStore::NoteReadFailed() {
  // keep the last snapshot; the poll retries. Before the server's first
  // answer the plan turns Failed, with Try again, never Free, and the figures
  // turn Failed with it (a Pro claim's plan stays Pro: the figures alone)
  proTracker_.balanceFailed();
  if (SyncPlan()) Publish();
}

void SubscriptionBalanceStore::FetchStripeTrial() {
  if (trialRead_ || trialLoading_ || !sdk_.IsLoggedIn()) return;
  trialLoading_ = true;
  const uint64_t read = ++trialSerial_;
  const uint32_t generation = generation_;
  auto queue = queue_;
  // no storefront on the desktop: Stripe prices from the server's own reading
  sdk_.api().stripePrices(
      "", [this, queue, generation, read](std::optional<urnet::StripePricesResult> result,
                                          std::optional<std::string> err) {
        // sdk callback thread: only marshal
        queue.TryEnqueue([this, generation, read, result = std::move(result), err = std::move(err)]() mutable {
          // a logout superseded this read, or a payment came after it
          if (generation != generation_ || read != trialSerial_) return;
          trialLoading_ = false;
          if (err || !result) {
            if (err) LogWarn("balance: stripe prices failed: {}", *err);
            return;  // asked again with the next fetch
          }
          trialRead_ = true;
          // the sdk's reading: 0 (no trial words) for refused prices or none
          snapshot_.tier.yearlyTrialDays = urnet::stripeYearlyTrialDays(result);
          snapshot_.tier.trialNoteKey = urnet::stripeTrialNoteKey(result);
          stripePrices_ = std::move(result);
          Publish();
        });
      });
}

void SubscriptionBalanceStore::ReadTrialAgainAfterAPayment(std::optional<std::string> const& paidTimeEnd) {
  const std::string end = paidTimeEnd.value_or(std::string());
  // the first balance is as old as the first prices
  const bool changed = paidTimeEnd_ && *paidTimeEnd_ != end;
  paidTimeEnd_ = end;
  if (changed) ReadTrialAgain();
}

void SubscriptionBalanceStore::ReadTrialAgain() {
  ++trialSerial_;  // an answer from before is dropped
  trialLoading_ = false;
  trialRead_ = false;
  FetchStripeTrial();
}

void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {
  snapshot_.availableByteCount = result.balance_byte_count;
  snapshot_.pendingByteCount = result.open_transfer_byte_count;
  // the sdk's rule: never below 0 (the three counts are sampled on their own,
  // and the raw difference showed "-N B" on Account)
  snapshot_.usedByteCount = urnet::usedBalanceByteCount(result);
  snapshot_.startBalanceByteCount = result.start_balance_byte_count;
  snapshot_.loaded = true;
  snapshot_.fetchedAtMillis = NowMillis();
  // no login method on the network (a legacy guest), read live by the server:
  // right even after a refresh cleared the jwt claim
  serverGuest_ = result.guest.value_or(false);
  snapshot_.guest = IsGuestNetwork(jwtGuest_, serverGuest_);
  // only a server that takes a guest's payment says so
  snapshot_.guestCanPay = result.guest_can_pay.value_or(false);
  ReadTrialAgainAfterAPayment(result.paid_time_end);
  if (result.price_tier) {
    snapshot_.tier.name =
        result.price_tier->name.empty() ? kPriceTierStandard : result.price_tier->name;
    if (0 < result.price_tier->yearly_usd) snapshot_.tier.yearly = result.price_tier->yearly_usd;
    if (0 < result.price_tier->monthly_usd) snapshot_.tier.monthly = result.price_tier->monthly_usd;
    if (!result.price_tier->currency.empty()) snapshot_.tier.currency = result.price_tier->currency;
  }
  if (result.onboarding_offer) {
    ApplyOffer(*result.onboarding_offer);
    // issued, in whatever state: never issued again (DataPlanAlerts.h)
    snapshot_.offerIssued = true;
  } else {
    snapshot_.offer.active = false;
  }
  // the coins on sale and the crypto term, read through the one adapter that
  // names the sdk's crypto fields (CryptoPaySdk.h)
  snapshot_.cryptoAssets = cryptopay::AssetsFromSdk(result);
  snapshot_.cryptoUnavailableAssets = cryptopay::UnavailableAssetsFromSdk(result);
  snapshot_.cryptoTerm = cryptopay::TermFromSdk(result);
  // Every balance read goes to the subscription state tracker, which decides
  // the payment failed notice and the free trial and reads the details when
  // they are due. Its state reaches the snapshot through its listener
  // (ApplySubscriptionState), never from the balance here.
  if (subscriptionState_) subscriptionState_.updateBalance(result);
  snapshot_.offerVariant.clear();
  snapshot_.offerExperimentId.clear();
  snapshot_.cardFormVariant.clear();
  if (result.experiments) {
    for (auto const& a : *result.experiments) {
      if (a.surface == "offer.in_app") {
        snapshot_.offerVariant = a.variant;
        snapshot_.offerExperimentId = a.experiment_id;
      } else if (a.surface == kCardFormExperimentSurface) {
        snapshot_.cardFormVariant = a.variant;
      }
    }
  }
  // The in-app re-engagement reads every plan response too (ReengageInApp.h):
  // the reminder test's arm and the dated "what changed" items. The sdk writes
  // only what changed, so a poll costs a file read: off this thread, in the
  // order the responses came (SdkHost::PostFileWork).
  if (std::shared_ptr<ReengageInApp> reengage = sdk_.Reengage()) {
    sdk_.PostFileWork("the re-engagement plan", [reengage = std::move(reengage), result] {
      reengage->SetPlan(result);
    });
  }

  // The server is the source of truth for Pro, and current_subscription is
  // set exactly when the network is Pro. The jwt's Pro claim is baked in when
  // the token is issued, so it goes stale on BOTH an upgrade and a lapse. The
  // sdk's decision (urnet::SubscriptionProTracker) keeps Pro the server's from
  // here on and asks for one refresh per stored jwt: the refresh renews the
  // client token and leaves the stored jwt as it was, so asking on every poll
  // refreshed on every poll (support inbox 8211). A stored jwt renewed since
  // (it renews on its own schedule) is read again here.
  const bool serverIsPro = result.current_subscription.has_value();
  TrackStoredJwt();
  const bool refreshJwt = proTracker_.balanceLoaded(serverIsPro);
  // the plan is the server's answer now: Pro or Free
  SyncPlan();
  if (refreshJwt) sdk_.RefreshJwt();
  // a Pro plan's windows, for the Pro ending notice (DataPlanAlerts.h): read
  // once a session and again after 12 hours, Pro only
  if (planalerts::DetailsDue(snapshot_.isPro, GuestSignsInFirst(snapshot_.guest, snapshot_.guestCanPay),
                             detailsReadAtMillis_, NowMillis())) {
    FetchSubscriptionDetails();
  }
  // A gift year is the plan's store only while no other store is active: a
  // subscriber who pays and redeems a gift keeps that store's controls
  // (ManageSubscription.h PlanStoreFamily).
  std::vector<std::string> activeFamilies;
  if (result.subscriptions) {
    for (auto const& subscription : *result.subscriptions) {
      activeFamilies.push_back(urnet::classifySubscriptionStore(subscription.store));
    }
  }
  snapshot_.subscriptionStoreFamily = PlanStoreFamily(
      result.current_subscription ? urnet::classifySubscriptionStore(result.current_subscription->store)
                                  : std::string(),
      activeFamilies);

  // little data left: the sdk says when, once per threshold per balance
  // period, and remembers it in the LocalState. It only informs; nothing
  // disconnects. And the warning that showed is over once new data arrived.
  // The sdk decides under the LocalState's auth lock, which a write of the
  // stored sign-in holds through its sync to disk, so the decision is made off
  // this thread (SdkHost::DecideLowDataWarning) and lands here after this
  // balance's publish below; a sign-out or a new session since drops it, as
  // it drops a fetch.
  const uint32_t generation = generation_;
  auto queue = queue_;
  sdk_.DecideLowDataWarning(
      result, [this, queue, generation](std::optional<urnet::LowDataWarning> lowDataWarning,
                                        bool lowDataWarningEnded) {
        // the decider's thread: only marshal (the store lives for the process,
        // owned by AppController)
        queue.TryEnqueue([this, generation, lowDataWarning, lowDataWarningEnded] {
          if (generation != generation_) return;
          if (lowDataWarning) {
            if (onLowDataWarning_) onLowDataWarning_(*lowDataWarning);
          } else if (lowDataWarningEnded && onLowDataWarningEnded_) {
            onLowDataWarningEnded_();
          }
        });
      });

  // an account that already was Pro still waits for its card payment's credit
  const bool awaitsCredit =
      gate_.Confirming() && confirmingCard_ && cardRefusals_.AwaitsCredit();
  if (IsSupporterWithBalance() && !awaitsCredit) {
    // nothing left to poll for
    StopConfirmation(/*timedOut=*/false);
    StopBackground();
  } else if (!gate_.Confirming()) {
    EnsureBackgroundPolling();
  }
  Publish();
}

void SubscriptionBalanceStore::EnsureBackgroundPolling() {
  if (!backgroundTimer_ || !started_ || !visible_ || gate_.Confirming() ||
      IsSupporterWithBalance()) {
    return;
  }
  if (!backgroundTimer_.IsRunning()) backgroundTimer_.Start();
}

void SubscriptionBalanceStore::StopBackground() {
  if (backgroundTimer_) backgroundTimer_.Stop();
}

void SubscriptionBalanceStore::StopConfirmation(bool timedOut) {
  if (confirmTimer_) confirmTimer_.Stop();
  gate_.Stop();
  if (timedOut) timedOut_ = true;
}

// ---- the subscription state (SubscriptionState.h) ------------------------------

void SubscriptionBalanceStore::StartSubscriptionState() {
  StopSubscriptionState();
  if (!sdk_.apiReady()) return;
  const uint32_t generation = generation_;
  auto queue = queue_;
  subscriptionState_ = urnet::newSubscriptionStateTracker(sdk_.api(), substate::kCryptoPaySupported);
  subscriptionStateSub_ = subscriptionState_.addSubscriptionStateListener([this, queue, generation] {
    // any thread, an updateBalance on this one included: only marshal (the
    // store lives for the process, owned by AppController)
    queue.TryEnqueue([this, generation] {
      if (generation != generation_) return;  // a sign-out or a new session superseded it
      ApplySubscriptionState();
    });
  });
}

void SubscriptionBalanceStore::StopSubscriptionState() {
  // the listener goes first; then the tracker starts no read and drops an
  // answer in flight
  subscriptionStateSub_ = urnet::Sub{};
  if (subscriptionState_) subscriptionState_.close();
  subscriptionState_ = urnet::SubscriptionStateTracker{};
}

void SubscriptionBalanceStore::ApplySubscriptionState() {
  if (!subscriptionState_) return;
  substate::SubscriptionStateView state;
  try {
    state = substate::StateFromSdk(subscriptionState_.getState());
  } catch (std::exception const& e) {
    LogWarn("balance: the subscription state did not read: {}", e.what());
    return;
  }
  snapshot_.subscriptionState = state;
  Publish();
  if (onSubscriptionState_) onSubscriptionState_();
}

void SubscriptionBalanceStore::RefreshSubscriptionState() {
  if (subscriptionState_) subscriptionState_.refresh();
}

void SubscriptionBalanceStore::CloseOtherPlanNotice() {
  // the listener brings the state without it (ApplySubscriptionState)
  if (subscriptionState_) subscriptionState_.closeOtherPlanNotice();
}

std::string SubscriptionBalanceStore::PlanNote(bool yearly, bool card) const {
  if (!subscriptionState_) return std::string();
  try {
    return subscriptionState_.getPlanNote(yearly, card);
  } catch (std::exception const& e) {
    LogWarn("balance: the plan's line did not read: {}", e.what());
    return std::string();
  }
}

std::string SubscriptionBalanceStore::SkipTrialButtonFor(bool yearly, bool card) const {
  return urnet::stripeSkipTrialButton(stripePrices_, PlanName(yearly), card);
}

bool SubscriptionBalanceStore::AsksBeforeSignOut() const {
  if (!subscriptionState_) return false;
  try {
    return subscriptionState_.asksBeforeSignOut();
  } catch (std::exception const& e) {
    LogWarn("balance: the question before a sign-out did not read: {}", e.what());
    return false;
  }
}

void SubscriptionBalanceStore::PutOffGuestSignIn() {
  // the listener brings the state without the request (ApplySubscriptionState)
  if (subscriptionState_) subscriptionState_.putOffGuestSignIn();
}

std::string SubscriptionBalanceStore::GuestSignInCodeUserAuth(
    std::optional<urnet::NetworkUser> const& user) const {
  if (!subscriptionState_ || !user) return std::string();
  try {
    return subscriptionState_.getGuestSignInCodeUserAuth(user);
  } catch (std::exception const& e) {
    LogWarn("balance: the sign-in still to be verified did not read: {}", e.what());
    return std::string();
  }
}

std::optional<substate::BuyProView> SubscriptionBalanceStore::ReadBuyPro() const {
  if (!subscriptionState_) return std::nullopt;
  try {
    return substate::BuyProFromSdk(subscriptionState_.getBuyProOffer(proTracker_.getShownPlan()));
  } catch (std::exception const& e) {
    LogWarn("balance: the button that sells Pro did not read: {}", e.what());
    return std::nullopt;
  }
}

std::optional<SubscriptionBalanceStore::TrialReminderPlans> SubscriptionBalanceStore::TrialReminderPlan(
    bool enabled, std::string const& scheduledReminderId) const {
  if (!subscriptionState_) return std::nullopt;
  try {
    // one plan, read once: the view the app decides with, and the same plan as
    // the family's local notifications
    const auto plan = subscriptionState_.trialReminderPlan(enabled, scheduledReminderId);
    const std::optional<substate::ReminderPlanView> view = substate::ReminderPlanFromSdk(plan);
    if (!view) return std::nullopt;
    return TrialReminderPlans{.plan = *view, .notifications = substate::ReminderNotificationsFromSdk(plan)};
  } catch (std::exception const& e) {
    LogWarn("balance: the trial reminder plan did not read: {}", e.what());
    return std::nullopt;
  }
}

// ---- referrals (the king-frog gold celebrations) ----------------------------
//
// The sdk's ReferralCodeViewController decides the referral program: the poll,
// the load state (a failed poll keeps what is shown; only a failure with
// nothing shown is failed), the terms with their display defaults, the counts
// derived from them and the referral network. The store keeps its snapshot
// and words nothing.

void SubscriptionBalanceStore::StartReferral() {
  StopReferral();
  // IsLoggedIn(), not apiReady() alone: apiReady is set at SDK init, not at
  // sign-in, and the controller's poll reads authenticated endpoints
  if (!sdk_.apiReady() || !sdk_.IsLoggedIn()) return;
  const uint32_t generation = generation_;
  auto queue = queue_;
  try {
    referralVc_ = sdk_.api().openReferralCodeViewController();
    referralSub_ = referralVc_.addSnapshotListener(
        [this, queue, generation](std::optional<urnet::ReferralSnapshot> snapshot) {
          // an sdk thread: only marshal (the store lives for the process,
          // owned by AppController)
          if (!snapshot) return;
          queue.TryEnqueue([this, generation, snapshot = std::move(*snapshot)] {
            if (generation != generation_) return;  // a sign-out or a new session superseded it
            ApplyReferral(snapshot);
          });
        });
    // the state now: the listener hears only the changes after it was added
    referral_ = referralVc_.getSnapshot();
    if (visible_) referralVc_.start();
  } catch (std::exception const& e) {
    LogError("referral: the referral controller did not open: {}", e.what());
    StopReferral();
  }
}

void SubscriptionBalanceStore::StopReferral() {
  // the listener goes first; then the controller stops its poll, and an
  // answer still out changes nothing
  referralSub_ = urnet::Sub{};
  if (referralVc_) {
    try {
      referralVc_.close();
    } catch (std::exception const& e) {
      LogWarn("referral: closing the referral controller failed: {}", e.what());
    }
  }
  referralVc_ = urnet::ReferralCodeViewController{};
  referral_.reset();
}

void SubscriptionBalanceStore::ApplyReferral(urnet::ReferralSnapshot const& snapshot) {
  referral_ = snapshot;
  // a read landed: its count against this network's celebration baseline
  if (snapshot.load_state == urnet::ReferralLoadLoaded) {
    MaybeCelebrateReferrals(snapshot.referral_code, snapshot.total_referrals);
  }
  // the referral card, the rows and the update sheet follow the store
  Publish();
}

void SubscriptionBalanceStore::RetryReferral() {
  if (referralVc_) referralVc_.retry();
}

void SubscriptionBalanceStore::RefreshReferralNetwork() {
  if (referralVc_) referralVc_.refreshReferralNetwork();
}

bool SubscriptionBalanceStore::UpdateReferralNetwork(std::string const& code,
                                                     ReferralNetworkUpdateHandler done) {
  if (!referralVc_) return false;
  return referralVc_.updateReferralNetwork(code, ReferralOutcomeCallback(std::move(done)));
}

bool SubscriptionBalanceStore::UnlinkReferralNetwork(ReferralNetworkUpdateHandler done) {
  if (!referralVc_) return false;
  return referralVc_.unlinkReferralNetwork(ReferralOutcomeCallback(std::move(done)));
}

urnet::ReferralNetworkUpdateCallback SubscriptionBalanceStore::ReferralOutcomeCallback(
    ReferralNetworkUpdateHandler done) {
  const uint32_t generation = generation_;
  auto queue = queue_;
  return [this, queue, generation, done = std::move(done)](std::string outcome) {
    // an sdk thread, once: only marshal
    queue.TryEnqueue([this, generation, done, outcome = std::move(outcome)] {
      if (generation != generation_) return;  // a sign-out superseded the change
      if (done) done(outcome);
    });
  };
}

// The celebration baseline is the count the last celebration (or the first
// observation) left behind, persisted per network in the app prefs so an
// increment observed on this machine celebrates exactly once. The prefs are a
// file: read and written off this thread, in the order the counts came
// (SdkHost::PostFileWork), and a celebration comes back to this thread unless a
// sign-out or a new session came first, as a fetch's answer does.
void SubscriptionBalanceStore::MaybeCelebrateReferrals(std::string const& code,
                                                       int64_t count) {
  auto jwt = sdk_.ParsedJwt();
  if (!jwt || !jwt->NetworkId) return;
  const std::string key = "referral_celebrated_count_" + *jwt->NetworkId;
  const uint32_t generation = generation_;
  auto queue = queue_;

  sdk_.PostFileWork("the referral celebration", [this, queue, generation, key, count] {
    nlohmann::json prefs = LoadAppPrefs();
    if (!prefs.contains(key)) {
      // first observation for this network on this machine: baseline only --
      // pre-existing referrals are old news, not a surprise
      SaveAppPref(key.c_str(), count);
      return;
    }

    const int64_t previous = prefs.value(key, int64_t{0});
    if (count > previous) {
      ReferralCelebration celebration{count - previous, previous == 0};
      SaveAppPref(key.c_str(), count);
      // the file worker's thread: only marshal (the store lives for the
      // process, owned by AppController)
      queue.TryEnqueue([this, generation, celebration] {
        if (generation != generation_) return;
        if (onReferralCelebration_) onReferralCelebration_(celebration);
      });
    } else if (count < previous) {
      // referrals can be unlinked; re-baseline quietly
      SaveAppPref(key.c_str(), count);
    }
  });
}

void SubscriptionBalanceStore::ApplyOffer(urnet::OnboardingOffer const& offer) {
  // this offer's numbers alone: none of an earlier answer's, and no default
  // (OfferView has none); a regular price the server left out is the tier's
  OfferView view;
  view.active = offer.state == "active";
  view.percentOff = offer.percent_off;
  view.monthsFree = offer.months_free;
  view.regularYear = 0 < offer.regular_year_usd ? offer.regular_year_usd : snapshot_.tier.yearly;
  view.firstYear = 0 < offer.first_year_usd ? offer.first_year_usd
                                            : OfferFirstYear(view.regularYear, view.percentOff);
  view.currency = offer.currency.empty() ? snapshot_.tier.currency : offer.currency;
  view.expiresAt = offer.expires_at;
  snapshot_.offer = std::move(view);
}

void SubscriptionBalanceStore::SetOffer(urnet::OnboardingOffer const& offer) {
  ApplyOffer(offer);
  snapshot_.offerIssued = true;
  Publish();
}

void SubscriptionBalanceStore::FetchSubscriptionDetails() {
  if (detailsLoading_ || !sdk_.IsLoggedIn()) return;
  detailsLoading_ = true;
  const uint32_t generation = generation_;
  auto queue = queue_;
  sdk_.api().subscriptionDetails(
      [this, queue, generation](std::optional<urnet::SubscriptionDetailsResult> result,
                                std::optional<std::string> err) {
        // sdk callback thread: only marshal (the store lives for the process,
        // owned by AppController)
        queue.TryEnqueue([this, generation, result = std::move(result), err = std::move(err)] {
          if (generation != generation_) return;  // a sign-out superseded this read
          detailsLoading_ = false;
          if (err || !result) {
            // the last windows stand; the next balance asks again
            if (err) LogWarn("balance: subscription details failed: {}", *err);
            return;
          }
          detailsReadAtMillis_ = NowMillis();
          std::vector<planalerts::ProWindow> windows;
          const urnet::SubscriptionDetailList details = result->subscriptions.value_or(urnet::SubscriptionDetailList{});
          for (urnet::SubscriptionDetail const& detail : details) {
            windows.push_back(planalerts::ProWindow{.store = detail.store,
                                                    .endUnix = cryptopay::ParseRfc3339(detail.end_time),
                                                    .autoRenew = detail.auto_renew,
                                                    .autoRenewKnown = detail.auto_renew_known,
                                                    .cancelAtPeriodEnd = detail.cancel_at_period_end,
                                                    .cadence = detail.cadence,
                                                    .inTrial = detail.trial.has_value()});
          }
          const bool changed = !snapshot_.proWindowsRead || windows != snapshot_.proWindows;
          snapshot_.proWindows = std::move(windows);
          snapshot_.proWindowsRead = true;
          if (changed) Publish();
        });
      });
}

std::wstring DataLowBodyText(BalanceSnapshot const& snapshot) {
  // the amount as the usage bar and the data sheet print it, and the refresh
  // as the out-of-data banner says it
  return Format("data_low_body", Widen(FormatByteCountCompact(snapshot.availableByteCount)),
                FreeRefreshCountdownText());
}

std::wstring DataLowNotificationBodyText(BalanceSnapshot const& snapshot) {
  // the same amount and refresh, with no Pro line: Get Pro is the notice's,
  // which the click opens
  return Format("data_low_notification_body", Widen(FormatByteCountCompact(snapshot.availableByteCount)),
                FreeRefreshCountdownText());
}

std::wstring ProEndingTitleText(int64_t endUnix) {
  std::wstring date;
  try {
    // the medium date style on every app (P16), "Dec 29, 2026" in English:
    // the abbreviated month, the day and the year, in the user's language's
    // order, with no time
    winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(L"month.abbreviated day year");
    date = std::wstring{
        formatter.Format(winrt::clock::from_sys(std::chrono::sys_seconds{std::chrono::seconds{endUnix}}))};
  } catch (...) {
    // the formatter needs the user's culture: an ISO date otherwise
    const std::chrono::year_month_day day{
        std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds{std::chrono::seconds{endUnix}})};
    date = std::format(L"{:04}-{:02}-{:02}", static_cast<int>(day.year()), static_cast<unsigned>(day.month()),
                       static_cast<unsigned>(day.day()));
  }
  return Format("pro_ending_title", date);
}

namespace {

// The crypto term's grace end, only where it can stand alone: an older one
// beside a subscription that renews is not the end of Pro. A coin's year ends
// with its grace, as its window does (DataPlanAlerts.h), never its paid year.
std::optional<int64_t> CryptoGraceEndFor(BalanceSnapshot const& snapshot) {
  if (!planalerts::CryptoTermStandsAlone(snapshot.proWindowsRead,
                                         snapshot.subscriptionStoreFamily == cryptopay::kStoreFamilyCrypto)) {
    return std::nullopt;
  }
  return cryptopay::ParseRfc3339(snapshot.cryptoTerm.graceEndTime);
}

// The windows read so far: none until a details read answers.
std::vector<planalerts::ProWindow> const& ProWindowsFor(BalanceSnapshot const& snapshot) {
  static const std::vector<planalerts::ProWindow> kNone;
  return snapshot.proWindowsRead ? snapshot.proWindows : kNone;
}

}  // namespace

std::optional<int64_t> ProEndingEnd(BalanceSnapshot const& snapshot, int64_t nowUnix) {
  return planalerts::NonRenewingProEnd(ProWindowsFor(snapshot), CryptoGraceEndFor(snapshot), nowUnix);
}

bool ProEndingIsCoinYear(BalanceSnapshot const& snapshot, int64_t nowUnix) {
  const std::optional<int64_t> cryptoGraceEnd = CryptoGraceEndFor(snapshot);
  const std::vector<planalerts::ProWindow>& windows = ProWindowsFor(snapshot);
  return planalerts::ProEndIsCoinYear(windows, cryptoGraceEnd,
                                      planalerts::NonRenewingProEnd(windows, cryptoGraceEnd, nowUnix));
}

bool ProEndingDueAt(BalanceSnapshot const& snapshot, int64_t nowUnix) {
  // a coin's year is never asked to renew before its paid term ends (P8): the
  // term the balance carries, and with none, no crypto prompt
  return planalerts::ProEndingDue(snapshot.isPro, GuestSignsInFirst(snapshot.guest, snapshot.guestCanPay),
                                  ProEndingEnd(snapshot, nowUnix),
                                  ProEndingIsCoinYear(snapshot, nowUnix),
                                  cryptopay::ParseRfc3339(snapshot.cryptoTerm.termEndTime), nowUnix);
}

bool ProEndingNotifiesFor(BalanceSnapshot const& snapshot, int64_t nowUnix) {
  return planalerts::ProEndNotifies(ProWindowsFor(snapshot), ProEndingEnd(snapshot, nowUnix));
}

void SubscriptionBalanceStore::Publish() {
  // Pro, by this purchase or any other: a refused card payment is never shown
  // to it, now or after a lapse. One that already was Pro as it paid keeps its
  // refusal until the next attempt.
  if (snapshot_.isPro && !cardRefusals_.AwaitsCredit()) cardRefusals_.Clear();
  // the button follows the plan, the balance and the details: whichever changed
  snapshot_.buyPro = ReadBuyPro();
  if (onChange_) onChange_(snapshot_, CurrentPoll());
}

}  // namespace urnw
