// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/StorageBrought.h"

#include <utility>

#include "Sidecar/Core/StorageBringWords.h"

namespace urnw::sidecar::storage {

using kit::hstring;

std::wstring HolderIn(const std::string& holder) {
  return holder.empty() ? InSentence(Loc("remote_harnesses_unnamed")) : InSentence(holder);
}

hstring JoinLine(const JoinStands& now) {
  if (now.state == urnet::SidecarStorageJoinLooking) return Loc("storage_join_looking");
  if (now.state == urnet::SidecarStorageJoinBringing) return Loc("storage_join_bringing");
  if (now.state == urnet::SidecarStorageJoinDeclined) return Loc("storage_join_declined");
  if (now.state == urnet::SidecarStorageJoinAway) return Say("storage_join_away", HolderIn(now.holder));
  if (now.state == urnet::SidecarStorageJoinLetIn) return Say("storage_join_let_in", HolderIn(now.holder));
  if (now.state == urnet::SidecarStorageJoinCompare || now.state == urnet::SidecarStorageJoinAsk) {
    return now.holderKind == urnet::SidecarStorageHolderHosted ? Loc("storage_join_about_hosted")
                                                               : Say("storage_join_about", HolderIn(now.holder));
  }
  // the sdk's word for it: "everything" stands only where nothing stayed on this device
  if (now.state == urnet::SidecarStorageJoinDone) return Loc("storage_join_done");
  if (now.state == urnet::SidecarStorageJoinDoneSome) return Loc("storage_join_done_some");
  return {};
}

bool JoinEnded(const std::string& state) {
  return state == urnet::SidecarStorageJoinDone || state == urnet::SidecarStorageJoinDoneSome;
}

void AddBringing(std::vector<kit::Item>& items, const hstring& activity, const BringingNow& now) {
  hstring words;
  if (now.waits == urnet::SidecarStorageBringWaitsHolder) {
    words = Say("storage_brought_waits_holder", HolderIn(now.holder));
  } else if (const char* waits = StorageBringWaitsKey(now.waits)) {
    words = Loc(waits);
  } else if (0 < now.totalByteCount) {
    words = Say("storage_brought_progress", SizeInSentence(now.doneByteCount), SizeInSentence(now.totalByteCount));
  }
  // while it waits nothing is at work
  items.push_back({.key = "progress",
                   .part = kit::ProgressLines{
                       .progress = kit::ProgressOfCount(now.doneByteCount, 0, now.totalByteCount),
                       .words = words,
                       .activity = now.waits.empty() ? activity : hstring{}}});
}

hstring BroughtName(const std::string& kind, const std::string& name) {
  if (!name.empty()) return NameText(name);
  const StorageCountKey words = StorageBroughtKey(kind);
  // a kind whose words count things has no name for one of them
  return words.key && !words.counted ? Loc(words.key) : Loc("remote_harnesses_unnamed");
}

void AddStayed(std::vector<kit::Item>& items, const std::vector<Stayed>& stayed) {
  kit::Group group;
  for (const Stayed& one : stayed) {
    const char* reason = StorageStaysKey(one.reason);
    group.rows.push_back({.key = "stays-" + std::to_string(group.rows.size()),
                          .title = BroughtName(one.kind, one.name),
                          .whole = true,
                          .supporting = reason ? Loc(reason) : hstring{},
                          .end = one.bring ? kit::End::Act(*one.bring) : kit::End{}});
  }
  if (group.rows.empty()) return;
  items.push_back({.key = "stays-title", .part = kit::SectionTitle{Loc("storage_join_stays")}});
  items.push_back({.key = "stays", .part = std::move(group)});
}

}  // namespace urnw::sidecar::storage
