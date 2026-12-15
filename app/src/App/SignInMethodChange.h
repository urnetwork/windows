// What Settings says when adding or removing a sign-in method did not go
// through: the add sheet's call (SettingsSheets.cpp SdkAddSignInSession) and
// the remove's snackbar (SettingsPage::RemoveAuth).
//
// No call's own text is shown (owner decision 5): a refusal shows the
// server's words when it wrote some a person can read, else the change's own
// line; a call that ran nothing is busy or wants a sign-in. add-auth and
// remove-auth are not keyed in the sdk, so a lost answer reads failed: any
// other call failure may have made the change, so the list of sign-in methods
// is read again, and only a list that does not show the change says it
// couldn't confirm it, to check the list before trying again (owner decision
// 2; the shared keys of localizations 6395fe3).
//
// SDK-free and WinRT-free, so tools/sign-in-method-change-tests.cpp runs it
// on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

#include "ApiErrorKind.h"

namespace urnw::signinmethod {

enum class Change { Add, Remove };

// A change that did not go through, read on the sdk's thread.
struct Failure {
  // the server answered with a refusal (result.error)
  bool refused = false;
  // the refusal's message as the server wrote it
  std::string refusalMessage = {};
  // the server's words for it a person can read (urnet::signInRefusalText of
  // the message), "" for none
  std::string refusalWords = {};
  // the call's own failure, by the sdk's kind; "" when the server answered
  std::string kind = {};
  // the call's own text, Go's or a response body: the log's
  std::string callText = {};
};

// What the screen says: `text` as it is, else the line `key`; `recheck`: the
// list of sign-in methods is read again before anything is said.
struct Words {
  std::string text = {};
  const char* key = nullptr;
  bool recheck = false;
};

inline constexpr const char* kAddFailedKey = "sign_in_method_add_failed";
inline constexpr const char* kRemoveFailedKey = "sign_in_method_remove_failed";
inline constexpr const char* kOutcomeUnknownKey = "sign_in_method_outcome_unknown";

inline Words WordsFor(Change change, Failure const& failure) {
  if (failure.refused) {
    // the server's words, else the change's own line; never a bare code
    return failure.refusalWords.empty()
               ? Words{.text = {},
                       .key = change == Change::Add ? kAddFailedKey : kRemoveFailedKey,
                       .recheck = false}
               : Words{.text = failure.refusalWords, .key = nullptr, .recheck = false};
  }
  if (const char* shared = apierror::SharedKeyFor(failure.kind)) {
    return Words{.text = {}, .key = shared, .recheck = false};
  }
  // the call may have made the change: the list read again tells
  return Words{.text = {}, .key = kOutcomeUnknownKey, .recheck = true};
}

// After the list was read again: whether it shows the change (the method
// listed after an add, gone after a remove), so nothing need be said.
constexpr bool ListShowsChange(Change change, bool methodListed) {
  return change == Change::Add ? methodListed : !methodListed;
}

}  // namespace urnw::signinmethod
