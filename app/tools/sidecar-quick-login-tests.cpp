// Executable spec for what Find a login works out for itself
// (App/Sidecar/Areas/Burner/QuickLoginRules.h): the shortcuts that take no letter away, the
// row that Up and Down choose, what Enter copies, what can be typed, and when.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-quick-login-tests.cpp -o /tmp/t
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

#include "Sidecar/Areas/Burner/QuickLoginRules.h"

namespace {

using namespace urnw::sidecar::burner::quick;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

bool Nothing(const Shortcut&) { return false; }
// a Polish keyboard: AltGr with L is a letter
bool Polish(const Shortcut& shortcut) { return shortcut.alt && shortcut.key == L'L'; }
bool Everything(const Shortcut&) { return true; }

void TestShortcuts() {
  std::set<std::string> ids;
  for (const Shortcut& shortcut : kShortcuts) {
    CHECK(ids.insert(shortcut.id).second);
    CHECK(shortcut.id != kNoShortcut);
    CHECK(ShortcutOf(shortcut.id) == &shortcut);
    // one key alone, or with Shift, would be taken from every program's own typing
    CHECK(shortcut.control && (shortcut.alt || shortcut.shift));
  }
  CHECK(ShortcutOf("") == nullptr);
  CHECK(ShortcutOf(kNoShortcut) == nullptr);

  const auto all = OfferedShortcuts("", Nothing);
  CHECK(all.size() == kShortcuts.size());
  CHECK(std::wstring(ShortcutNow("", all)->words) == L"Ctrl+Alt+L");

  // the first that writes no letter, until the person chooses
  const auto polish = OfferedShortcuts("", Polish);
  CHECK(polish.size() == kShortcuts.size() - 1);
  CHECK(std::string(ShortcutNow("", polish)->id) == "ctrl-alt-p");
  // their own stays, with a keyboard that came later too
  const auto kept = OfferedShortcuts("ctrl-alt-l", Polish);
  CHECK(kept.size() == kShortcuts.size());
  CHECK(std::string(ShortcutNow("ctrl-alt-l", kept)->id) == "ctrl-alt-l");
  // off, and what this version doesn't know
  CHECK(ShortcutNow(kNoShortcut, all) == nullptr);
  CHECK(std::string(ShortcutNow("ctrl-alt-f13", all)->id) == "ctrl-alt-l");
  CHECK(OfferedShortcuts("", Everything).empty());
  CHECK(ShortcutNow("", {}) == nullptr);
}

void TestList() {
  CHECK(Step(0, 1, 3) == 1);
  CHECK(Step(2, 1, 3) == 0);
  CHECK(Step(0, -1, 3) == 2);
  CHECK(Step(2, -1, 3) == 1);
  CHECK(Step(0, 1, 0) == 0);
  // the list became shorter meanwhile
  CHECK(Step(9, 1, 3) == 0);
  CHECK(Step(9, -1, 3) == 2);
  CHECK(EnterCopies(true, true) == Copies::Password);
  CHECK(EnterCopies(false, true) == Copies::Code);
  CHECK(EnterCopies(false, false) == Copies::UserName);
}

void TestRefusals() {
  CHECK(UnlockRefusalKey("") == nullptr);
  CHECK(UnlockRefusalKey("MAIL_UNAVAILABLE") == nullptr);
  CHECK(std::string(UnlockRefusalKey("UNLOCK_TOO_MANY")) == "unlock_too_many");
  // one of a later core
  CHECK(std::string(UnlockRefusalKey("UNLOCK_SOMETHING")) == "unlock_failed");
}

void TestTyping() {
  CHECK(CanType(L"correct horse"));
  CHECK(CanType(L"pässwörd€ 🐎"));
  CHECK(!CanType(L""));
  for (const wchar_t* text : {L"a\nb", L"a\r", L"\tb", L"a\x1B", L"a\x7F", L"a\x85", L"a\x2028"}) CHECK(!CanType(text));

  using Now = TypingWait::Now;
  TypingWait calm;
  CHECK(calm.Look(true, false) == Now::Wait);
  CHECK(calm.Look(true, false) == Now::Wait);
  CHECK(calm.Look(true, false) == Now::Type);

  // a key that is held, and another window that comes between, start the count again
  TypingWait held;
  held.Look(true, false);
  held.Look(true, false);
  CHECK(held.Look(true, true) == Now::Wait);
  held.Look(true, false);
  held.Look(true, false);
  CHECK(held.Look(false, false) == Now::Wait);
  held.Look(true, false);
  held.Look(true, false);
  CHECK(held.Look(true, false) == Now::Type);

  // never for ever
  TypingWait never;
  int looks = 1;
  while (never.Look(false, false) == Now::Wait && looks < 1000) ++looks;
  CHECK(looks == TypingWait::kMostLooks);
}

}  // namespace

int main() {
  TestShortcuts();
  TestList();
  TestRefusals();
  TestTyping();
  std::cout << (gFailures ? "FAILED " : "ok ") << gChecks - gFailures << "/" << gChecks << "\n";
  return gFailures ? 1 : 0;
}
