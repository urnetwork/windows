// "Bring files back" (owner decision 1593): an export or a takeout comes back into the
// storage in use, whole or in parts, and overwrites nothing. What was picked and what is
// chosen belong to the core: the page shows it again after a restart, and what was cut goes
// on. The 12 words are handed over once and kept nowhere.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ApiKeysPresentation.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Areas/Storage/StorageBrought.h"
#include "Sidecar/Core/StorageBringWords.h"
#include "Sidecar/Shell/KeepsAwake.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageBringBackViewController;
using Snapshot = urnet::SidecarStorageBringBackSnapshot;
using BackRow = urnet::SidecarStorageBringBackRow;
using account::WordsItem;
using kit::hstring;
using Items = std::vector<kit::Item>;
using Foot = std::vector<kit::Action>;

class StorageBringBackScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit StorageBringBackScreen(const ScreenContext& context) : ControllerScreen(context, Loc("storage_back_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStorageBringBackViewController(api);
    });
  }

  void HideSecret() override { words_.Hide(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (!shown_ || shown_->state_id != urnet::SidecarStorageBringBackWords) {
      words_.Clear();
      wrong_ = false;
    }
    // what waits goes on by itself later
    awake_.Set(shown_ && shown_->can_cancel && shown_->waits_id.empty());
    DrawNow();
  }

 private:
  bool isBusy(const char* act) const { return shown_->act_id == act; }
  bool isFree() const { return shown_->act_id.empty(); }

  void DrawNow() {
    ShowsSecret(words_.isShown());
    Items items;
    Foot foot;
    if (shown_) {
      AddNotice(items, shown_->notice_id, shown_->notice_text,
                [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.failed = std::wstring(Loc("storage_unread"))}));
    if (shown_ && HasContent(*shown_)) AddState(items, foot, *shown_);
    Show(std::move(items));
    page().SetFoot(std::move(foot));
  }

  void AddState(Items& items, Foot& foot, const Snapshot& now) {
    const std::string& state = now.state_id;
    if (state == urnet::SidecarStorageBringBackBusy) {
      items.push_back(WordsItem("state", Loc("storage_back_busy")));
      return;
    }
    if (state == urnet::SidecarStorageBringBackRestore) {
      items.push_back(WordsItem("state", Loc("storage_back_restore")));
      foot.push_back({.label = Loc("storage_restore"), .run = [this] { context().open({account::kRestore}); }});
      return;
    }
    items.push_back({.key = "about", .part = kit::Note{Loc("storage_back_about")}});
    if (state == urnet::SidecarStorageBringBackPick) {
      foot.push_back({.label = Loc("storage_export_choose"),
                      .run = [this] { ChooseFolder(); },
                      .enabled = now.can_pick && isFree(),
                      .busy = isBusy(urnet::SidecarStorageBringBackActCheck)});
      foot.push_back({.label = Loc("choose_file"),
                      .run = [this] { ChooseFile(); },
                      .enabled = now.can_pick && isFree(),
                      .plain = true});
      // the full copy that this device keeps, which is ahead of the storage
      if (now.can_pick_copy) {
        foot.push_back({.label = Loc("storage_back_copy"),
                        .run = [this] { Act([](const Controller& c) { c.checkCopy(); }); },
                        .enabled = isFree(),
                        .plain = true});
      }
    } else if (state == urnet::SidecarStorageBringBackChecking || state == urnet::SidecarStorageBringBackComparing) {
      AddBringing(items,
                  Loc(state == urnet::SidecarStorageBringBackChecking ? "storage_back_checking" : "storage_back_comparing"),
                  {now.done_byte_count, now.total_byte_count, now.waits_id, {}});
      AddCancel(foot, now);
    } else if (state == urnet::SidecarStorageBringBackWords) {
      AddMade(items, now);
      AddWords(items, foot, now);
    } else if (state == urnet::SidecarStorageBringBackLetIn) {
      AddMade(items, now);
      items.push_back(WordsItem("state", Say("storage_back_let_in", InSentence(DateTimeText(now.admits_at_millis)))));
    } else if (state == urnet::SidecarStorageBringBackChoose) {
      AddMade(items, now);
      AddLeftOut(items, now.left_out_count);
      AddRows(items, now);
      foot.push_back({.label = Say("storage_back_bring", SizeInSentence(now.chosen_byte_count)),
                      .run = [this] { Act([](const Controller& c) { c.bring(); }); },
                      .enabled = now.can_bring && isFree(),
                      .busy = isBusy(urnet::SidecarStorageBringBackActBring)});
    } else if (state == urnet::SidecarStorageBringBackBringing) {
      AddBringing(items, Loc("storage_back_bringing"),
                  {now.done_byte_count, now.total_byte_count, now.waits_id, now.holder_name});
      AddCancel(foot, now);
    } else if (state == urnet::SidecarStorageBringBackDone) {
      items.push_back(WordsItem("state", Loc("storage_back_done")));
      std::vector<Stayed> stayed;
      for (const BackRow& row : ValuesOf(now.rows)) {
        if (!row.stayed_id.empty()) stayed.push_back({row.kind_id, row.name, row.stayed_id});
      }
      AddStayed(items, stayed);
      foot.push_back({.label = Loc("done"),
                      .run = [this] { Act([](const Controller& c) { c.done(); }); },
                      .enabled = now.can_done && isFree(),
                      .busy = isBusy(urnet::SidecarStorageBringBackActDone)});
    }
    if (0 < now.unknown_count) {
      items.push_back({.key = "unknown",
                       .part = kit::Note{SayCount("storage_back_unknown", now.unknown_count, now.unknown_count)}});
    }
    if (now.can_give_up) {
      // nothing is deleted by it: the files stay where they were picked
      items.push_back({.key = "let-go",
                       .part = kit::Actions{.actions = {{.label = Loc("storage_back_let_go"),
                                                         .run = [this] { Act([](const Controller& c) { c.giveUp(); }); },
                                                         .enabled = isFree(),
                                                         .busy = isBusy(urnet::SidecarStorageBringBackActGiveUp),
                                                         .plain = true}}}});
    }
    if (const char* error = StorageBackErrorKey(now.error_id)) AddSaid(items, "error", Loc(error), kit::Tone::Danger);
  }

  static void AddMade(Items& items, const Snapshot& now) {
    if (now.made_at_millis == 0) return;
    const std::wstring day = InSentence(DayText(now.made_at_millis));
    items.push_back({.key = "made",
                     .part = kit::Note{now.device_name.empty()
                                           ? Say("storage_back_made", day)
                                           : Say("storage_back_made_on", day, InSentence(now.device_name))}});
  }

  void AddCancel(Foot& foot, const Snapshot& now) {
    if (!now.can_cancel) return;
    foot.push_back({.label = Loc("cancel"),
                    .run = [this] { Act([](const Controller& c) { c.cancel(); }); },
                    .busy = isBusy(urnet::SidecarStorageBringBackActCancel)});
  }

  void ChooseFolder() {
    PickFolder([this, weak = weak_from_this()](std::string path) {
      if (weak.lock()) Check(std::move(path));
    });
  }
  void ChooseFile() {
    PickFile([this, weak = weak_from_this()](PickedFile file) {
      if (weak.lock()) Check(winrt::to_string(file.path));
    });
  }
  void Check(std::string path) {
    Act([path = std::move(path)](const Controller& c) { c.check(path); });
  }

  // ---- the 12 words ----

  void AddWords(Items& items, Foot& foot, const Snapshot& now) {
    items.push_back(WordsItem("state", Loc("storage_back_words")));
    items.push_back(words_.Of("words", Loc("recovery_code"), wrong_ ? Loc("storage_restore_words_wrong") : hstring{},
                              kit::Tone::Danger, isFree() && !sending_));
    foot.push_back({.label = Loc("continue_txt"),
                    .run = [this] { Send(); },
                    .enabled = !words_.empty() && now.can_open && isFree() && !sending_,
                    .busy = sending_ || isBusy(urnet::SidecarStorageBringBackActOpen)});
  }

  // Says at once whether they are 12 words at all, and those that aren't stay in the field to
  // be corrected; whether they open these files shows later.
  void Send() {
    if (words_.empty() || sending_ || !shown_ || !shown_->can_open || !isFree()) return;
    sending_ = true;
    wrong_ = false;
    Query<bool>(
        [secret = words_.Read()](const Controller& c) {
          std::string words(reinterpret_cast<const char*>(secret->data()), static_cast<size_t>(secret->size()));
          const bool are = c.open(words);
          apikeys::Wipe(words);
          return are;
        },
        [this](const bool& are) {
          sending_ = false;
          wrong_ = !are;
          if (are) words_.Clear();
          DrawNow();
        });
    DrawNow();
  }

  // ---- what comes back ----

  // One that was deleted for good comes without a tick, and only the person sets it.
  void AddRows(Items& items, const Snapshot& now) {
    const bool free = isFree();
    kit::Group group;
    bool some = false;
    for (const BackRow& row : ValuesOf(now.rows)) {
      const StorageCountKey words = StorageBackRowKey(row.state_id);
      const hstring state = !words.key       ? hstring{}
                            : words.counted ? SayCount(words.key, row.count, row.count)
                                            : Loc(words.key);
      const char* stays = StorageBackStaysKey(row.stayed_id);
      some = some || row.can_choose;
      group.rows.push_back(
          {.key = "back-" + row.key,
           .title = BroughtName(row.kind_id, row.name),
           .supporting = FactsLine({state,
                                    row.as_name.empty() ? hstring{} : Say("storage_back_as", InSentence(row.as_name)),
                                    0 < row.byte_count ? SizeText(row.byte_count) : hstring{},
                                    stays ? Loc(stays) : hstring{}}),
           .end = row.can_choose ? kit::End::Switch(row.chosen,
                                                    [this, key = row.key](bool on) {
                                                      Act([key, on](const Controller& c) { c.choose(key, on); });
                                                    })
                                 : kit::End{},
           .enabled = row.can_choose && free});
    }
    if (some) {
      items.push_back({.key = "all",
                       .part = kit::Group{{{.key = "back-all",
                                            .title = Loc("burner_all"),
                                            .end = kit::End::Switch(now.all_chosen,
                                                                    [this](bool on) {
                                                                      Act([on](const Controller& c) { c.chooseAll(on); });
                                                                    }),
                                            .enabled = free}}}});
    }
    if (!group.rows.empty()) items.push_back({.key = "rows", .part = std::move(group)});
    if (!now.has_room) {
      AddSaid(items, "room",
              Say("storage_back_room", SizeInSentence(now.chosen_byte_count), SizeInSentence(now.free_byte_count)),
              kit::Tone::Danger);
    }
  }

  std::optional<Snapshot> shown_;
  KeepsAwake awake_;
  bool sending_ = false;
  // the last text wasn't 12 words of a recovery code
  bool wrong_ = false;
  settings::SecretField words_{{.changed =
                                    [this] {
                                      if (!words_.empty()) wrong_ = false;
                                      DrawNow();
                                    },
                                .entered = [this] { Send(); },
                                .canShow = true}};
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(const char* state) {
  Snapshot now;
  now.read = SampleRead("content");
  now.state_id = state;
  now.source_kind_id = urnet::SidecarStorageBringBackExport;
  now.made_at_millis = 1'766'000'000'000;
  now.device_name = "studio";
  now.has_room = true;
  return now;
}

}  // namespace

void AddStorageBringBack(Areas& areas) {
  areas.AddScreen(kStorageBringBack, MakesScreen<StorageBringBackScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StorageBringBackScreen>(sample)});
  };
  Snapshot pick = Sample(urnet::SidecarStorageBringBackPick);
  pick.can_pick = true;
  add("storage-back", pick);
  pick.can_pick_copy = true;
  add("storage-back-copy", pick);
  pick.can_pick_copy = false;
  pick.error_id = urnet::SidecarStorageBringBackErrorFiles;
  add("storage-back-error", pick);
  Snapshot words = Sample(urnet::SidecarStorageBringBackWords);
  words.can_open = words.can_give_up = true;
  add("storage-back-words", words);
  Snapshot choose = Sample(urnet::SidecarStorageBringBackChoose);
  const auto row = [](const char* key, const char* name, const char* state, bool chosen, bool can) {
    BackRow back;
    back.key = key;
    back.kind_id = urnet::SidecarStorageBroughtRepositories;
    back.name = name;
    back.state_id = state;
    back.count = 3;
    back.byte_count = 420'000'000;
    back.chosen = chosen;
    back.can_choose = can;
    return back;
  };
  choose.rows = urnet::SidecarStorageBringBackRowList{
      row("1", "notes", urnet::SidecarStorageBringBackMissing, true, true),
      row("2", "website", urnet::SidecarStorageBringBackDiffers, true, true),
      row("3", "old-invoices", urnet::SidecarStorageBringBackErased, false, true),
      row("4", "photos-from-the-studio-and-the-road", urnet::SidecarStorageBringBackSame, false, false)};
  choose.rows->at(1).as_name = "website (studio)";
  choose.chosen_count = 2;
  choose.chosen_byte_count = 840'000'000;
  choose.unknown_count = 1;
  choose.can_bring = choose.can_give_up = true;
  add("storage-back-choose", choose);
  choose.has_room = choose.can_bring = false;
  choose.free_byte_count = 120'000'000;
  add("storage-back-room", choose);
  Snapshot bringing = Sample(urnet::SidecarStorageBringBackBringing);
  bringing.done_byte_count = 210'000'000;
  bringing.total_byte_count = 840'000'000;
  bringing.can_cancel = true;
  add("storage-back-bringing", bringing);
}

}  // namespace urnw::sidecar::storage
