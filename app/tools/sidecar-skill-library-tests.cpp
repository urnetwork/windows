// Executable spec for what the skill library's ids are called on its page in Settings, on an
// agent's page and in Featured skills (App/Sidecar/Core/SkillLibraryWords.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-skill-library-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#include "Sidecar/Core/SkillLibraryWords.h"
#include "Sidecar/Core/StateWords.h"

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
  CHECK(Is(SkillLibraryStateKey("coming", false), "skill_library_coming"));
  // never that it is on its way, after a download that failed
  CHECK(Is(SkillLibraryStateKey("coming", true), "skill_library_failed_download"));
  for (const bool failed : {false, true}) {
    CHECK(Is(SkillLibraryStateKey("deleted", failed), "skill_library_not_here"));
    CHECK(Is(SkillLibraryStateKey("waiting", failed), "skill_library_waiting"));
    // its date and size say that it is here
    CHECK(!SkillLibraryStateKey("here", failed));
    // the card isn't there
    CHECK(!SkillLibraryStateKey("none", failed));
    CHECK(!SkillLibraryStateKey("", failed));
    CHECK(!SkillLibraryStateKey(kNew, failed));
  }
}

void TestError() {
  CHECK(Is(SkillLibraryErrorKey("offline"), "connected_apps_unconfirmed"));
  CHECK(Is(SkillLibraryErrorKey("not_built"), "sidecar_state_unavailable"));
  CHECK(Is(SkillLibraryErrorKey("update_required"), "ur_older_than_app"));
  CHECK(Is(SkillLibraryErrorKey("not_allowed"), "skill_library_error_agent"));
  CHECK(Is(SkillLibraryErrorKey("gone"), "bot_agent_gone"));
  // the core's own words say why
  CHECK(!SkillLibraryErrorKey("failed"));
  CHECK(!SkillLibraryErrorKey(kNew));
}

// The storage's reasons have the words that every other page has for them.
void TestStorage() {
  for (const char* id : {"vault_not_ready", "vault_other_device", "vault_key_waiting", "vault_key_no_device",
                         "storage_switching", "storage_switching_waits"}) {
    CHECK(!SkillLibraryErrorKey(id));
    CHECK(StorageWordsKey(id, false)[0] != '\0');
  }
}

}  // namespace

int main() {
  TestState();
  TestError();
  TestStorage();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
