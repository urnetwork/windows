// Executable spec for what the Windows app shows for the product-updates email
// opt-in (App/ProductUpdatesPresentation.h, owner 2026-11-30): the words for the
// sdk's codes on the Settings row, and the state a change's answer rebuilds the
// row from. The rules themselves (what the row shows, whether an address may
// go, what a change sends, the one-time prompt) are the sdk's, tested there.
// Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App product-updates-tests.cpp -o /tmp/product-updates-tests && /tmp/product-updates-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "ProductUpdatesPresentation.h"

using namespace urnw::productupdates;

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
  TestTheField();
  std::cout << (gCases - gFailures) << "/" << gCases << " product-updates checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
