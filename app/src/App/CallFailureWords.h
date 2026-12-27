// What a sheet shows for an api call that did not succeed: the Settings sheets
// (the device name, the guest conversion and adding a sign-in method, the
// sign-in code; SettingsSheets.cpp), the Account page's network name
// (AccountPage.cpp) and the upgrade sheet's hosted checkout session
// (BalanceSheets.cpp UpgradeSheet::RequestSession).
//
// Every api call has two channels: the server's answer, which may be its
// refusal with words it wrote for a person (a name already taken, a code that
// is wrong), and the call's own failure (`err`), whose text is Go's or a
// response body. No raw error text is shown (owner decision 5, 2026-12-15): a
// refusal shows the server's words, the one exception the owner made, and the
// call's own failure is worded by the sdk's kind (ApiErrorKind.h): busy for
// retry_shortly, sign in again for not_sent, else the sheet's own line. These
// calls are not keyed, so they never end with an unknown outcome; one that
// did would read the sheet's own line too.
//
// SDK-free: AnswerOf reads any generated result whose refusal is `error` with
// a `message`, so tools/call-failure-words-tests.cpp runs it on any host with
// a fake. The caller reads the call's kind on the sdk's thread
// (apierror::FailureOf) and hands it in.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ApiErrorKind.h"

namespace urnw::callwords {

// One api call's answer, as a sheet words it.
struct CallAnswer {
  // a result came back
  bool answered = false;
  // the result is the server's refusal (result.error)
  bool refused = false;
  // the refusal's words as the server wrote them, "" for none
  std::string refusalMessage;
  // the call's own failure, by the sdk's kind; none when the server answered
  apierror::ApiFailure failure;
  // the call's own text, Go's or a response body: the log's
  std::string callText;
};

// What the sheet shows.
struct Words {
  // the call did not succeed
  bool failed = false;
  // the server's refusal as it wrote it, shown as is
  std::string text = {};
  // else this line; "" for the sheet's own line
  std::string key = {};
};

// A generated refusal carries its message as a string or, for some calls
// (urnet::AuthCodeCreateError), as an optional one.
inline std::string MessageOf(std::string const& message) { return message; }
inline std::string MessageOf(std::optional<std::string> const& message) {
  return message.value_or(std::string());
}

template <typename Result>
CallAnswer AnswerOf(std::optional<Result> const& result, std::optional<std::string> const& err,
                    apierror::ApiFailure failure) {
  CallAnswer answer;
  answer.answered = result.has_value();
  answer.refused = result && result->error;
  if (answer.refused) answer.refusalMessage = MessageOf(result->error->message);
  answer.failure = std::move(failure);
  answer.callText = err.value_or(std::string());
  return answer;
}

// The server's refusal as it wrote it, or the sheet's line when it wrote
// none; the call's own failure by its kind, never its text; the sheet's line
// for no answer at all.
inline Words WordsFor(CallAnswer const& answer) {
  if (answer.refused) return Words{.failed = true, .text = answer.refusalMessage};
  if (answer.failure.Failed() || !answer.callText.empty()) {
    const char* shared = apierror::SharedKeyFor(answer.failure.kind);
    return Words{.failed = true, .key = shared ? shared : ""};
  }
  if (!answer.answered) return Words{.failed = true};
  return Words{};
}

// The code of an email or phone added to the account: a failed verify's kinds
// (urnet::VerifyRefusalKind*, urnet::verifyRefusalKindForError), which
// SettingsSheets.cpp holds to the sdk's.
inline constexpr std::string_view kVerifyCodeRefused = "code";
inline constexpr std::string_view kVerifyTooManyTries = "too_many_tries";
inline constexpr std::string_view kVerifyUnreachable = "unreachable";
inline constexpr std::string_view kVerifyBusy = "busy";

// Its line, the verify step's (LoginPage::RenderVerifyStep) for a refused code
// and for one that was not checked: too many tries, no answer, a busy server.
inline std::string_view VerifyKeyFor(std::string_view kind) {
  if (kind == kVerifyCodeRefused) return "verify_input_invalid";
  if (kind == kVerifyTooManyTries) return "account_too_many_tries";
  if (kind == kVerifyUnreachable) return "site_payment_error_network";
  if (kind == kVerifyBusy) return "api_error_busy";
  return "something_went_wrong";
}

// The line a sheet shows when there is no text: the words' own, else the
// sheet's.
inline std::string_view KeyOr(Words const& words, std::string_view screenKey) {
  return words.key.empty() ? screenKey : std::string_view(words.key);
}

}  // namespace urnw::callwords
