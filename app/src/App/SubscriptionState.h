// The subscription notices beside the plan (owner, 2026-11-30: "Card check +
// Radar" and "Emails + in-app status + reminder"), as this app shows them:
//
//   - the payment failed notice, while a store retries a payment that did not
//     go through (a free trial's first charge or a renewal), with Retry
//     payment, Update payment method and Pay with crypto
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
// The reminder is the app's own. Windows delivers no notification later for
// this app: it is unpackaged (the MSI and the portable build), its Start menu
// shortcut does not carry its AppUserModelId, and its notifications are the
// tray's (TrayIcon::ShowBalloon), which Windows shows as toasts only once they
// are posted. So there is no ScheduledToastNotification here. The app keeps
// the pending reminder in app_prefs.json (ReminderRecord) and posts it from a
// timer while it runs (AppController). The limitations: a reminder whose
// moment passes while the app is not running shows when the app next runs and
// the tracker knows the trial, and only if the sdk's plan still keeps it; it
// never shows if the app is not started again before the trial ends. And the
// tracker learns of a trial only from the balances the app reads (the window
// on screen, a connect, a reminder's moment), so a trial started elsewhere
// while the app sits hidden in the tray is scheduled when the window next
// shows.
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
  std::optional<TrialStatusView> trial;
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

// ---- the trial reminder's own scheduler ----------------------------------------

// The scheduler's tunables. A new instance on every call of
// DefaultReminderSchedulerSettings.
struct ReminderSchedulerSettings {
  // How long the timer waits at most before it reads the clock again,
  // milliseconds: 1 hour. A timer does not count the time the machine sleeps,
  // so a reminder whose moment passed during a sleep shows within the hour
  // after the wake instead of its whole wait later. Non-positive waits for the
  // moment in one timer.
  int64_t recheckMillis = 60 * 60 * 1000;
};

inline ReminderSchedulerSettings DefaultReminderSchedulerSettings() { return ReminderSchedulerSettings{}; }

// The reminder this app scheduled, as a system scheduler would keep it: its
// text is made when it is scheduled.
struct PendingReminder {
  // the sdk's TrialReminder.Id
  std::string id;
  // when it shows, unix milliseconds
  int64_t fireTimeMillis = 0;
  // its title and body in the reader's language, UTF-8
  std::string title;
  std::string body;
  // it was posted, so it never shows again
  bool shown = false;

  bool operator==(const PendingReminder&) const = default;
};

// What the app keeps for the reminder across launches (app_prefs.json).
struct ReminderRecord {
  // the sdk's scheduledReminderId: the id of the reminder scheduled last, ""
  // for none. A reminder that showed keeps its id, so the sdk's plan never
  // schedules it twice.
  std::string scheduledId;
  // the reminder scheduled last, waiting for its moment or shown
  std::optional<PendingReminder> pending;

  bool operator==(const ReminderRecord&) const = default;
};

// The record after the sdk's plan: schedule keeps `scheduled` (the plan's
// reminder with its text) and its id, replacing the one the plan cancels;
// cancel keeps none; none, or an action this app does not know, keeps the
// record as it is.
inline ReminderRecord RecordAfterPlan(const ReminderRecord& record, const ReminderPlanView& plan,
                                      const std::optional<PendingReminder>& scheduled) {
  if (plan.action == kReminderActionSchedule && scheduled && !scheduled->id.empty()) {
    return ReminderRecord{.scheduledId = scheduled->id, .pending = scheduled};
  }
  if (plan.action == kReminderActionCancel) return ReminderRecord{};
  return record;
}

// Whether the plan drops the pending reminder, which then never shows: the
// one it cancels, or any for cancel and schedule.
inline bool PlanDropsPending(const ReminderRecord& record, const ReminderPlanView& plan) {
  if (!record.pending) return false;
  if (!plan.cancelId.empty() && plan.cancelId == record.pending->id) return true;
  return plan.action == kReminderActionCancel || plan.action == kReminderActionSchedule;
}

// Whether the pending reminder waits to show: the one scheduled last, and not
// shown yet.
inline bool ReminderWaiting(const ReminderRecord& record) {
  return record.pending && !record.pending->id.empty() && record.pending->id == record.scheduledId &&
         !record.pending->shown;
}

// Whether it shows now, by the sdk's plan at nowMillis: waiting, its moment
// has come, and the plan keeps it (none) for a trial the tracker knows
// (`trialKnown`). A plan that cancels or replaces it never shows it late: the
// trial ended, renews no more, or changed. While the trial is not known the
// plan's none only leaves the reminder as it is, and says nothing of whether
// the trial still holds (one refunded while the app was not running), so a
// late reminder waits for the details.
inline bool ReminderShowsNow(const ReminderRecord& record, const ReminderPlanView& plan, bool trialKnown,
                             int64_t nowMillis) {
  if (!trialKnown || plan.action != kReminderActionNone) return false;
  return ReminderWaiting(record) && record.pending->fireTimeMillis <= nowMillis;
}

// How long the timer waits before it looks again, milliseconds: until the
// moment, but at most settings.recheckMillis; 0 when the moment has come.
inline int64_t ReminderWaitMillis(int64_t fireTimeMillis, int64_t nowMillis,
                                  const ReminderSchedulerSettings& settings) {
  const int64_t left = fireTimeMillis - nowMillis;
  if (left <= 0) return 0;
  if (0 < settings.recheckMillis && settings.recheckMillis < left) return settings.recheckMillis;
  return left;
}

// The record after its reminder was posted: shown, so it never shows again.
inline ReminderRecord RecordAfterShown(ReminderRecord record) {
  if (record.pending) record.pending->shown = true;
  return record;
}

}  // namespace urnw::substate
