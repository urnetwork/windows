// The subscription notices beside the plan (owner, 2026-11-30: "Card check +
// Radar" and "Emails + in-app status + reminder"), as this app shows them:
//
//   - the payment failed notice, while a store retries a payment that did not
//     go through (a free trial's first charge or a renewal), with Retry
//     payment, Update payment method and Pay with crypto
//   - the other-plan notice (owner, 2026-12-22), after a crypto payment was
//     credited beside another plan: we turned that plan's renewal off, and the
//     user can close the notice, or it still renews, with Cancel the other
//     plan; and the same after a card payment
//   - the plan card's button that sells Pro, and the request to a guest that
//     has paid to add a sign-in (owner, 2026-12-22)
//   - the free trial's status line: when it ends, and what the store charges
//     then, or that it won't renew
//   - the trial reminder, a notification 2 days before the trial ends, behind
//     Settings' "Trial reminder" switch, on by default
//
// Every rule is the sdk's (urnet::SubscriptionStateTracker, sdk
// subscription_state.go): when each shows, the store key it reads, and when
// the reminder fires. The balance store keeps the session's tracker and feeds
// it every balance (SubscriptionBalance.h). SubscriptionStateSdk.h is the one
// place that reads the tracker's structs into the views below, and
// SubscriptionStateText.h fills the keys' {date} and {price} in the reader's
// locale. The notice and the line show on the Account plan pane, the app's one
// plan area (SettingsPage::BuildSubscriptionSection): Home shows no plan.
//
// The reminder is one family of the app's local notifications (the sdk's
// LocalNotificationPlan). Windows delivers no notification later for this
// app: it is unpackaged (the MSI and the portable build), its Start menu
// shortcut does not carry its AppUserModelId, and its notifications are the
// tray's (TrayIcon::ShowBalloon), which Windows shows as toasts only once they
// are posted. So there is no ScheduledToastNotification here: the sdk's plan
// for the reminder (TrialReminderNotificationPlan) is kept pending by the
// app's one timer, the one that keeps the connection reminders
// (ReengageReminders.h), under the family's own key, and handed back when its
// moment comes; the app then reads the balance and posts the reminder while
// the plan still keeps it (AppController). That timer keeps nothing across
// runs, so what outlives a run is the id of a reminder that showed, which the
// sdk then never schedules again (TrialReminderKept): at the next run a
// reminder that never showed is planned again, at its moment, or soon after
// the start while the sdk's catch-up allows (12 hours or more left). The
// limitations: nothing shows while the app is not running, and the tracker
// learns of a trial only from the balances the app reads (the window on
// screen, a connect, a reminder's moment), so a trial started elsewhere while
// the app sits hidden in the tray is scheduled when the window next shows.
//
// WinRT/SDK-free so tools/subscription-state-tests.cpp runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::substate {

// This app sells the Pro year in crypto in every build (the upgrade sheet's
// coins, crypto-pay CONTRACT §6), so the notice may offer it: the tracker's
// cryptoPaySupported.
inline constexpr bool kCryptoPaySupported = true;

// ---- the store keys the sdk hands out --------------------------------------
// Named here so the catalog test sees each one looked up. SubscriptionStateSdk.h
// holds each to the sdk's constant.

// The notice: a free trial's first charge failed, or a renewal did
// (urnet::PaymentFailedMessage*).
inline constexpr std::string_view kPaymentFailedMessageFirstCharge = "payment_failed_trial_notice";
inline constexpr std::string_view kPaymentFailedMessageRenewal = "payment_past_due_notice";
// Its actions (urnet::PaymentFailedAction*).
inline constexpr std::string_view kPaymentFailedActionRetry = "payment_failed_retry";
inline constexpr std::string_view kPaymentFailedActionUpdatePayment = "payment_past_due_update_payment";
inline constexpr std::string_view kPaymentFailedActionPayWithCrypto = "payment_failed_pay_with_crypto";
// The other-plan notice: we turned the other plan's renewal off, or it still
// renews, a whole sentence per store (urnet::OtherPlanMessage*); and its action
// (urnet::OtherPlanActionCancel).
inline constexpr std::string_view kOtherPlanRenewalOff = "other_plan_renewal_off";
inline constexpr std::string_view kOtherPlanRenewsApple = "other_plan_renews_apple";
inline constexpr std::string_view kOtherPlanRenewsGoogle = "other_plan_renews_google";
inline constexpr std::string_view kOtherPlanRenewsCard = "other_plan_renews_card";
inline constexpr std::string_view kOtherPlanRenewsGamma = "other_plan_renews_gamma";
// ...and the same after a card payment (urnet::OtherPlanCardMessage*)
inline constexpr std::string_view kOtherPlanCardRenewalOff = "other_plan_card_renewal_off";
inline constexpr std::string_view kOtherPlanCardRenewsApple = "other_plan_card_renews_apple";
inline constexpr std::string_view kOtherPlanCardRenewsGoogle = "other_plan_card_renews_google";
inline constexpr std::string_view kOtherPlanCardRenewsGamma = "other_plan_card_renews_gamma";
inline constexpr std::string_view kOtherPlanActionCancel = "other_plan_cancel";
// The Account plan card's button that sells Pro (urnet::BuyProKind*,
// BuyProLabel*, BuyProNote*).
inline constexpr std::string_view kBuyProKindGetPro = "get_pro";
inline constexpr std::string_view kBuyProKindAddYear = "add_year";
inline constexpr std::string_view kBuyProKindChangeToYearly = "change_to_yearly";
inline constexpr std::string_view kBuyProLabelGetPro = "get_pro";
inline constexpr std::string_view kBuyProLabelRenew = "crypto_term_renew";
inline constexpr std::string_view kBuyProLabelAddYear = "buy_pro_add_year";
inline constexpr std::string_view kBuyProLabelChangeToYearly = "buy_pro_change_to_yearly";
inline constexpr std::string_view kBuyProNoteNewYear = "buy_pro_new_year_note";
inline constexpr std::string_view kBuyProNoteDifference = "buy_pro_difference_note";
// under the button that buys a month by card (urnet::BuyProPlanNoteFor)
inline constexpr std::string_view kBuyProNoteNewPlan = "buy_pro_new_plan_note";
// A guest that has paid is asked to add a sign-in: when (urnet::
// GuestSignInAfterPayment), and the request's words (urnet::GuestSignInTitle,
// also its button, GuestSignInBody, GuestSignInPutOff).
inline constexpr std::string_view kGuestSignInAfterPayment = "after_payment";
inline constexpr std::string_view kGuestSignInTitle = "add_a_sign_in_method";
inline constexpr std::string_view kGuestSignInBody = "guest_paid_add_sign_in_body";
inline constexpr std::string_view kGuestSignInPutOff = "not_now";
// The question before that guest signs out (urnet::GuestSignOut*), whose first
// button is kGuestSignInTitle.
inline constexpr std::string_view kGuestSignOutTitle = "guest_paid_sign_out_title";
inline constexpr std::string_view kGuestSignOutBody = "guest_paid_sign_out_body";
inline constexpr std::string_view kGuestSignOutAnyway = "guest_paid_sign_out_anyway";
// The status line, with {date} and, for the two "then" keys, {price}
// (urnet::TrialStatusMessage*).
inline constexpr std::string_view kTrialStatusThenYearly = "trial_status_then_yearly";
inline constexpr std::string_view kTrialStatusThenMonthly = "trial_status_then_monthly";
inline constexpr std::string_view kTrialStatusRenews = "trial_status_renews";
inline constexpr std::string_view kTrialStatusNoRenew = "trial_status_no_renew";
// The reminder's title, with {date}, and its body, with {price} for the
// yearly and monthly ones (urnet::TrialReminderTitle, urnet::TrialReminderBody*).
inline constexpr std::string_view kTrialReminderTitle = "trial_reminder_title";
inline constexpr std::string_view kTrialReminderBodyYearly = "trial_reminder_body_yearly";
inline constexpr std::string_view kTrialReminderBodyMonthly = "trial_reminder_body_monthly";
inline constexpr std::string_view kTrialReminderBody = "trial_reminder_body";

// What the reminder plan asks (urnet::TrialReminderAction*).
inline constexpr std::string_view kReminderActionNone = "none";
inline constexpr std::string_view kReminderActionSchedule = "schedule";
inline constexpr std::string_view kReminderActionCancel = "cancel";

// ---- the views ----------------------------------------------------------------

// The payment failed notice (urnet::PaymentFailedNotice), as the plan pane
// shows it.
struct PaymentFailedView {
  // the notice's store key: kPaymentFailedMessageFirstCharge or
  // kPaymentFailedMessageRenewal
  std::string messageKey;
  // Retry payment opens it in the browser: the failing invoice's Stripe-hosted
  // page (https only, the sdk's check). "" when none is on file.
  std::string retryUrl;
  // Pay with crypto shows: this app sells crypto and the balance lists a coin
  bool cryptoOffered = false;

  bool operator==(const PaymentFailedView&) const = default;
};

// The other-plan notice (urnet::OtherPlanNotice), as the plan pane shows it.
struct OtherPlanView {
  // the notice's store key (kOtherPlanRenewalOff, kOtherPlanRenews*)
  std::string messageKey;
  // we turned the other plan's renewal off: the notice can be closed, and has
  // no action
  bool renewalOff = false;
  // Cancel the other plan opens it in the browser: the page where the plan is
  // canceled (https only, the sdk's check). "" for no action.
  std::string cancelUrl;
  // that page is ur.io's Manage Subscription, which opens signed in
  bool cancelOnUrIo = false;

  bool operator==(const OtherPlanView&) const = default;
};

// The button that sells Pro on the Account plan card (urnet::BuyProOffer;
// owner, 2026-12-22: a user is never kept from paying). The sdk decides all of
// it: whether there is a button, its words, the line under it and what it
// opens. Someone without Pro, or whose plan is not known yet, gets Get Pro;
// someone with Pro can buy one more year, or change a monthly plan to yearly.
// Every member has a default, so an initializer that names only some of them
// builds without a warning on gcc as it does on clang.
struct BuyProView {
  // what it opens (kBuyProKind*)
  std::string kind{};
  // the button's words (kBuyProLabel*)
  std::string labelKey{};
  // the line under it (kBuyProNote*), "" for none
  std::string noteKey{};
  // only a coin can pay for it: it opens the plans with a coin chosen
  bool cryptoOnly = false;

  bool operator==(const BuyProView&) const = default;
};

// What a click on the button opens.
enum class BuyProAction { None, Plans, Crypto, ChangeToYearly };

inline BuyProAction BuyProActionFor(const std::optional<BuyProView>& buyPro) {
  if (!buyPro) return BuyProAction::None;
  if (buyPro->kind == kBuyProKindChangeToYearly) return BuyProAction::ChangeToYearly;
  return buyPro->cryptoOnly ? BuyProAction::Crypto : BuyProAction::Plans;
}

// The quiet button beside the plan is for someone with Pro alone: Get Pro is
// the card's own command below. `signsInFirst`: a guest whose payment the
// server refuses (GuestConversion.h GuestSignsInFirst) has no button that
// sells.
inline bool ShowsBuyMorePro(const std::optional<BuyProView>& buyPro, bool pro, bool signsInFirst) {
  return pro && !signsInFirst && buyPro.has_value() && !buyPro->labelKey.empty();
}

// The free trial's status (urnet::TrialStatus), as the line and the reminder
// read it.
struct TrialStatusView {
  // when the free period ends, unix milliseconds
  int64_t endTimeMillis = 0;
  // what the store charges then: priceAmountMicros (39.99 is 39990000) of
  // priceCurrency (ISO 4217)
  bool hasPrice = false;
  int64_t priceAmountMicros = 0;
  std::string priceCurrency;
  // the line's store key (kTrialStatus*)
  std::string messageKey;

  bool operator==(const TrialStatusView&) const = default;
};

// What the plan pane shows beside the plan (urnet::SubscriptionState). Each
// part is nullopt while it has nothing to show.
struct SubscriptionStateView {
  std::optional<PaymentFailedView> paymentFailed;
  // never for the store of paymentFailed, and nullopt once the user closed it
  std::optional<OtherPlanView> otherPlan;
  std::optional<TrialStatusView> trial;
  // a guest that has paid is asked to add a sign-in now: right after the
  // payment and at every start, until one is added or it is put off
  // (urnet::SubscriptionStateTracker::putOffGuestSignIn)
  bool asksGuestSignIn = false;
  // the tracker knows the trial: the balance is read, and it shows no plan or
  // the details are read too. While it does not, trial is nullopt for want of
  // the details, and the reminder plan leaves the reminder as it is.
  bool trialKnown = false;

  bool operator==(const SubscriptionStateView&) const = default;
};

// The reminder the sdk's plan schedules (urnet::TrialReminder).
struct ReminderView {
  // the notification's id; a new id is a new reminder
  std::string id;
  // when it shows, unix milliseconds
  int64_t fireTimeMillis = 0;
  // the trial, for the title's {date} and the body's {price}
  TrialStatusView trial;
  // the store keys: the title (kTrialReminderTitle) and the body
  // (kTrialReminderBody*)
  std::string titleKey;
  std::string bodyKey;

  bool operator==(const ReminderView&) const = default;
};

// What the app does with its reminder now (urnet::TrialReminderPlan).
struct ReminderPlanView {
  // kReminderAction*; anything else is read as none
  std::string action;
  // the reminder to schedule, set for kReminderActionSchedule
  std::optional<ReminderView> reminder;
  // the reminder to cancel first, "" for none
  std::string cancelId;

  bool operator==(const ReminderPlanView&) const = default;
};

// ---- the payment failed notice's actions -------------------------------------

enum class PaymentFailedAction { Retry, UpdatePayment, PayWithCrypto };

// The notice's actions, the primary first: Retry payment while the failing
// invoice's page is on file, else Update payment method; then Update payment
// method beside Retry, and Pay with crypto while the sdk offers it.
inline std::vector<PaymentFailedAction> PaymentFailedActionsFor(const PaymentFailedView& notice) {
  std::vector<PaymentFailedAction> actions;
  if (!notice.retryUrl.empty()) actions.push_back(PaymentFailedAction::Retry);
  actions.push_back(PaymentFailedAction::UpdatePayment);
  if (notice.cryptoOffered) actions.push_back(PaymentFailedAction::PayWithCrypto);
  return actions;
}

// ---- the trial reminder in the app's one timer ------------------------------------

// What the app keeps for the trial reminder (AppController).
struct TrialReminderKept {
  // the sdk's scheduledReminderId: the reminder scheduled last, pending in the
  // timer or shown; "" for none
  std::string scheduledId;
  // that reminder while it is pending: its trial and keys, for its words when
  // it posts. nullopt once it showed, and for an id kept from an earlier run
  std::optional<ReminderView> pending{};
  // its moment came (the timer handed it back): it posts once the plan keeps
  // it for a trial the tracker knows
  bool due = false;

  bool operator==(const TrialReminderKept&) const = default;
};

// The kept reminder after the sdk's plan: schedule keeps the plan's reminder
// and its id, replacing the one the plan cancels; cancel keeps none; none, or
// an action this app does not know, keeps it as it is, unless the plan cancels
// the kept one.
inline TrialReminderKept KeptAfterPlan(const TrialReminderKept& kept, const ReminderPlanView& plan) {
  if (plan.action == kReminderActionSchedule && plan.reminder && !plan.reminder->id.empty()) {
    return TrialReminderKept{.scheduledId = plan.reminder->id, .pending = plan.reminder};
  }
  if (plan.action == kReminderActionCancel) return TrialReminderKept{};
  if (!plan.cancelId.empty() && plan.cancelId == kept.scheduledId) return TrialReminderKept{};
  return kept;
}

// The kept reminder when the timer hands it back at its moment: due. Nothing
// pending (canceled since, or shown) changes nothing.
inline TrialReminderKept KeptAtMoment(TrialReminderKept kept) {
  if (kept.pending) kept.due = true;
  return kept;
}

// Whether the reminder posts now: its moment came, and the plan keeps it
// (none) for a trial the tracker knows (`trialKnown`). A plan that cancels or
// replaces it never posts it late: the trial ended, renews no more, or
// changed. While the trial is not known the plan's none only leaves the
// reminder as it is, and says nothing of whether the trial still holds (one
// refunded since), so a due reminder waits for the details.
inline bool ReminderPostsNow(const TrialReminderKept& kept, const ReminderPlanView& plan, bool trialKnown) {
  if (!trialKnown || plan.action != kReminderActionNone) return false;
  return kept.due && kept.pending && !kept.scheduledId.empty() && kept.pending->id == kept.scheduledId;
}

// The kept reminder after it posted: shown, so it never shows again. Its id
// stays.
inline TrialReminderKept KeptAfterShown(const TrialReminderKept& kept) {
  return TrialReminderKept{.scheduledId = kept.scheduledId, .pending = std::nullopt};
}

// The id that outlives the run (app_prefs.json): a shown reminder's, which the
// sdk then never schedules again. A pending one's does not, since the timer
// keeps nothing across runs: the next run's plan schedules it again.
inline std::string KeptIdAcrossRuns(const TrialReminderKept& kept) {
  return kept.pending ? std::string() : kept.scheduledId;
}

}  // namespace urnw::substate
