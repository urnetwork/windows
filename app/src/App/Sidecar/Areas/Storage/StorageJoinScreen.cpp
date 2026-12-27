// "Bring this device's files in" (owner decision 1593): this device has a storage of its own
// beside its network's. The person compares one number, sees what comes along, and says yes
// once; the rest follows by itself, also with this page closed and after a restart.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Storage/StorageBrought.h"
#include "Sidecar/Core/StorageBringWords.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageJoinViewController;
using Snapshot = urnet::SidecarStorageJoinSnapshot;
using Reader = urnet::SidecarStorageReaderRow;
using account::WordsItem;
using kit::hstring;

hstring ReaderWords(const Reader& reader) {
  const std::wstring people = bot::NamesInSentence(reader.people_names);
  const std::wstring name = InSentence(BroughtName(reader.kind_id, reader.name));
  if (reader.more_count == 0) return Say("storage_join_readers", people, name);
  return SayCount("storage_join_readers_more", reader.more_count, reader.more_count, people, name);
}

class StorageJoinScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit StorageJoinScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("storage_join_title")),
        asked_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    SetBody(asked_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openStorageJoinViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    // nothing is left to bring anywhere
    if (snapshot && HasContent(*snapshot) && snapshot->state_id == urnet::SidecarStorageJoinNone && canGoBack()) {
      if (!std::exchange(left_, true)) context().back();
      return;
    }
    std::vector<kit::Item> items;
    settings::Asked asked;
    std::vector<kit::Action> foot;
    if (snapshot) {
      AddNotice(items, snapshot->notice_id, snapshot->notice_text,
                [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    items.push_back(ReadItem(snapshot, {.failed = std::wstring(Loc("storage_unread"))}));
    if (snapshot && HasContent(*snapshot)) {
      AddState(items, *snapshot);
      AddParts(items, *snapshot);
      AddReaders(items, *snapshot);
      AddNames(items, *snapshot);
      std::vector<Stayed> stayed;
      for (const auto& row : ValuesOf(snapshot->stays)) {
        stayed.push_back({row.kind_id, row.name, row.reason_id, BringOf(*snapshot, row)});
      }
      AddStayed(items, stayed);
      AddFoot(foot, *snapshot);
      if (snapshot->can_answer) {
        // how far it is and what came of a press isn't asked
        asked.request = AskedBy(*snapshot, {"version", "read", "number_version", "can_answer", "done_byte_count",
                                            "total_byte_count", "waits_id", "act_id", "act_key", "notice_id",
                                            "notice_text"});
      }
    }
    asked_->Show(std::move(items), std::move(asked), std::move(foot));
  }

 private:
  // What stayed can come after all.
  std::optional<kit::Action> BringOf(const Snapshot& now, const urnet::SidecarStorageStayedRow& row) {
    const bool busy = now.act_id == urnet::SidecarStorageJoinActBring && now.act_key == row.key;
    if (!row.can_bring && !busy) return std::nullopt;
    return kit::Action{.label = Loc("storage_join_bring_stayed"),
                       .run = [this, key = row.key] { Act([key](const Controller& c) { c.bringStayed(key); }); },
                       .enabled = now.act_id.empty(),
                       .busy = busy};
  }

  static void AddNumber(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.number_text.empty()) return;
    items.push_back({.key = "number", .part = kit::Words{winrt::to_hstring(now.number_text), kit::WordsUse::Code}});
  }

  static void AddState(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::string& state = now.state_id;
    if (state == urnet::SidecarStorageJoinBringing) {
      AddBringing(items, Loc("storage_join_bringing"),
                  {now.done_byte_count, now.total_byte_count, now.waits_id, now.holder_name});
      return;
    }
    const hstring line = JoinLine({state, now.holder_kind_id, now.holder_name});
    if (line.empty()) return;
    if (state == urnet::SidecarStorageJoinLooking) {
      items.push_back(
          {.key = "looking",
           .part = kit::Group{{{.key = "looking", .title = line, .whole = true, .end = kit::End::Busy(line)}}}});
      return;
    }
    items.push_back(WordsItem("state", line));
    if (state == urnet::SidecarStorageJoinCompare) {
      items.push_back(WordsItem("compare", Say("storage_join_compare", HolderIn(now.holder_name))));
    }
    if (state == urnet::SidecarStorageJoinCompare || state == urnet::SidecarStorageJoinLetIn) AddNumber(items, now);
  }

  static void AddParts(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group parts;
    for (const auto& part : ValuesOf(now.parts)) {
      const StorageCountKey words = StorageBroughtKey(part.kind_id);
      if (!words.key) continue;
      parts.rows.push_back({.key = "part-" + part.kind_id,
                            .title = words.counted ? SayCount(words.key, part.count, part.count) : Loc(words.key),
                            .whole = true,
                            .end = 0 < part.byte_count ? kit::End::Value(SizeText(part.byte_count)) : kit::End{}});
    }
    if (!parts.rows.empty()) {
      items.push_back({.key = "comes", .part = kit::SectionTitle{Loc("storage_join_comes")}});
      items.push_back({.key = "parts", .part = std::move(parts)});
    }
    if (now.can_answer) items.push_back({.key = "both-stay", .part = kit::Note{Loc("storage_join_both_stay")}});
  }

  // Who could read a repository there and can't here: the person says yes or no to each.
  void AddReaders(std::vector<kit::Item>& items, const Snapshot& now) {
    for (const Reader& reader : ValuesOf(now.readers)) {
      const bool busy = now.act_id == urnet::SidecarStorageJoinActReaders && now.act_key == reader.key;
      const bool free = now.act_id.empty();
      items.push_back(
          {.key = "readers-" + reader.key,
           .part = kit::Attention{
               .title = BroughtName(reader.kind_id, reader.name),
               .text = ReaderWords(reader),
               .actions = {{.label = Loc("storage_join_readers_leave"),
                            .run = [this, key = reader.key] { Act([key](const Controller& c) { c.leaveOut(key); }); },
                            .enabled = free},
                           {.label = Loc("storage_join_readers_allow"),
                            .run = [this, key = reader.key] { Act([key](const Controller& c) { c.allowReaders(key); }); },
                            .enabled = free || busy,
                            .busy = busy}},
               .equal = true}});
    }
  }

  static void AddNames(std::vector<kit::Item>& items, const Snapshot& now) {
    const bool is = now.state_id == urnet::SidecarStorageJoinBringing || JoinEnded(now.state_id);
    int number = 0;
    for (const auto& name : ValuesOf(now.names)) {
      items.push_back({.key = "name-" + std::to_string(++number),
                       .part = kit::Note{Say(is ? "storage_join_name_is" : "storage_join_name_will",
                                             InSentence(name.name), InSentence(name.as_name))}});
    }
  }

  void AddFoot(std::vector<kit::Action>& foot, const Snapshot& now) {
    const std::string& state = now.state_id;
    if (JoinEnded(state)) {
      foot.push_back({.label = Loc("done"),
                      .run = [this] { Act([](const Controller& c) { c.done(); }); },
                      .busy = now.act_id == urnet::SidecarStorageJoinActDone});
    } else if (state == urnet::SidecarStorageJoinDeclined) {
      foot.push_back({.label = Loc("storage_join_ask_again"),
                      .run = [this] { Act([](const Controller& c) { c.askAgain(); }); },
                      .busy = now.act_id == urnet::SidecarStorageJoinActAskAgain});
    } else if (now.can_answer) {
      const bool compares = state == urnet::SidecarStorageJoinCompare;
      const bool answering = now.act_id == urnet::SidecarStorageJoinActAnswer;
      const auto answer = [this, version = now.number_version](bool yes) {
        return [this, version, yes] { Act([version, yes](const Controller& c) { c.answer(version, yes); }); };
      };
      foot.push_back({.label = compares ? Loc("storage_pair_match") : Loc("storage_join_bring"),
                      .run = answer(true),
                      .busy = answering,
                      .agrees = true});
      foot.push_back({.label = compares ? Loc("storage_pair_mismatch") : Loc("not_now"),
                      .run = answer(false),
                      .enabled = !answering});
    }
  }

  const std::shared_ptr<settings::AskedPage> asked_;
  bool left_ = false;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(const char* state) {
  Snapshot now;
  now.read = SampleRead("content");
  now.state_id = state;
  now.holder_kind_id = urnet::SidecarStorageHolderDevice;
  now.holder_name = "nas";
  now.parts = urnet::SidecarStorageBroughtPartList{
      {.kind_id = urnet::SidecarStorageBroughtRepositories, .count = 3, .byte_count = 1'240'000'000},
      {.kind_id = urnet::SidecarStorageBroughtVault},
      {.kind_id = urnet::SidecarStorageBroughtMail, .count = 214, .byte_count = 38'000'000},
      {.kind_id = urnet::SidecarStorageBroughtSettings}};
  now.names = urnet::SidecarStorageBroughtNameList{
      {.kind_id = urnet::SidecarStorageBroughtRepositories, .name = "notes", .as_name = "notes (studio)"}};
  return now;
}

}  // namespace

void AddStorageJoin(Areas& areas) {
  areas.AddScreen(kStorageJoin, MakesScreen<StorageJoinScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StorageJoinScreen>(sample)});
  };
  Snapshot compare = Sample(urnet::SidecarStorageJoinCompare);
  compare.can_answer = true;
  compare.number_text = "04271 55830 19962 70418\n88105 32764 90031 45527\n61390 07745 22816 53904";
  add("storage-join", compare);
  Snapshot ask = Sample(urnet::SidecarStorageJoinAsk);
  ask.can_answer = true;
  ask.holder_kind_id = urnet::SidecarStorageHolderHosted;
  add("storage-join-ask", ask);
  Snapshot bringing = Sample(urnet::SidecarStorageJoinBringing);
  bringing.done_byte_count = 420'000'000;
  bringing.total_byte_count = 1'278'000'000;
  bringing.readers = urnet::SidecarStorageReaderRowList{
      {.key = "1",
       .kind_id = urnet::SidecarStorageBroughtRepositories,
       .name = "reports",
       .people_names = urnet::StringList{"Ann", "Ben"},
       .more_count = 3}};
  add("storage-join-bringing", bringing);
  bringing.waits_id = urnet::SidecarStorageBringWaitsHolder;
  add("storage-join-waits", bringing);
  add("storage-join-done", Sample(urnet::SidecarStorageJoinDone));
  Snapshot done = Sample(urnet::SidecarStorageJoinDoneSome);
  done.stays = urnet::SidecarStorageStayedRowList{{.key = "1",
                                                   .kind_id = urnet::SidecarStorageBroughtRepositories,
                                                   .name = "field-notes",
                                                   .reason_id = urnet::SidecarStorageStaysLeftOut,
                                                   .can_bring = true},
                                                  {.kind_id = urnet::SidecarStorageBroughtAddresses,
                                                   .reason_id = urnet::SidecarStorageStaysOtherMember}};
  add("storage-join-done-some", done);
  Snapshot declined = Sample(urnet::SidecarStorageJoinDeclined);
  declined.parts.reset();
  declined.names.reset();
  add("storage-join-declined", declined);
}

}  // namespace urnw::sidecar::storage
