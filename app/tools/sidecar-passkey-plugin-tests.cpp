// Executable spec for what the app works out for itself of Windows' passkey questions
// (App/Sidecar/Areas/Burner/PasskeyPluginRules.h): ids in hex, what Windows is told of each
// outcome, an account's name on a button, and which accounts a dialog asks about.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-passkey-plugin-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <set>
#include <string>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Burner/PasskeyPluginRules.h"

namespace {

using namespace urnw::sidecar::burner::passkeys;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

void Ids() {
  const std::vector<uint8_t> bytes{0x00, 0x0f, 0xa9, 0xff};
  CHECK(Hex(bytes.data(), bytes.size()) == "000fa9ff");
  CHECK(Hex(nullptr, 4).empty());
  CHECK(Unhex("000fa9ff") == bytes);
  CHECK(Unhex("") == std::vector<uint8_t>{});
  // an id that isn't one names no other credential
  for (const char* wrong : {"0", "0g", "0A", "0x", " 0"}) CHECK(!Unhex(wrong));
}

void Results() {
  const std::vector<std::string> outcomes{"cancelled", "held", "none", "unsupported", "busy", "failed"};
  std::set<uint32_t> results;
  for (const std::string& outcome : outcomes) {
    CHECK((ResultOf(outcome) & 0x80000000u) != 0);
    results.insert(ResultOf(outcome));
  }
  CHECK(results.size() == outcomes.size());
  CHECK(ResultOf("done") == 0);
  // one that a later sdk adds is no answer
  CHECK(ResultOf("another") == kFailed);
  CHECK(ResultOf("") == kFailed);
}

void Buttons() {
  CHECK(ButtonWords(L"mo@example.org") == L"mo@example.org");
  CHECK(ButtonWords(L"R&D") == L"R&&D");
  CHECK(ButtonWords(L"one\r\ntwo") == L"one  two");
}

// Every account is on one page, and Next goes around.
void Pages() {
  for (size_t count = 1; count <= 20; ++count) {
    std::vector<size_t> shown;
    size_t first = 0;
    do {
      const AccountPage page = PageOf(first, count);
      CHECK(page.count >= 1 && page.count <= kAccountsOnPage);
      CHECK(page.more == (count > kAccountsOnPage));
      for (size_t i = 0; i < page.count; ++i) shown.push_back(page.first + i);
      first = page.first + page.count;
    } while (first < count);
    CHECK(shown.size() == count);
    for (size_t i = 0; i < shown.size(); ++i) CHECK(shown[i] == i);
    CHECK(PageOf(first, count).first == 0);
  }
}

}  // namespace

int main() {
  Ids();
  Results();
  Buttons();
  Pages();
  if (gFailures) {
    std::cout << gFailures << " of " << gChecks << " checks failed\n";
    return 1;
  }
  std::cout << "sidecar passkey plugin: " << gChecks << " checks\n";
  return 0;
}
