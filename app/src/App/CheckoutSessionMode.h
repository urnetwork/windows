// The upgrade sheet's checkout session shape (BalanceSheets.cpp).
//
// WinRT/SDK-free so tools/checkout-session-mode-tests.cpp runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw {

// The checkout session the upgrade sheet asks Stripe for, and how its page
// hands control back. The strings are the SDK's (urnet::StripeUiModeEmbedded,
// urnet::StripeUiModeHosted, urnet::StripeRedirectOnCompletionNever).
//
// Embedded sessions are "never": Stripe fires onComplete on the ur.io/checkout
// bridge instead of redirecting the webview through the server's return_url,
// and the bridge hands back from that callback only when its url says the
// session is "never" (urnet::buildInlineCheckoutBridgeUrl). The two go
// together: a "never" session on the plain bridge url would finish with no
// hand-back. Hosted sessions run in the browser and leave
// redirect_on_completion unset.
struct CheckoutSessionMode {
  std::string uiMode;
  // empty: redirect_on_completion stays unset
  std::string redirectOnCompletion;
  // open the session with urnet::buildInlineCheckoutBridgeUrl
  bool inlineBridge = false;
};

inline CheckoutSessionMode CheckoutSessionModeFor(bool embedded) {
  if (embedded) {
    return {"embedded", "never", true};
  }
  return {"hosted", "", false};
}

// The desktop card form test (config main/onboarding.yml
// desktop_card_checkout_1): the plan response's assignment on this surface
// says which card form a card purchase opens first. The server stamps the
// purchase's events with the same arm. Linux UpgradeSheet parity.
inline constexpr const char* kCardFormExperimentSurface = "purchase.desktop_card";
// the arm that opens Stripe's hosted Checkout in the system browser first
inline constexpr const char* kCardFormHostedCheckout = "hosted_checkout";

// The first leg of a card purchase.
enum class CardFormFirst {
  // the in-app pay sheet in a WebView2 (then the embedded checkout bridge,
  // then a hosted session, as each leg falls back)
  PaySheet,
  // a hosted Checkout session in the system browser
  Hosted,
};

// Only the hosted_checkout arm opens hosted Checkout first: the control
// arm, an arm this build does not know, a paused arm (the server serves it as
// control) and no assignment (a draft or stopped test, an older server) keep
// the pay sheet.
inline bool CardFormHostedFirst(const std::string& variant) {
  return variant == kCardFormHostedCheckout;
}

// The first leg for the arm. Without the WebView2 runtime every purchase goes
// to the browser, as before the test.
inline CardFormFirst CardFormFirstFor(const std::string& variant, bool webViewAvailable) {
  if (CardFormHostedFirst(variant)) return CardFormFirst::Hosted;
  return webViewAvailable ? CardFormFirst::PaySheet : CardFormFirst::Hosted;
}

}  // namespace urnw
