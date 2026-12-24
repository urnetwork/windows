// Executable spec for the question after a free trial that didn't start
// (App/TrialQuestion.h; owner, 2026-12-22): which words and buttons each of the
// sdk's states has, when the bank's page opens, what closing the sheet means and
// what follows when the question ends. The amounts, the payment and what happened
// to it are the sdk's (TrialQuestionViewController), tested there. Run on any host
// with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App trial-question-tests.cpp -o /tmp/trial-question-tests && /tmp/trial-question-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <iostream>
#include <string>
#include <string_view>

#include "TrialQuestion.h"

using namespace urnw::trialquestion;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

TrialQuestionView At(std::string_view phase) {
  TrialQuestionView view;
  view.phase = std::string(phase);
  view.titleKey = "trial_used_title";
  view.textKey = "trial_used_card_body";
  view.termsKey = std::string(kYearTermsKey);
  view.amountDue = Amount{40000000, "USD"};
  view.renewPrice = Amount{40000000, "USD"};
  return view;
}

// Why the trial didn't start, and never a key without words.
void Words() {
  TrialQuestionView view = At(kPhaseAsking);
  Check(TitleKeyFor(view) == "trial_used_title" && TextKeyFor(view) == "trial_used_card_body", "the card had one");
  view.textKey = "trial_used_account_body";
  Check(TextKeyFor(view) == "trial_used_account_body", "the account had one");
  view.titleKey = "trial_needs_card_title";
  view.textKey = "trial_needs_card_body";
  Check(TitleKeyFor(view) == "trial_needs_card_title" && TextKeyFor(view) == "trial_needs_card_body", "not a card");
  view.titleKey = "a_later_title";
  view.textKey = "a_later_text";
  Check(TitleKeyFor(view).empty(), "no words for a title: none");
  Check(TextKeyFor(view) == urnw::kPaymentOutcomeUnknownKey, "no words for a text: the money is never unmentioned");
  view.textKey = urnw::kPaymentNotChargedKey;
  Check(TextKeyFor(view) == urnw::kPaymentNotChargedKey, "a yes that took no money says so");
  Check(TextKeyFor(At(kPhaseConfirm)) == urnw::planchange::kBankConfirmKey, "the bank asks");
  TrialQuestionView closed = At(kPhaseClosed);
  closed.textKey = "trial_question_not_now_notice";
  Check(TextKeyFor(closed) == "trial_question_not_now_notice", "not now: nothing was charged");
}

// What is paid today, then what each later year costs.
void TheTerms() {
  TrialQuestionView view = At(kPhaseAsking);
  Check(TermsFor(view) == Terms{kYearTermsKey, {*view.renewPrice}}, "the regular year");
  view.termsKey = std::string(kFirstYearTermsKey);
  view.amountDue = Amount{30000000, "USD"};
  Check(TermsFor(view) == Terms{kFirstYearTermsKey, {*view.amountDue, *view.renewPrice}}, "the welcome offer's first year");
  view.renewPrice.reset();
  Check(!TermsFor(view), "no line without its amounts");
  Check(!TermsFor(TrialQuestionView{}), "nothing asked: no line");
}

// Only its button pays, once; a click beside it, or a second one, never does.
void Buttons() {
  Check(CommandFor(At(kPhaseAsking)) == Command::Subscribe && ButtonsEnabled(At(kPhaseAsking)), "asking: pay or not now");
  Check(CommandFor(At(kPhaseAnswering)) == Command::Subscribe && !ButtonsEnabled(At(kPhaseAnswering)),
        "answering: both buttons wait");
  Check(CommandFor(At(kPhaseConfirm)) == Command::Confirm && ButtonsEnabled(At(kPhaseConfirm)),
        "at the bank: the button opens its page again, and never pays twice");
  for (const std::string_view phase : {kPhaseNone, kPhaseSubscribed, kPhaseOtherPlan, kPhaseClosed, kPhaseCheckout}) {
    Check(CommandFor(At(phase)) == Command::None && !ButtonsEnabled(At(phase)), std::string("no buttons: ") + std::string(phase));
  }
  TrialQuestionView noAmount = At(kPhaseAsking);
  noAmount.amountDue.reset();
  Check(CommandFor(noAmount) == Command::None, "no amount: nothing to say yes to");
}

// Someone whose way to pay was no card can still have the trial, with a card, and
// someone whose saved way to pay couldn't be charged can pay another way. The
// question had only the same payment again and Not now.
void TheOtherWay() {
  TrialQuestionView view = At(kPhaseAsking);
  Check(OtherWayKeyFor(view).empty(), "a card that had its trial: no other way");
  view.otherWayKey = "a_later_way";
  Check(OtherWayKeyFor(view).empty(), "no words for a way: no button");
  for (const std::string key : {"trial_start_with_card", "crypto_invoice_pay_another_way"}) {
    view.phase = std::string(kPhaseAsking);
    view.otherWayKey = key;
    Check(OtherWayKeyFor(view) == key, key);
    view.phase = std::string(kPhaseAnswering);
    Check(OtherWayKeyFor(view).empty(), key + " waits while an answer is on its way");
  }
}

// Not now is the way out of the question; closing the sheet while it is asked is
// a no, and takes nothing back that was sent.
void Closing() {
  Check(!ShowsClose(At(kPhaseAsking)) && !ShowsClose(At(kPhaseAnswering)), "asked: no Close beside Not now");
  Check(ShowsClose(At(kPhaseConfirm)) && ShowsClose(At(kPhaseClosed)), "at the bank, or over: Close");
  Check(ClosingSaysNo(At(kPhaseAsking)), "no answer is a no");
  for (const std::string_view phase :
       {kPhaseNone, kPhaseAnswering, kPhaseConfirm, kPhaseSubscribed, kPhaseOtherPlan, kPhaseClosed, kPhaseCheckout}) {
    Check(!ClosingSaysNo(At(phase)), std::string("takes nothing back: ") + std::string(phase));
  }
}

// A click outside while a yes was on its way closed the sheet, and nobody heard
// that the card was declined: the sheet waits for the answer, a minute at most.
void WaitingForTheAnswer() {
  using namespace std::chrono_literals;
  Check(HoldsSheet(At(kPhaseAnswering), 0s) && HoldsSheet(At(kPhaseAnswering), 59999ms), "waits for the answer");
  Check(!HoldsSheet(At(kPhaseAnswering), 60s) && !HoldsSheet(At(kPhaseAnswering), 1h), "a minute at most");
  for (const std::string_view phase :
       {kPhaseNone, kPhaseAsking, kPhaseConfirm, kPhaseSubscribed, kPhaseOtherPlan, kPhaseClosed, kPhaseCheckout}) {
    Check(!HoldsSheet(At(phase), 0s), std::string("closes at once: ") + std::string(phase));
  }
}

void Ending() {
  Check(EndFor(At(kPhaseSubscribed)) == End::Subscribed, "paid");
  Check(EndFor(At(kPhaseOtherPlan)) == End::OtherPlan, "another plan by now");
  Check(EndFor(At(kPhaseCheckout)) == End::Checkout, "left for a new purchase by card");
  for (const std::string_view phase : {kPhaseNone, kPhaseAsking, kPhaseAnswering, kPhaseConfirm, kPhaseClosed}) {
    Check(EndFor(At(phase)) == End::Stay, std::string("stays: ") + std::string(phase));
  }
}

// The bank's page opens once by itself, not at every state the sdk reports.
void TheBanksPage() {
  TrialQuestionView confirm = At(kPhaseConfirm);
  confirm.confirmUrl = "https://bank.example/confirm";
  Check(OpensConfirmation(At(kPhaseAnswering), confirm), "as the phase begins");
  Check(!OpensConfirmation(confirm, confirm), "once");
  TrialQuestionView next = confirm;
  next.confirmUrl = "https://bank.example/again";
  Check(OpensConfirmation(confirm, next), "a new page opens too");
  Check(!OpensConfirmation(At(kPhaseAnswering), At(kPhaseConfirm)), "no page: nothing to open");
}

}  // namespace

int main() {
  Words();
  TheTerms();
  Buttons();
  TheOtherWay();
  Closing();
  WaitingForTheAnswer();
  Ending();
  TheBanksPage();
  std::cout << (gCases - gFailures) << "/" << gCases << " trial question checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
