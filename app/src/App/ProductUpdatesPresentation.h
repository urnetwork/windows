// What the Windows app shows for the product-updates email opt-in (owner,
// 2026-11-30: "There is a product updates tick in the account settings. Adding
// an email address there seems like the best place to put it."): the words for
// the sdk's codes on the Settings row, and which state the row is rebuilt from
// once a change answers. Every rule is the sdk's (product_updates_email.go):
// what the row shows (NewProductUpdatesView), whether an address may go
// (ProductUpdatesEmailProblem), what a change sends (NewProductUpdatesSetArgs,
// with the consent) and how the server refused one
// (ProductUpdatesSetResultError). Nothing here decides any of that.
//
// Pure, header-only and free of Windows and sdk headers:
// tools/product-updates-tests.cpp runs it on any host. The sdk's codes are
// spelled here; SettingsPage.cpp holds them to the sdk's at compile time, and
// tests/product_updates_email_test.go to the sdk header when one is around.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::productupdates {

// ---- the sdk's codes --------------------------------------------------------

// Why an address or a change was refused (ProductUpdatesEmailError*).
inline constexpr const char* kErrorEmpty = "empty";
inline constexpr const char* kErrorInvalid = "invalid";
inline constexpr const char* kErrorRateLimited = "rate_limited";
inline constexpr const char* kErrorEmailLogin = "email_login";
inline constexpr const char* kErrorFailed = "failed";

// ---- the words --------------------------------------------------------------

// The line a refusal shows under the field, by its store key; nullptr for no
// refusal, and for email_login, whose answer is the rebuilt row (the plain
// tick of a network that signs in with an email). A code this app has no
// words for did not save.
constexpr const char* ErrorKeyFor(std::string_view code) {
  if (code.empty() || code == kErrorEmailLogin) return nullptr;
  if (code == kErrorEmpty) return "product_updates_email_empty";
  if (code == kErrorInvalid) return "email_change_invalid_email";
  if (code == kErrorRateLimited) return "product_updates_email_rate_limited";
  return "product_updates_email_failed";
}

// The status line under the field, by its store key (it takes the address,
// {email}); nullptr while the tick is off.
constexpr const char* StatusKeyFor(bool pendingConfirmation, bool confirmed) {
  if (pendingConfirmation) return "product_updates_email_pending";
  if (confirmed) return "product_updates_email_confirmed";
  return nullptr;
}

// ---- a change's answer ------------------------------------------------------

// The state the row is rebuilt from once a change answers.
enum class Rebuild {
  // the preferences the answer carries: the state after the change
  FromAnswer,
  // the row as it was before the change: the toggle goes back where it was
  AsItWas,
  // nothing yet: the change went through, and the re-read rebuilds the row
  Keep,
};

struct ChangeAnswer {
  Rebuild rebuild = Rebuild::AsItWas;
  // read the preferences again for the row (GET /preferences)
  bool reread = false;
  // the line to show (ErrorKeyFor), or nullptr
  const char* errorKey = nullptr;
};

// The row's answer to a change: `reached` is whether the server answered at
// all, `hasPreferences` whether its answer carries the preferences after the
// change, and `code` the sdk's reading of its refusal
// (ProductUpdatesSetResultError, "" for none). Without the server nothing
// changed, so the toggle goes back; an answer without the state after it is
// read again.
constexpr ChangeAnswer AnswerFor(bool reached, bool hasPreferences, std::string_view code) {
  if (!reached) {
    return ChangeAnswer{.rebuild = Rebuild::AsItWas, .reread = false, .errorKey = ErrorKeyFor(kErrorFailed)};
  }
  if (hasPreferences) {
    return ChangeAnswer{.rebuild = Rebuild::FromAnswer, .reread = false, .errorKey = ErrorKeyFor(code)};
  }
  return ChangeAnswer{.rebuild = code.empty() ? Rebuild::Keep : Rebuild::AsItWas,
                      .reread = true,
                      .errorKey = ErrorKeyFor(code)};
}

// ---- the field --------------------------------------------------------------

// Whether a rebuild leaves the field as the user typed it. While the tick is
// off the field is the user's, and a re-read (Settings shown again, the app
// back in the foreground) must not take a half-typed address away; while on,
// it shows the address on file.
constexpr bool KeepsTypedEmail(bool checked, bool edited) { return !checked && edited; }

// The field takes typing only while the tick is off and no change is out: to
// change the address, turn the tick off, edit, and turn it on again.
constexpr bool EmailEditable(bool checked, bool changing) { return !checked && !changing; }

}  // namespace urnw::productupdates
