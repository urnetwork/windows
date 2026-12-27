// Executable spec for what Settings > Agents > Assistants says for the sdk's ids
// (App/Sidecar/Core/AssistantsWords.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-assistants-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#include "Sidecar/Core/AssistantsWords.h"

namespace {

using namespace urnw::sidecar;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

bool Is(const char* key, std::string_view expected) { return key && key == expected; }

constexpr const char* kNew = "a_newer_one";

void TestState() {
  for (const char* id : {"off", "connecting", "on", "taking", "unread"}) {
    CHECK(Is(AssistantsStateKey(id, ""), std::string("assistants_") + id));
  }
  // a cloud computer's alone
  CHECK(Is(AssistantsStateKey("asked", ""), "assistants_cloud_asked"));
  CHECK(!AssistantsStateKey("", ""));
  // never that it is on, for one that isn't known
  CHECK(!AssistantsStateKey(kNew, ""));
}

void TestRefused() {
  for (const char* id : {"phone", "page", "enclave", "network", "app", "device", "no_internet", "unreachable"}) {
    CHECK(Is(AssistantsRefusedKey(id), std::string("assistants_refused_") + id));
    CHECK(Is(AssistantsStateKey("cant_serve", id), std::string("assistants_refused_") + id));
  }
  // it can't, whatever the reason is
  CHECK(Is(AssistantsStateKey("cant_serve", kNew), "assistants_refused_device"));
}

void TestNotice() {
  for (const char* id : {"turned_off", "not_kept", "refused", "unanswered"}) {
    CHECK(Is(AssistantsNoticeKey(id), std::string("assistants_") + id));
  }
  CHECK(Is(AssistantsNoticeKey("asked"), "assistants_cloud_asked"));
  // a removal has the words of Lasting approvals
  CHECK(!AssistantsNoticeKey("remove"));
  CHECK(!AssistantsNoticeKey(kNew));
}

}  // namespace

int main() {
  TestState();
  TestRefused();
  TestNotice();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
