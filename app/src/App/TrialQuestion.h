// The question after a free trial that didn't start, as the upgrade sheet draws
// it (owner, 2026-12-22: one free trial per card and per account, then the app
// asks whether to subscribe now). The sdk decides all of it
// (urnet::TrialQuestionViewController): what was shown is what a yes charges,
// only a yes charges, a bank's confirmation is followed until the plan is there,
// and after a failure it says whether money moved. This is only which words and
// buttons the page has for a state, and what follows when it ends.
//
// WinRT/SDK-free so tools/trial-question-tests.cpp runs it on any host;
// SubscriptionStateSdk.h reads the sdk's state into it.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "PaymentRefusal.h"
#include "PlanChange.h"  // Amount, and the words of a payment and its bank page

namespace urnw::trialquestion {

using Amount = planchange::Amount;

// The sdk's phases (urnet::TrialQuestionPhase*).
inline constexpr std::string_view kPhaseNone = "none";
inline constexpr std::string_view kPhaseAsking = "asking";
inline constexpr std::string_view kPhaseAnswering = "answering";
inline constexpr std::string_view kPhaseConfirm = "confirm";
inline constexpr std::string_view kPhaseSubscribed = "subscribed";
inline constexpr std::string_view kPhaseOtherPlan = "other_plan";
inline constexpr std::string_view kPhaseClosed = "closed";
inline constexpr std::string_view kPhaseCheckout = "checkout";

inline constexpr std::string_view kNotNowKey = "not_now";
inline constexpr std::string_view kYearTermsKey = "plan_terms_yearly_billed_today";
inline constexpr std::string_view kFirstYearTermsKey = "plan_terms_first_year_billed_today";

// urnet::TrialQuestionState. The keys are the store's, "" for no text.
struct TrialQuestionView {
  std::string phase = std::string(kPhaseNone);
  std::string titleKey;
  // the question, what happened to the last try, or how it ended
  std::string textKey;
  std::string termsKey;
  // what a yes charges now
  std::optional<Amount> amountDue;
  // what each later year costs
  std::optional<Amount> renewPrice;
  std::string otherWayKey;
  // the page of the bank's confirmation
  std::string confirmUrl;
  // of the new purchase (kPhaseCheckout): it is paid at once, without the trial
  bool skipTrial = false;

  bool operator==(const TrialQuestionView&) const = default;
};

// The title; "" once the question is over, or for a key without words here.
inline std::string TitleKeyFor(const TrialQuestionView& view) {
  for (const std::string_view key : {"trial_used_title", "trial_needs_card_title"}) {
    if (view.titleKey == key) return view.titleKey;
  }
  return std::string();
}

// What is asked, what happened to the last try, or what the bank asks for. A key
// without words here never leaves the money unmentioned.
inline std::string TextKeyFor(const TrialQuestionView& view) {
  if (view.phase == kPhaseConfirm) return std::string(planchange::kBankConfirmKey);
  for (const std::string_view key :
       {std::string_view("trial_used_card_body"), std::string_view("trial_used_account_body"),
        std::string_view("trial_needs_card_body"), std::string_view("trial_question_not_now_notice"),
        std::string_view(kPaymentNotChargedKey)}) {
    if (view.textKey == key) return view.textKey;
  }
  return std::string(kPaymentOutcomeUnknownKey);
}

// What is paid today and what each later year costs: a store key with the
// amounts it takes, in their order.
struct Terms {
  std::string_view key;
  std::vector<Amount> amounts;

  bool operator==(const Terms&) const = default;
};

inline std::optional<Terms> TermsFor(const TrialQuestionView& view) {
  if (!view.amountDue || !view.renewPrice) return std::nullopt;
  if (view.termsKey == kFirstYearTermsKey) return Terms{kFirstYearTermsKey, {*view.amountDue, *view.renewPrice}};
  if (view.termsKey == kYearTermsKey) return Terms{kYearTermsKey, {*view.renewPrice}};
  return std::nullopt;
}

// The question is asked, answered or at the bank: its two buttons show.
inline bool Open(const TrialQuestionView& view) {
  return view.phase == kPhaseAsking || view.phase == kPhaseAnswering || view.phase == kPhaseConfirm;
}

// An answer is on its way.
inline bool Answering(const TrialQuestionView& view) { return view.phase == kPhaseAnswering; }

// The button with the amount in its words.
enum class Command {
  None,
  // charges that amount (urnet::TrialQuestionViewController::subscribe)
  Subscribe,
  // opens the bank's page again; its words stay the payment's
  Confirm,
};

inline Command CommandFor(const TrialQuestionView& view) {
  if (!Open(view) || !view.amountDue) return Command::None;
  return view.phase == kPhaseConfirm ? Command::Confirm : Command::Subscribe;
}

// Both buttons wait while an answer is on its way, so one click pays once.
inline bool ButtonsEnabled(const TrialQuestionView& view) { return Open(view) && !Answering(view); }

// The button between the payment's and Not now, a new purchase by card: for a way
// to pay that was no card, the free trial with one; once the saved way to pay
// couldn't be charged, any other. "" for none, and while an answer is on its way.
inline std::string OtherWayKeyFor(const TrialQuestionView& view) {
  if (view.phase != kPhaseAsking) return std::string();
  for (const std::string_view key : {"trial_start_with_card", "crypto_invoice_pay_another_way"}) {
    if (view.otherWayKey == key) return view.otherWayKey;
  }
  return std::string();
}

// The dialog has a Close of its own once nothing is asked any more, and while
// the bank confirms; Not now is the way out of the question.
inline bool ShowsClose(const TrialQuestionView& view) {
  return view.phase != kPhaseAsking && view.phase != kPhaseAnswering;
}

// The sheet closed without a button: no answer is a no. An answer on its way, or
// a payment at the bank, isn't taken back.
inline bool ClosingSaysNo(const TrialQuestionView& view) { return view.phase == kPhaseAsking; }

// How long Escape and a click outside wait for an answer on its way.
inline constexpr std::chrono::seconds kAnswerHold{60};

// Whether they wait: only the sheet shows that answer, so a stray click would
// lose a declined card. `answering` is how long it has been on its way.
inline bool HoldsSheet(const TrialQuestionView& view, std::chrono::steady_clock::duration answering) {
  return Answering(view) && answering < kAnswerHold;
}

// What follows when the question ends by itself.
enum class End {
  Stay,
  // paid: the purchase is confirmed as any other
  Subscribed,
  // another plan pays for the account by now, and nothing was charged
  OtherPlan,
  // the question was left for a new purchase by card
  Checkout,
};

inline End EndFor(const TrialQuestionView& view) {
  if (view.phase == kPhaseSubscribed) return End::Subscribed;
  if (view.phase == kPhaseOtherPlan) return End::OtherPlan;
  if (view.phase == kPhaseCheckout) return End::Checkout;
  return End::Stay;
}

// The bank's page opens by itself once, as the phase begins with it; the button
// opens it again.
inline bool OpensConfirmation(const TrialQuestionView& before, const TrialQuestionView& after) {
  return after.phase == kPhaseConfirm && !after.confirmUrl.empty() &&
         (before.phase != kPhaseConfirm || before.confirmUrl != after.confirmUrl);
}

}  // namespace urnw::trialquestion
