// Executable spec for what a repository's "Rules for folders" says for the sdk's ids,
// what it asks before an act, and the steps between folders (App/Sidecar/Core/FoldersWords.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-folders-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#include "Sidecar/Core/FoldersWords.h"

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

const std::string kWords = "repo_folders_";

void TestNotes() {
  for (const char* id :
       {"reads_all", "agents", "servers", "role_follows", "changes_rules", "others_all", "others_none"}) {
    CHECK(Is(FoldersNoteKey(id), kWords + "note_" + id));
  }
  CHECK(!FoldersNoteKey(kNew));
}

void TestStates() {
  for (const char* id : {"waiting", "update"}) CHECK(Is(FoldersStateKey(id), kWords + id));
  for (const char* id : {"free", "held", kNew}) CHECK(!FoldersStateKey(id));
  for (const char* id : {"ask", "soon", "elsewhere"}) CHECK(Is(FoldersRolesKey(id), kWords + "roles_" + id));
  CHECK(!FoldersRolesKey(""));
  CHECK(!FoldersRolesKey(kNew));
}

void TestPeople() {
  for (const char* id : {"all", "some", "none"}) CHECK(Is(FoldersOwnKey(id, "rule"), kWords + "own_" + id));
  // no rule is to blame where the person only reads
  CHECK(Is(FoldersOwnKey("none", "reads"), "repo_folders_own_reads"));
  CHECK(Is(FoldersOwnKey("some", "reads"), "repo_folders_own_some"));
  CHECK(!FoldersOwnKey(kNew, ""));
  for (const char* id : {"rule", "role", "others", "reads"}) CHECK(Is(FoldersWhyKey(id), kWords + "why_" + id));
  CHECK(!FoldersWhyKey(kNew));
  for (const char* id : {"everyone", "people", "servers", "temporary"}) {
    CHECK(Is(FoldersWhoKey(id), kWords + "who_" + id));
  }
  // these have a name of their own
  for (const char* id : {"person", "role", "device", "tag", kNew}) CHECK(!FoldersWhoKey(id));
}

void TestBranches() {
  for (const char* id : {"held", "next"}) {
    CHECK(Is(FoldersBranchKey(id, false), kWords + "branch_" + id));
    CHECK(Is(FoldersBranchKey(id, true), kWords + "branch_" + id));
  }
  CHECK(Is(FoldersBranchKey("stopped", true), "repo_folders_branch_stopped"));
  CHECK(Is(FoldersBranchKey("stopped", false), "repo_folders_branch_stopped_no_path"));
  CHECK(!FoldersBranchKey(kNew, true));
  for (const char* id : {"added", "changed", "removed"}) CHECK(Is(FoldersBreachKey(id), kWords + "breach_" + id));
  CHECK(Is(FoldersBreachKey(kNew), "repo_folders_breach_changed"));
}

void TestErrors() {
  for (const char* id : {"deep", "name", "twice"}) CHECK(Is(FoldersPathKey(id), kWords + "path_" + id));
  CHECK(!FoldersPathKey(""));
  CHECK(Is(FoldersPathKey(kNew), "repo_folders_path_name"));
  for (const char* id : {"elsewhere", "failed", "full", "gone", "moved", "not_allowed", "not_confirmed", "off",
                         "offline", "too_many", "unsure", "update", "waiting"}) {
    CHECK(Is(FoldersErrorKey(id), kWords + "error_" + id));
  }
  CHECK(!FoldersErrorKey(""));
  // it never reads as done
  CHECK(Is(FoldersErrorKey(kNew), "repo_folders_error_failed"));
  CHECK(Is(FoldersErrorKey("update_required"), "ur_older_than_app"));
}

void TestDone() {
  for (const char* id : {"save", "remove", "lift", "others_on", "others_off", "reset", "roles", "put_back"}) {
    CHECK(Is(FoldersDoneKey(id, true), kWords + "done_" + id));
  }
  CHECK(Is(FoldersDoneKey("put_back", false), "repo_folders_done_put_back_none"));
  CHECK(!FoldersDoneKey(kNew, true));
}

void TestAsks() {
  const FoldersAskKeys on = FoldersAskOf("remove", true);
  const FoldersAskKeys off = FoldersAskOf("remove", false);
  CHECK(Is(on.title, "repo_folders_ask_remove") && Is(off.title, "repo_folders_ask_remove"));
  CHECK(Is(on.text, "repo_folders_ask_remove_others_on") && Is(off.text, "repo_folders_ask_remove_others_off"));
  CHECK(Is(on.yes, "repo_folders_take_away") && on.danger && off.danger);
  for (const char* id : {"lift", "others_on", "others_off", "reset"}) {
    const FoldersAskKeys keys = FoldersAskOf(id, true);
    CHECK(Is(keys.title, kWords + "ask_" + id));
    CHECK(Is(keys.text, kWords + "ask_" + id + "_text"));
    CHECK(Is(keys.yes, kWords + id));
    CHECK(keys.danger == (std::string_view(id) != "others_on"));
  }
  // nobody says yes to what has no words
  for (const char* id : {"", "save", "put_back", kNew}) CHECK(!FoldersAskOf(id, true).title);
}

void TestFolders() {
  CHECK(FolderOver("design/logos/old") == "design/logos");
  CHECK(FolderOver("design").empty());
  CHECK(FolderOver("").empty());
  CHECK(FolderIn("", "design") == "design");
  CHECK(FolderIn("design", "logos") == "design/logos");
}

}  // namespace

int main() {
  TestNotes();
  TestStates();
  TestPeople();
  TestBranches();
  TestErrors();
  TestDone();
  TestAsks();
  TestFolders();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
