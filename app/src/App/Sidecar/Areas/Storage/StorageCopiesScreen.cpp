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
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Core/RemovalWords.h"
#include "Sidecar/Core/StorageBringWords.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageCopiesViewController;
using Snapshot = urnet::SidecarStorageCopiesSnapshot;
using CopyRow = urnet::SidecarStorageCopyRow;
using Question = urnet::SidecarStorageTakeOverQuestion;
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
      // the open question says more than that the person still has the device
      const bool asked =
          snapshot->other_holder && snapshot->notice_id == urnet::SidecarStorageNoticeOtherHolder;
      AddNotice(items, asked ? std::string() : snapshot->notice_id, snapshot->notice_text,
                [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("storage_copy_none")),
                                        .failed = std::wstring(Loc("storage_unread"))}));
    if (snapshot && HasContent(*snapshot)) {
      AddHead(items, *snapshot);
      AddRows(items, *snapshot);
    }
    Show(std::move(items));
    DrawQuestion(snapshot);
  }

 private:
  void AddHead(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::wstring holder = InSentence(DeviceName(now.holder_name));
    // with URnetwork's own storage nobody keeps a full copy: the page is this device's alone then
    if (now.holder_kind_id != urnet::SidecarStorageHolderHosted) {
      items.push_back({.key = "about", .part = kit::Note{Say("storage_copy_about", holder)}});
    }
    if (now.holder_removed) {
      items.push_back(WordsItem("holder", Say("storage_copy_removed", holder)));
    } else if (0 < now.away_since_millis) {
      items.push_back(
          WordsItem("holder", Say("storage_copy_away", holder, InSentence(bot::ClockText(now.away_since_millis)))));
      // an enclave that restarted has everything still: using a copy in its place would lose the rest
      if (now.holder_locked) AddSaid(items, "holder-locked", Say("storage_copy_holder_locked", holder), kit::Tone::Caution);
    }
    const std::wstring next = InSentence(DeviceName(now.take_over_name));
    if (now.take_over_id == urnet::SidecarStorageTakeOverDone) {
      items.push_back(WordsItem("take-over", Say("storage_copy_took_over", next)));
    } else if (now.take_over_id == urnet::SidecarStorageTakeOverWaits) {
      items.push_back(WordsItem("take-over", Say("storage_copy_took_over", next)));
      AddLost(items, now);
    } else if (now.take_over_id == urnet::SidecarStorageTakeOverRunning) {
      items.push_back(WordsItem("take-over", Say("storage_copy_taking_over", next)));
      AddBringing(items, {}, {now.done_byte_count, now.total_byte_count, now.waits_id, now.take_over_name});
    }
  }

  // What its removal does to the app on the lost device, where somebody can say so.
  static void AddSignsOut(std::vector<kit::Item>& items, const Snapshot& now) {
    if (const char* key = SignOutHintKey(now.sign_out_hint_id)) items.push_back(WordsItem("signs-out", Loc(key)));
  }

  // The storage is here already, and the lost device still in the network. Removing it is
  // what the person said yes to: their key comes, and no second question.
  void AddLost(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::wstring old = InSentence(DeviceName(now.take_over_old_name));
    items.push_back(WordsItem("lost", Say("storage_copy_lost_stays", old)));
    AddSignsOut(items, now);
    items.push_back({.key = "lost-remove",
                     .part = kit::Actions{{{.label = Say("storage_copy_lost_remove", old),
                                            .run = [this] { Act([](const Controller& c) { c.removeLost(); }); },
                                            .danger = true,
                                            .enabled = now.act_id.empty(),
                                            .busy = now.act_id == urnet::SidecarStorageCopyActionRemoveLost}}}});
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
                     {StateWords(copy),
                      copy.unread_count == 0 ? hstring{}
                                             : SayCount("storage_copy_unread", copy.unread_count, copy.unread_count),
                      copy.left_out_count == 0 ? hstring{} : Loc("storage_left_out")})};
    if (copy.left_out_count != 0) row.supportingTone = kit::Tone::Caution;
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
    } else if (copy.action_id == urnet::SidecarStorageCopyActionDelete) {
      kit::Action erase{.label = Loc("storage_copy_delete"),
                        .run = [this, copy] { AskDelete(copy); },
                        .danger = true,
                        .enabled = free};
      row.end = copy.can_remove ? kit::End::Menu({std::move(erase), std::move(remove)}) : kit::End::Act(std::move(erase));
    } else if (copy.action_id == urnet::SidecarStorageCopyActionTakeOver) {
      kit::Action use{.label = Loc("storage_copy_take_over"),
                      .run = [this, key] { Act([key](const Controller& c) { c.askTakeOver(key); }); },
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

  // This device's own copy, whose changes may be nowhere else.
  void AskDelete(const CopyRow& copy) {
    Ask({.title = Say("storage_copy_delete_title", InSentence(DeviceName(copy.device_name))),
         .text = Loc("storage_copy_delete_body"),
         .action = {.label = Loc("storage_copy_delete"),
                    .run = [this, key = copy.key] { Act([key](const Controller& c) { c.delete_(key); }); },
                    .danger = true}});
  }

  // It can't be taken back: what the copy lacks is gone with the old device. So all of that
  // stands in the question, by name, and there is no yes while the sdk doesn't know it. The
  // yes is to these words alone: with other ones the sdk has another question.
  void DrawQuestion(const Snapshot* now) {
    // after the yes, a device that this one never heard of stands in the way
    if (storage::AskOtherHolder(
            sheet_, holderAsked_, root(), context(),
            now ? now->other_holder : std::optional<urnet::SidecarStorageOtherHolder>{},
            now && now->act_id == urnet::SidecarStorageCopyActionHolderLost,
            [this](const std::string& key) { Act([key](const Controller& c) { c.confirmHolderLost(key); }); },
            [this] { Act([](const Controller& c) { c.cancelHolderLost(); }); })) {
      return;
    }
    const Question* question = now && now->take_over_question ? &*now->take_over_question : nullptr;
    if (!question) {
      sheet_.Close();
      return;
    }
    const std::wstring device = InSentence(DeviceName(question->device_name));
    const std::wstring old = InSentence(DeviceName(question->old_name));
    SheetParts sheet{.title = Say("storage_copy_take_over_title", device)};
    auto& items = sheet.items;
    items.push_back(WordsItem("body", Say("storage_copy_take_over_body", device, old)));
    AddSignsOut(items, *now);
    items.push_back(WordsItem("time", question->current_at_millis == 0
                                          ? Loc("storage_copy_take_over_unfinished")
                                          : Say("storage_copy_take_over_time",
                                                InSentence(bot::ClockText(question->current_at_millis)), old)));
    if (!question->missing_known) {
      const hstring checking = Loc("storage_copy_take_over_checking");
      items.push_back({.key = "checking",
                       .part = kit::Group{{{.key = "checking",
                                            .title = checking,
                                            .whole = true,
                                            .end = kit::End::Busy(checking)}}}});
    }
    AddLeftOut(items, question->left_out_count);
    if (question->missing_known && 0 < question->missing_count) AddMissing(items, *question);
    const int64_t version = question->question_version;
    sheet.action = {.label = Loc("storage_copy_take_over"),
                    .run = [this, version] { Act([version](const Controller& c) { c.confirmTakeOver(version); }); },
                    .danger = true,
                    .enabled = question->can_confirm,
                    .agrees = true};
    sheet.asked = std::to_string(version);
    sheet_.Show(root(), context(), std::move(sheet), [this] { Act([](const Controller& c) { c.cancelTakeOver(); }); });
  }

  static void AddMissing(std::vector<kit::Item>& items, const Question& question) {
    AddSaid(items, "missing", SayCount("storage_copy_take_over_missing", question.missing_count, bot::CountIn(question.missing_count)),
            kit::Tone::Caution);
    kit::Group group;
    for (const std::string& name : ValuesOf(question.missing_names)) {
      group.rows.push_back(
          {.key = "missing-" + std::to_string(group.rows.size()), .title = NameText(name), .whole = true});
    }
    if (0 < question.more_count) {
      group.rows.push_back(
          {.key = "missing-more",
           .title = SayCount("storage_copy_take_over_missing_more", question.more_count, bot::CountIn(question.more_count)),
           .whole = true});
    }
    if (!group.rows.empty()) items.push_back({.key = "missing-names", .part = std::move(group)});
  }

  // the device whose question is in the sheet, "" for none
  std::string holderAsked_;
  // last, so it closes before what it reads
  SheetSlot sheet_;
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
  Snapshot ahead = Sample();
  ahead.rows->at(0).state_id = urnet::SidecarStorageCopyAhead;
  ahead.rows->at(0).action_id = urnet::SidecarStorageCopyActionDelete;
  ahead.rows->at(0).can_remove = true;
  add("storage-copies-ahead", ahead);
  Snapshot away = Sample();
  away.away_since_millis = 1'765'500'000'000;
  away.rows->at(0).action_id = urnet::SidecarStorageCopyActionTakeOver;
  away.rows->at(0).can_remove = true;
  add("storage-copies-away", away);
  Snapshot locked = away;
  locked.holder_locked = true;
  locked.rows->at(2).state_id = urnet::SidecarStorageCopyLeft;
  add("storage-copies-locked", locked);
  away.sign_out_hint_id = urnet::SidecarSignOutHintUnless;
  away.take_over_question = Question{.question_version = 1,
                                     .key = "1",
                                     .device_name = "studio",
                                     .old_name = "nas",
                                     .current_at_millis = 1'765'400'000'000,
                                     .missing_known = true,
                                     .missing_count = 3,
                                     .missing_names = urnet::StringList{"field-notes", "reports"},
                                     .more_count = 1,
                                     .can_confirm = true};
  add("storage-copies-question", away);
  Snapshot other = Sample();
  other.other_holder = urnet::SidecarStorageOtherHolder{
      .key = "0195b1c2", .name = "studio-mini", .short_id = "0195b1c2", .since_millis = 1'760'000'000'000};
  add("storage-copies-other-holder", other);
  other.other_holder->name.clear();
  other.other_holder->since_millis = 0;
  add("storage-copies-other-holder-unnamed", other);
  other.other_holder.reset();
  other.notice_id = urnet::SidecarStorageNoticeOtherHolder;
  other.rows->at(1).state_id = urnet::SidecarStorageCopyPartial;
  other.rows->at(1).left_out_count = 3;
  other.rows->at(1).current_at_millis = 1'766'000'000'000;
  add("storage-copies-kept", other);
  away.take_over_question->missing_known = false;
  away.take_over_question->can_confirm = false;
  add("storage-copies-checking", away);
  Snapshot taking = Sample();
  taking.take_over_id = urnet::SidecarStorageTakeOverRunning;
  taking.take_over_name = "studio";
  taking.done_byte_count = 400'000'000;
  taking.total_byte_count = 3'000'000'000;
  add("storage-copies-taking-over", taking);
  taking.take_over_id = urnet::SidecarStorageTakeOverWaits;
  taking.take_over_old_name = "nas";
  taking.sign_out_hint_id = urnet::SidecarSignOutHintEnds;
  add("storage-copies-lost-stays", taking);
}

}  // namespace urnw::sidecar::storage
