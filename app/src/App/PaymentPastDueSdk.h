// The sdk's side of "Update payment method" (PaymentPastDue.h): the one place
// that reads the answer of the auth code the action asks for. The notice
// itself is the sdk's subscription state (SubscriptionStateSdk.h), and no
// source reads the balance's payment_past_due. The wire's update_payment_url is
// never read: the action's url comes from pastdue::kManageSubscriptionUrl.
//
// Header-only and WinRT-free. It needs the generated urnetwork_sdk.hpp (and
// nlohmann/json), so tools/payment-past-due-tests.cpp builds it against the
// generated header (URNETWORK_SDK_INCLUDE, the vendored
// app/third_party/urnetwork-sdk/<arch>, or the sdk checkout beside this
// repository). That pins every field name and type read below to the wrapper.
// Nothing here calls the C ABI, so the spec links without the sdk library.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>

#include <urnetwork_sdk.hpp>

#include "PaymentPastDue.h"

namespace urnw::pastdue {

// The request for the action's one-time code: one use within five minutes.
inline urnet::AuthCodeCreateArgs UpdatePaymentAuthCodeArgs() {
  urnet::AuthCodeCreateArgs args;
  args.duration_minutes = kAuthCodeDurationMinutes;
  args.uses = kAuthCodeUses;
  return args;
}

// The code authCodeCreate answered with, or "" when there is none: a failure
// with no answer from the server (`err`), the server's refusal (the auth-code
// limit among them), or an answer without a code. "" opens the bare url
// (UpdatePaymentUrl), and ur.io asks the user to sign in.
inline std::string AuthCodeFromSdk(const std::optional<urnet::AuthCodeCreateResult>& result,
                                   const std::optional<std::string>& err) {
  if (err || !result || result->error || !result->auth_code) return std::string();
  return *result->auth_code;
}

}  // namespace urnw::pastdue
