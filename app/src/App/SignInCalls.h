// What the sign-in screen does around a keyed sign-in call: an auth code's,
// an identity token's or a wallet's authLogin, each a keyed operation the sdk
// may run for up to a minute (sdk API-FOR-APPS section 4).
//
// A window activation ends a browser flow from the person's side, but not a
// keyed call that runs: enabling the buttons then let a second tap start
// another sign-in, and so another session (windows audit WIN-11). A code
// sign-in whose outcome is unknown may have used its single-use code, so it
// asks for a new code rather than saying it failed (owner decision 2).
//
// SDK-free and WinRT-free, so tools/sign-in-calls-tests.cpp runs it on any
// host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

#include "ApiErrorKind.h"

namespace urnw::signin {

// Whether a window activation enables the sign-in buttons again.
// `browserFlowArmed`: a browser or wallet flow turned them off, and a browser
// the person closed never answers. `keyedCallInFlight`: a keyed sign-in call
// runs (SdkHost::KeyedSignInInFlight).
constexpr bool ReenableOnActivation(bool browserFlowArmed, bool keyedCallInFlight) {
  return browserFlowArmed && !keyedCallInFlight;
}

// The line of a code sign-in whose call failed, by the sdk's kind; nullptr for
// the page's words for its answer (SignInFailureLine with auth_code_error).
constexpr const char* CodeSignInFailureKey(std::string_view kind) {
  if (apierror::MayHaveTakenEffect(kind)) return "auth_code_outcome_unknown";
  // busy, sign in again; else the page's words
  return apierror::SharedKeyFor(kind);
}

// What a wallet challenge whose call failed hands on as its error (to the
// wallet sign-in, the wallet sign-up and the add sheet's wallet): a token
// that carries the sdk's kind of the call, never the call's text, which was
// shown as it came (owner decision 5). The screens word the token by its kind
// (WalletChallengeFailureKey).
inline constexpr std::string_view kWalletChallengeFailed = "wallet_challenge_failed:";

inline std::string WalletChallengeError(std::string const& callText, std::string_view kind) {
  (void)callText;  // for the log only, never handed on
  return std::string(kWalletChallengeFailed) + std::string(kind.empty() ? apierror::kFailed : kind);
}

// The line for an error WalletChallengeError made: busy, sign in again, else
// the sign-in screen's own line; nullptr for any other error.
constexpr const char* WalletChallengeFailureKey(std::string_view error) {
  if (error.substr(0, kWalletChallengeFailed.size()) != kWalletChallengeFailed) return nullptr;
  if (const char* shared = apierror::SharedKeyFor(error.substr(kWalletChallengeFailed.size()))) {
    return shared;
  }
  return "there_was_an_error_logging_in";
}

}  // namespace urnw::signin
