// Subscription balance store: the app-side port of macOS
// SubscriptionBalanceViewModel. Fetches Api::subscriptionBalance into a
// snapshot (used / pending / available / start bytes + the Pro plan state),
// keeps it fresh with a 30-second background poll while the window is visible,
// and offers a 5-second confirmation poll with a 2-minute active-polling
// budget for after a checkout or a code redeem, so the plan flips as soon as
// the server's payment webhook lands. The confirmation poll and its budget run
// only while the window is visible AND focused (ConfirmationPollGate): a hosted
// checkout leaves the window visible behind the browser, so the clock must
// also stop on focus loss while the user is off paying.
//
// It also makes the card payment report and keeps the newest attempt's refusal
// past the upgrade sheet (CardPaymentReport.h), so a refusal that lands after
// the buyer closed the sheet shows the next time Get Pro opens.
//
// And it keeps the session's subscription state (SubscriptionState.h): the
// sdk's urnet::SubscriptionStateTracker, made at Start with the session's Api,
// fed every balance a fetch reads, and closed at Stop. Its state rides the
// snapshot (BalanceSnapshot::subscriptionState): the payment failed notice and
// the free trial's line. Each change fires the subscription state handler,
// which applies the trial reminder's plan (AppController).
//
// Pro is the sdk's decision (urnet::SubscriptionProTracker): readable OFFLINE
// from the stored jwt's claim, which seeds the snapshot at login, and the
// server's answer from the first fetch on. When the two disagree (an upgrade
// and a lapse both go stale in the token) the jwt is refreshed once per
// stored jwt: the refresh renews the client token, not the stored network
// jwt, so taking Pro from the unchanged claim on the refresh flipped the plan
// back on every background poll and asked for a refresh on every one
// (support inbox 8211).
//
// The plan shown (snapshot.planView) is the same decision. Before the server
// answers, a claim of Free is not shown as Free, since the claim stays Free
// after a purchase until the network jwt renews: the plan reads Loading, or
// Failed once a fetch failed, and offers no upgrade (support inbox 4074).
//
// One fetch is in flight at a time, with a 20 s deadline (BalanceReadGate.h):
// a fetch with no answer by then counts as failed, so the plan and the figures
// show the failure with Try again and the next fetch may start. A lost answer
// used to keep every later fetch out for the session, and the figures on
// "0 B" (monitor alert 213).
//
// Threading: all public methods run on the UI thread; SDK callbacks marshal
// back through the DispatcherQueue. The change handler fires on the UI thread.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "BalanceReadGate.h"
#include "CardPaymentReport.h"
#include "ConfirmationPollGate.h"
#include "CryptoPayPresentation.h"
#include "DataPlanAlerts.h"
#include "PlanView.h"
#include "PricePresentation.h"
#include "SdkHost.h"
#include "SubscriptionState.h"

namespace urnw {

// One reading of the network's balance + plan.
struct BalanceSnapshot {
  int64_t usedByteCount = 0;
  int64_t pendingByteCount = 0;
  int64_t availableByteCount = 0;
  int64_t startBalanceByteCount = 0;  // the "daily data balance" row
  bool isPro = false;
  // What the plan card shows (PlanView.h), from the sdk's decision: Pro or
  // Free as the server answered (Pro also by the stored jwt's claim before it
  // does), else Loading or Failed, never Free. isPro is its being Pro.
  planview::PlanView planView = planview::PlanView::Loading;
  // The sdk's getLastReadFailed: a fetch failed, or ran past its deadline, and
  // none has loaded since. With `loaded` it decides the figures' state
  // (planview::FigureFor): a Pro claim's plan reads Pro, and only the figures
  // show its failed first read.
  bool lastReadFailed = false;
  // the current subscription's store family (urnet::classifySubscriptionStore:
  // "stripe", "apple", "google", "crypto" for a year paid once in a coin,
  // "gift" for a gift code's year of Pro, "other"), "" without a subscription.
  // A gift gives way to another store that is still active (PlanStoreFamily).
  std::string subscriptionStoreFamily;
  bool guest = false;
  // the server takes a guest's payment (guest_can_pay), so a guest pays first
  // (GuestConversion.h GuestSignsInFirst); false from an older server
  bool guestCanPay = false;
  // The plan card's button that sells Pro (SubscriptionState.h), the sdk's for
  // the plan above; nullopt for none. Read again at every publish.
  std::optional<substate::BuyProView> buyPro;
  bool loaded = false;  // at least one successful fetch this session
  int64_t fetchedAtMillis = 0;  // steady clock, the last successful fetch
  // The plan response's price tier (standard/regional, from the storefront
  // country the server resolved), the network's welcome offer and the
  // in-app offer experiment's assignment (mmm/onboarding/PLAN.md). Defaults
  // until fetched. The tier's yearly trial is the Stripe prices' instead
  // (FetchStripeTrial): 0 until they answer.
  PriceTierView tier;
  OfferView offer;
  // The welcome offer was issued to the network: the plan response carried it,
  // in any state, or an issue answered with it (SetOffer). The out-of-data
  // upsell issues it only when it never was (DataPlanAlerts.h).
  bool offerIssued = false;
  // this session asked to issue it from out_of_data (NoteOfferIssueTried),
  // answered or not: it is not asked again
  bool offerIssueTried = false;
  std::string offerVariant;       // offer.in_app variant ("" when unassigned)
  std::string offerExperimentId;
  // The desktop card form test's arm (CheckoutSessionMode.h
  // kCardFormExperimentSurface), "" when unassigned: which card form a card
  // purchase opens first (CardFormFirstFor).
  std::string cardFormVariant;
  // The coins the server sells now (crypto-pay CONTRACT §2.2 crypto_assets),
  // what the payment-method rows offer (cryptopay::PaymentTabsFor). Empty
  // from an older server and with every coin switched off, which keeps every
  // billing surface exactly as it was.
  urnet::CryptoPaymentAssetList cryptoAssets;
  // The coins that are on but cannot be quoted now
  // (crypto_unavailable_assets), which the rows show greyed, "Temporarily
  // unavailable", beside the others instead of leaving out. Empty from a
  // server before 2026-11-10.
  urnet::CryptoPaymentAssetList cryptoUnavailableAssets;
  // The network's latest one-time crypto credit still in its grace
  // (crypto_term): the renewal notice's dates. Empty when there is none.
  cryptopay::CryptoTermView cryptoTerm;
  // A Pro plan's windows as GET /subscription/details reads them (their ends
  // and whether their stores renew them), and whether a read answered this
  // session: with the crypto term, the facts of the Pro ending notice
  // (DataPlanAlerts.h, ProEndingEnd). Read for a Pro plan only.
  std::vector<planalerts::ProWindow> proWindows;
  bool proWindowsRead = false;
  // The sdk's subscription state (SubscriptionState.h): the payment failed
  // notice while a store retries a payment, and the free trial's status. Not
  // the raw balance: the tracker decides both, from every balance and the
  // details it reads. Nothing until it has.
  substate::SubscriptionStateView subscriptionState;
};

// When this plan's Pro ends without renewing (planalerts::NonRenewingProEnd),
// unix seconds: from the details' windows current at `nowUnix`, and the crypto
// term's grace end when it can stand alone. nullopt when any current window
// renews (P21), or with nothing known.
std::optional<int64_t> ProEndingEnd(BalanceSnapshot const& snapshot, int64_t nowUnix);

// That end is a coin's year's (planalerts::ProEndIsCoinYear): never asked to
// renew before its paid term ends (planalerts::ProEndingDue, P8).
bool ProEndingIsCoinYear(BalanceSnapshot const& snapshot, int64_t nowUnix);

// Pro ending is due now (planalerts::ProEndingDue): from 14 days before that
// end, on a Pro plan, and for a coin's year not before the paid term the
// balance's crypto_term names has ended (none read: never).
bool ProEndingDueAt(BalanceSnapshot const& snapshot, int64_t nowUnix);

// That end may post the tray's notification (planalerts::ProEndNotifies, P7):
// a gift, a manual grant or a store's window ends then, never a coin's year
// or x402 alone.
bool ProEndingNotifiesFor(BalanceSnapshot const& snapshot, int64_t nowUnix);

// The words of the data and plan alerts (DataPlanAlerts.h): the low data
// body, with the free data left and when it refreshes (the notice's, with its
// Get Pro line, and the tray notification's own, with no Pro line: owner
// decision 12, 2026-12-16), and the Pro ending title, with its end's date in
// the user's locale and time zone, the notices' and the tray's alike.
std::wstring DataLowBodyText(BalanceSnapshot const& snapshot);
std::wstring DataLowNotificationBodyText(BalanceSnapshot const& snapshot);
std::wstring ProEndingTitleText(int64_t endUnix);

// Confirmation-poll state, for the upgrade flow UI.
struct BalancePollState {
  bool confirming = false;  // the 5s post-checkout poll is running
  // The confirmation poll gave up without the server confirming Pro (a lost or
  // slow payment webhook). The purchase is still likely to land: the background
  // poll and the next launch pick it up. The UI must say so instead of spinning.
  bool timedOut = false;
  // The newest purchase attempt's refused card payment (CardPaymentReport.h),
  // kept past the upgrade sheet: an open sheet shows it at once, and the next
  // Get Pro shows it on its products with Try again. Never for an account that
  // became Pro since.
  std::optional<CardRefusal> cardRefusal;
  // The newest purchase attempt's payment arrived (CardRefusalKeeper
  // Confirmed): Pro, and for an account that already was Pro the payment's own
  // credit.
  bool confirmed = false;
};

// A batch of newly observed referrals for the local network. `isFirst` marks
// the crowning: the count went from zero to earned, which gets the full-screen
// celebration; later batches get the gold toast.
struct ReferralCelebration {
  int64_t joined = 0;
  bool isFirst = false;
};

class SubscriptionBalanceStore {
 public:
  using ChangeHandler =
      std::function<void(BalanceSnapshot const&, BalancePollState const&)>;
  using ReferralCelebrationHandler = std::function<void(ReferralCelebration const&)>;
  using LowDataWarningHandler = std::function<void(urnet::LowDataWarning const&)>;
  using LowDataWarningEndedHandler = std::function<void()>;

  explicit SubscriptionBalanceStore(SdkHost& sdk) : sdk_(sdk) {}
  ~SubscriptionBalanceStore();

  // Create the timers on the UI thread's queue. Call once, before Start().
  void Initialize(winrt::Microsoft::UI::Dispatching::DispatcherQueue queue);

  void SetChangeHandler(ChangeHandler h) { onChange_ = std::move(h); }
  // A loaded balance the sdk says to warn about: little data is left (once per
  // threshold per balance period, SdkHost::LowDataWarningForBalance). Fires on
  // the UI thread, after the change handler of the same balance.
  void SetLowDataWarningHandler(LowDataWarningHandler h) { onLowDataWarning_ = std::move(h); }
  // A loaded balance with new data since the last warning showed: the warning
  // is over (SdkHost::LowDataWarningEndedForBalance). Fires on the UI thread
  // with each such balance, after the change handler of the same balance.
  void SetLowDataWarningEndedHandler(LowDataWarningEndedHandler h) {
    onLowDataWarningEnded_ = std::move(h);
  }
  // Stop/start every timer with window visibility (shown and not minimized).
  // A confirmation pauses with the window, and showing it again fires an
  // immediate poll with the banked budget. Re-showing also always fetches
  // once — even for a Pro network whose background poll is stopped — so a
  // plan bought or lapsed on the web lands on the next show.
  void SetVisible(bool visible);
  // Window activation. Only the confirmation poll follows focus (the
  // background poll and the presentation keep running while another app is
  // in front): its give-up budget only burns while the poll actually runs, so
  // time spent typing card details in the browser costs nothing, and
  // refocusing the window fires an immediate poll with the banked budget.
  void SetFocused(bool focused);

  // Login: seed Pro/guest offline from the stored jwt, fetch once, and begin
  // the 30s background poll. Once Pro with balance the periodic poll stops,
  // but every window (re)activation still fetches once (SetVisible), so the
  // stop is per focus interval, never for the whole session — a web-side
  // purchase, lapse, or cancellation shows on the next focus.
  void Start();
  // Logout: stop the timers and clear the snapshot.
  void Stop();
  // Fetch now (navigating to the account panel, window shown, redeem success).
  void Refresh();
  // Fetch now and call `settled` once the fetch has settled: succeeded,
  // failed, or not back within kFetchSettleTimeout. Waiters share one fetch.
  // (A start connect waits on the sdk's own read instead: its start gate,
  // SdkHost::AdmitStartConnect.)
  void FetchThen(std::function<void()> settled);
  // How long a FetchThen waiter waits for the fetch before it runs without it:
  // 5 s, a read that is slower than that is not coming soon.
  static constexpr std::chrono::milliseconds kFetchSettleTimeout{5'000};
  // steady clock, when a fetch last settled (0 = never this session)
  int64_t FetchSettledAtMillis() const { return fetchSettledAtMillis_; }

  // Hand the stored jwt to the Pro decision after a jwt refresh (the sdk's
  // jwt-refresh listener), so the claim tracking advances only when a new jwt
  // actually lands. Its claim counts only before the first fetch: once the
  // server answered, Pro stays the server's until the next fetch. Must be
  // called on the UI thread (AppController marshals it via OnUi).
  void OnJwtRefreshed();

  // After a checkout was handed to the browser: poll every 5 seconds until the
  // server confirms Pro, giving up after 2 minutes of ACTIVE polling. The
  // budget pauses with the poll (SetVisible, SetFocused), so a slow browser
  // checkout can never burn it down to a false TimedOut. `card`: for the newest
  // attempt's card payment, which an account that already was Pro waits for
  // until its credit, not until Pro.
  void StartConfirmationPolling(bool card = false);
  void ClearTimeout();

  // ---- the card payment report and its refusal (CardPaymentReport.h) --------
  // Made and kept here, not by the upgrade sheet: the sheet is built for each
  // opening, and the buyer can close it while the report is still asking (a
  // hosted checkout's report retries for about 21 minutes).
  //
  // A new purchase attempt: a checkout (the buy button, Try again, one an
  // onboarding page starts) or a coin's invoice. Any earlier attempt's refusal
  // goes. `yearly` is the attempt's plan. Returns its id. Publishes when a
  // refusal went. `card`: a checkout; a coin's invoice says itself that it is
  // paid.
  uint64_t BeginPurchaseAttempt(bool yearly, bool card);
  // A card attempt whose payment the server already took: the yes after a free
  // trial that didn't start (TrialQuestion.h). `storeId` is what its purchase
  // events end with (CardReportStoreId). The confirmation is the sheet's to start.
  uint64_t BeginPaidAttempt(bool yearly, std::string const& storeId);
  // Reports the card payment of `attempt` by its Stripe id
  // (Api::reportStripePurchase): the payment sheet's subscription, else the
  // checkout session. A credit reads the balance now (and drops a kept
  // refusal). A refusal is kept when it is the newest attempt's
  // (KeepCardRefusal).
  void ReportCardPayment(uint64_t attempt, std::string const& subscriptionId,
                         std::string const& sessionId);
  // A refusal of `attempt`, from its report or a checkout stage the sheet
  // asked. Kept only for the newest attempt, and not for an account that became
  // Pro since. Nothing of the attempt will land then: its confirmation ends,
  // without the timeout's give-up, the background poll takes over, and the
  // refusal is published (BalancePollState::cardRefusal) until Try again, a
  // credit, another plan or method, Pro or a sign-out.
  void KeepCardRefusal(uint64_t attempt, std::string const& code, PaymentRefusalText const& text);
  // The report's answer that refused `attempt`, while its refusal is kept: what
  // the sdk asks its question from (urnet::TrialQuestionViewController::open).
  std::optional<urnet::VerifyStorePurchaseResult> CardRefusalReport(uint64_t attempt) const {
    return attempt != 0 && attempt == cardRefusalReportAttempt_ && cardRefusals_.Has() ? cardRefusalReport_
                                                                                       : std::nullopt;
  }
  // Another plan or method was picked on the sheet: the kept refusal goes.
  // Publishes when there was one.
  void ClearCardRefusal();
  // The kept refusal's purchase.failed event was sent, by whichever sheet
  // showed it first.
  void MarkCardRefusalEventSent(uint64_t attempt);
  // The Stripe id `attempt`'s purchase events end with, from its card payment
  // report's answer (urnet::purchaseReportStoreId): the invoice the answer
  // names, which the server's ledgers key the credit on, else the id it was
  // reported by. "" until that report answers, and for any other attempt.
  std::string CardReportStoreId(uint64_t attempt) const {
    return attempt != 0 && attempt == cardReportAttempt_ ? cardReportStoreId_ : std::string();
  }

  BalanceSnapshot Current() const { return snapshot_; }
  BalancePollState CurrentPoll() const {
    return {gate_.Confirming(), timedOut_, cardRefusals_.Shown(snapshot_.isPro),
            cardRefusals_.Confirmed(snapshot_.isPro)};
  }
  // A freshly issued offer (POST /onboarding/offer/issue) lands here so every
  // plan surface prints it before the next poll. Publishes.
  void SetOffer(urnet::OnboardingOffer const& offer);
  // The out-of-data upsell asked to issue the welcome offer (DataPlanAlerts.h
  // OutOfDataRoute): once a session, answered or not.
  void NoteOfferIssueTried() { snapshot_.offerIssueTried = true; }

  // ---- the subscription state (SubscriptionState.h) ---------------------------
  // The tracker's state changed: fires on the UI thread, after the change
  // handler of the same state, while the session that made it lasts.
  void SetSubscriptionStateHandler(std::function<void()> h) { onSubscriptionState_ = std::move(h); }
  // The tracker's state as the snapshot has it: what the last change reported.
  substate::SubscriptionStateView CurrentSubscriptionState() const { return snapshot_.subscriptionState; }
  // The Account plan pane opened: the tracker reads the subscription details
  // again (urnet::SubscriptionStateTracker::refresh). Nothing signed out.
  void RefreshSubscriptionState();
  // The user closed the other-plan notice: the tracker leaves it out of the
  // state, now and after a restart (its closeOtherPlanNotice). Nothing signed
  // out, or while the other plan still renews.
  void CloseOtherPlanNotice();
  // The key of the line under the button that buys a plan, "" for none: it
  // starts when the time already paid for ends (urnet::BuyProPlanNoteFor).
  std::string PlanNote(bool yearly, bool card) const;
  // Whether a page has the button that pays the yearly plan at once, without
  // its trial, for the plan and method chosen on it (SkipTrialButton.h; the
  // sdk's urnet::StripeSkipTrialButton*, from the Stripe prices).
  std::string SkipTrialButtonFor(bool yearly, bool card) const;
  // A sign-out would lose what a guest paid for, so the app asks first (the
  // tracker's asksBeforeSignOut), also once the request below was put off.
  bool AsksBeforeSignOut() const;
  // A guest that has paid put off adding a sign-in: the tracker asks again at
  // the next start (its putOffGuestSignIn). Nothing signed out.
  void PutOffGuestSignIn();
  // The email or phone of `user` whose code completes the sign-in, "" for
  // none: added after the payment, its code never entered (the tracker's
  // getGuestSignInCodeUserAuth).
  std::string GuestSignInCodeUserAuth(std::optional<urnet::NetworkUser> const& user) const;
  // The tracker's plan for the trial reminder now (its trialReminderPlan):
  // `enabled` is Settings' switch, `scheduledReminderId` the id scheduled
  // last ("" for none). It leaves the reminder as it is (none) while the trial
  // is not known (BalanceSnapshot::subscriptionState.trialKnown). With it, the
  // same plan as the trial family's local notifications (the sdk's
  // TrialReminderNotificationPlan; nullopt for none), which the app's one
  // timer keeps (ReengageReminders::ApplyPlan). nullopt signed out.
  struct TrialReminderPlans {
    substate::ReminderPlanView plan;
    std::optional<urnet::LocalNotificationPlan> notifications;
  };
  std::optional<TrialReminderPlans> TrialReminderPlan(bool enabled, std::string const& scheduledReminderId) const;

  // ---- referrals (the king-frog gold celebrations) --------------------------
  // The referral program is the sdk's ReferralCodeViewController (owner
  // 2026-12-08: "Fix now, through the SDK"): one per sign-in, opened at Start
  // on the session's Api and closed at Stop. It opens on the Api, not the
  // device, because this app holds a DeviceRemote only while a session is
  // attached, and the figures must not wait for a Connect. Its poll runs while
  // the window is visible (SetVisible): a read now, then every 30 s. Unlike
  // the balance poll it never stops for Pro: referrals keep landing either
  // way. Every snapshot it reports is published.
  //
  // A loaded snapshot's count over the persisted per-network baseline fires
  // the celebration handler exactly once (the first observation only records
  // the baseline, so pre-existing referrals -- reinstall, second machine --
  // are old news, not a surprise).
  void SetReferralCelebrationHandler(ReferralCelebrationHandler h) {
    onReferralCelebration_ = std::move(h);
  }
  // The controller's snapshot as it last reported, nullopt signed out: the
  // code and its counts by their load state (urnet::ReferralLoad*), the
  // program's terms (pro.yml, with the sdk's display defaults while the
  // server reports none) and the referral network
  // (urnet::ReferralNetworkState*).
  std::optional<urnet::ReferralSnapshot> Referral() const { return referral_; }
  // Try again after a failed read: loading again until the read lands.
  void RetryReferral();
  // Looks the referral network up: as the Refer and earn page and the update
  // sheet open, and as their Try again.
  void RefreshReferralNetwork();
  // Links the referral network of the typed code, or unlinks the linked one.
  // False, and `done` is never called, when the controller refused (an
  // incomplete code, a link or unlink in flight, no linked network to unlink,
  // signed out). `done` gets the outcome (urnet::ReferralNetworkUpdateOutcome*)
  // on the UI thread unless a sign-out came first. After a link or an unlink
  // the sdk reads the referral network and the counts again itself.
  using ReferralNetworkUpdateHandler = std::function<void(std::string const& outcome)>;
  bool UpdateReferralNetwork(std::string const& code, ReferralNetworkUpdateHandler done);
  bool UnlinkReferralNetwork(ReferralNetworkUpdateHandler done);

 private:
  void Fetch();
  // Read `read`'s deadline passed: when it is still the read in flight it is
  // given up as failed (BalanceReadGate::Expire), as an error answer is.
  void ExpireRead(uint64_t read);
  // A fetch failed (an error, no result, or its deadline): the last snapshot
  // stays, and the sdk's decision turns the plan and the figures failed until
  // a balance loads.
  void NoteReadFailed();
  // The yearly plan's free trial from the server's Stripe prices
  // (Api::stripePrices, read by urnet::stripeYearlyTrialDays) into
  // snapshot_.tier.yearlyTrialDays: asked with each balance fetch until the
  // server answers once per session (a failed call is asked again), then
  // published, with the line about that trial (urnet::stripeTrialNoteKey,
  // snapshot_.tier.trialNoteKey) and the answer itself for SkipTrialButtonFor.
  // The app keeps no trial number of its own.
  void FetchStripeTrial();
  // Reads those prices again once the balance's paid_time_end changed: the
  // server gives a card year no trial while time already paid for runs, so a
  // payment changes its answer. The app never works the trial out itself.
  void ReadTrialAgainAfterAPayment(std::optional<std::string> const& paidTimeEnd);
  // Reads those prices again: a payment came in, or a card payment was refused,
  // after which the account may have had its one trial.
  void ReadTrialAgain();
  void MaybeCelebrateReferrals(std::string const& code, int64_t count);
  // the session's referral controller: made by Start with the session's Api
  // (a repeated Start makes a new one), closed by Stop
  void StartReferral();
  void StopReferral();
  // the controller's listener, on the UI thread: the snapshot kept, a loaded
  // count celebrated, then published
  void ApplyReferral(urnet::ReferralSnapshot const& snapshot);
  // the controller's outcome callback for `done`, marshalled to the UI thread
  // for this session only
  urnet::ReferralNetworkUpdateCallback ReferralOutcomeCallback(ReferralNetworkUpdateHandler done);
  void Apply(urnet::SubscriptionBalanceResult const& result);
  void ApplyOffer(urnet::OnboardingOffer const& offer);
  // GET /subscription/details for a Pro plan (planalerts::DetailsDue: once a
  // session, again after 12 hours): its windows into snapshot_.proWindows, then
  // published. A failed read keeps what the last one read; the next balance
  // asks again.
  void FetchSubscriptionDetails();
  // Pro with a positive balance: nothing left to poll for (macOS
  // isSupporterWithBalance).
  bool IsSupporterWithBalance() const {
    return snapshot_.isPro && snapshot_.availableByteCount > 0;
  }
  void EnsureBackgroundPolling();
  // The gate opened (or a confirmation started): arm the timer and poll now,
  // or give up when the banked budget is already spent.
  void ResumeConfirmationPolling();
  void StopBackground();
  void StopConfirmation(bool timedOut);
  // hands the stored jwt to proTracker_ (an empty read changes nothing)
  void TrackStoredJwt();
  // snapshot_.planView, snapshot_.isPro and snapshot_.lastReadFailed as
  // proTracker_ decides them now; whether any changed
  bool SyncPlan();
  // the tracker's button that sells Pro for the plan proTracker_ shows
  std::optional<substate::BuyProView> ReadBuyPro() const;
  void Publish();
  // a fetch settled: run the FetchThen waiters
  void Settle();
  // the session's tracker: made by Start with the session's Api (a repeated
  // Start makes a new one), closed by Stop
  void StartSubscriptionState();
  void StopSubscriptionState();
  // the tracker's listener, on the UI thread: its state into the snapshot
  void ApplySubscriptionState();

  SdkHost& sdk_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer backgroundTimer_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer confirmTimer_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer settleTimer_{nullptr};
  // the balance read in flight, its deadline's timer and the read it fails
  BalanceReadGate readGate_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer readDeadlineTimer_{nullptr};
  uint64_t readDeadlineRead_ = 0;
  std::vector<std::function<void()>> settleWaiters_;  // FetchThen
  int64_t fetchSettledAtMillis_ = 0;
  ChangeHandler onChange_;
  ReferralCelebrationHandler onReferralCelebration_;
  LowDataWarningHandler onLowDataWarning_;
  LowDataWarningEndedHandler onLowDataWarningEnded_;
  // the session's referral controller, its listener's subscription and its
  // last snapshot; none signed out
  urnet::ReferralCodeViewController referralVc_;
  urnet::Sub referralSub_;
  std::optional<urnet::ReferralSnapshot> referral_;
  BalanceSnapshot snapshot_;
  bool started_ = false;
  bool visible_ = false;
  // the sdk's Pro and jwt refresh decision (made in Initialize, driven from
  // the UI thread only); snapshot_.isPro is its GetIsPro
  // and snapshot_.planView its GetShownPlan (a failed fetch turns it Failed)
  urnet::SubscriptionProTracker proTracker_;
  // snapshot_.guest is IsGuestNetwork(jwtGuest_, serverGuest_): the jwt's
  // GuestMode claim (a refresh clears it) or the server's `guest` (no login
  // method, read live)
  bool jwtGuest_ = false;
  bool serverGuest_ = false;
  bool timedOut_ = false;
  bool confirmingCard_ = false;  // StartConfirmationPolling's card
  bool trialLoading_ = false;  // FetchStripeTrial in flight
  bool trialRead_ = false;     // the server answered this session's FetchStripeTrial
  std::optional<urnet::StripePricesResult> stripePrices_;  // its answer; nullopt before it
  uint64_t trialSerial_ = 0;  // moves on with each read, and past one a payment made old
  // the last balance's paid_time_end, "" for none; nullopt before this
  // session's first balance
  std::optional<std::string> paidTimeEnd_;
  bool detailsLoading_ = false;  // FetchSubscriptionDetails in flight
  // steady clock, when this session's details read last answered
  std::optional<int64_t> detailsReadAtMillis_;
  // whether a confirmation runs, and its give-up budget in ACTIVE polling time
  ConfirmationPollGate gate_{kConfirmationBudgetMillis};
  uint32_t generation_ = 0;      // drops fetch results from a superseded session
  // the purchase attempts, and the newest one's refused card payment
  CardRefusalKeeper cardRefusals_;
  // the attempt whose card payment report answered last, and the Stripe id
  // its purchase events end with (CardReportStoreId)
  uint64_t cardReportAttempt_ = 0;
  std::string cardReportStoreId_;
  // the attempt whose report was refused last, and that answer (CardRefusalReport)
  uint64_t cardRefusalReportAttempt_ = 0;
  std::optional<urnet::VerifyStorePurchaseResult> cardRefusalReport_;
  // the session's subscription state tracker and its listener's subscription
  // (urnet::Sub unsubscribes when it goes); none signed out
  urnet::SubscriptionStateTracker subscriptionState_;
  urnet::Sub subscriptionStateSub_;
  std::function<void()> onSubscriptionState_;
};

}  // namespace urnw
