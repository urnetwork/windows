// Executable spec for the upgrade sheet's checkout session shape
// (App/CheckoutSessionMode.h): an embedded session is redirect_on_completion
// "never" and opens on the inline bridge url, so the payment hands back from
// Stripe's onComplete; a hosted session leaves redirect_on_completion unset.
// The desktop card form test's arm picks the first leg of a card purchase.
//
//   c++ -std=c++20 -I ../src/App checkout-session-mode-tests.cpp -o /tmp/checkout-session-mode-tests && /tmp/checkout-session-mode-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "CheckoutSessionMode.h"

using urnw::CardFormFirst;
using urnw::CardFormFirstFor;
using urnw::CheckoutSessionModeFor;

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

void CheckEq(const std::string& want, const std::string& got, const std::string& what) {
  Check(want == got, what + ": want \"" + want + "\", got \"" + got + "\"");
}

}  // namespace

int main() {
  // embedded: Stripe completes through onComplete, never the return_url
  const auto embedded = CheckoutSessionModeFor(true);
  CheckEq("embedded", embedded.uiMode, "embedded ui_mode");
  CheckEq("never", embedded.redirectOnCompletion, "embedded redirect_on_completion");
  Check(embedded.inlineBridge, "embedded opens the inline bridge url (onComplete hand-back)");

  // hosted: the browser checkout, unchanged
  const auto hosted = CheckoutSessionModeFor(false);
  CheckEq("hosted", hosted.uiMode, "hosted ui_mode");
  CheckEq("", hosted.redirectOnCompletion, "hosted redirect_on_completion");
  Check(!hosted.inlineBridge, "hosted does not open the bridge");

  // the desktop card form test (desktop_card_checkout_1): only the
  // hosted_checkout arm opens the browser first
  CheckEq("purchase.desktop_card", urnw::kCardFormExperimentSurface, "card form surface");
  Check(CardFormFirstFor("hosted_checkout", true) == CardFormFirst::Hosted,
        "hosted_checkout opens hosted Checkout first with a web view");
  Check(CardFormFirstFor("hosted_checkout", false) == CardFormFirst::Hosted,
        "hosted_checkout opens hosted Checkout without a web view");
  Check(CardFormFirstFor("control", true) == CardFormFirst::PaySheet, "control keeps the pay sheet");
  Check(CardFormFirstFor("", true) == CardFormFirst::PaySheet,
        "no assignment (a draft, a stopped test, an older server) keeps the pay sheet");
  Check(CardFormFirstFor("holdout", true) == CardFormFirst::PaySheet,
        "an arm this build does not know keeps the pay sheet");
  Check(CardFormFirstFor("Hosted_Checkout", true) == CardFormFirst::PaySheet,
        "the arm's name is matched exactly");
  // without the WebView2 runtime every purchase goes to the browser, as before
  Check(CardFormFirstFor("control", false) == CardFormFirst::Hosted, "control without a web view");
  Check(CardFormFirstFor("", false) == CardFormFirst::Hosted, "unassigned without a web view");

  std::cout << (gCases - gFailures) << "/" << gCases << " checkout session mode cases passed\n";
  return gFailures == 0 ? 0 : 1;
}
