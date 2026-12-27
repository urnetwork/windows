// Executable spec for what the pages over Storage work out for themselves: what the ids of the
// changes that aren't in the storage say, and what a choice there asks first
// (App/Sidecar/Core/KeptChangesWords.h), and how the sdk's lines and buttons of a move are
// drawn (StorageLineWords.h).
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
#include "Sidecar/Core/StorageBringWords.h"
#include "Sidecar/Core/StorageLineWords.h"
#include "Sidecar/Core/TakeoutWords.h"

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

// What comes into the storage, what stays and what a copy says are the shared text's, an id each.
void TestStorageBringWords() {
  for (const char* id : {"repositories", "mail", "addresses", "vault", "agents", "programs", "settings"}) {
    CHECK(Is(StorageBroughtKey(id).key, std::string("storage_brought_") + id));
    CHECK(StorageBroughtKey(id).counted == (std::string_view(id) != "vault" && std::string_view(id) != "settings"));
  }
  CHECK(!StorageBroughtKey(kNew).key);
  for (const char* id : {"holder", "room", "room_here", "app", "unmetered", "readers", "retry"}) {
    CHECK(Is(StorageBringWaitsKey(id), std::string("storage_brought_waits_") + id));
  }
  CHECK(!StorageBringWaitsKey("") && !StorageBringWaitsKey(kNew));
  for (const char* id : {"other_member", "not_admin", "readers", "rules", "differs", "left_out"}) {
    CHECK(Is(StorageStaysKey(id), std::string("storage_stays_") + id));
  }
  CHECK(!StorageStaysKey(kNew));
  for (const char* id : {"missing", "differs", "erased", "same", "closed"}) {
    CHECK(Is(StorageBackRowKey(id).key, std::string("storage_back_") + id));
    CHECK(StorageBackRowKey(id).counted == (std::string_view(id) == "differs"));
  }
  CHECK(!StorageBackRowKey(kNew).key);
  for (const char* id : {"files", "folder", "network", "words", "room", "room_there", "rules", "retry"}) {
    CHECK(Is(StorageBackErrorKey(id), std::string("storage_back_error_") + id));
  }
  CHECK(!StorageBackErrorKey("") && Is(StorageBackErrorKey(kNew), "storage_back_error_retry"));
  for (const char* id : {"asked", "copying", "current", "behind", "full", "damaged", "leaving"}) {
    CHECK(Is(StorageCopyKeyOf(id).key, std::string("storage_copy_") + id));
  }
  CHECK(StorageCopyKeyOf("current").takes == StorageCopyTakes::Until);
  CHECK(StorageCopyKeyOf("behind").takes == StorageCopyTakes::Until);
  CHECK(StorageCopyKeyOf("copying").takes == StorageCopyTakes::Sizes);
  CHECK(!StorageCopyKeyOf("").key && !StorageCopyKeyOf(kNew).key);
}

void TestTakeoutWords() {
  CHECK(TakeoutFaceOf("idle") == TakeoutFace::Ask && TakeoutFaceOf("counting") == TakeoutFace::Ask);
  CHECK(TakeoutFaceOf("ready") == TakeoutFace::Ask);
  CHECK(TakeoutFaceOf("running") == TakeoutFace::Running && TakeoutFaceOf("waiting") == TakeoutFace::Running);
  CHECK(TakeoutFaceOf("stopped") == TakeoutFace::Stopped && TakeoutFaceOf("done") == TakeoutFace::Done);
  CHECK(TakeoutFaceOf("") == TakeoutFace::Unknown && TakeoutFaceOf(kNew) == TakeoutFace::Unknown);
  for (const char* id : {"files", "repositories", "mail", "logins", "sessions", "programs", "settings"}) {
    CHECK(Is(TakeoutPartKey(id), std::string("takeout_part_") + id));
  }
  // what this app can't name is left out
  CHECK(!TakeoutPartKey(kNew) && !TakeoutPartKey(""));
  for (const char* id : {"old_versions", "elsewhere", "mail_elsewhere", "calendars", "passkeys", "logins",
                         "logins_here", "team", "team_closed", "groups", "members", "drafts", "unread"}) {
    CHECK(Is(TakeoutLeftKey(id).key, std::string("takeout_left_") + id));
  }
  CHECK(TakeoutLeftKey("team_closed").counted && TakeoutLeftKey("groups").counted);
  CHECK(TakeoutLeftKey("team").counted && TakeoutLeftKey("unread").counted && !TakeoutLeftKey("passkeys").counted);
  CHECK(!TakeoutLeftKey(kNew).key);
  for (const char* id : {"folder", "folder_gone", "folder_other", "no_room", "network", "locked", "busy", "typed",
                         "unlock", "person_only", "unavailable", "failed"}) {
    CHECK(Is(TakeoutErrorKey(id), std::string("takeout_error_") + id));
  }
  CHECK(!TakeoutErrorKey(""));
  CHECK(Is(TakeoutErrorKey(kNew), "takeout_error_failed"));
  CHECK(Is(TakeoutUnlockKey("UNLOCK_TOO_MANY"), "unlock_too_many"));
  // what speaks of a saved login isn't said here
  CHECK(Is(TakeoutUnlockKey("UNLOCK_CHANGED"), "takeout_error_unlock"));
  CHECK(TakeoutFolderMoved("folder_gone") && TakeoutFolderMoved("folder_other") && !TakeoutFolderMoved("folder"));
}

// The copy begins in the folder that was picked and in no other, once it was looked at.
// What belongs in the copy and can't be read: five rows, then all that the snapshot lists, and
// what is beyond them in one line.
void TestTakeoutMissing() {
  CHECK(TakeoutMissingRows(0, false) == 0 && TakeoutMissingRows(5, false) == 5);
  CHECK(TakeoutMissingRows(6, false) == 5 && TakeoutMissingRows(6, true) == 6);
  // while some are folded away the line would count them wrong
  CHECK(TakeoutMissingMore(9, 6, 5) == 0);
  CHECK(TakeoutMissingMore(9, 6, 6) == 3 && TakeoutMissingMore(6, 6, 6) == 0);
  // none of them is of a part that this app knows: it still says how many
  CHECK(TakeoutMissingMore(2, 0, 0) == 2);
  CHECK(TakeoutMissingMore(0, 0, 0) == 0 && TakeoutMissingMore(1, 3, 3) == 0);
}

void TestTakeoutStart() {
  CHECK(TakeoutStartOf({}) == TakeoutStart::Wait);
  CHECK(TakeoutStartOf({.isReading = true, .canBegin = true}) == TakeoutStart::Wait);
  // the snapshot is of the folder before
  CHECK(TakeoutStartOf({.canBegin = true}) == TakeoutStart::Wait);
  CHECK(TakeoutStartOf({.isPlace = true, .isReading = true, .canBegin = true}) == TakeoutStart::Wait);
  CHECK(TakeoutStartOf({.isPlace = true, .canBegin = true}) == TakeoutStart::Begin);
  CHECK(TakeoutStartOf({.isPlace = true}) == TakeoutStart::Stop);
  CHECK(TakeoutStartOf({.isPlace = true, .canBegin = true, .hasError = true}) == TakeoutStart::Stop);
}

// A line and a button of a later sdk have no words here; a tone of one is text.
void TestStorageLines() {
  const StorageLineWords* size = StorageLineWordsOf("storage_device_offer_size");
  CHECK(size && size->says[0] == StorageSays::Name && size->says[1] == StorageSays::Size && !size->counted);
  const StorageLineWords* days = StorageLineWordsOf("storage_end_days");
  CHECK(days && days->counted && days->says[0] == StorageSays::Count && days->says[1] == StorageSays::Nothing);
  CHECK(!StorageLineWordsOf(kNew) && !StorageLineWordsOf(""));
  for (const StorageLineWords& words : kStorageLineWords) {
    CHECK(StorageLineWordsOf(words.id) == &words);
    // the first place is filled first, and only days are counted
    CHECK(words.says[0] != StorageSays::Nothing || words.says[1] == StorageSays::Nothing);
    CHECK(!words.counted || words.says[0] == StorageSays::Count);
  }
  CHECK(IsStorageButtonWord("storage_home_row") && IsStorageButtonWord("storage_move_lost_wait"));
  CHECK(!IsStorageButtonWord(kNew) && !IsStorageButtonWord(""));
  CHECK(StorageToneOf("caution") == StorageTone::Caution && StorageToneOf("progress") == StorageTone::Progress);
  CHECK(StorageToneOf("") == StorageTone::Text && StorageToneOf(kNew) == StorageTone::Text);
}

// An action that isn't known is none of the sdk's: its button is left out.
void TestStorageActs() {
  for (const char* id : {"start", "pause", "resume", "cancel", "refresh", "mobile_data", "pause_session",
                         "remove_device", "keep_device", "go_on_without"}) {
    CHECK(StorageActOf(id) == StorageAct::Press);
  }
  CHECK(StorageActOf("leave") == StorageAct::Leave);
  CHECK(StorageActOf("open_plan") == StorageAct::Plan && StorageActOf("open_payment") == StorageAct::Payment);
  CHECK(StorageActOf("open_credit") == StorageAct::Credit && StorageActOf("open_home") == StorageAct::Home);
  CHECK(StorageActOf("open_takeout") == StorageAct::Takeout && StorageActOf("open_export") == StorageAct::Export);
  CHECK(StorageActOf("open_support") == StorageAct::Support);
  CHECK(StorageActOf(kNew) == StorageAct::Unknown && StorageActOf("") == StorageAct::Unknown);
}

}  // namespace

int main() {
  TestKeptChangesWords();
  TestKeptChangesAsk();
  TestFolderOfPath();
  TestStorageBringWords();
  TestTakeoutWords();
  TestTakeoutMissing();
  TestTakeoutStart();
  TestStorageLines();
  TestStorageActs();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
