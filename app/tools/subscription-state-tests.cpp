// Executable spec for the subscription notices (App/SubscriptionState.h): the
// payment failed notice's actions, the primary first, and the trial reminder's
// own scheduler. The sdk's plan decides; the record keeps what it scheduled,
// shows it once when its moment has come and the plan keeps it for a trial the
// tracker knows, never after a plan that cancels or replaces it, and the timer
// reads the clock again at least every recheck.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App subscription-state-tests.cpp -o /tmp/subscription-state-tests && /tmp/subscription-state-tests
//
// With URNW_SUBSCRIPTION_STATE_TESTS_SDK it also builds
// App/SubscriptionStateSdk.h against the generated header: its static_asserts
// hold the store keys and actions to the sdk's constants, and the tracker's
// json reads through the header's conversions into the views. The header needs
// nlohmann/json, and both are system includes because the generated code does
// not build with -Wextra -Werror:
//
//   ... -DURNW_SUBSCRIPTION_STATE_TESTS_SDK -isystem <dir of urnetwork_sdk.hpp> -isystem <dir of nlohmann/> ...
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "SubscriptionState.h"

#if defined(URNW_SUBSCRIPTION_STATE_TESTS_SDK)
#include "SubscriptionStateSdk.h"
#endif

using namespace urnw::substate;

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

void CheckEq(int64_t want, int64_t got, const std::string& what) {
  Check(want == got, what + ": want " + std::to_string(want) + ", got " + std::to_string(got));
}

void CheckStr(const std::string& want, const std::string& got, const std::string& what) {
  Check(want == got, what + ": want \"" + want + "\", got \"" + got + "\"");
}

// a moment, unix milliseconds
constexpr int64_t kNow = 1'800'000'000'000;
constexpr int64_t kHour = 60 * 60 * 1000;

ReminderPlanView Plan(std::string_view action, std::string cancelId = std::string()) {
  ReminderPlanView plan;
  plan.action = std::string(action);
  plan.cancelId = std::move(cancelId);
  return plan;
}

ReminderView Reminder(std::string id, int64_t fireTimeMillis) {
  ReminderView reminder;
  reminder.id = std::move(id);
  reminder.fireTimeMillis = fireTimeMillis;
  reminder.trial = TrialStatusView{.endTimeMillis = fireTimeMillis + 48 * kHour,
                                   .hasPrice = true,
                                   .priceAmountMicros = 39990000,
                                   .priceCurrency = "USD",
                                   .messageKey = std::string(kTrialStatusThenYearly)};
  reminder.titleKey = std::string(kTrialReminderTitle);
  reminder.bodyKey = std::string(kTrialReminderBodyYearly);
  return reminder;
}

ReminderPlanView Schedule(const ReminderView& reminder, std::string cancelId = std::string()) {
  ReminderPlanView plan = Plan(kReminderActionSchedule, std::move(cancelId));
  plan.reminder = reminder;
  return plan;
}

void Actions() {
  using Action = PaymentFailedAction;
  PaymentFailedView notice;
  notice.messageKey = std::string(kPaymentFailedMessageFirstCharge);
  notice.retryUrl = "https://invoice.example/pay";
  Check(PaymentFailedActionsFor(notice) == std::vector<Action>{Action::Retry, Action::UpdatePayment},
        "a page on file: Retry payment leads, Update payment method beside it");
  notice.cryptoOffered = true;
  Check(PaymentFailedActionsFor(notice) ==
            std::vector<Action>{Action::Retry, Action::UpdatePayment, Action::PayWithCrypto},
        "and Pay with crypto last while the sdk offers it");
  notice.retryUrl.clear();
  Check(PaymentFailedActionsFor(notice) == std::vector<Action>{Action::UpdatePayment, Action::PayWithCrypto},
        "no page on file: Update payment method is the primary");
  notice.cryptoOffered = false;
  Check(PaymentFailedActionsFor(notice) == std::vector<Action>{Action::UpdatePayment},
        "no page and no crypto: Update payment method alone");
}

// The trial reminder kept in the app's one timer (ReengageReminders): the plan
// schedules, replaces and cancels it, its moment makes it due, it posts only
// while the plan keeps it for a trial the tracker knows, once, and only a
// shown reminder's id outlives the run.
void Kept() {
  const TrialReminderKept none;
  CheckStr("", KeptIdAcrossRuns(none), "nothing kept: no id across runs");
  Check(KeptAtMoment(none) == none, "nothing pending: a moment changes nothing");

  const ReminderView first = Reminder("trial-0000000000000001", kNow + kHour);
  TrialReminderKept kept = KeptAfterPlan(none, Schedule(first));
  Check(kept.scheduledId == first.id && kept.pending == first && !kept.due, "schedule keeps the reminder and its id");
  CheckEq(kNow + kHour, kept.pending ? kept.pending->fireTimeMillis : 0, "and its moment");
  CheckStr("", KeptIdAcrossRuns(kept), "a pending reminder's id does not outlive the run");
  Check(KeptAfterPlan(kept, Plan(kReminderActionNone)) == kept, "none keeps it");
  Check(KeptAfterPlan(kept, Plan("snooze")) == kept, "an action this app does not know keeps it");

  const bool known = true;
  Check(!ReminderPostsNow(kept, Plan(kReminderActionNone), known), "before its moment it waits");
  kept = KeptAtMoment(kept);
  Check(kept.due, "the timer's moment makes it due");
  Check(ReminderPostsNow(kept, Plan(kReminderActionNone), known), "due, for a known trial the plan keeps: it posts");
  Check(!ReminderPostsNow(kept, Plan(kReminderActionNone), /*trialKnown=*/false),
        "a trial not known yet: it waits for the details");
  Check(!ReminderPostsNow(kept, Plan(kReminderActionCancel, first.id), known), "a plan that cancels it: never late");
  Check(!ReminderPostsNow(kept, Schedule(Reminder("trial-0000000000000002", kNow + 2 * kHour), first.id), known),
        "a plan that replaces it: never late");
  Check(!ReminderPostsNow(kept, Plan("snooze"), known), "an action this app does not know: it waits");

  const TrialReminderKept shown = KeptAfterShown(kept);
  Check(shown.scheduledId == first.id && !shown.pending && !shown.due, "a posted reminder keeps its id alone");
  CheckStr(first.id, KeptIdAcrossRuns(shown), "a shown reminder's id outlives the run");
  Check(!ReminderPostsNow(shown, Plan(kReminderActionNone), known), "and it never posts twice");
  Check(KeptAtMoment(shown) == shown, "nor comes due again");

  // the next run starts from the shown id alone: the plan's none keeps it
  const TrialReminderKept nextRun{.scheduledId = KeptIdAcrossRuns(shown), .pending = std::nullopt};
  Check(KeptAfterPlan(nextRun, Plan(kReminderActionNone)) == nextRun, "the next run: none keeps the shown id");

  // a changed trial: the new reminder replaces the shown one
  const ReminderView second = Reminder("trial-0000000000000002", kNow + 3 * kHour);
  kept = KeptAfterPlan(shown, Schedule(second, first.id));
  Check(kept.scheduledId == second.id && kept.pending == second && !kept.due, "the new reminder replaces the old");
  CheckStr("", KeptIdAcrossRuns(kept), "and, pending, its id does not outlive the run");

  // cancelled: converted, cancelled, refunded, or the switch off
  Check(KeptAfterPlan(kept, Plan(kReminderActionCancel, second.id)) == TrialReminderKept{},
        "a cancel keeps no id and no reminder");
  Check(KeptAfterPlan(KeptAtMoment(kept), Plan("snooze", second.id)) == TrialReminderKept{},
        "an unknown action that cancels the kept one drops it");
  Check(KeptAfterPlan(kept, Plan("snooze", "trial-00000000000000ff")) == kept,
        "one that cancels another id keeps it");

  // a schedule without its reminder or id keeps what was kept
  ReminderPlanView empty = Plan(kReminderActionSchedule);
  Check(KeptAfterPlan(kept, empty) == kept, "a schedule without a reminder changes nothing");
  empty.reminder = Reminder("", kNow);
  Check(KeptAfterPlan(kept, empty) == kept, "a schedule of a reminder without an id changes nothing");
}

// The plan card's button for someone with Pro, and what a click opens: the sdk's
// decision, drawn beside the plan. Get Pro is the card's own command, so the
// quiet button is for Pro alone.
void BuyMorePro() {
  const BuyProView getPro{.kind = std::string(kBuyProKindGetPro), .labelKey = std::string(kBuyProLabelGetPro)};
  const BuyProView renew{.kind = std::string(kBuyProKindAddYear),
                         .labelKey = std::string(kBuyProLabelRenew),
                         .noteKey = std::string(kBuyProNoteNewYear)};
  BuyProView coinYear = renew;
  coinYear.labelKey = std::string(kBuyProLabelAddYear);
  coinYear.cryptoOnly = true;
  const BuyProView change{.kind = std::string(kBuyProKindChangeToYearly),
                          .labelKey = std::string(kBuyProLabelChangeToYearly),
                          .noteKey = std::string(kBuyProNoteDifference)};
  Check(ShowsBuyMorePro(renew, /*pro=*/true, /*signsInFirst=*/false), "Pro: the button shows");
  Check(!ShowsBuyMorePro(getPro, false, false), "Free: Get Pro below, not here");
  Check(!ShowsBuyMorePro(std::nullopt, true, false), "nothing to sell: no button");
  Check(!ShowsBuyMorePro(renew, true, true), "a guest the server refuses: no button");
  Check(!ShowsBuyMorePro(BuyProView{}, true, false), "no words: no button");
  Check(BuyProActionFor(getPro) == BuyProAction::Plans, "Get Pro opens the plans");
  Check(BuyProActionFor(renew) == BuyProAction::Plans, "Renew opens the plans");
  Check(BuyProActionFor(coinYear) == BuyProAction::Crypto, "a year only a coin pays opens the coins");
  Check(BuyProActionFor(change) == BuyProAction::ChangeToYearly, "a monthly plan changes to yearly");
  Check(BuyProActionFor(std::nullopt) == BuyProAction::None, "no button opens nothing");
}

#if defined(URNW_SUBSCRIPTION_STATE_TESTS_SDK)
// The button, a paid guest's request and the change to yearly, through the
// generated header's conversions.
void SdkBuyPro() {
  const urnet::BuyProOffer offer =
      nlohmann::json::parse(R"({"Kind": "add_year", "LabelKey": "buy_pro_add_year",
          "NoteKey": "buy_pro_new_year_note", "CryptoOnly": true})").get<urnet::BuyProOffer>();
  Check(BuyProFromSdk(offer) == BuyProView{.kind = "add_year",
                                           .labelKey = "buy_pro_add_year",
                                           .noteKey = "buy_pro_new_year_note",
                                           .cryptoOnly = true},
        "sdk: the button is read");
  Check(!BuyProFromSdk(std::nullopt), "sdk: no button");

  const auto asks = [](const char* json) {
    return StateFromSdk(nlohmann::json::parse(json).get<urnet::SubscriptionState>()).asksGuestSignIn;
  };
  Check(asks(R"({"GuestSignIn": "after_payment"})"), "sdk: a guest that has paid is asked");
  Check(!asks(R"({"GuestSignIn": "before_payment"})"), "sdk: before a payment the purchase asks, not the start");
  Check(!asks(R"({"GuestSignIn": ""})"), "sdk: nothing to ask");

  const urnet::PlanChangeState change = nlohmann::json::parse(R"({
    "phase": "ready", "amount_due": {"amount_micros": 36670000, "currency": "USD"},
    "credit": {"amount_micros": 3330000, "currency": "USD"}, "end_time_millis": 1829434800000,
    "renew_price": {"amount_micros": 40000000, "currency": "USD"}, "confirm_url": "",
    "message_key": "payment_failed_not_charged"
  })").get<urnet::PlanChangeState>();
  const urnw::planchange::PlanChangeView view = PlanChangeFromSdk(change);
  Check(view.phase == urnw::planchange::kPhaseReady, "sdk: the phase");
  Check(view.amountDue == urnw::planchange::Amount{36670000, "USD"}, "sdk: what is paid today");
  Check(view.credit == urnw::planchange::Amount{3330000, "USD"}, "sdk: what was taken off");
  Check(view.renewPrice == urnw::planchange::Amount{40000000, "USD"}, "sdk: what renews");
  CheckEq(1829434800000, view.endTimeMillis, "sdk: when");
  Check(view.messageKey == "payment_failed_not_charged", "sdk: what happened");
  Check(PlanChangeFromSdk(std::nullopt).phase == urnw::planchange::kPhaseNone, "sdk: no state");
}

// The tracker's json, through the generated header's conversions and
// SubscriptionStateSdk.h.
void Sdk() {
  const urnet::SubscriptionState state = nlohmann::json::parse(R"({
    "PaymentFailed": {"Store": "stripe", "FailTimeMillis": 1800000000000, "FirstCharge": true,
                      "MessageKey": "payment_failed_trial_notice",
                      "RetryUrl": "https://invoice.example/pay",
                      "UpdatePaymentUrl": "https://ur.io/app/subscription", "CryptoOffered": true},
    "Trial": {"Store": "stripe", "Cadence": "yearly", "EndTimeMillis": 1800172800000, "Renews": true,
              "HasPrice": true, "PriceAmountMicros": 39990000, "PriceCurrency": "USD",
              "MessageKey": "trial_status_then_yearly"},
    "TrialKnown": true,
    "OtherPlan": {"Id": "stripe@1800000000000", "Store": "stripe", "RenewalOff": false,
                  "MessageKey": "other_plan_renews_card",
                  "CancelUrl": "https://ur.io/app/subscription", "CancelOnUrIo": true}
  })").get<urnet::SubscriptionState>();
  const SubscriptionStateView view = StateFromSdk(state);
  Check(view.trialKnown, "sdk: the trial is known");
  Check(view.paymentFailed.has_value(), "sdk: the notice is read");
  if (view.paymentFailed) {
    Check(view.paymentFailed->messageKey == kPaymentFailedMessageFirstCharge, "sdk: the notice's key");
    Check(view.paymentFailed->retryUrl == "https://invoice.example/pay", "sdk: the retry page");
    Check(view.paymentFailed->cryptoOffered, "sdk: crypto offered");
  }
  Check(view.otherPlan == OtherPlanView{.messageKey = std::string(kOtherPlanRenewsCard),
                                        .renewalOff = false,
                                        .cancelUrl = "https://ur.io/app/subscription",
                                        .cancelOnUrIo = true},
        "sdk: the other-plan notice is read");
  const SubscriptionStateView closed = StateFromSdk(
      nlohmann::json::parse(R"({"TrialKnown": true, "OtherPlan": {"Id": "apple@1", "Store": "apple",
          "RenewalOff": true, "MessageKey": "other_plan_renewal_off", "CancelUrl": "", "CancelOnUrIo": false}})")
          .get<urnet::SubscriptionState>());
  Check(closed.otherPlan && closed.otherPlan->renewalOff && closed.otherPlan->cancelUrl.empty(),
        "sdk: a renewal we turned off, with no page");
  Check(view.trial.has_value(), "sdk: the trial is read");
  if (view.trial) {
    CheckEq(1800172800000, view.trial->endTimeMillis, "sdk: the trial's end");
    Check(view.trial->hasPrice, "sdk: a price");
    CheckEq(39990000, view.trial->priceAmountMicros, "sdk: the price in micros");
    Check(view.trial->priceCurrency == "USD", "sdk: its currency");
    Check(view.trial->messageKey == kTrialStatusThenYearly, "sdk: the line's key");
  }
  Check(StateFromSdk(std::nullopt) == SubscriptionStateView{}, "sdk: no state shows nothing and knows no trial");
  Check(StateFromSdk(nlohmann::json::parse("{}").get<urnet::SubscriptionState>()) == SubscriptionStateView{},
        "sdk: an empty state shows nothing and knows no trial");
  // a plan balance read before its details: nothing to show, and not known
  const SubscriptionStateView unread =
      StateFromSdk(nlohmann::json::parse(R"({"TrialKnown": false})").get<urnet::SubscriptionState>());
  Check(!unread.trial && !unread.trialKnown, "sdk: details not read yet: no trial, not known");

  const urnet::TrialReminderPlan plan = nlohmann::json::parse(R"({
    "Action": "schedule", "CancelId": "trial-0000000000000001",
    "Reminder": {"Id": "trial-0000000000000002", "FireTimeMillis": 1800000060000,
                 "Trial": {"Store": "stripe", "Cadence": "monthly", "EndTimeMillis": 1800172800000,
                           "Renews": true, "HasPrice": true, "PriceAmountMicros": 4990000,
                           "PriceCurrency": "EUR", "MessageKey": "trial_status_then_monthly"},
                 "TitleKey": "trial_reminder_title", "BodyKey": "trial_reminder_body_monthly"}
  })").get<urnet::TrialReminderPlan>();
  const std::optional<ReminderPlanView> planView = ReminderPlanFromSdk(plan);
  Check(planView.has_value(), "sdk: the plan is read");
  if (planView) {
    Check(planView->action == kReminderActionSchedule, "sdk: schedule");
    Check(planView->cancelId == "trial-0000000000000001", "sdk: the id to cancel first");
    Check(planView->reminder.has_value(), "sdk: the reminder");
    if (planView->reminder) {
      Check(planView->reminder->id == "trial-0000000000000002", "sdk: the reminder's id");
      CheckEq(1800000060000, planView->reminder->fireTimeMillis, "sdk: its moment");
      Check(planView->reminder->titleKey == kTrialReminderTitle, "sdk: its title's key");
      Check(planView->reminder->bodyKey == kTrialReminderBodyMonthly, "sdk: its body's key");
      CheckEq(4990000, planView->reminder->trial.priceAmountMicros, "sdk: its price");
      Check(planView->reminder->trial.priceCurrency == "EUR", "sdk: its currency");
    }
  }
  Check(!ReminderPlanFromSdk(std::nullopt), "sdk: no plan");
  const std::optional<ReminderPlanView> none =
      ReminderPlanFromSdk(nlohmann::json::parse(R"({"Action": "none"})").get<urnet::TrialReminderPlan>());
  Check(none && none->action == kReminderActionNone && !none->reminder && none->cancelId.empty(),
        "sdk: none, with nothing to schedule or cancel");
}
#endif

}  // namespace

int main() {
  Actions();
  Kept();
  BuyMorePro();
#if defined(URNW_SUBSCRIPTION_STATE_TESTS_SDK)
  Sdk();
  SdkBuyPro();
#endif
  std::cout << (gCases - gFailures) << "/" << gCases << " subscription state checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
