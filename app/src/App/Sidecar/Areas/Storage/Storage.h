// The storage screens, each added by its own file, and what they share. The ids are
// the sdk's (sidecar_storage*.go).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::storage {

using pages::Loc;

// ST3 with ST2, ST4 and ST5.
void AddStorageHome(Areas& areas);
// ST3's argument that opens its page for a new repository.
inline constexpr const char* kNewRepository = "new_repository";
// ST3's argument that opens the page of the repository `key` (SidecarStorageRepository's), "" for
// the list.
std::string RepositoryArgument(const std::string& key);
// ST7 to ST16.
void AddStorageMove(Areas& areas);
// ST7's argument from the page where a Team is bought: its storage has to be with
// URnetwork first, and the page leads back there.
inline constexpr const char* kMoveForTeam = "team";
// ST7's argument from Storage, where a person on Pro moves theirs without buying anything.
inline constexpr const char* kMoveForPro = "pro";
// ST7's arguments for the storage's way to a device of the person's: to this one, and to one
// that they choose.
inline constexpr const char* kMoveHome = "home";
inline constexpr const char* kMoveToDevice = "device";
// ST3's argument to begin at the export.
inline constexpr const char* kStorageExport = "export";
// ST18.
void AddPairedDevices(Areas& areas);
// ST19: which files have old versions, and deleting those.
inline constexpr const char* kOldVersions = "ST19";
void AddOldVersions(Areas& areas);
// ST20: changes made here that the storage doesn't have, until the person decides.
inline constexpr const char* kStorageConflicts = "ST20";
void AddStorageConflicts(Areas& areas);
// ST21: a copy of everything that opens without us, in a folder of the person's.
inline constexpr const char* kTakeout = "ST21";
void AddTakeout(Areas& areas);
// Bring this device's own storage into the network's.
inline constexpr const char* kStorageJoin = "storage_join";
void AddStorageJoin(Areas& areas);
// An export or a takeout comes back into the storage in use.
inline constexpr const char* kStorageBringBack = "storage_bring_back";
void AddStorageBringBack(Areas& areas);
// The devices that keep everything the storage has.
inline constexpr const char* kStorageCopies = "storage_copies";
void AddStorageCopies(Areas& areas);
// What Storage's row says of the readable copy (ST21): how it stands, or what it is.
kit::hstring TakeoutLine(const std::optional<urnet::SidecarTakeoutSnapshot>& now);

// What an act that did not simply succeed says, with Dismiss; nothing for none.
// Storage, its pairings and its moves share the ids.
inline void AddNotice(std::vector<kit::Item>& items, const std::string& noticeId, const std::string& text,
                      std::function<void()> dismiss) {
  if (noticeId.empty()) return;
  kit::hstring words = Loc("storage_act_check");
  if (noticeId == "refused") words = text.empty() ? Loc("storage_act_refused") : winrt::to_hstring(text);
  // no window of this computer can ask for its password, so nothing was done
  if (noticeId == urnet::SidecarStorageNoticeNoUnlock) words = Loc("approval_unlock_unsupported");
  if (noticeId == urnet::SidecarStorageNoticeOtherHolder) words = Loc("storage_other_holder_kept");
  items.push_back(MessageItem("notice", words, kit::Action{.label = Loc("dismiss"), .run = std::move(dismiss)}));
}

// Under an export, a copy or a list that lacks what a disk didn't give any more. The
// count itself isn't said.
inline void AddLeftOut(std::vector<kit::Item>& items, int64_t leftOutCount) {
  if (leftOutCount != 0) AddSaid(items, "left-out", Loc("storage_left_out"), kit::Tone::Caution);
}

}  // namespace urnw::sidecar::storage
