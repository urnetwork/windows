// Changes that aren't in the storage (ST20): what was made on this computer while the storage's
// device was away or full, and that met a newer version or was refused. It is nowhere else, so
// it stays until the person decides. Only their presses choose, one change at a time, and no
// choice is marked for them.
//
// Names, folders and what the files say are the words of whoever made them: text alone, and in
// no log.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/KeptChangesWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {

using kit::hstring;

namespace {

using Controller = urnet::SidecarStorageConflictsViewController;
using Snapshot = urnet::SidecarStorageConflictsSnapshot;
using Conflict = urnet::SidecarStorageConflict;
using Version = urnet::SidecarStorageConflictVersion;
using Items = std::vector<kit::Item>;

bool Removed(const std::optional<Version>& version) { return version && version->removed; }

hstring NameOf(const Conflict& conflict) {
  if (!conflict.name.empty()) return bot::PathText(conflict.name);
  if (conflict.kind_id == urnet::SidecarStorageConflictKindDeposit) return Loc("unsent_deposit");
  return Loc("unsent_mail");
}

// This computer's version: who made it, when, and how much it is.
hstring MineText(const Version& mine) {
  const std::wstring when = InSentence(DateTimeText(mine.at_millis));
  if (mine.removed) return Say(mine.by_agent ? "unsent_here_deleted_agent" : "unsent_here_deleted", when);
  return Say(mine.by_agent ? "unsent_here_agent" : "unsent_here", when, SizeInSentence(mine.byte_count));
}

hstring TheirsText(const Version& theirs) {
  const hstring name = bot::DeviceName(theirs.device_name);
  if (theirs.at_millis <= 0) return name;
  const std::wstring when = InSentence(DateTimeText(theirs.at_millis));
  if (!theirs.removed) return Say("unsent_there", InSentence(name), when);
  if (theirs.device_name.empty()) return Say("unsent_there_deleted_unnamed", when);
  return Say("unsent_there_deleted", InSentence(name), when);
}

// What stands under a version's line. One that is still without a word after its text was
// asked for has none to show here.
hstring VersionNote(const Version& version, bool compared) {
  if (version.removed) return version.at_millis <= 0 ? Loc("old_versions_removed") : hstring{};
  if (version.text_state_id == urnet::SidecarStorageConflictTextOther ||
      (compared && version.text_state_id == urnet::SidecarStorageConflictTextNone)) {
    return Loc("unsent_text_other");
  }
  if (version.text_state_id == urnet::SidecarStorageConflictTextFailed) return Loc("unsent_text_failed");
  return {};
}

// Its text wasn't asked for, or may be there at the next try.
bool CanAskText(const std::optional<Version>& version, bool compared) {
  return version && !version->removed &&
         ((!compared && version->text_state_id == urnet::SidecarStorageConflictTextNone) ||
          version->text_state_id == urnet::SidecarStorageConflictTextFailed);
}

bool IsReading(const std::optional<Version>& version) {
  return version && version->text_state_id == urnet::SidecarStorageConflictTextReading;
}

using Choice = urnet::SidecarStorageConflictChoice;

// The question before a choice, none where nothing is lost by it.
std::optional<kit::Question> QuestionOf(const Conflict& conflict, const Choice& choice) {
  const KeptChangeQuestion asks = KeptChangeQuestionOf(choice.asks_id, choice.keeps_no_old_versions);
  if (!asks.title) return std::nullopt;
  return kit::Question{
      .title = Loc(asks.title),
      .text = bot::Paragraphs(
          {NameOf(conflict), Loc(asks.line), choice.theirs_unseen ? Loc("unsent_take_unseen") : hstring{}}),
      .action = {.label = Loc(KeptChangeLabelKey(choice.label_id)), .danger = choice.danger}};
}

// This app has the words for it: one whose question it can't say is not offered.
bool Offers(const Conflict& conflict, const Choice& choice) {
  return KeptChangeLabelKey(choice.label_id) && (choice.asks_id.empty() || QuestionOf(conflict, choice));
}

class StorageConflictsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit StorageConflictsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("unsent_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStorageConflictsViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    const std::vector<Conflict>& rows = ValuesOf(now_ ? now_->rows : std::nullopt);
    DropQuestion(rows);
    Items items;
    if (now_ && now_->done) AddDone(items, *now_->done);
    if (!rows.empty()) items.push_back({.key = "intro", .part = kit::Note{Loc("unsent_intro")}});
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("unsent_none")),
                                        .failed = std::wstring(Loc("storage_unread"))}));
    for (const Conflict& row : rows) AddConflict(items, row);
    Show(std::move(items));
  }

 private:
  // A choice that has nothing to tell says nothing: the change left the list.
  void AddDone(Items& items, const urnet::SidecarStorageConflictDone& done) {
    std::vector<hstring> lines;
    if (!done.copy_name.empty()) lines.push_back(Say("unsent_done_copy", InSentence(bot::PathText(done.copy_name))));
    if (done.waits) lines.push_back(Loc("unsent_done_waits"));
    if (lines.empty()) return;
    if (!done.name.empty()) lines.insert(lines.begin(), bot::PathText(done.name));
    items.push_back(MessageItem("done", bot::Paragraphs(lines), kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                                              Act([](const Controller& c) {
                                                                                c.clearConflictDone();
                                                                              });
                                                                            }}));
  }

  void AddConflict(Items& items, const Conflict& conflict) {
    const std::string at = conflict.key + "-";
    const std::string asked = conflict.key + "/" + conflict.version_key;
    if (IsReading(conflict.mine) || IsReading(conflict.theirs)) compared_.insert(asked);
    const bool compared = compared_.contains(asked);
    kit::Group card;
    card.rows.push_back({.key = at + "what",
                         .title = NameOf(conflict),
                         .whole = true,
                         .supporting = bot::RowLines({bot::PathText(conflict.folder_path),
                                                      Loc(KeptChangeReasonKey(conflict.reason_id))})});
    if (conflict.mine) AddVersion(card, at + "mine", *conflict.mine, MineText(*conflict.mine), compared);
    if (conflict.theirs) {
      AddVersion(card, at + "theirs", *conflict.theirs, TheirsText(*conflict.theirs), compared);
    } else if (conflict.reason_id == urnet::SidecarStorageConflictReasonChanged) {
      card.rows.push_back({.key = at + "theirs",
                           .title = Loc(conflict.theirs_offline ? "unsent_there_offline" : "unsent_there_unread"),
                           .whole = true});
    }
    items.push_back({.key = at + "card", .part = std::move(card)});

    // what came of the last save, and why a choice did nothing
    if (const auto& paths = ValuesOf(conflict.saved_paths); !paths.empty()) {
      const hstring folder = bot::PathText(std::string(FolderOfPath(paths.front())));
      AddSaid(items, at + "saved", Say("unsent_saved", InSentence(folder)), kit::Tone::Neutral);
    }
    const char* error = KeptChangeErrorKey(
        noPath_ == conflict.key ? urnet::SidecarStorageConflictErrorFolder : conflict.error_id);
    if (error) AddSaid(items, at + "error", Loc(error), kit::Tone::Danger);
    AddActs(items, conflict, at, compared);
  }

  static void AddVersion(kit::Group& card, const std::string& key, const Version& version, const hstring& who,
                         bool compared) {
    kit::Row row{.key = key, .title = who, .whole = true, .supporting = VersionNote(version, compared)};
    if (version.text_state_id == urnet::SidecarStorageConflictTextReading) row.end = kit::End::Busy(Loc("unsent_compare"));
    card.rows.push_back(std::move(row));
    // plain text, whatever is in it: the sdk took out what no screen may draw
    if (version.text_state_id == urnet::SidecarStorageConflictTextShown && !version.text.empty()) {
      card.rows.push_back({.key = key + "-text", .title = winrt::to_hstring(version.text), .code = true, .whole = true});
    }
  }

  // Every choice in view and all alike, two beside each other where they fit.
  void AddActs(Items& items, const Conflict& conflict, const std::string& at, bool compared) {
    // nothing else begins while one of them is on its way
    const bool free = conflict.taking_id.empty() && !conflict.saving;
    std::vector<kit::Action> actions;
    if (conflict.can_save && (CanAskText(conflict.mine, compared) || CanAskText(conflict.theirs, compared))) {
      actions.push_back({.label = Loc("unsent_compare"),
                         .run = [this, key = conflict.key] {
                           Press([key](const Controller& c) { c.compareConflict(key); });
                         },
                         .enabled = free});
    }
    const bool both = conflict.mine && conflict.theirs && !Removed(conflict.mine) && !Removed(conflict.theirs);
    std::optional<kit::Action> save;
    if (conflict.can_save) {
      save = kit::Action{.label = Loc(both ? "unsent_save_both" : "unsent_save_one"),
                         .run = [this, key = conflict.key] { ChooseFolder(key); },
                         .enabled = free,
                         .busy = conflict.saving};
    }
    for (const Choice& choice : ValuesOf(conflict.choices)) {
      if (!Offers(conflict, choice)) continue;
      // it stands before what deletes the only version
      if (choice.take_id == urnet::SidecarStorageConflictTakeDelete && save) {
        actions.push_back(*std::exchange(save, {}));
      }
      if (choice.may_be_twice) items.push_back({.key = at + "twice", .part = kit::Note{Loc("unsent_again_twice")}});
      actions.push_back({.label = Loc(KeptChangeLabelKey(choice.label_id)),
                         .run = [this, conflict, choice] { Take(conflict, choice); },
                         .danger = choice.danger,
                         .enabled = free,
                         .busy = conflict.taking_id == choice.take_id});
    }
    if (save) actions.push_back(*std::move(save));
    for (size_t i = 0; i < actions.size(); i += 2) {
      kit::Actions pair{.equal = true};
      for (size_t j = i; j < std::min(i + 2, actions.size()); ++j) pair.actions.push_back(actions[j]);
      items.push_back({.key = at + "acts-" + std::to_string(i / 2), .part = std::move(pair)});
    }
  }

  // For the versions that stood there as it was pressed: the sdk takes none for others.
  void Take(const Conflict& conflict, const Choice& choice) {
    const auto settle = [this, key = conflict.key, versionKey = conflict.version_key, take = choice.take_id] {
      Press([key, versionKey, take](const Controller& c) { c.settleConflict(key, versionKey, take); });
    };
    std::optional<kit::Question> question = QuestionOf(conflict, choice);
    if (!question) {
      settle();
      return;
    }
    question->action.run = settle;
    askedKey_ = conflict.key;
    askedVersion_ = conflict.version_key;
    question_ = Ask(*std::move(question));
  }

  // A question is of what stood there: with another version the person looks again.
  void DropQuestion(const std::vector<Conflict>& rows) {
    const auto question = question_.get();
    if (!question) return;
    const bool stands = std::any_of(rows.begin(), rows.end(), [this](const Conflict& row) {
      return row.key == askedKey_ && row.version_key == askedVersion_;
    });
    if (stands) return;
    question_ = nullptr;
    question.Hide();
  }

  // Whatever the person does next, the folder that had no path is a thing of the past, and
  // no longer in the way of what came of the act.
  void Press(std::function<void(const Controller&)> act) {
    noPath_.clear();
    Act(std::move(act));
  }

  void ChooseFolder(const std::string& key) {
    PickFolder([this, weak = weak_from_this(), key](std::string path) {
      if (!weak.lock()) return;
      // one on a phone or a camera has no path to write to
      noPath_ = path.empty() ? key : std::string();
      if (path.empty()) {
        if (const std::optional<Snapshot> now = now_) Draw(&*now);
        return;
      }
      Act([key, path = std::move(path)](const Controller& c) { c.saveVersions(key, path); });
    });
  }

  std::optional<Snapshot> now_;
  // the change whose folder can't be written to
  std::string noPath_;
  // the changes whose texts were asked for, each with the versions it had then
  std::set<std::string> compared_;
  // the open question, and what it is of
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::ContentDialog> question_;
  std::string askedKey_;
  std::string askedVersion_;
};

// ---- to look at with no account ------------------------------------------------------

constexpr int64_t kSampleTime = 1'798'300'000'000;

Version SampleVersion(bool here) {
  Version version;
  version.here = here;
  version.at_millis = kSampleTime - (here ? 0 : 3'600'000);
  version.byte_count = here ? 14'000 : 0;
  if (!here) version.device_name = "office-desktop";
  return version;
}

void AddSampleChoice(Conflict& conflict, const char* take, const char* label, const char* asks, bool danger) {
  if (!conflict.choices) conflict.choices.emplace();
  Choice choice;
  choice.take_id = take;
  choice.label_id = label;
  choice.asks_id = asks;
  choice.danger = danger;
  choice.may_be_twice = choice.take_id == urnet::SidecarStorageConflictTakeAgain &&
                        conflict.reason_id == urnet::SidecarStorageConflictReasonUncertain;
  choice.theirs_unseen = choice.take_id == urnet::SidecarStorageConflictTakeTheirs && conflict.theirs_offline;
  conflict.choices->push_back(std::move(choice));
}

Conflict SampleConflict(const char* key, const char* kind, const char* name, const char* reason) {
  Conflict conflict;
  conflict.key = key;
  conflict.version_key = reason;
  conflict.kind_id = kind;
  conflict.name = name;
  conflict.reason_id = reason;
  conflict.mine = SampleVersion(true);
  conflict.can_save = true;
  return conflict;
}

Conflict SampleChanged(const char* key, const char* name) {
  Conflict changed = SampleConflict(key, urnet::SidecarStorageConflictKindFile, name,
                                    urnet::SidecarStorageConflictReasonChanged);
  changed.folder_path = "projects/a-website";
  changed.theirs = SampleVersion(false);
  AddSampleChoice(changed, urnet::SidecarStorageConflictTakeMine, "mine", urnet::SidecarStorageConflictAsksKeep, false);
  AddSampleChoice(changed, urnet::SidecarStorageConflictTakeTheirs, "theirs", urnet::SidecarStorageConflictAsksTake, true);
  AddSampleChoice(changed, urnet::SidecarStorageConflictTakeBoth, "both", "", false);
  return changed;
}

Conflict SampleRefused(const char* key, const char* kind, const char* name, const char* reason) {
  Conflict refused = SampleConflict(key, kind, name, reason);
  AddSampleChoice(refused, urnet::SidecarStorageConflictTakeAgain, "again", "", false);
  AddSampleChoice(refused, urnet::SidecarStorageConflictTakeDelete, "delete", urnet::SidecarStorageConflictAsksDelete, true);
  return refused;
}

}  // namespace

void AddStorageConflicts(Areas& areas) {
  areas.AddScreen(kStorageConflicts, MakesScreen<StorageConflictsScreen>());
  const auto add = [&areas](const char* name, std::vector<Conflict> rows,
                            std::optional<urnet::SidecarStorageConflictDone> done = {}) {
    Snapshot sample;
    sample.read = SampleRead(rows.empty() ? urnet::SidecarReadEmpty : urnet::SidecarReadContent);
    sample.rows = std::move(rows);
    sample.done = std::move(done);
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<StorageConflictsScreen>(std::move(sample)),
                            .at = {{kStorageConflicts, ""}}});
  };
  add("unsent-none", {});
  const Conflict changed = SampleChanged("1", "an-invoice-with-a-name-that-is-long.md");
  add("unsent", {changed,
                 SampleRefused("2", urnet::SidecarStorageConflictKindFile, "index.html",
                               urnet::SidecarStorageConflictReasonNoRoom),
                 SampleRefused("3", urnet::SidecarStorageConflictKindMail, "",
                               urnet::SidecarStorageConflictReasonUncertain),
                 SampleRefused("4", urnet::SidecarStorageConflictKindDeposit, "",
                               urnet::SidecarStorageConflictReasonNotAllowed)});
  Conflict compared = changed;
  compared.mine->text_state_id = compared.theirs->text_state_id = urnet::SidecarStorageConflictTextShown;
  compared.mine->text = "# Invoice 12\n\n- 14 hours\n- due in 30 days\n";
  compared.theirs->text = "# Invoice 12\n\n- 12 hours\n- due in 14 days\n";
  Conflict other = SampleChanged("2", "logo.png");
  other.mine->text_state_id = urnet::SidecarStorageConflictTextOther;
  other.theirs->text_state_id = urnet::SidecarStorageConflictTextFailed;
  Conflict reading = SampleChanged("3", "notes.txt");
  reading.mine->text_state_id = reading.theirs->text_state_id = urnet::SidecarStorageConflictTextReading;
  add("unsent-compared", {compared, other, reading});
  Conflict deletedHere = SampleChanged("1", "old.txt");
  deletedHere.mine->removed = deletedHere.mine->by_agent = true;
  deletedHere.choices.reset();
  AddSampleChoice(deletedHere, urnet::SidecarStorageConflictTakeMine, urnet::SidecarStorageConflictLabelKeepDeleted,
                  urnet::SidecarStorageConflictAsksKeepDeleted, true);
  AddSampleChoice(deletedHere, urnet::SidecarStorageConflictTakeTheirs, urnet::SidecarStorageConflictLabelKeepFile, "",
                  false);
  Conflict deletedThere = SampleChanged("2", "kept.txt");
  deletedThere.theirs->removed = true;
  deletedThere.theirs->device_name.clear();
  deletedThere.choices->front().label_id = urnet::SidecarStorageConflictLabelBringBack;
  deletedThere.choices->front().asks_id.clear();
  Conflict offline = SampleChanged("3", "plan.txt");
  offline.theirs.reset();
  offline.theirs_offline = true;
  offline.choices.reset();
  AddSampleChoice(offline, urnet::SidecarStorageConflictTakeTheirs, "theirs", urnet::SidecarStorageConflictAsksTake, true);
  add("unsent-deleted", {deletedHere, deletedThere, offline});
  Conflict taking = changed;
  taking.taking_id = urnet::SidecarStorageConflictTakeBoth;
  Conflict saving = SampleRefused("2", urnet::SidecarStorageConflictKindFile, "index.html",
                                  urnet::SidecarStorageConflictReasonRepositoryGone);
  saving.saving = true;
  Conflict saved = SampleRefused("3", urnet::SidecarStorageConflictKindMail, "",
                                 urnet::SidecarStorageConflictReasonFailed);
  saved.saved_paths = urnet::StringList{"C:\\Users\\sam\\Documents\\message.eml"};
  Conflict unsure = SampleRefused("4", urnet::SidecarStorageConflictKindFile, "a.txt",
                                  urnet::SidecarStorageConflictReasonNotStorable);
  unsure.error_id = urnet::SidecarStorageConflictErrorUnsure;
  urnet::SidecarStorageConflictDone done;
  done.name = "budget.csv";
  done.taken_id = urnet::SidecarStorageConflictTakeBoth;
  done.copy_name = "budget (sam-laptop).csv";
  done.waits = true;
  add("unsent-busy", {taking, saving, saved, unsure}, done);
}

}  // namespace urnw::sidecar::storage
