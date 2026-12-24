// What the upgrade sheet says when its checkout page fails
// (BalanceSheets.cpp UpgradeSheet::HandleCheckoutCallback).
//
// The ur.io checkout page hands a failure back as
// urnetwork://checkout?errorCode=<code>&errorMessage=<its English text>, and the
// SDK's urnet::parseCheckoutRedirect passes the code on as sent
// (CheckoutRedirect::ErrorCode, one of urnet::CheckoutBridgeError*). A code
// this app knows reads in its own words; any other failure says whether money
// moved (owner 2026-12-22), with the page's text, which says what happened,
// under it (the page's invalid_request and checkout_error, a code this app does
// not know, and the -1 of pages before the codes). The checkout page fails only
// before its form is up: nothing was charged. The pay page keeps its failures
// to itself today; one that hands a failure back after its form was up leaves
// the charge unknown, and so does a hand-back that names no failure at all (a
// link this app could not read).
//
// WinRT/SDK-free so tools/checkout-bridge-error-tests.cpp runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

#include "PaymentRefusal.h"

namespace urnw {

// The words for a failed hand-back: a store key, and the page's own text to
// show under it ("" for none).
struct CheckoutFailureText {
  std::string key;
  std::string pageText;
};

inline CheckoutFailureText CheckoutFailureTextFor(std::string_view code,
                                                  const std::string& errorMessage,
                                                  bool payPage) {
  if (code == "checkout_unavailable") return {"checkout_error_unavailable", ""};
  if (code == "stripe_unavailable") return {"checkout_error_payment_form_unavailable", ""};
  const bool unknown = payPage || (code.empty() && errorMessage.empty());
  return {unknown ? kPaymentOutcomeUnknownKey : kPaymentNotChargedKey, errorMessage};
}

}  // namespace urnw
