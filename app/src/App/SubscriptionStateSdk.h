// The sdk's side of the subscription notices (SubscriptionState.h). This is
// the one place that names the tracker's structs (urnet::SubscriptionState,
// PaymentFailedNotice, OtherPlanNotice, TrialStatus, TrialReminderPlan,
// TrialReminder, BuyProOffer) and the change to yearly's (PlanChangeState), and
// their fields, and it holds the store keys and actions SubscriptionState.h names to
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

#include "PlanChange.h"
#include "SubscriptionState.h"
#include "TrialQuestion.h"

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
static_assert(std::string_view(urnet::OtherPlanCardMessageRenewalOff) == kOtherPlanCardRenewalOff);
static_assert(std::string_view(urnet::OtherPlanCardMessageRenewsApple) == kOtherPlanCardRenewsApple);
static_assert(std::string_view(urnet::OtherPlanCardMessageRenewsGoogle) == kOtherPlanCardRenewsGoogle);
static_assert(std::string_view(urnet::OtherPlanCardMessageRenewsGamma) == kOtherPlanCardRenewsGamma);
static_assert(std::string_view(urnet::BuyProKindGetPro) == kBuyProKindGetPro);
static_assert(std::string_view(urnet::BuyProKindAddYear) == kBuyProKindAddYear);
static_assert(std::string_view(urnet::BuyProKindChangeToYearly) == kBuyProKindChangeToYearly);
static_assert(std::string_view(urnet::BuyProLabelGetPro) == kBuyProLabelGetPro);
static_assert(std::string_view(urnet::BuyProLabelRenew) == kBuyProLabelRenew);
static_assert(std::string_view(urnet::BuyProLabelAddYear) == kBuyProLabelAddYear);
static_assert(std::string_view(urnet::BuyProLabelChangeToYearly) == kBuyProLabelChangeToYearly);
static_assert(std::string_view(urnet::BuyProNoteNewYear) == kBuyProNoteNewYear);
static_assert(std::string_view(urnet::BuyProNoteDifference) == kBuyProNoteDifference);
static_assert(std::string_view(urnet::BuyProNoteNewPlan) == kBuyProNoteNewPlan);
static_assert(std::string_view(urnet::GuestSignInAfterPayment) == kGuestSignInAfterPayment);
static_assert(std::string_view(urnet::GuestSignInTitle) == kGuestSignInTitle);
static_assert(std::string_view(urnet::GuestSignInBody) == kGuestSignInBody);
static_assert(std::string_view(urnet::GuestSignInPutOff) == kGuestSignInPutOff);
static_assert(std::string_view(urnet::GuestSignOutTitle) == kGuestSignOutTitle);
static_assert(std::string_view(urnet::GuestSignOutBody) == kGuestSignOutBody);
static_assert(std::string_view(urnet::GuestSignOutAnyway) == kGuestSignOutAnyway);
static_assert(std::string_view(urnet::PlanChangePhaseNone) == planchange::kPhaseNone);
static_assert(std::string_view(urnet::PlanChangePhaseLoading) == planchange::kPhaseLoading);
static_assert(std::string_view(urnet::PlanChangePhaseLoadFailed) == planchange::kPhaseLoadFailed);
static_assert(std::string_view(urnet::PlanChangePhaseReady) == planchange::kPhaseReady);
static_assert(std::string_view(urnet::PlanChangePhasePaying) == planchange::kPhasePaying);
static_assert(std::string_view(urnet::PlanChangePhaseConfirm) == planchange::kPhaseConfirm);
static_assert(std::string_view(urnet::PlanChangePhaseChanged) == planchange::kPhaseChanged);
static_assert(std::string_view(urnet::PlanChangePhasePastDue) == planchange::kPhasePastDue);
static_assert(std::string_view(urnet::PlanChangePhaseUnavailable) == planchange::kPhaseUnavailable);
static_assert(std::string_view(urnet::PaymentFailedMessageNotStarted) == planchange::kMessageNotStarted);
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

// The button for the plan the app shows (SubscriptionStateTracker::
// getBuyProOffer), nullopt for none.
inline std::optional<BuyProView> BuyProFromSdk(const std::optional<urnet::BuyProOffer>& offer) {
  if (!offer) return std::nullopt;
  return BuyProView{
      .kind = offer->Kind,
      .labelKey = offer->LabelKey,
      .noteKey = offer->NoteKey,
      .cryptoOnly = offer->CryptoOnly,
  };
}

// The change of a monthly card plan to yearly (PlanChangeViewController::
// getState), as its sheet draws it (PlanChange.h).
inline std::optional<planchange::Amount> PlanChangeAmountFromSdk(const std::optional<urnet::SubscriptionPrice>& price) {
  if (!price) return std::nullopt;
  return planchange::Amount{.amountMicros = price->amount_micros, .currency = price->currency};
}

inline planchange::PlanChangeView PlanChangeFromSdk(const std::optional<urnet::PlanChangeState>& state) {
  planchange::PlanChangeView view;
  if (!state) return view;
  view.phase = state->phase;
  view.amountDue = PlanChangeAmountFromSdk(state->amount_due);
  view.credit = PlanChangeAmountFromSdk(state->credit);
  view.endTimeMillis = state->end_time_millis;
  view.renewPrice = PlanChangeAmountFromSdk(state->renew_price);
  view.confirmUrl = state->confirm_url;
  view.messageKey = state->message_key;
  return view;
}

// The question after a free trial that didn't start
// (TrialQuestionViewController::getState), as its page draws it (TrialQuestion.h).
inline trialquestion::TrialQuestionView TrialQuestionFromSdk(const std::optional<urnet::TrialQuestionState>& state) {
  trialquestion::TrialQuestionView view;
  if (!state) return view;
  view.phase = state->phase;
  view.titleKey = state->title_key;
  view.textKey = state->text_key;
  view.termsKey = state->terms_key;
  view.amountDue = PlanChangeAmountFromSdk(state->amount_due);
  view.renewPrice = PlanChangeAmountFromSdk(state->renew_price);
  view.otherWayKey = state->other_way_key;
  view.confirmUrl = state->confirm_url;
  view.skipTrial = state->skip_trial;
  return view;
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
  view.asksGuestSignIn = state->GuestSignIn == urnet::GuestSignInAfterPayment;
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
