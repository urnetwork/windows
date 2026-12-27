// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/StorageBrought.h"

#include <utility>

#include "Sidecar/Core/StorageBringWords.h"

namespace urnw::sidecar::storage {

using kit::hstring;

void AddBringing(std::vector<kit::Item>& items, const hstring& activity, const BringingNow& now) {
  hstring words;
  if (now.waits == urnet::SidecarStorageBringWaitsHolder) {
    words = Say("storage_brought_waits_holder", now.holder.empty() ? InSentence(Loc("remote_harnesses_unnamed")) : InSentence(now.holder));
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
                          .supporting = reason ? Loc(reason) : hstring{}});
  }
  if (group.rows.empty()) return;
  items.push_back({.key = "stays-title", .part = kit::SectionTitle{Loc("storage_join_stays")}});
  items.push_back({.key = "stays", .part = std::move(group)});
}

}  // namespace urnw::sidecar::storage
