// Executable spec for what the upgrade sheet says when its checkout page fails
// (App/CheckoutBridgeError.h): the checkout page's codes this app knows read in
// its own words, and any other failure says whether money moved, with the
// page's text under it.
//
//   c++ -std=c++20 -I ../src/App checkout-bridge-error-tests.cpp -o /tmp/checkout-bridge-error-tests && /tmp/checkout-bridge-error-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "CheckoutBridgeError.h"

using urnw::CheckoutFailureText;
using urnw::CheckoutFailureTextFor;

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
  const std::string english = "The page's English text.";

  // the page's codes (urnet::CheckoutBridgeError*) this app says in its own words
  struct Expected {
    const char* code;
    const char* key;
  };
  for (const Expected& c : {
           Expected{"checkout_unavailable", "checkout_error_unavailable"},
           Expected{"stripe_unavailable", "checkout_error_payment_form_unavailable"},
       }) {
    const CheckoutFailureText text = CheckoutFailureTextFor(c.code, english, /*payPage=*/false);
    CheckEq(c.key, text.key, std::string("the key for ") + c.code);
    CheckEq("", text.pageText, std::string("no page text for ") + c.code);
  }

  // the page's other failures, a code this app does not know, a page before the
  // codes (-1) or no code: the checkout page fails only before its form is up,
  // so nothing was charged, with the page's text under it when it has one (the
  // page's text alone didn't say whether money was taken)
  for (const char* code : {"invalid_request", "checkout_error", "checkout_paused", "-1", ""}) {
    for (const std::string& message : {english, std::string()}) {
      if (std::string(code).empty() && message.empty()) continue;
      const CheckoutFailureText text = CheckoutFailureTextFor(code, message, /*payPage=*/false);
      CheckEq("payment_failed_not_charged", text.key, std::string("the line for \"") + code + "\"");
      CheckEq(message, text.pageText, std::string("the page's text for \"") + code + "\"");
    }
  }

  // the pay page's failure, which has no code: its form was up, so the app
  // cannot know
  for (const std::string& message : {english, std::string()}) {
    const CheckoutFailureText text = CheckoutFailureTextFor("", message, /*payPage=*/true);
    CheckEq("payment_outcome_unknown", text.key, "the pay page's line");
    CheckEq(message, text.pageText, "the pay page's text");
  }

  // a hand-back that names no failure: this app could not read it, so it cannot
  // say that nothing was charged
  CheckEq("payment_outcome_unknown", CheckoutFailureTextFor("", "", /*payPage=*/false).key,
          "a hand-back without a code and a text");

  CheckEq("checkout_error_unavailable",
          CheckoutFailureTextFor("checkout_unavailable", "", /*payPage=*/false).key,
          "a known code without a text");

  std::cout << (gCases - gFailures) << "/" << gCases << " checkout bridge error checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
