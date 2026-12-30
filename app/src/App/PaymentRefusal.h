// What the app's own payment screens say when the server refuses: the upgrade
// sheet's hosted checkout session (BalanceSheets.cpp UpgradeSheet::RequestSession,
// POST /stripe/create-checkout-session), the upgrade sheet's card payment
// report (made and kept by SubscriptionBalanceStore::ReportCardPayment, POST
// /subscription/verify-stripe-checkout) and Manage subscription in Settings (SettingsPage.cpp
// SettingsPage::OpenCustomerPortal, POST /stripe/customer-portal).
// The rule is ur.io's (src/lib/paymentFailure.js):
//
// - a code with a line of its own reads that line alone, in the reader's
//   language (already_subscribed, plan_unavailable and checkout_unavailable
//   from a checkout; incorrect_cvc and card_declined from the card payment
//   report; no_customer and store_unavailable from the billing portal)
// - invalid_request (a defect of this app's request) and start_failed (a start
//   to try again) read the screen's own line alone
// - a yearly trial that didn't start (trial_used, trial_needs_card) reads its
//   own line (TrialRefusalTextFor), where the sheet can't ask whether to
//   subscribe now (TrialQuestion.h)
// - any other code, or none (an older server), reads the screen's own line
//   with the server's English words under it
//
// The refusal's code is error.code as the server sent it (connect's
// PurchaseError and SubscriptionError), kept by the sdk's
// urnet::StripeCreateCheckoutSessionError, urnet::OnboardingError (the card
// payment report's) and urnet::StripeCreateCustomerPortalError; codes compare
// exactly. A guest's guest_sign_in_required never gets here: the upgrade sheet
// sends a guest to the add-sign-in flow first (GuestConversion.h
// PurchaseRefusalFor). A failure with no answer from the server (the sdk's
// err) is not a refusal: each screen words it by the call's kind
// (CallFailureWords.h, and the crypto invoice's below), never its text.
//
// The screen's own line of a payment says whether money moved (owner
// 2026-12-22): kPaymentNotChargedKey when certainly none did, which holds for
// every refused start, kPaymentOutcomeUnknownKey when the app cannot know, and
// kCheckoutStartUnknownKey for a start without an answer.
//
// WinRT/SDK-free so tools/payment-refusal-tests.cpp runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "ApiErrorKind.h"

namespace urnw {

// A Stripe yearly trial whose card failed its CVC check when it was attached
// (the sdk's urnet::PurchaseErrorCodeIncorrectCvc): no trial, no Pro, and the
// card was detached, so it is never charged. A new payment form tries again.
inline constexpr std::string_view kPurchaseErrorCodeIncorrectCvc = "incorrect_cvc";
// A Stripe trial whose card the bank declined at the trial's card check (a
// temporary authorization, released at once; owner 2026-11-30; the sdk's
// urnet::PurchaseErrorCodeCardDeclined): no trial, no Pro, nothing charged.
// Another card tries again, as for incorrect_cvc.
inline constexpr std::string_view kPurchaseErrorCodeCardDeclined = "card_declined";
// A Stripe yearly trial that didn't start: its card or its account already had
// one, or the way to pay is no card (owner 2026-12-22; the sdk's
// urnet::PurchaseErrorCodeTrialUsed and urnet::PurchaseErrorCodeTrialNeedsCard).
// Nothing was charged, and the same card can subscribe without the free days.
inline constexpr std::string_view kPurchaseErrorCodeTrialUsed = "trial_used";
inline constexpr std::string_view kPurchaseErrorCodeTrialNeedsCard = "trial_needs_card";

// The payment certainly failed and nothing was charged.
inline constexpr const char* kPaymentNotChargedKey = "payment_failed_not_charged";
// The payment was made or sent and no answer says how it ended: money may have
// moved, so the line asks to look at the plan before paying again.
inline constexpr const char* kPaymentOutcomeUnknownKey = "payment_outcome_unknown";
// A checkout or invoice start without an answer: nothing was shown to pay, so
// nothing was charged, and a new start is safe.
inline constexpr const char* kCheckoutStartUnknownKey = "site_payment_error_outcome_unknown";

// The words for a refusal: the store key of the line, and the server's words
// to show under it ("" for none). With no key the server's words are the line.
struct PaymentRefusalText {
  std::string key;
  std::string detail;
};

// `screenKey` is the screen's own line, for a refusal without a line of its own.
inline PaymentRefusalText PaymentRefusalTextFor(std::string_view code,
                                                const std::string& serverMessage,
                                                std::string_view screenKey) {
  if (code == "already_subscribed") return {"site_payment_error_already_subscribed", ""};
  if (code == "plan_unavailable") return {"site_payment_error_plan_unavailable", ""};
  if (code == "checkout_unavailable") return {"checkout_error_unavailable", ""};
  if (code == kPurchaseErrorCodeIncorrectCvc) return {"checkout_error_incorrect_cvc", ""};
  if (code == kPurchaseErrorCodeCardDeclined) return {"checkout_error_card_declined", ""};
  if (code == "no_customer") return {"site_subscription_error_no_customer", ""};
  if (code == "store_unavailable") return {"site_subscription_error_store_unavailable", ""};
  if (code == "invalid_request" || code == "start_failed") return {std::string(screenKey), ""};
  return {std::string(screenKey), serverMessage};
}

// The same for the sdk's refusal (a urnet::*Error with an optional code beside
// its message), as the screens read it.
template <typename SdkError>
PaymentRefusalText PaymentRefusalTextFor(const SdkError& error, std::string_view screenKey) {
  return PaymentRefusalTextFor(error.code.value_or(std::string()), error.message, screenKey);
}

// A trial that didn't start took no money, so it never reads the line of a
// payment whose end is unknown: its own line (`trialKey`, the sdk's
// urnet::stripeTrialRefusalKey, "" for none), else the server's words alone,
// which say so too, else that nothing was charged. nullopt for another refusal.
inline std::optional<PaymentRefusalText> TrialRefusalTextFor(std::string_view code,
                                                             const std::string& serverMessage,
                                                             const std::string& trialKey) {
  if (!trialKey.empty()) return PaymentRefusalText{trialKey, ""};
  if (code != kPurchaseErrorCodeTrialUsed && code != kPurchaseErrorCodeTrialNeedsCard) return std::nullopt;
  if (serverMessage.empty()) return PaymentRefusalText{kPaymentNotChargedKey, ""};
  return PaymentRefusalText{"", serverMessage};
}

// What the screen shows: the line in the reader's language, and the server's
// words on the line under it when there are any.
inline std::wstring PaymentRefusalMessage(std::wstring line, std::wstring_view detail) {
  if (detail.empty()) return line;
  if (line.empty()) return std::wstring(detail);
  line += L"\n";
  line += detail;
  return line;
}

// ---- the card payment report ------------------------------------------------
// The balance store reports a finished card payment by its Stripe id (the
// sdk's Api::reportStripePurchase) and is called back once, with the server's
// last answer. An answer that carries an error is a refusal unless it is a
// credit, whatever its status (CardPaymentReport.h CardReportOutcomeFor, the
// Linux app's rule; the sdk stops asking at such an answer): the server will
// never credit the purchase, and says why (incorrect_cvc or card_declined
// today, beside status invalid). Each of those reads its own line; any other
// code reads the screen's own line with the server's words under it: the person
// has paid, so that line is kPaymentOutcomeUnknownKey.
//
// The words for the error the sdk's answer carries (a
// urnet::VerifyStorePurchaseResult, with an optional urnet::OnboardingError
// beside its status), or none when it carries none. `trialKey` is the answer's
// urnet::stripeTrialRefusalKey.
template <typename SdkResult>
std::optional<PaymentRefusalText> PurchaseReportRefusalFor(const SdkResult& result,
                                                           std::string_view screenKey,
                                                           const std::string& trialKey = std::string()) {
  if (!result.error) return std::nullopt;
  if (auto trial = TrialRefusalTextFor(result.error->code.value_or(std::string()), result.error->message, trialKey)) {
    return trial;
  }
  return PaymentRefusalTextFor(*result.error, screenKey);
}

// ---- the crypto invoice ------------------------------------------------------
// The sdk's crypto invoice controller ends a start or a requote that did not
// go through with its state's error_code and error_message
// (urnet::CryptoInvoiceState; CryptoPaySdk.h). The upgrade sheet shows it
// under the invoice (CryptoPayViews.cpp) and when a start fails
// (BalanceSheets.cpp UpgradeSheet::RefuseCryptoStart, CryptoStartFailureTextFor
// below).
//
// A start or requote whose call failed carries the call's kind as its code
// (the sdk's ApiErrorKind*, ApiErrorKind.h), and its message is the call's
// own text, Go's or a response body: the log's, never shown (owner decision
// 5, 2026-12-15). So each kind reads a line alone:
//   - outcome_unknown, in_progress: the invoice may have opened. Starting
//     again returns the open invoice for the same coin and plan (the server
//     reuses it), so the line says so (crypto_invoice_outcome_unknown).
//   - retry_shortly: busy; not_sent: sign in again; failed: the screen's line.
// No code with a message is an answer that could not be read: the screen's
// line, without the message. Every other code is the server's refusal, by the
// rule above with the screen's own line, something_went_wrong.
inline constexpr const char* kCryptoInvoiceOutcomeUnknownKey = "crypto_invoice_outcome_unknown";

inline PaymentRefusalText CryptoInvoiceFailureTextFor(std::string_view code,
                                                      const std::string& message) {
  constexpr std::string_view screenKey = "something_went_wrong";
  if (code.empty() || code == apierror::kFailed) return {std::string(screenKey), ""};
  if (apierror::MayHaveTakenEffect(code)) return {kCryptoInvoiceOutcomeUnknownKey, ""};
  if (const char* shared = apierror::SharedKeyFor(code)) return {shared, ""};
  return PaymentRefusalTextFor(code, message, screenKey);
}

// The same for the invoice's start, before there is anything to pay: a refusal
// without a line of its own says that nothing was charged, and so does a start
// whose answer never came or could not be read. A requote (above) keeps
// something_went_wrong: coins sent to the invoice still count.
inline PaymentRefusalText CryptoStartFailureTextFor(std::string_view code,
                                                    const std::string& message) {
  if (code.empty() || code == apierror::kFailed) return {kCheckoutStartUnknownKey, ""};
  if (apierror::MayHaveTakenEffect(code)) return {kCryptoInvoiceOutcomeUnknownKey, ""};
  if (const char* shared = apierror::SharedKeyFor(code)) return {shared, ""};
  return PaymentRefusalTextFor(code, message, kPaymentNotChargedKey);
}

// A refusal of the card itself ends the attempt wherever it is answered: the
// sheet shows it with Try again instead of falling through to its next
// checkout stage (payment sheet, then embedded checkout, then hosted), which
// would only ask for a card again without saying why. Only the card payment
// report answers one today (incorrect_cvc, card_declined); the payment sheet
// and checkout session read it too, so a stage never swallows it.
inline bool PaymentRefusalEndsAttempt(std::string_view code) {
  return code == kPurchaseErrorCodeIncorrectCvc || code == kPurchaseErrorCodeCardDeclined;
}

}  // namespace urnw
