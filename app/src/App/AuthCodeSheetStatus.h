// The line under Settings' "Create auth code" (SettingsSheets.cpp
// AuthCodeSheet), for the answer of authCodeCreate: the auth code limit's own
// line, a failure, or none for a code to show. SDK-free, so
// tools/call-failure-words-tests.cpp runs it on any host.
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

// `limitExceeded` is the refusal's auth_code_limit_exceeded; `hasCode` the
// answer carries a code.
inline callwords::Words StatusFor(callwords::CallAnswer const& answer, bool limitExceeded,
                                  bool hasCode) {
  if (limitExceeded) return callwords::Words{.failed = true, .key = kLimitKey};
  if (answer.refused && !answer.refusalMessage.empty()) {
    return callwords::Words{.failed = true, .text = answer.refusalMessage};
  }
  if (!answer.refused && !answer.callText.empty()) {
    return callwords::Words{.failed = true, .text = answer.callText};
  }
  if (!answer.answered) return callwords::Words{.failed = true, .key = "something_went_wrong"};
  if (!hasCode) return callwords::Words{.failed = true, .key = kScreenKey};
  return callwords::Words{};
}

}  // namespace urnw::authcode
