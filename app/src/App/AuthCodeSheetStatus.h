// The line under Settings' "Create auth code" (SettingsSheets.cpp
// AuthCodeSheet), for the answer of authCodeCreate: the auth code limit's own
// line, a failure, or none for a code to show. SDK-free, so
// tools/call-failure-words-tests.cpp runs it on any host.
//
// authCodeCreate is keyed (server routeidempotency/routes.go): a create
// whose outcome is unknown may have made a code that was never shown. Making
// another is harmless (an unused code expires on its own, and the account
// may hold 500), so the line says it couldn't confirm and to make another.
// The call's own text, Go's or a response body, is never the line (owner
// decision 5, 2026-12-15); a refusal shows the server's words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "CallFailureWords.h"

namespace urnw::authcode {

// "Auth code limit reached. Try again later.": asked too often, which is not a
// failure of the call
inline constexpr const char* kLimitKey = "site_app_auth_code_limit";
// the sheet's own line for a create that failed
inline constexpr const char* kScreenKey = "auth_code_error";
// a create that may have made a code: make another
inline constexpr const char* kOutcomeUnknownKey = "auth_code_create_outcome_unknown";

// `limitExceeded` is the refusal's auth_code_limit_exceeded; `hasCode` the
// answer carries a code.
inline callwords::Words StatusFor(callwords::CallAnswer const& answer, bool limitExceeded,
                                  bool hasCode) {
  if (limitExceeded) return callwords::Words{.failed = true, .key = kLimitKey};
  // the server's words as it wrote them, else the sheet's line
  if (answer.refused) return callwords::Words{.failed = true, .text = answer.refusalMessage};
  if (answer.failure.Failed() || !answer.callText.empty()) {
    if (apierror::MayHaveTakenEffect(answer.failure.kind)) {
      return callwords::Words{.failed = true, .key = kOutcomeUnknownKey};
    }
    // busy, sign in again, else the sheet's line
    const char* shared = apierror::SharedKeyFor(answer.failure.kind);
    return callwords::Words{.failed = true, .key = shared ? shared : ""};
  }
  if (!answer.answered || !hasCode) return callwords::Words{.failed = true};
  return callwords::Words{};
}

}  // namespace urnw::authcode
