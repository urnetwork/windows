// The sdk's side of the subscription notices (SubscriptionState.h). This is
// the one place that names the tracker's structs (urnet::SubscriptionState,
// PaymentFailedNotice, OtherPlanNotice, TrialStatus, TrialReminderPlan,
// TrialReminder) and their
// fields, and it holds the store keys and actions SubscriptionState.h names to
// the sdk's constants. Everything else in the app reads the views, so a change
// in the generated wrapper is a change here alone.
//
// The notice's UpdatePaymentUrl is not read: Update payment method opens ur.io's
// Manage subscription signed in with a one-time code, from
// pastdue::kManageSubscriptionUrl alone (PaymentPastDue.h), as it always has.
//
// Header-only and WinRT-free. It needs the generated urnetwork_sdk.hpp (and
// nlohmann/json), so tools/subscription-state-tests.cpp builds it against a
// header that has the tracker (URNETWORK_SDK_INCLUDE, the vendored
// app/third_party/urnetwork-sdk/<arch>, or the sdk checkout beside this
// repository). Nothing here calls the C ABI, so the spec links without the sdk
// library.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include <urnetwork_sdk.hpp>

#include "SubscriptionState.h"

namespace urnw::substate {

// the keys and actions SubscriptionState.h names are the sdk's
static_assert(std::string_view(urnet::PaymentFailedMessageFirstCharge) == kPaymentFailedMessageFirstCharge);
static_assert(std::string_view(urnet::PaymentFailedMessageRenewal) == kPaymentFailedMessageRenewal);
static_assert(std::string_view(urnet::PaymentFailedActionRetry) == kPaymentFailedActionRetry);
static_assert(std::string_view(urnet::PaymentFailedActionUpdatePayment) == kPaymentFailedActionUpdatePayment);
static_assert(std::string_view(urnet::PaymentFailedActionPayWithCrypto) == kPaymentFailedActionPayWithCrypto);
static_assert(std::string_view(urnet::OtherPlanMessageRenewalOff) == kOtherPlanRenewalOff);
static_assert(std::string_view(urnet::OtherPlanMessageRenewsApple) == kOtherPlanRenewsApple);
static_assert(std::string_view(urnet::OtherPlanMessageRenewsGoogle) == kOtherPlanRenewsGoogle);
static_assert(std::string_view(urnet::OtherPlanMessageRenewsCard) == kOtherPlanRenewsCard);
static_assert(std::string_view(urnet::OtherPlanMessageRenewsGamma) == kOtherPlanRenewsGamma);
static_assert(std::string_view(urnet::OtherPlanActionCancel) == kOtherPlanActionCancel);
static_assert(std::string_view(urnet::TrialStatusMessageThenYearly) == kTrialStatusThenYearly);
static_assert(std::string_view(urnet::TrialStatusMessageThenMonthly) == kTrialStatusThenMonthly);
static_assert(std::string_view(urnet::TrialStatusMessageRenews) == kTrialStatusRenews);
static_assert(std::string_view(urnet::TrialStatusMessageNoRenew) == kTrialStatusNoRenew);
static_assert(std::string_view(urnet::TrialReminderTitle) == kTrialReminderTitle);
static_assert(std::string_view(urnet::TrialReminderBodyYearly) == kTrialReminderBodyYearly);
static_assert(std::string_view(urnet::TrialReminderBodyMonthly) == kTrialReminderBodyMonthly);
static_assert(std::string_view(urnet::TrialReminderBody) == kTrialReminderBody);
static_assert(std::string_view(urnet::TrialReminderActionNone) == kReminderActionNone);
static_assert(std::string_view(urnet::TrialReminderActionSchedule) == kReminderActionSchedule);
static_assert(std::string_view(urnet::TrialReminderActionCancel) == kReminderActionCancel);

inline PaymentFailedView PaymentFailedFromSdk(const urnet::PaymentFailedNotice& notice) {
  return PaymentFailedView{
      .messageKey = notice.MessageKey,
      .retryUrl = notice.RetryUrl,
      .cryptoOffered = notice.CryptoOffered,
  };
}

inline OtherPlanView OtherPlanFromSdk(const urnet::OtherPlanNotice& notice) {
  return OtherPlanView{
      .messageKey = notice.MessageKey,
      .renewalOff = notice.RenewalOff,
      .cancelUrl = notice.CancelUrl,
      .cancelOnUrIo = notice.CancelOnUrIo,
  };
}

inline TrialStatusView TrialFromSdk(const urnet::TrialStatus& trial) {
  return TrialStatusView{
      .endTimeMillis = trial.EndTimeMillis,
      .hasPrice = trial.HasPrice,
      .priceAmountMicros = trial.PriceAmountMicros,
      .priceCurrency = trial.PriceCurrency,
      .messageKey = trial.MessageKey,
  };
}

// The tracker's state (SubscriptionStateTracker::getState), nothing to show
// without one.
inline SubscriptionStateView StateFromSdk(const std::optional<urnet::SubscriptionState>& state) {
  SubscriptionStateView view;
  if (!state) return view;
  if (state->PaymentFailed) view.paymentFailed = PaymentFailedFromSdk(*state->PaymentFailed);
  if (state->OtherPlan) view.otherPlan = OtherPlanFromSdk(*state->OtherPlan);
  if (state->Trial) view.trial = TrialFromSdk(*state->Trial);
  view.trialKnown = state->TrialKnown;
  return view;
}

// The tracker's plan for the reminder (SubscriptionStateTracker::
// trialReminderPlan), nullopt without one. A schedule whose reminder came
// without its trial keeps the trial empty: its text then has no date or price.
inline std::optional<ReminderPlanView> ReminderPlanFromSdk(const std::optional<urnet::TrialReminderPlan>& plan) {
  if (!plan) return std::nullopt;
  ReminderPlanView view;
  view.action = plan->Action;
  view.cancelId = plan->CancelId;
  if (plan->Reminder) {
    ReminderView reminder;
    reminder.id = plan->Reminder->Id;
    reminder.fireTimeMillis = plan->Reminder->FireTimeMillis;
    if (plan->Reminder->Trial) reminder.trial = TrialFromSdk(*plan->Reminder->Trial);
    reminder.titleKey = plan->Reminder->TitleKey;
    reminder.bodyKey = plan->Reminder->BodyKey;
    view.reminder = reminder;
  }
  return view;
}

// The same plan as the trial family's local notifications (the sdk's
// TrialReminderNotificationPlan, one key and kind of its own), which the app's
// one timer keeps beside the connection reminders (ReengageReminders::ApplyPlan);
// nullopt for none.
inline std::optional<urnet::LocalNotificationPlan> ReminderNotificationsFromSdk(
    const std::optional<urnet::TrialReminderPlan>& plan) {
  return urnet::trialReminderNotificationPlan(plan);
}

}  // namespace urnw::substate
