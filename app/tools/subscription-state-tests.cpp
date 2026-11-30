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

// a moment, unix milliseconds
constexpr int64_t kNow = 1'800'000'000'000;
constexpr int64_t kHour = 60 * 60 * 1000;

ReminderPlanView Plan(std::string_view action, std::string cancelId = std::string()) {
  ReminderPlanView plan;
  plan.action = std::string(action);
  plan.cancelId = std::move(cancelId);
  return plan;
}

PendingReminder Pending(std::string id, int64_t fireTimeMillis, bool shown = false) {
  return PendingReminder{
      .id = std::move(id),
      .fireTimeMillis = fireTimeMillis,
      .title = "Your free trial ends Dec 2, 2026",
      .body = "UR Pro then renews at $39.99 per year. You can cancel anytime before then.",
      .shown = shown,
  };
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

void Wait() {
  const ReminderSchedulerSettings settings = DefaultReminderSchedulerSettings();
  CheckEq(kHour, settings.recheckMillis, "the clock is read again every hour");
  CheckEq(kHour, ReminderWaitMillis(kNow + 2 * 24 * kHour, kNow, settings), "two days away: a recheck in an hour");
  CheckEq(5 * 60 * 1000, ReminderWaitMillis(kNow + 5 * 60 * 1000, kNow, settings), "minutes away: the moment");
  CheckEq(0, ReminderWaitMillis(kNow, kNow, settings), "the moment itself: now");
  CheckEq(0, ReminderWaitMillis(kNow - kHour, kNow, settings), "a moment passed: now");
  ReminderSchedulerSettings once = settings;
  once.recheckMillis = 0;
  CheckEq(2 * 24 * kHour, ReminderWaitMillis(kNow + 2 * 24 * kHour, kNow, once),
          "no recheck: the whole wait in one timer");
}

void Records() {
  const ReminderRecord none;
  Check(!ReminderWaiting(none), "nothing kept: nothing waits");

  // schedule: the plan's reminder, with its text, and its id
  const PendingReminder first = Pending("trial-0000000000000001", kNow + kHour);
  ReminderRecord record = RecordAfterPlan(none, Plan(kReminderActionSchedule), first);
  Check(record.scheduledId == first.id && record.pending == first, "schedule keeps the reminder and its id");
  Check(ReminderWaiting(record), "a scheduled reminder waits");
  Check(!PlanDropsPending(none, Plan(kReminderActionSchedule)), "nothing kept: nothing to drop");

  // none keeps it; it shows once its moment has come, and only by a plan of
  // none for a trial the tracker knows
  const bool known = true;
  Check(RecordAfterPlan(record, Plan(kReminderActionNone), std::nullopt) == record, "none keeps the record");
  Check(!ReminderShowsNow(record, Plan(kReminderActionNone), known, kNow), "before its moment it waits");
  Check(ReminderShowsNow(record, Plan(kReminderActionNone), known, kNow + kHour), "at its moment it shows");
  Check(ReminderShowsNow(record, Plan(kReminderActionNone), known, kNow + 30 * kHour),
        "a moment passed while the app was not running: it shows when the plan still keeps it");
  // right after a launch the tracker has the balance but not the details: its
  // none only leaves the reminder as it is, and the trial may have been
  // refunded meanwhile, so a late reminder waits for the details
  Check(!ReminderShowsNow(record, Plan(kReminderActionNone), /*trialKnown=*/false, kNow + 30 * kHour),
        "a trial not known yet shows no late reminder");
  Check(!ReminderShowsNow(record, Plan(kReminderActionCancel, first.id), known, kNow + kHour),
        "a plan that cancels it never shows it late");
  Check(!ReminderShowsNow(record, Plan(kReminderActionSchedule, first.id), known, kNow + kHour),
        "a plan that replaces it never shows it late");
  Check(!ReminderShowsNow(record, Plan("snooze"), known, kNow + kHour),
        "an action this app does not know shows nothing");
  Check(RecordAfterPlan(record, Plan("snooze"), std::nullopt) == record, "and changes nothing");

  // shown: never again, and the id stays, so the sdk's plan keeps it as none
  const ReminderRecord shown = RecordAfterShown(record);
  Check(shown.pending && shown.pending->shown, "a posted reminder is marked shown");
  Check(shown.scheduledId == first.id, "and keeps its id");
  Check(!ReminderWaiting(shown), "a shown reminder waits no more");
  Check(!ReminderShowsNow(shown, Plan(kReminderActionNone), known, kNow + 2 * kHour), "and never shows twice");

  // a new trial's end or price: the plan replaces it, cancelling the old id
  const PendingReminder second = Pending("trial-0000000000000002", kNow + 3 * kHour);
  const ReminderPlanView replace = Plan(kReminderActionSchedule, first.id);
  Check(PlanDropsPending(shown, replace), "a replacing plan drops the old reminder");
  record = RecordAfterPlan(shown, replace, second);
  Check(record.scheduledId == second.id && record.pending == second, "the new reminder replaces the old");
  Check(ReminderWaiting(record), "and waits for its own moment");
  Check(RecordAfterPlan(record, Plan(kReminderActionSchedule), std::nullopt) == record,
        "a schedule without a reminder changes nothing");

  // cancel: converted, cancelled, refunded, or the switch went off
  const ReminderPlanView cancel = Plan(kReminderActionCancel, second.id);
  Check(PlanDropsPending(record, cancel), "a cancel drops the reminder");
  Check(RecordAfterPlan(record, cancel, std::nullopt) == ReminderRecord{}, "a cancel keeps no id and no reminder");
  Check(!PlanDropsPending(record, Plan(kReminderActionNone)), "none drops nothing");

  // a kept reminder that is not the one scheduled last never shows
  ReminderRecord stray = record;
  stray.scheduledId = "trial-0000000000000003";
  Check(!ReminderWaiting(stray), "another id was scheduled last: this one does not wait");
  Check(!ReminderShowsNow(stray, Plan(kReminderActionNone), known, kNow + 4 * kHour), "and never shows");
  ReminderRecord nameless;
  nameless.pending = Pending("", kNow);
  Check(!ReminderWaiting(nameless), "a reminder without an id never waits");
}

#if defined(URNW_SUBSCRIPTION_STATE_TESTS_SDK)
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
    "TrialKnown": true
  })").get<urnet::SubscriptionState>();
  const SubscriptionStateView view = StateFromSdk(state);
  Check(view.trialKnown, "sdk: the trial is known");
  Check(view.paymentFailed.has_value(), "sdk: the notice is read");
  if (view.paymentFailed) {
    Check(view.paymentFailed->messageKey == kPaymentFailedMessageFirstCharge, "sdk: the notice's key");
    Check(view.paymentFailed->retryUrl == "https://invoice.example/pay", "sdk: the retry page");
    Check(view.paymentFailed->cryptoOffered, "sdk: crypto offered");
  }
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
  Wait();
  Records();
#if defined(URNW_SUBSCRIPTION_STATE_TESTS_SDK)
  Sdk();
#endif
  std::cout << (gCases - gFailures) << "/" << gCases << " subscription state checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
