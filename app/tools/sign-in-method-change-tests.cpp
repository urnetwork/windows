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

void TestTheListShowsTheChange() {
  Check(ListShowsChange(Change::Add, true) && !ListShowsChange(Change::Add, false),
        "an add shows as the method listed");
  Check(ListShowsChange(Change::Remove, false) && !ListShowsChange(Change::Remove, true),
        "a remove shows as the method gone");
}

}  // namespace

int main() {
  TestARefusalWithWordsShowsThem();
  TestTheListShowsTheChange();
  std::cout << (gCases - gFailures) << "/" << gCases << " sign-in method change checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
