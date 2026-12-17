// The sdk's side of ApiErrorKind.h: the one place that asks the sdk for a
// call's kind, and that holds the app's copies of the kinds equal to the
// sdk's.
//
// Classify in the callback (sdk API-FOR-APPS section 1, "C ABI"): the bridge
// resolves an error's text back to the Go error it handed out only while it
// still keeps it, so FailureOf runs on the sdk's thread as the callback runs,
// and the UI thread gets its ApiFailure, never `err`. Pass the callback's own
// `err`: a string the app built or prefixed has no kind.
//
// Header-only and WinRT-free. It needs the generated urnetwork_sdk.hpp, so it
// builds only where the sdk header is (the app, and a spec given
// URNETWORK_SDK_INCLUDE). Nothing here calls into the sdk but the classifier.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <urnetwork_sdk.hpp>

#include "ApiErrorKind.h"

static_assert(std::string_view(urnet::ApiErrorKindOutcomeUnknown) ==
              urnw::apierror::kOutcomeUnknown);
static_assert(std::string_view(urnet::ApiErrorKindInProgress) == urnw::apierror::kInProgress);
static_assert(std::string_view(urnet::ApiErrorKindNotSent) == urnw::apierror::kNotSent);
static_assert(std::string_view(urnet::ApiErrorKindRetryShortly) ==
              urnw::apierror::kRetryShortly);
static_assert(std::string_view(urnet::ApiErrorKindFailed) == urnw::apierror::kFailed);
static_assert(std::string_view(urnet::RecheckOutcomeDone) == urnw::apierror::kRecheckDone);
static_assert(std::string_view(urnet::RecheckOutcomeNotDone) == urnw::apierror::kRecheckNotDone);
static_assert(std::string_view(urnet::RecheckOutcomeUnknown) == urnw::apierror::kRecheckUnknown);

namespace urnw::apierror {

// A generated field that the wire may omit is a std::optional; these read
// either shape, so a field's optionality is the wrapper's business.
inline std::string StringOf(std::string const& value) { return value; }
inline std::string StringOf(std::optional<std::string> const& value) {
  return value.value_or(std::string());
}
inline int64_t MillisOf(int64_t value) { return value; }
inline int64_t MillisOf(std::optional<int64_t> const& value) { return value.value_or(0); }

// The kind and the server's wait of a callback's `err`; no failure for none.
inline ApiFailure FailureOf(std::optional<std::string> const& err) {
  if (!err) return ApiFailure{};
  return ApiFailure{.kind = urnet::apiErrorKindFor(err),
                    .retryAfterMillis = urnet::apiErrorRetryAfterMillisFor(err)};
}

// The call's own failure that a re-check helper's answer carries
// (urnet::AuthEmailChangeRecheck and its siblings): "" when the server
// answered.
template <class Recheck>
ApiFailure FailureOfRecheck(Recheck const& recheck) {
  return ApiFailure{.kind = StringOf(recheck.error_kind),
                    .retryAfterMillis = MillisOf(recheck.retry_after_millis)};
}

}  // namespace urnw::apierror
