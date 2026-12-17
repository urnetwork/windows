// Executable spec for what Settings says when adding or removing a sign-in
// method did not go through (App/SignInMethodChange.h). Run on any host with a
// C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sign-in-method-change-tests.cpp -o /tmp/sign-in-method-change-tests && /tmp/sign-in-method-change-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <utility>

#include "SignInMethodChange.h"

using namespace urnw::signinmethod;
namespace apierror = urnw::apierror;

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

Failure Refused(std::string message, std::string words) {
  return Failure{.refused = true, .refusalMessage = std::move(message), .refusalWords = std::move(words),
                 .kind = {}, .callText = {}};
}

void TestARefusalWithWordsShowsThem() {
  const Words add = WordsFor(Change::Add, Refused("That sign-in is in use.", "That sign-in is in use."));
  Check(add.text == "That sign-in is in use." && !add.recheck, "an add the server refused in words: its words");
  const Words remove =
      WordsFor(Change::Remove, Refused("That sign-in is in use.", "That sign-in is in use."));
  Check(remove.text == "That sign-in is in use." && !remove.recheck,
        "a remove the server refused in words: its words");
}

std::string KeyOf(Words const& words) { return words.key ? words.key : ""; }

Failure CallFailed(const char* kind) {
  return Failure{.refused = false, .refusalMessage = {}, .refusalWords = {}, .kind = kind,
                 .callText = "Post \"https://api.example/auth/remove\": synthetic failure"};
}

void TestARefusalWithoutWordsIsTheChangesLine() {
  const Words add = WordsFor(Change::Add, Refused("invalid_auth", ""));
  Check(add.text.empty() && KeyOf(add) == "sign_in_method_add_failed",
        "an add refused with no words: the add's line, never the code");
  const Words remove = WordsFor(Change::Remove, Refused("401 Unauthorized", ""));
  Check(remove.text.empty() && KeyOf(remove) == "sign_in_method_remove_failed",
        "a remove refused with no words: the remove's line, never the code");
}

void TestACallFailureIsNeverItsText() {
  for (Change change : {Change::Add, Change::Remove}) {
    const std::string which = change == Change::Add ? "an add" : "a remove";
    for (const char* kind : {apierror::kFailed, apierror::kOutcomeUnknown, apierror::kInProgress}) {
      const Words words = WordsFor(change, CallFailed(kind));
      Check(words.text.empty() && words.recheck && KeyOf(words) == "sign_in_method_outcome_unknown",
            which + " whose call failed (" + kind +
                ") reads the list again, and says it couldn't confirm, never the call's text");
    }
    Check(KeyOf(WordsFor(change, CallFailed(apierror::kRetryShortly))) == apierror::kBusyKey &&
              !WordsFor(change, CallFailed(apierror::kRetryShortly)).recheck,
          which + " the server couldn't take: busy");
    Check(KeyOf(WordsFor(change, CallFailed(apierror::kNotSent))) == apierror::kSignInAgainKey,
          which + " not sent: sign in again");
  }
}

void TestARemoveSaysWhatTheListShows() {
  Check(WordsAfterReread(Change::Remove, true, false).key == nullptr,
        "a remove whose call failed, the method gone from the list: nothing to say");
  Check(KeyOf(WordsAfterReread(Change::Remove, true, true)) == "sign_in_method_outcome_unknown",
        "the method still listed: couldn't confirm");
  Check(KeyOf(WordsAfterReread(Change::Remove, false, false)) == "sign_in_method_outcome_unknown",
        "the list could not be read: couldn't confirm");
}

void TestAnAddSaysWhatTheListShows() {
  Check(WordsAfterReread(Change::Add, true, true).key == nullptr,
        "an add whose call failed, the method listed after all: nothing to say, it was added");
  Check(KeyOf(WordsAfterReread(Change::Add, true, false)) == "sign_in_method_outcome_unknown",
        "the method not listed: couldn't confirm");
  Check(KeyOf(WordsAfterReread(Change::Add, false, true)) == "sign_in_method_outcome_unknown",
        "the list could not be read: couldn't confirm");
}

void TestAnAddsAuthType() {
  Check(AuthTypeOfAdd("google", "") == "google" && AuthTypeOfAdd("x", "") == "x", "an identity token's type");
  Check(AuthTypeOfAdd("", "sol") == "solana" && AuthTypeOfAdd("", "Solana") == "solana",
        "a Solana wallet is listed as solana");
  Check(AuthTypeOfAdd("", "tao") == "bittensor" && AuthTypeOfAdd("", "bittensor") == "bittensor",
        "a Bittensor wallet is listed as bittensor");
  Check(AuthTypeOfAdd("", "").empty() && AuthTypeOfAdd("", "eth").empty(), "anything else: none known");
}

void TestTheListShowsTheChange() {
  Check(ListShowsChange(Change::Add, true) && !ListShowsChange(Change::Add, false),
        "an add shows as the method listed");
  Check(ListShowsChange(Change::Remove, false) && !ListShowsChange(Change::Remove, true),
        "a remove shows as the method gone");
}

}  // namespace

int main() {
  TestARefusalWithWordsShowsThem();
  TestARefusalWithoutWordsIsTheChangesLine();
  TestACallFailureIsNeverItsText();
  TestARemoveSaysWhatTheListShows();
  TestAnAddSaysWhatTheListShows();
  TestAnAddsAuthType();
  TestTheListShowsTheChange();
  std::cout << (gCases - gFailures) << "/" << gCases << " sign-in method change checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
