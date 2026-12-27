// Executable spec for what the pages over Storage work out for themselves: what the ids of the
// changes that aren't in the storage say, and what a choice there asks first
// (App/Sidecar/Core/KeptChangesWords.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-storage-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#include "Sidecar/Core/KeptChangesWords.h"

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

void TestKeptChangesWords() {
  for (const char* id : {"changed", "not_allowed", "repository_gone", "no_room", "not_storable", "failed", "uncertain",
                         "content_lost", "refused"}) {
    CHECK(Is(KeptChangeReasonKey(id), std::string("unsent_reason_") + id));
  }
  CHECK(Is(KeptChangeReasonKey(kNew), "unsent_reason_refused"));
  for (const char* id : {"moved", "waits", "holder_offline", "folder", "unsure", "failed"}) {
    CHECK(Is(KeptChangeErrorKey(id), std::string("unsent_error_") + id));
  }
  CHECK(!KeptChangeErrorKey(""));
  CHECK(Is(KeptChangeErrorKey(kNew), "unsent_error_failed"));
}

// What can't be taken back asks first, and nothing else does.
void TestKeptChangesAsk() {
  CHECK(KeptChangeAskOf("mine", false, false) == KeptChangeAsk::Keep);
  CHECK(KeptChangeAskOf("mine", true, false) == KeptChangeAsk::KeepDeletes);
  CHECK(KeptChangeAskOf("mine", false, true) == KeptChangeAsk::Nothing);
  CHECK(KeptChangeAskOf("theirs", false, false) == KeptChangeAsk::Take);
  CHECK(KeptChangeAskOf("theirs", false, true) == KeptChangeAsk::Take);
  CHECK(KeptChangeAskOf("theirs", true, false) == KeptChangeAsk::Nothing);
  CHECK(KeptChangeAskOf("delete", false, false) == KeptChangeAsk::Delete);
  CHECK(KeptChangeAskOf("delete", true, false) == KeptChangeAsk::Nothing);
  for (const bool removed : {false, true}) {
    CHECK(KeptChangeAskOf("both", removed, false) == KeptChangeAsk::Nothing);
    CHECK(KeptChangeAskOf("again", removed, false) == KeptChangeAsk::Nothing);
  }
}

void TestFolderOfPath() {
  CHECK(FolderOfPath("C:\\Users\\sam\\Documents\\a.txt") == "C:\\Users\\sam\\Documents");
  CHECK(FolderOfPath("D:\\a.txt") == "D:\\");
  CHECK(FolderOfPath("\\\\nas\\share\\a.txt") == "\\\\nas\\share");
  CHECK(FolderOfPath("a.txt").empty() && FolderOfPath("").empty());
}

}  // namespace

int main() {
  TestKeptChangesWords();
  TestKeptChangesAsk();
  TestFolderOfPath();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
