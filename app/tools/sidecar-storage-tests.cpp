// Executable spec for what the pages over Storage work out for themselves: what the ids of the
// changes that aren't in the storage say, and what a choice there asks first
// (App/Sidecar/Core/KeptChangesWords.h), and how the sdk's lines and buttons of a move are
// drawn (StorageLineWords.h), and what is said and offered of a storage in an enclave
// (StorageEnclaveWords.h).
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
#include "Sidecar/Core/StorageEnclaveWords.h"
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
  CHECK(Is(KeptChangeErrorKey("no_room"), "unsaved_queue_full"));
  CHECK(!KeptChangeErrorKey(""));
  CHECK(Is(KeptChangeErrorKey(kNew), "unsent_error_failed"));
  CHECK(Is(KeptChangeErrorKey("update_required"), "ur_older_than_app"));
}

// What can't be taken back asks first, and nothing else does.
void TestKeptChangesChoices() {
  for (const char* id : {"again", "mine", "keep_deleted", "bring_back", "theirs", "keep_file", "both", "delete", "forget"}) {
    CHECK(KeptChangeLabelKey(id));
  }
  // one that this app has no words for has no button
  CHECK(!KeptChangeLabelKey(kNew) && !KeptChangeLabelKey(""));
  for (const char* id : {"keep", "keep_deleted", "take", "delete"}) {
    CHECK(Is(KeptChangeQuestionOf(id, false).title, std::string("unsent_") + id + "_title"));
    CHECK(KeptChangeQuestionOf(id, false).line);
  }
  // a version that isn't kept is said to be lost, for each choice that replaces one
  CHECK(Is(KeptChangeQuestionOf("keep", true).line, "unsent_keep_line_none"));
  CHECK(Is(KeptChangeQuestionOf("keep_deleted", true).line, "unsent_keep_line_none"));
  CHECK(Is(KeptChangeQuestionOf("keep", false).line, "unsent_keep_line"));
  CHECK(!KeptChangeQuestionOf("", false).title && !KeptChangeQuestionOf(kNew, false).title);
}

void TestFolderOfPath() {
  CHECK(FolderOfPath("C:\\Users\\sam\\Documents\\a.txt") == "C:\\Users\\sam\\Documents");
  CHECK(FolderOfPath("D:\\a.txt") == "D:\\");
  CHECK(FolderOfPath("\\\\nas\\share\\a.txt") == "\\\\nas\\share");
  CHECK(FolderOfPath("a.txt").empty() && FolderOfPath("").empty());
}

// What comes into the storage, what stays and what a copy says are the shared text's, an id each.
void TestStorageBringWords() {
  for (const char* id : {"repositories", "mail", "addresses", "vault", "agents", "settings"}) {
    CHECK(Is(StorageBroughtKey(id).key, std::string("storage_brought_") + id));
    // the others' words are plain, whatever their count
    CHECK(StorageBroughtKey(id).counted == (std::string_view(id) == "repositories"));
  }
  CHECK(!StorageBroughtKey(kNew).key);
  for (const char* id : {"holder", "room", "room_here", "app", "unmetered", "readers", "retry"}) {
    CHECK(Is(StorageBringWaitsKey(id), std::string("storage_brought_waits_") + id));
  }
  CHECK(!StorageBringWaitsKey("") && !StorageBringWaitsKey(kNew));
  for (const char* id : {"other_member", "not_admin", "readers", "rules", "differs", "access", "left_out",
                         "unfinished"}) {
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
  for (const char* id : {"asked", "copying", "current", "behind", "ahead", "full", "damaged", "leaving", "left"}) {
    CHECK(Is(StorageCopyKeyOf(id).key, std::string("storage_copy_") + id));
  }
  CHECK(StorageCopyKeyOf("current").takes == StorageCopyTakes::Until);
  CHECK(StorageCopyKeyOf("behind").takes == StorageCopyTakes::Until);
  CHECK(StorageCopyKeyOf("copying").takes == StorageCopyTakes::Sizes);
  // no time stands beside changes that the storage lacks
  CHECK(StorageCopyKeyOf("ahead").takes == StorageCopyTakes::Nothing);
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
  CHECK(Is(TakeoutErrorKey("update_required"), "ur_older_than_app"));
  CHECK(Is(TakeoutUnlockKey("UNLOCK_TOO_MANY"), "unlock_too_many"));
  // what speaks of a saved login isn't said here
  CHECK(Is(TakeoutUnlockKey("UNLOCK_CHANGED"), "takeout_error_unlock"));
  CHECK(TakeoutFolderMoved("folder_gone") && TakeoutFolderMoved("folder_other") && !TakeoutFolderMoved("folder"));
}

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

// A line and a button of a later sdk have no words here; a tone of one is text.
void TestStorageLines() {
  const StorageLineWords* size = StorageLineWordsOf("storage_device_offer_size");
  CHECK(size && size->says[0] == StorageSays::Name && size->says[1] == StorageSays::Size && !size->counted);
  const StorageLineWords* days = StorageLineWordsOf("storage_end_days");
  CHECK(days && days->counted && days->says[0] == StorageSays::Count && days->says[1] == StorageSays::Nothing);
  // what was moved is freed where it comes from
  const StorageLineWords* freeing = StorageLineWordsOf("storage_move_freeing");
  CHECK(freeing && freeing->says[0] == StorageSays::Name && freeing->says[1] == StorageSays::From);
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
  CHECK(StorageActOf("unlock_enclave") == StorageAct::Unlock && IsStorageButtonWord("enclave_reopen_unlock"));
  CHECK(StorageActOf("open_devices") == StorageAct::Devices && StorageActOf("open_copies") == StorageAct::Copies);
  CHECK(StorageActOf(kNew) == StorageAct::Unknown && StorageActOf("") == StorageAct::Unknown);
}

void TestStorageEnclave() {
  const auto word = [](const char* id) -> const char* {
    const EnclaveLineWords* const words = EnclaveLineWordsOf(id);
    return words ? words->word : nullptr;
  };
  CHECK(Is(word("locked"), "enclave_reopen_locked") && Is(word("ended"), "enclave_reopen_ended"));
  // no cloud of this computer's is named, and a day only where one is said
  CHECK(EnclaveLineWordsOf("locked_elsewhere")->names == EnclaveNames::Nothing);
  CHECK(EnclaveLineWordsOf("ending")->names == EnclaveNames::CloudAndDay);
  CHECK(!word("") && !word(kNew));
  CHECK(Is(EnclaveErrorWordOf("enclave_store_late"), "enclave_reopen_error_again"));
  CHECK(!EnclaveErrorWordOf("CLOUD_DENIED") && !EnclaveErrorWordOf(kNew));

  CHECK(EnclaveActOf({.canUnlock = true}) == EnclaveAct::None);
  CHECK(EnclaveActOf({.stateId = "locked"}) == EnclaveAct::None);
  CHECK(EnclaveActOf({.stateId = "locked", .canUnlock = true}) == EnclaveAct::Unlock);
  // it stays while the press is on its way
  CHECK(EnclaveActOf({.stateId = "opening", .isUnlocking = true}) == EnclaveAct::Unlock);
  CHECK(EnclaveActOf({.stateId = "ending", .canUnlock = true}) == EnclaveAct::Update);
  CHECK(EnclaveActOf({.stateId = "locked", .canUnlock = true, .needsSignIn = true}) == EnclaveAct::SignIn);
  CHECK(EnclaveActOf({.stateId = "locked", .needsSignIn = true, .isSigningIn = true}) == EnclaveAct::CancelSignIn);
  CHECK(EnclaveActOf({.stateId = "move_out"}) == EnclaveAct::Move);
  // what opens it goes before what moves it
  CHECK(EnclaveActOf({.stateId = "locked", .canUnlock = true, .alsoMoveOut = true}) == EnclaveAct::Unlock);
  CHECK(EnclaveActOf({.stateId = "silent", .alsoMoveOut = true}) == EnclaveAct::Move);
  CHECK(EnclaveActOf({.stateId = "ended"}) == EnclaveAct::None);
}

}  // namespace

int main() {
  TestKeptChangesWords();
  TestKeptChangesChoices();
  TestFolderOfPath();
  TestStorageBringWords();
  TestTakeoutWords();
  TestTakeoutMissing();
  TestStorageLines();
  TestStorageActs();
  TestStorageEnclave();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
