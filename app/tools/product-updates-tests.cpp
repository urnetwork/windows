// Executable spec for what the Windows app shows for the product-updates email
// opt-in (App/ProductUpdatesPresentation.h, owner 2026-11-30): the words for the
// sdk's codes on the Settings row, the state a change's answer rebuilds the row
// from, and what both rows do with a change whose call failed, by the sdk's
// kind of the failure (the windows audit's WIN-10). The rules themselves (what
// the row shows, whether an address may go, what a change sends, the one-time
// prompt) are the sdk's, tested there.
// Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App product-updates-tests.cpp -o /tmp/product-updates-tests && /tmp/product-updates-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>

#include "ProductUpdatesPresentation.h"

using namespace urnw::productupdates;
namespace apierror = urnw::apierror;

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

bool Is(const char* key, const std::string& want) { return key != nullptr && want == key; }

void TestTheRefusalLines() {
  Check(ErrorKeyFor("") == nullptr, "error: no refusal, no line");
  Check(ErrorKeyFor(kErrorEmailLogin) == nullptr, "error: email_login just rebuilds the row");
  Check(Is(ErrorKeyFor(kErrorEmpty), "product_updates_email_empty"), "error: no address asks for one");
  Check(Is(ErrorKeyFor(kErrorInvalid), "email_change_invalid_email"),
        "error: an address that is not one says so");
  Check(Is(ErrorKeyFor(kErrorRateLimited), "product_updates_email_rate_limited"),
        "error: too many links lately says to try later");
  Check(Is(ErrorKeyFor(kErrorFailed), "product_updates_email_failed"), "error: a failure did not save");
  Check(Is(ErrorKeyFor("a_code_from_a_later_server"), "product_updates_email_failed"),
        "error: a code this app has no words for did not save");
  Check(Is(ErrorKeyFor(kErrorOutcomeUnknown), "product_updates_email_outcome_unknown"),
        "error: an unknown outcome says it couldn't confirm, never that it did not save");
  Check(Is(ErrorKeyFor(kErrorNotSent), "api_error_sign_in_again"),
        "error: a change not sent asks to sign in again");
  Check(Is(ErrorKeyFor(kErrorRetryShortly), "api_error_busy"), "error: a busy server says so");
}

void TestTheStatusLines() {
  Check(Is(StatusKeyFor(true, false), "product_updates_email_pending"),
        "status: the confirmation waits for its click");
  Check(Is(StatusKeyFor(false, true), "product_updates_email_confirmed"),
        "status: the address confirmed");
  Check(StatusKeyFor(false, false) == nullptr, "status: off, no status line");
}

void TestTheAnswers() {
  ChangeAnswer answer = AnswerFor(false, false, "");
  Check(answer.rebuild == Rebuild::AsItWas && !answer.reread &&
            Is(answer.errorKey, "product_updates_email_failed"),
        "answer: the server not reached puts the toggle back and says it did not save");

  answer = AnswerFor(true, true, "");
  Check(answer.rebuild == Rebuild::FromAnswer && !answer.reread && answer.errorKey == nullptr,
        "answer: the state after the change rebuilds the row");
  answer = AnswerFor(true, true, kErrorRateLimited);
  Check(answer.rebuild == Rebuild::FromAnswer && !answer.reread &&
            Is(answer.errorKey, "product_updates_email_rate_limited"),
        "answer: a refusal with the state rebuilds from it and says why");
  answer = AnswerFor(true, true, kErrorEmailLogin);
  Check(answer.rebuild == Rebuild::FromAnswer && !answer.reread && answer.errorKey == nullptr,
        "answer: email_login rebuilds the row with no line");

  answer = AnswerFor(true, false, kErrorFailed);
  Check(answer.rebuild == Rebuild::AsItWas && answer.reread &&
            Is(answer.errorKey, "product_updates_email_failed"),
        "answer: a refusal without the state puts the toggle back and reads the row");
  answer = AnswerFor(true, false, kErrorInvalid);
  Check(answer.rebuild == Rebuild::AsItWas && answer.reread &&
            Is(answer.errorKey, "email_change_invalid_email"),
        "answer: the server's invalid without the state puts the toggle back");
  answer = AnswerFor(true, false, "");
  Check(answer.rebuild == Rebuild::Keep && answer.reread && answer.errorKey == nullptr,
        "answer: a change with nothing to show reads the row");
}

// The root cause of WIN-10: a change whose call ended with no answer was put
// back and worded as failed, though it may have saved, so the row showed the
// old state and a retry mailed a second link.
void TestAChangeWhoseCallFailed() {
  for (const char* kind : {apierror::kOutcomeUnknown, apierror::kInProgress}) {
    const ChangeAnswer answer = AnswerFor(false, false, "", kind);
    Check(answer.rebuild == Rebuild::Keep && answer.reread && answer.unconfirmed &&
              Is(answer.errorKey, "product_updates_email_outcome_unknown"),
          std::string("answer: ") + kind +
              " keeps the row, reads it again and says it couldn't confirm the change");
  }
  ChangeAnswer answer = AnswerFor(false, false, "", apierror::kNotSent);
  Check(answer.rebuild == Rebuild::AsItWas && !answer.reread && !answer.unconfirmed &&
            Is(answer.errorKey, "api_error_sign_in_again"),
        "answer: a change not sent puts the toggle back and asks to sign in again");
  answer = AnswerFor(false, false, "", apierror::kRetryShortly);
  Check(answer.rebuild == Rebuild::AsItWas && !answer.reread && !answer.unconfirmed &&
            Is(answer.errorKey, "api_error_busy"),
        "answer: a busy server puts the toggle back and says so");
  answer = AnswerFor(false, false, "", apierror::kFailed);
  Check(answer.rebuild == Rebuild::AsItWas && !answer.reread && !answer.unconfirmed &&
            Is(answer.errorKey, "product_updates_email_failed"),
        "answer: a plain failure puts the toggle back and says it did not save");
  answer = AnswerFor(true, false, "", apierror::kOutcomeUnknown);
  Check(answer.rebuild == Rebuild::Keep && !answer.unconfirmed && answer.errorKey == nullptr,
        "answer: a kind with an answer is the answer's");

  Check(!UnconfirmedAfterReread(true, true) && !UnconfirmedAfterReread(false, false),
        "reread: a read that shows the change confirms it");
  Check(UnconfirmedAfterReread(true, false) && UnconfirmedAfterReread(false, true),
        "reread: a read that shows the other state leaves it unconfirmed");
  Check(UnconfirmedAfterReread(true, std::nullopt), "reread: a read that failed confirms nothing");
}

void TestThePlainTick() {
  TickAnswer answer = TickAnswerFor(true, "");
  Check(!answer.snapBack && !answer.reread && answer.lineKey == nullptr,
        "tick: a change that went through says nothing");
  for (const char* kind : {apierror::kOutcomeUnknown, apierror::kInProgress}) {
    answer = TickAnswerFor(false, kind);
    Check(!answer.snapBack && answer.reread &&
              Is(answer.lineKey, "product_updates_email_outcome_unknown"),
          std::string("tick: ") + kind +
              " keeps the switch, reads the tick again and says it couldn't confirm");
  }
  answer = TickAnswerFor(false, apierror::kNotSent);
  Check(answer.snapBack && !answer.reread && Is(answer.lineKey, "api_error_sign_in_again"),
        "tick: a change not sent snaps back and asks to sign in again");
  answer = TickAnswerFor(false, apierror::kRetryShortly);
  Check(answer.snapBack && !answer.reread && Is(answer.lineKey, "api_error_busy"),
        "tick: a busy server snaps back and says so");
  answer = TickAnswerFor(false, apierror::kFailed);
  Check(answer.snapBack && !answer.reread && Is(answer.lineKey, "couldnt_update_preferences"),
        "tick: a plain failure snaps back and says it couldn't update");
  answer = TickAnswerFor(false, "");
  Check(answer.snapBack && !answer.reread && Is(answer.lineKey, "couldnt_update_preferences"),
        "tick: no result, no failure: snaps back and says it couldn't update");
}

void TestTheField() {
  Check(KeepsTypedEmail(false, true), "field: a rebuild keeps what is typed while off");
  Check(!KeepsTypedEmail(false, false), "field: an untouched field shows the address on file");
  Check(!KeepsTypedEmail(true, true), "field: while on, the field shows the address on file");
  Check(EmailEditable(false, false), "field: editable while off");
  Check(!EmailEditable(true, false), "field: read-only while on");
  Check(!EmailEditable(false, true), "field: read-only while a change is out");
}

}  // namespace

int main() {
  TestTheRefusalLines();
  TestTheStatusLines();
  TestTheAnswers();
  TestAChangeWhoseCallFailed();
  TestThePlainTick();
  TestTheField();
  std::cout << (gCases - gFailures) << "/" << gCases << " product-updates checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
