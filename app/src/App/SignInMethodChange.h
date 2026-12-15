// What Settings says when adding or removing a sign-in method did not go
// through: the add sheet's call (SettingsSheets.cpp SdkAddSignInSession) and
// the remove's snackbar (SettingsPage::RemoveAuth).
//
// As they behave today: the add sheet shows the server's words for a refusal,
// else busy or sign in again for a call that ran nothing, else "Something
// went wrong."; the remove shows the refusal's message, else the call's own
// text, as they came.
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

inline Words WordsFor(Change change, Failure const& failure) {
  if (change == Change::Remove) {
    return Words{.text = failure.refused ? failure.refusalMessage : failure.callText,
                 .key = nullptr,
                 .recheck = false};
  }
  if (failure.refused) {
    return failure.refusalWords.empty()
               ? Words{.text = {}, .key = "something_went_wrong", .recheck = false}
               : Words{.text = failure.refusalWords, .key = nullptr, .recheck = false};
  }
  if (const char* shared = apierror::SharedKeyFor(failure.kind)) {
    return Words{.text = {}, .key = shared, .recheck = false};
  }
  return Words{.text = {}, .key = "something_went_wrong", .recheck = false};
}

// After the list was read again: whether it shows the change (the method
// listed after an add, gone after a remove), so nothing need be said.
constexpr bool ListShowsChange(Change change, bool methodListed) {
  return change == Change::Add ? methodListed : !methodListed;
}

}  // namespace urnw::signinmethod
