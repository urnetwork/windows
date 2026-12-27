// "Full copies" (owner decision 1593): other devices of the network that keep everything its
// storage has, and the way to use one where the storage's own device is gone. A row says
// until when a copy has everything, and never more.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/StorageBrought.h"
#include "Sidecar/Core/StorageBringWords.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageCopiesViewController;
using Snapshot = urnet::SidecarStorageCopiesSnapshot;
using CopyRow = urnet::SidecarStorageCopyRow;
using account::WordsItem;
using kit::hstring;

hstring DeviceName(const std::string& name) {
  return name.empty() ? Loc("remote_harnesses_unnamed") : NameText(name);
}

hstring StateWords(const CopyRow& copy) {
  const StorageCopyKey words = StorageCopyKeyOf(copy.state_id);
  if (!words.key) return {};
  switch (words.takes) {
    case StorageCopyTakes::Device:
      return Say(words.key, InSentence(DeviceName(copy.device_name)));
    case StorageCopyTakes::Sizes:
      return Say(words.key, SizeInSentence(copy.done_byte_count), SizeInSentence(copy.total_byte_count));
    case StorageCopyTakes::Until:
      // before its first pass it has nothing to date
      return copy.current_at_millis == 0 ? hstring{}
                                         : Say(words.key, InSentence(bot::ClockText(copy.current_at_millis)));
    case StorageCopyTakes::Nothing:
      break;
  }
  return Loc(words.key);
}

class StorageCopiesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit StorageCopiesScreen(const ScreenContext& context) : ControllerScreen(context, Loc("storage_copy_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStorageCopiesViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    if (snapshot) {
      AddNotice(items, snapshot->notice_id, snapshot->notice_text,
                [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("storage_copy_none")),
                                        .failed = std::wstring(Loc("storage_unread"))}));
    if (snapshot && HasContent(*snapshot)) {
      AddHead(items, *snapshot);
      AddRows(items, *snapshot);
    }
    Show(std::move(items));
  }

 private:
  static void AddHead(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::wstring holder = InSentence(DeviceName(now.holder_name));
    items.push_back({.key = "about", .part = kit::Note{Say("storage_copy_about", holder)}});
    if (now.holder_removed) {
      items.push_back(WordsItem("holder", Say("storage_copy_removed", holder)));
    } else if (0 < now.away_since_millis) {
      items.push_back(
          WordsItem("holder", Say("storage_copy_away", holder, InSentence(bot::ClockText(now.away_since_millis)))));
    }
    const std::wstring next = InSentence(DeviceName(now.take_over_name));
    if (now.take_over_id == urnet::SidecarStorageTakeOverDone) {
      items.push_back(WordsItem("take-over", Say("storage_copy_took_over", next)));
    } else if (now.take_over_id == urnet::SidecarStorageTakeOverRunning ||
               now.take_over_id == urnet::SidecarStorageTakeOverWaits) {
      items.push_back(WordsItem("take-over", Say("storage_copy_taking_over", next)));
      AddBringing(items, {}, {now.done_byte_count, now.total_byte_count, now.waits_id, now.take_over_name});
    }
  }

  void AddRows(std::vector<kit::Item>& items, const Snapshot& now) {
    std::string group;
    std::vector<kit::Row> rows;
    const auto flush = [&items, &group, &rows] {
      if (rows.empty()) return;
      if (group == urnet::SidecarStorageCopyGroupOther) {
        items.push_back({.key = group + "-title", .part = kit::SectionTitle{Loc("other_device_title")}});
      }
      items.push_back({.key = group, .part = kit::Group{std::exchange(rows, {})}});
    };
    for (const CopyRow& copy : ValuesOf(now.rows)) {
      if (copy.group_id != group) {
        flush();
        group = copy.group_id;
      }
      rows.push_back(RowOf(now, copy));
    }
    flush();
  }

  kit::Row RowOf(const Snapshot& now, const CopyRow& copy) {
    kit::Row row{.key = "copy-" + copy.key,
                 .title = DeviceName(copy.device_name),
                 .supporting = bot::RowLines(
                     {StateWords(copy), copy.unread_count == 0 ? hstring{}
                                                               : SayCount("storage_copy_unread", copy.unread_count,
                                                                          copy.unread_count)})};
    if (copy.this_device) row.pill = {.text = Loc("manage_devices_this_device")};
    if (!now.act_id.empty() && now.act_key == copy.key) {
      row.end = kit::End::Busy(row.title);
      return row;
    }
    const bool free = now.act_id.empty();
    const std::string key = copy.key;
    kit::Action remove{.label = Loc("storage_copy_remove"),
                       .run = [this, copy] { AskRemove(copy); },
                       .danger = true,
                       .enabled = free};
    if (copy.action_id == urnet::SidecarStorageCopyActionAdd) {
      row.end = kit::End::Act({.label = Loc("storage_copy_add"),
                               .run = [this, key] { Act([key](const Controller& c) { c.add(key); }); },
                               .enabled = free});
    } else if (copy.action_id == urnet::SidecarStorageCopyActionRemove) {
      row.end = kit::End::Act(std::move(remove));
    } else if (copy.action_id == urnet::SidecarStorageCopyActionTakeOver) {
      kit::Action use{.label = Loc("storage_copy_take_over"),
                      .run = [this, copy, old = now.holder_name] { AskTakeOver(copy, old); },
                      .danger = true,
                      .enabled = free};
      row.end = copy.can_remove ? kit::End::Menu({std::move(use), std::move(remove)}) : kit::End::Act(std::move(use));
    }
    return row;
  }

  void AskRemove(const CopyRow& copy) {
    Ask({.title = Say("storage_copy_remove_title", InSentence(DeviceName(copy.device_name))),
         .text = Loc("storage_copy_remove_body"),
         .action = {.label = Loc("storage_copy_remove"),
                    .run = [this, key = copy.key] { Act([key](const Controller& c) { c.remove(key); }); },
                    .danger = true}});
  }

  // It can't be taken back: what the old device alone had is gone, and the question says so,
  // with what the copy never had.
  void AskTakeOver(const CopyRow& copy, const std::string& old) {
    const std::wstring device = InSentence(DeviceName(copy.device_name));
    hstring text = Say("storage_copy_take_over_body", device, InSentence(bot::ClockText(copy.current_at_millis)),
                       InSentence(DeviceName(old)));
    if (0 < copy.unread_count) {
      text = text + L"\n\n" + SayCount("storage_copy_unread", copy.unread_count, copy.unread_count);
    }
    Ask({.title = Say("storage_copy_take_over_title", device),
         .text = text,
         .action = {.label = Loc("storage_copy_take_over"),
                    .run = [this, key = copy.key] { Act([key](const Controller& c) { c.takeOver(key); }); },
                    .danger = true}});
  }
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample() {
  Snapshot now;
  now.read = SampleRead("content");
  now.offered = true;
  now.holder_kind_id = urnet::SidecarStorageHolderDevice;
  now.holder_name = "nas";
  now.copy_count = 1;
  const auto row = [](const char* key, const char* group, const char* name, const char* state, const char* action) {
    CopyRow copy;
    copy.key = key;
    copy.group_id = group;
    copy.device_name = name;
    copy.state_id = state;
    copy.action_id = action;
    copy.current_at_millis = 1'766'000'000'000;
    return copy;
  };
  now.rows = urnet::SidecarStorageCopyRowList{
      row("1", urnet::SidecarStorageCopyGroupCopies, "studio", urnet::SidecarStorageCopyCurrent,
          urnet::SidecarStorageCopyActionRemove),
      row("2", urnet::SidecarStorageCopyGroupCopies, "desk", urnet::SidecarStorageCopyCopying,
          urnet::SidecarStorageCopyActionRemove),
      row("3", urnet::SidecarStorageCopyGroupOther, "travel-laptop-with-a-long-name-from-the-office",
          urnet::SidecarStorageCopyNone, urnet::SidecarStorageCopyActionAdd)};
  now.rows->at(0).this_device = true;
  now.rows->at(0).unread_count = 2;
  now.rows->at(1).done_byte_count = 1'200'000'000;
  now.rows->at(1).total_byte_count = 3'000'000'000;
  return now;
}

}  // namespace

void AddStorageCopies(Areas& areas) {
  areas.AddScreen(kStorageCopies, MakesScreen<StorageCopiesScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StorageCopiesScreen>(sample)});
  };
  add("storage-copies", Sample());
  Snapshot away = Sample();
  away.away_since_millis = 1'765'500'000'000;
  away.rows->at(0).action_id = urnet::SidecarStorageCopyActionTakeOver;
  away.rows->at(0).can_remove = true;
  add("storage-copies-away", away);
  Snapshot taking = Sample();
  taking.take_over_id = urnet::SidecarStorageTakeOverRunning;
  taking.take_over_name = "studio";
  taking.done_byte_count = 400'000'000;
  taking.total_byte_count = 3'000'000'000;
  add("storage-copies-taking-over", taking);
}

}  // namespace urnw::sidecar::storage
