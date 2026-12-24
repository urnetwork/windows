// Executable spec for what the sidecar's pages of Settings work out for themselves: when
// the dialog for a private input is up and when what was typed in it is thrown away
// (App/Sidecar/Areas/Settings/PrivateInputRules.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-settings-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Settings/PrivateInputRules.h"

namespace {

using namespace urnw::sidecar::settings;
using Shows = PrivateInputRules::Shows;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

PrivateInputRules::Now Asks(const char* id) { return {.requestId = id, .hasEnded = false}; }
PrivateInputRules::Now Ended() { return {.requestId = "", .hasEnded = true}; }

void TestOneRequest() {
  PrivateInputRules rules;
  CHECK(rules.shows() == Shows::Nothing && rules.dialog().empty());
  CHECK(rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Request);
  const std::string dialog = rules.dialog();
  // another one came to wait behind it: what is typed stays
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.dialog() == dialog);
  // Submit empties the fields at the press, and the dialog doesn't wait for the snapshot
  CHECK(rules.OnAnswered());
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(rules.OnSnapshot({}));
  CHECK(rules.shows() == Shows::Nothing);
}

void TestTheNextRequest() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string first = rules.dialog();
  // the first was taken back while it was read: its fields and its dialog go with it
  CHECK(rules.OnSnapshot(Asks("b")));
  CHECK(rules.shows() == Shows::Request && rules.dialog() != first);
  // one that is answered leaves the next one alone
  rules.OnAnswered();
  CHECK(rules.OnSnapshot(Asks("c")));
  CHECK(rules.shows() == Shows::Request);
}

void TestAnAnswerNotTaken() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.OnAnswered());
  rules.OnNotTaken("a");
  CHECK(rules.shows() == Shows::Request);
  // a late word about another request brings nothing back
  rules.OnSnapshot(Asks("b"));
  rules.OnAnswered();
  rules.OnNotTaken("a");
  CHECK(rules.shows() == Shows::Nothing);
}

void TestEnded() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string dialog = rules.dialog();
  // it ran out: its own dialog closes, and another says so
  CHECK(rules.OnSnapshot(Ended()));
  CHECK(rules.shows() == Shows::Ended && !rules.dialog().empty() && rules.dialog() != dialog);
  CHECK(!rules.OnSnapshot({}));
  CHECK(rules.shows() == Shows::Nothing);
  // what ended before says nothing over a request
  CHECK(rules.OnSnapshot({.requestId = "b", .hasEnded = true}));
  CHECK(rules.shows() == Shows::Request);
}

void TestLocked() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string dialog = rules.dialog();
  CHECK(rules.SetLocked(true));
  CHECK(rules.shows() == Shows::Nothing && rules.dialog().empty());
  // nothing comes up behind the lock
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.OnSnapshot(Asks("b")));
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(!rules.SetLocked(false));
  CHECK(rules.shows() == Shows::Request && rules.dialog() != dialog);
  // an ending waits for the person too
  rules.SetLocked(true);
  rules.OnSnapshot(Ended());
  CHECK(rules.shows() == Shows::Nothing);
  rules.SetLocked(false);
  CHECK(rules.shows() == Shows::Ended);
}

void TestHost() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.OnHost());
  CHECK(rules.shows() == Shows::Nothing);
  // the same request from the new sidecar starts with empty fields
  CHECK(rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Request);
  // a sign-out while the session is locked shows nothing at unlock
  rules.SetLocked(true);
  CHECK(rules.OnHost());
  rules.SetLocked(false);
  CHECK(rules.shows() == Shows::Nothing);
  // what was answered on the old sidecar may be asked again on the new one
  rules.OnSnapshot(Asks("a"));
  rules.OnAnswered();
  rules.OnHost();
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.shows() == Shows::Request);
}

}  // namespace

int main() {
  TestOneRequest();
  TestTheNextRequest();
  TestAnAnswerNotTaken();
  TestEnded();
  TestLocked();
  TestHost();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
