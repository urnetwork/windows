// What the sign-in screen does around a keyed sign-in call: an auth code's,
// an identity token's or a wallet's authLogin, each a keyed operation the sdk
// may run for up to a minute (sdk API-FOR-APPS section 4).
//
// As the screen behaves today: coming back to the window enables the sign-in
// buttons again whenever a browser flow had them off, and a code sign-in
// that failed shows the page's words for its answer.
//
// SDK-free and WinRT-free, so tools/sign-in-calls-tests.cpp runs it on any
// host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

#include "ApiErrorKind.h"

namespace urnw::signin {

// Whether a window activation enables the sign-in buttons again.
// `browserFlowArmed`: a browser or wallet flow turned them off, and a browser
// the person closed never answers. `keyedCallInFlight`: a keyed sign-in call
// runs (SdkHost::KeyedSignInInFlight).
constexpr bool ReenableOnActivation(bool browserFlowArmed, bool keyedCallInFlight) {
  (void)keyedCallInFlight;
  return browserFlowArmed;
}

// The line of a code sign-in whose call failed, by the sdk's kind; nullptr for
// the page's words for its answer (SignInFailureLine with auth_code_error).
constexpr const char* CodeSignInFailureKey(std::string_view kind) {
  (void)kind;
  return nullptr;
}

}  // namespace urnw::signin
