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
// The codes for a change whose call failed are the sdk's kinds of the failure
// (ApiErrorKind.h), which SettingsPage.cpp reads in the call's callback.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string_view>

#include "ApiErrorKind.h"

namespace urnw::productupdates {

// ---- the sdk's codes --------------------------------------------------------

// Why an address or a change was refused (ProductUpdatesEmailError*).
inline constexpr const char* kErrorEmpty = "empty";
inline constexpr const char* kErrorInvalid = "invalid";
inline constexpr const char* kErrorRateLimited = "rate_limited";
inline constexpr const char* kErrorEmailLogin = "email_login";
inline constexpr const char* kErrorFailed = "failed";
// A change whose call failed with no answer (ProductUpdatesEmailError*, as the
// sdk's view controller answers it): the call's kind, so one copy each.
inline constexpr const char* kErrorOutcomeUnknown = apierror::kOutcomeUnknown;
inline constexpr const char* kErrorNotSent = apierror::kNotSent;
inline constexpr const char* kErrorRetryShortly = apierror::kRetryShortly;

// ---- the words --------------------------------------------------------------

// The line a refusal shows under the field, by its store key; nullptr for no
// refusal, and for email_login, whose answer is the rebuilt row (the plain
// tick of a network that signs in with an email). A code this app has no
// words for did not save. A change that may have taken effect is never worded
// as failed (owner decision 2): the row shows what the server keeps, and the
// line says so. One that ran nothing says to sign in again or that the
// service is busy, in the lines every screen shares.
constexpr const char* ErrorKeyFor(std::string_view code) {
  if (code.empty() || code == kErrorEmailLogin) return nullptr;
  if (code == kErrorEmpty) return "product_updates_email_empty";
  if (code == kErrorInvalid) return "email_change_invalid_email";
  if (code == kErrorRateLimited) return "product_updates_email_rate_limited";
  if (code == kErrorOutcomeUnknown) return "product_updates_email_outcome_unknown";
  if (code == kErrorNotSent) return apierror::kSignInAgainKey;
  if (code == kErrorRetryShortly) return apierror::kBusyKey;
  return "product_updates_email_failed";
}

// The code for a change whose call failed with the sdk's `kind`, as the sdk's
// view controller answers it: one in progress may still take effect, so it
// reads as an unknown outcome; a kind this app has no words for, as failed.
constexpr const char* FailureCodeFor(std::string_view kind) {
  if (apierror::MayHaveTakenEffect(kind)) return kErrorOutcomeUnknown;
  if (kind == apierror::kNotSent) return kErrorNotSent;
  if (kind == apierror::kRetryShortly) return kErrorRetryShortly;
  return kErrorFailed;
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
  // the change may have taken effect: the re-read decides, and one that shows
  // the change drops the line (UnconfirmedAfterReread)
  bool unconfirmed = false;
};

// The row's answer to a change: `reached` is whether the server answered at
// all, `hasPreferences` whether its answer carries the preferences after the
// change, `code` the sdk's reading of its refusal
// (ProductUpdatesSetResultError, "" for none), and `failureKind` the sdk's
// kind of the call's failure when it was not reached (apierror::FailureOf, ""
// for none). A call whose outcome is unknown may have made the change: the
// row stays as the user put it, is read again, and says it couldn't confirm
// until the read shows the change (UnconfirmedAfterReread). Any other call
// that did not reach the server changed nothing, so the toggle goes back,
// with why. An answer without the state after it is read again.
constexpr ChangeAnswer AnswerFor(bool reached, bool hasPreferences, std::string_view code,
                                 std::string_view failureKind = {}) {
  if (!reached && apierror::MayHaveTakenEffect(failureKind)) {
    return ChangeAnswer{.rebuild = Rebuild::Keep,
                        .reread = true,
                        .errorKey = ErrorKeyFor(kErrorOutcomeUnknown),
                        .unconfirmed = true};
  }
  if (!reached) {
    return ChangeAnswer{.rebuild = Rebuild::AsItWas,
                        .reread = false,
                        .errorKey = ErrorKeyFor(FailureCodeFor(failureKind)),
                        .unconfirmed = false};
  }
  if (hasPreferences) {
    return ChangeAnswer{.rebuild = Rebuild::FromAnswer,
                        .reread = false,
                        .errorKey = ErrorKeyFor(code),
                        .unconfirmed = false};
  }
  return ChangeAnswer{.rebuild = code.empty() ? Rebuild::Keep : Rebuild::AsItWas,
                      .reread = true,
                      .errorKey = ErrorKeyFor(code),
                      .unconfirmed = false};
}

// Whether a change whose outcome was unknown (ChangeAnswer::unconfirmed) is
// still unconfirmed once the row is read again: the tick the change asked for
// against the tick the read found, none when the read failed.
constexpr bool UnconfirmedAfterReread(bool requestedChecked, std::optional<bool> rereadChecked) {
  return !rereadChecked.has_value() || *rereadChecked != requestedChecked;
}

// ---- the plain tick -----------------------------------------------------------

// A network that signs in with an email has the tick alone, and its change
// answers only whether it went through (the window-level snackbar says why it
// did not).
inline constexpr const char* kTickFailedKey = "couldnt_update_preferences";

struct TickAnswer {
  // the switch back where it was: nothing changed
  bool snapBack = false;
  // read the preferences again: the change may have taken effect
  bool reread = false;
  // the snackbar's line, or nullptr; with reread, shown only when the read
  // does not show the change (UnconfirmedAfterReread)
  const char* lineKey = nullptr;
};

// The plain tick's answer: `ok` is a result with no call failure,
// `failureKind` the sdk's kind of the failure (apierror::FailureOf). A change
// that may have taken effect keeps the switch, reads the tick again, and says
// it couldn't confirm only when the read does not show it; one that ran
// nothing goes back, with the shared line for its kind, else the tick's own.
constexpr TickAnswer TickAnswerFor(bool ok, std::string_view failureKind) {
  if (ok) return TickAnswer{.snapBack = false, .reread = false, .lineKey = nullptr};
  if (apierror::MayHaveTakenEffect(failureKind)) {
    return TickAnswer{.snapBack = false,
                      .reread = true,
                      .lineKey = ErrorKeyFor(kErrorOutcomeUnknown)};
  }
  if (const char* shared = apierror::SharedKeyFor(failureKind)) {
    return TickAnswer{.snapBack = true, .reread = false, .lineKey = shared};
  }
  return TickAnswer{.snapBack = true, .reread = false, .lineKey = kTickFailedKey};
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
