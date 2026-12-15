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

void TestTheAuthCodeLine() {
  Check(!authcode::StatusFor(Answered(), false, true).failed, "a code: nothing to say");
  const callwords::Words limit = authcode::StatusFor(Refused(""), true, false);
  Check(limit.failed && limit.key == "site_app_auth_code_limit" && limit.text.empty(),
        "the auth code limit: its own line");
  const callwords::Words refused = authcode::StatusFor(Refused("Too many codes"), false, false);
  Check(refused.failed && refused.text == "Too many codes", "a refusal: the server's words");
}

}  // namespace

int main() {
  TestTheAnswer();
  TestTheWords();
  TestTheAuthCodeLine();
  std::cout << (gCases - gFailures) << "/" << gCases << " call failure words checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
