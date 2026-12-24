// Executable spec for the sheet that changes a monthly card plan to yearly
// (App/PlanChange.h; owner, 2026-12-22): which lines, button and message each of
// the sdk's states has, when the bank's page opens and when the sheet closes.
// The amounts, the payment and what happened to it are the sdk's
// (PlanChangeViewController), tested there. Run on any host with a C++20
// compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App plan-change-tests.cpp -o /tmp/plan-change-tests && /tmp/plan-change-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "PlanChange.h"

using namespace urnw::planchange;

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

PlanChangeView At(std::string_view phase) {
  PlanChangeView view;
  view.phase = std::string(phase);
  view.amountDue = Amount{36670000, "USD"};
  view.credit = Amount{3330000, "USD"};
  view.endTimeMillis = 1829434800000;
  view.renewPrice = Amount{40000000, "USD"};
  return view;
}

// The lines in their order, each only with what the server sent.
void Lines() {
  const PlanChangeView view = At(kPhaseReady);
  Check(LinesFor(view) == std::vector<Line>{{kToPayTodayKey, *view.amountDue, std::nullopt},
                                            {kCreditKey, *view.credit, std::nullopt},
                                            {kYearEndsKey, *view.renewPrice, view.endTimeMillis}},
        "today, what was taken off, then the year's end with its price");
  PlanChangeView noCredit = view;
  noCredit.credit.reset();
  Check(LinesFor(noCredit).size() == 2 && LinesFor(noCredit)[1].key == kYearEndsKey,
        "nothing taken off: no line about it");
  PlanChangeView noEnd = view;
  noEnd.endTimeMillis = 0;
  Check(LinesFor(noEnd).size() == 2, "no date: no line promises one");
  Check(LinesFor(PlanChangeView{}).empty(), "nothing read: no lines");
}

// One button: pays the amount shown, opens the bank's page again, or reads again.
void Commands() {
  Check(CommandFor(At(kPhaseReady)) == Command::Pay && CommandEnabled(At(kPhaseReady)), "ready: pays");
  Check(CommandFor(At(kPhasePaying)) == Command::Pay && !CommandEnabled(At(kPhasePaying)),
        "on its way: the button waits, so one click pays once");
  Check(Busy(At(kPhasePaying)), "and the ring turns");
  Check(CommandFor(At(kPhaseConfirm)) == Command::Confirm && CommandEnabled(At(kPhaseConfirm)),
        "the bank asks: the button opens its page again");
  Check(!Busy(At(kPhaseConfirm)), "with no ring: the person has something to do");
  PlanChangeView loading;
  loading.phase = std::string(kPhaseLoading);
  Check(CommandFor(loading) == Command::None && !CommandEnabled(loading) && Busy(loading), "reading: no button yet");
  PlanChangeView failed;
  failed.phase = std::string(kPhaseLoadFailed);
  failed.messageKey = std::string(kMessageNotStarted);
  Check(CommandFor(failed) == Command::TryAgain && CommandEnabled(failed) && !Busy(failed),
        "the read failed: try again");
  Check(MessageKeyFor(failed) == kMessageNotStarted, "and it says that nothing was charged");
}

// A failed payment keeps the button and says whether money moved, in the sdk's
// words; the bank's request has its own.
void Messages() {
  PlanChangeView declined = At(kPhaseReady);
  declined.messageKey = "payment_failed_not_charged";
  Check(MessageKeyFor(declined) == "payment_failed_not_charged" && CommandEnabled(declined),
        "declined: nothing charged, and it can be paid again");
  Check(MessageKeyFor(At(kPhaseReady)).empty(), "before a try: nothing to say");
  Check(MessageKeyFor(At(kPhaseConfirm)) == kBankConfirmKey, "the bank asks");
}

// The sheet closes by itself exactly when there is nothing left to do in it.
void Leaving() {
  Check(LeaveFor(At(kPhaseChanged)) == Leave::Changed, "yearly");
  Check(LeaveFor(At(kPhasePastDue)) == Leave::PastDue, "the last payment failed: its notice has the ways to pay");
  Check(LeaveFor(At(kPhaseUnavailable)) == Leave::OpenPlans, "no monthly plan any more: the plans");
  for (const std::string_view phase :
       {kPhaseNone, kPhaseLoading, kPhaseLoadFailed, kPhaseReady, kPhasePaying, kPhaseConfirm}) {
    Check(LeaveFor(At(phase)) == Leave::Stay, std::string("stays: ") + std::string(phase));
  }
}

// The bank's page opens once by itself, not at every state the sdk reports.
void TheBanksPage() {
  PlanChangeView confirm = At(kPhaseConfirm);
  confirm.confirmUrl = "https://bank.example/confirm";
  Check(OpensConfirmation(At(kPhasePaying), confirm), "as the phase begins");
  Check(!OpensConfirmation(confirm, confirm), "once");
  PlanChangeView next = confirm;
  next.confirmUrl = "https://bank.example/again";
  Check(OpensConfirmation(confirm, next), "a new page opens too");
  Check(!OpensConfirmation(At(kPhasePaying), At(kPhaseConfirm)), "no page: nothing to open");
}

}  // namespace

int main() {
  Lines();
  Commands();
  Messages();
  Leaving();
  TheBanksPage();
  std::cout << (gCases - gFailures) << "/" << gCases << " plan change checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
