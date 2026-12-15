// Executable spec for what the sign-in screen does around a keyed sign-in
// call (App/SignInCalls.h): when a window activation enables its buttons
// again, and the line of a code sign-in whose call failed. Run on any host
// with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sign-in-calls-tests.cpp -o /tmp/sign-in-calls-tests && /tmp/sign-in-calls-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "SignInCalls.h"

using namespace urnw::signin;
namespace apierror = urnw::apierror;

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

void TestAnActivationEndsABrowserFlow() {
  Check(ReenableOnActivation(true, false),
        "a browser flow the person may have closed: coming back enables the buttons");
  Check(!ReenableOnActivation(false, false), "nothing turned them off: nothing to do");
}

std::string KeyOf(const char* key) { return key ? key : "(the page's words)"; }

void TestAKeyedCallKeepsTheButtonsOff() {
  Check(!ReenableOnActivation(true, true),
        "a keyed sign-in call that runs keeps the buttons off when the window comes back");
}

void TestACodeSignInWhoseOutcomeIsUnknown() {
  Check(KeyOf(CodeSignInFailureKey(apierror::kOutcomeUnknown)) == "auth_code_outcome_unknown",
        "a code sign-in whose outcome is unknown asks for a new code");
  Check(KeyOf(CodeSignInFailureKey(apierror::kInProgress)) == "auth_code_outcome_unknown",
        "one in progress: the same");
  Check(KeyOf(CodeSignInFailureKey(apierror::kRetryShortly)) == apierror::kBusyKey &&
            KeyOf(CodeSignInFailureKey(apierror::kNotSent)) == apierror::kSignInAgainKey,
        "busy, and sign in again");
}

void TestACodeSignInsPlainFailure() {
  Check(CodeSignInFailureKey("") == nullptr, "no failure: the page's words for the answer");
  Check(CodeSignInFailureKey(apierror::kFailed) == nullptr, "failed: the page's words (auth_code_error)");
}

// A wallet challenge whose call failed: what it hands on is something the
// screens word (a refusal's own words are the server's, apart from this).
void TestAWalletChallengeHandsOnSomething() {
  const std::string text = WalletChallengeError("synthetic call failure", apierror::kFailed);
  Check(!text.empty(), "a failed wallet challenge hands on an error");
}

}  // namespace

int main() {
  TestAnActivationEndsABrowserFlow();
  TestAKeyedCallKeepsTheButtonsOff();
  TestACodeSignInWhoseOutcomeIsUnknown();
  TestACodeSignInsPlainFailure();
  TestAWalletChallengeHandsOnSomething();
  std::cout << (gCases - gFailures) << "/" << gCases << " sign-in call checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
