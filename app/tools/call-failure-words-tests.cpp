// Executable spec for what a sheet shows for an api call that did not succeed
// (App/CallFailureWords.h): the Settings sheets, the Account page's network
// name and the upgrade sheet's hosted checkout session; and the line under
// Settings' "Create auth code" (App/AuthCodeSheetStatus.h). Run on any host
// with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App call-failure-words-tests.cpp -o /tmp/call-failure-words-tests && /tmp/call-failure-words-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>

#include "AuthCodeSheetStatus.h"
#include "CallFailureWords.h"

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The shapes of the generated results AnswerOf reads: a refusal whose message
// is a string (most calls), or an optional one (urnet::AuthCodeCreateError).
struct FakeRefusal {
  std::string message;
};
struct FakeResult {
  std::optional<FakeRefusal> error;
};
struct FakeOptionalRefusal {
  std::optional<std::string> message;
};
struct FakeOptionalResult {
  std::optional<FakeOptionalRefusal> error;
};

callwords::CallAnswer Answered() {
  return callwords::AnswerOf(std::optional<FakeResult>{FakeResult{}}, std::nullopt,
                             apierror::ApiFailure{});
}

callwords::CallAnswer Refused(const std::string& message) {
  return callwords::AnswerOf(std::optional<FakeResult>{FakeResult{.error = FakeRefusal{message}}},
                             std::nullopt, apierror::ApiFailure{});
}

void TestTheAnswer() {
  const callwords::CallAnswer answered = Answered();
  Check(answered.answered && !answered.refused && answered.refusalMessage.empty() &&
            !answered.failure.Failed() && answered.callText.empty(),
        "an answer with no refusal");
  const callwords::CallAnswer refused = Refused("This network name is taken");
  Check(refused.answered && refused.refused && refused.refusalMessage == "This network name is taken",
        "a refusal keeps the server's words");
  const callwords::CallAnswer optional = callwords::AnswerOf(
      std::optional<FakeOptionalResult>{FakeOptionalResult{.error = FakeOptionalRefusal{}}},
      std::nullopt, apierror::ApiFailure{});
  Check(optional.refused && optional.refusalMessage.empty(),
        "a refusal whose optional message is absent has no words");
}

void TestTheWords() {
  Check(!callwords::WordsFor(Answered()).failed, "an answer with no refusal is no failure");
  const callwords::Words refused = callwords::WordsFor(Refused("This network name is taken"));
  Check(refused.failed && refused.text == "This network name is taken",
        "the server's refusal shows as it wrote it (owner decision 5's exception)");
  Check(callwords::KeyOr(callwords::Words{.failed = true}, "error_updating_device_name") ==
            "error_updating_device_name",
        "no line of the words' own: the sheet's");
  Check(callwords::KeyOr(callwords::Words{.failed = true, .key = "api_error_busy"},
                         "error_updating_device_name") == "api_error_busy",
        "the words' own line first");
}

// A call's own text, as Go or a response body writes it: synthetic, and never
// on screen (owner decision 5).
const char* const kCallText = "Post \"https://api.example/device/set-name\": 503 Service Unavailable";

callwords::CallAnswer CallFailed(const char* kind) {
  return callwords::AnswerOf(std::optional<FakeResult>{}, std::optional<std::string>{kCallText},
                             apierror::ApiFailure{.kind = kind, .retryAfterMillis = 1000});
}

void TestACallFailureReadsByItsKind() {
  const callwords::Words busy = callwords::WordsFor(CallFailed(apierror::kRetryShortly));
  Check(busy.failed && busy.text.empty() && busy.key == "api_error_busy",
        "retry_shortly: the service is busy, never the call's text");
  const callwords::Words signIn = callwords::WordsFor(CallFailed(apierror::kNotSent));
  Check(signIn.failed && signIn.text.empty() && signIn.key == "api_error_sign_in_again",
        "not_sent: sign in again, never the call's text");
  const callwords::Words failed = callwords::WordsFor(CallFailed(apierror::kFailed));
  Check(failed.failed && failed.text.empty() && failed.key.empty() &&
            callwords::KeyOr(failed, "error_updating_device_name") == "error_updating_device_name",
        "failed: the sheet's own line, never the call's text");
  const callwords::Words unclassified = callwords::WordsFor(callwords::AnswerOf(
      std::optional<FakeResult>{}, std::optional<std::string>{kCallText}, apierror::ApiFailure{}));
  Check(unclassified.failed && unclassified.text.empty() && unclassified.key.empty(),
        "a call's text with no kind: still a failure, worded by the sheet");
}

void TestARefusalWithoutWordsIsStillAFailure() {
  const callwords::Words words = callwords::WordsFor(Refused(""));
  Check(words.failed && words.text.empty() && words.key.empty(),
        "a refusal the server wrote no words for: the sheet's line, not a success");
  const callwords::Words none = callwords::WordsFor(
      callwords::AnswerOf(std::optional<FakeResult>{}, std::nullopt, apierror::ApiFailure{}));
  Check(none.failed && none.text.empty() && none.key.empty(), "no answer at all: the sheet's line");
}

// The code of an email or phone added to the account: a refused code, a code
// that was not checked and why, and any other failure each have their line.
void TestTheVerifyLine() {
  Check(callwords::VerifyKeyFor("code") == "verify_input_invalid", "a refused code");
  Check(callwords::VerifyKeyFor("too_many_tries") == "account_too_many_tries", "too many tries");
  Check(callwords::VerifyKeyFor("unreachable") == "site_payment_error_network", "no answer");
  Check(callwords::VerifyKeyFor("busy") == "api_error_busy", "a busy server");
  for (const char* kind : {"failed", "session_limit", "", "a_newer_kind"}) {
    Check(callwords::VerifyKeyFor(kind) == "something_went_wrong",
          std::string("any other failure: the sheet's line (") + kind + ")");
  }
}

void TestTheAuthCodeLine() {
  Check(!authcode::StatusFor(Answered(), false, true).failed, "a code: nothing to say");
  const callwords::Words limit = authcode::StatusFor(Refused(""), true, false);
  Check(limit.failed && limit.key == "site_app_auth_code_limit" && limit.text.empty(),
        "the auth code limit: its own line");
  const callwords::Words refused = authcode::StatusFor(Refused("Too many codes"), false, false);
  Check(refused.failed && refused.text == "Too many codes", "a refusal: the server's words");
}

// authCodeCreate is keyed: an unknown outcome may have made a code that was
// never shown, and another is harmless.
void TestTheAuthCodeLineReadsTheKind() {
  for (const char* kind : {apierror::kOutcomeUnknown, apierror::kInProgress}) {
    const callwords::Words words = authcode::StatusFor(CallFailed(kind), false, false);
    Check(words.failed && words.text.empty() && words.key == "auth_code_create_outcome_unknown",
          std::string(kind) + ": couldn't confirm a code was made; make another");
  }
  const callwords::Words busy = authcode::StatusFor(CallFailed(apierror::kRetryShortly), false, false);
  Check(busy.failed && busy.text.empty() && busy.key == "api_error_busy",
        "auth code, retry_shortly: busy, never the call's text");
  const callwords::Words signIn = authcode::StatusFor(CallFailed(apierror::kNotSent), false, false);
  Check(signIn.failed && signIn.text.empty() && signIn.key == "api_error_sign_in_again",
        "auth code, not_sent: sign in again");
  const callwords::Words failed = authcode::StatusFor(CallFailed(apierror::kFailed), false, false);
  Check(failed.failed && failed.text.empty() &&
            callwords::KeyOr(failed, authcode::kScreenKey) == "auth_code_error",
        "auth code, failed: the create failed, never the call's text");
  const callwords::Words noCode = authcode::StatusFor(Answered(), false, false);
  Check(noCode.failed && noCode.text.empty() &&
            callwords::KeyOr(noCode, authcode::kScreenKey) == "auth_code_error",
        "auth code, an answer with no code: the create failed");
}

}  // namespace

int main() {
  TestTheAnswer();
  TestTheWords();
  TestACallFailureReadsByItsKind();
  TestARefusalWithoutWordsIsStillAFailure();
  TestTheVerifyLine();
  TestTheAuthCodeLine();
  TestTheAuthCodeLineReadsTheKind();
  std::cout << (gCases - gFailures) << "/" << gCases << " call failure words checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
