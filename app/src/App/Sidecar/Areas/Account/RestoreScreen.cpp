// "Restore from an export", for a person whose only device is this one (DESIGN.md §18.8,
// owner decision 1271): the export is chosen and checked first, then restored with the 12
// words, and once the three days are over the words are entered again.
//
// Before the words are asked for, the page says when this device is let in, and that the
// export's other devices lose their access, and the person says that none is left. The
// words go to the sdk at once and are kept nowhere. The sdk holds the checked export while
// the person is in another window, and lets go of it when this page is closed.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "ApiKeysPresentation.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/RestoreEntry.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/KeepsAwake.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarStorageRestoreViewController;
using Snapshot = urnet::SidecarStorageRestoreSnapshot;
using Export = urnet::SidecarStorageRestoreExport;
using kit::hstring;
using pages::Loc;
using settings::SecretField;

// ---- words ----

// Why the last act did nothing, "" for none.
hstring ErrorWords(std::string_view id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarStorageRestoreErrorWordsOther) return Loc("storage_restore_words_other");
  if (id == urnet::SidecarStorageRestoreErrorWordsReplaced) return Loc("storage_restore_words_replaced");
  if (id == urnet::SidecarStorageRestoreErrorNoWords) return Loc("storage_restore_no_words");
  if (id == urnet::SidecarStorageRestoreErrorMembers) return Loc("storage_restore_members_app");
  if (id == urnet::SidecarStorageRestoreErrorIndexer) return Loc("storage_restore_indexer_app");
  if (id == urnet::SidecarStorageRestoreErrorKnown) return Loc("storage_restore_known_app");
  if (id == urnet::SidecarStorageRestoreErrorInUse) return Loc("storage_restore_in_use_app");
  if (id == urnet::SidecarStorageRestoreErrorElsewhere) return Loc("storage_restore_elsewhere_app");
  if (id == urnet::SidecarStorageRestoreErrorSignedIn) return Loc("storage_restore_signed_in_app");
  if (id == urnet::SidecarStorageRestoreErrorOtherHolder) return Loc("storage_other_holder_kept");
  if (id == urnet::SidecarStorageRestoreErrorOtherExport) return Loc("storage_restore_other_export");
  if (id == urnet::SidecarStorageRestoreErrorFiles) return Loc("storage_restore_files_app");
  if (id == urnet::SidecarStorageRestoreErrorFolder) return Loc("storage_restore_folder_unread");
  if (id == urnet::SidecarStorageRestoreErrorNoRoom) return Loc("storage_restore_no_room_app");
  return Loc("storage_restore_retry");
}

// From when until when the words are taken again, both with the time: the last day doesn't
// count whole. "" while the store doesn't say.
hstring DatesWords(int64_t fromMillis, int64_t untilMillis) {
  if (fromMillis == 0 || untilMillis == 0) return {};
  return Say("storage_restore_dates_app", InSentence(DateTimeText(fromMillis)), InSentence(DateTimeText(untilMillis)));
}

hstring ActivityWords(std::string_view act) {
  if (act == urnet::SidecarStorageRestoreActCheck) return Loc("storage_restore_checking");
  if (act == urnet::SidecarStorageRestoreActRestore) return Loc("storage_restore_running");
  if (act == urnet::SidecarStorageRestoreActGiveUp) return Loc("storage_restore_giving_up");
  return {};
}

// Why this export can't be restored here at all, "" where nothing is in the way: then no
// words are asked for.
hstring ExportStops(const Export& chosen) {
  // one of their devices lets this one in
  if (1 < chosen.member_count) return Loc("storage_restore_members_app");
  if (!chosen.has_code) return Loc("storage_restore_no_words");
  if (!chosen.has_room) return Loc("storage_restore_no_room_app");
  return {};
}

// ---- the page ----

class RestoreScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit RestoreScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("storage_restore")),
        asked_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    ShowsBeforeNetwork();
    SetBody(asked_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStorageRestoreViewController(api);
    });
  }

  void HideSecret() override {
    code_.Hide();
    again_.Hide();
  }

  // for a preview: the person said that no other device is left, and is asked for the words
  void OpenWords() {
    noneLeft_ = entering_ = true;
    DrawNow();
  }

 protected:
  bool InnerBeside() const override { return false; }

  void Draw(const Snapshot* snapshot) override {
    const std::string was = Chosen();
    // what was typed is for where it stood
    if (snapshot && shown_ && snapshot->state_id != shown_->state_id) again_.Clear();
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    awake_.Set(shown_ && shown_->can_cancel);
    if (IsOver() && canGoBack()) {
      if (!std::exchange(left_, true)) context().back();
      return;
    }
    begun_ = begun_ || (shown_ && shown_->begun);
    // what was said of one export isn't said of another
    if (Chosen() != was) noneLeft_ = false;
    if (!MayRestore()) entering_ = false;
    DrawNow();
    storage::AskOtherHolder(
        holderSheet_, holderAsked_, root(), context(),
        shown_ ? shown_->other_holder : std::optional<urnet::SidecarStorageOtherHolder>{}, isBusy(),
        [this](const std::string& key) { Act([key](const Controller& c) { c.confirmHolderLost(key); }); },
        [this] { Act([](const Controller& c) { c.cancelHolderLost(); }); });
  }

 private:
  // Why the last act did nothing. While the question about another device is open, it
  // says more than this would.
  hstring ErrorSaid() const {
    if (shown_->other_holder && shown_->error_id == urnet::SidecarStorageRestoreErrorOtherHolder) return {};
    return ErrorWords(shown_->error_id);
  }
  // Which export is shown, "" for none.
  std::string Chosen() const {
    if (!shown_ || !shown_->export_) return {};
    return AskedBy(*shown_->export_, {"need_byte_count", "free_byte_count", "has_room"});
  }
  bool isBusy() const { return shown_ && !shown_->act_id.empty(); }
  // What began is restored and this device let in.
  bool IsOver() const {
    return begun_ && !isBusy() && shown_ && shown_->error_id.empty() &&
           shown_->state_id == urnet::SidecarStorageRestoreNone;
  }
  bool TakesExport() const {
    return shown_->state_id == urnet::SidecarStorageRestoreReady ||
           shown_->state_id == urnet::SidecarStorageRestoreStopped;
  }
  bool MayRestore() const {
    return shown_ && !isBusy() && TakesExport() && noneLeft_ && shown_->export_ &&
           ExportStops(*shown_->export_).empty();
  }

  void DrawNow() {
    ShowsSecret(code_.isShown() || again_.isShown());
    std::vector<kit::Item> items;
    settings::Asked asked;
    std::vector<kit::Action> foot;
    // where nothing could be read the host says why, as on every page
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.failed = std::wstring(Loc("load_failed"))}));
    if (shown_ && HasContent(*shown_)) {
      const std::string& state = shown_->state_id;
      if (const hstring activity = ActivityWords(shown_->act_id); !activity.empty()) {
        AddActivity(items, foot, activity);
      } else if (TakesExport()) {
        AddExport(items, asked, foot);
      } else if (state == urnet::SidecarStorageRestoreWaiting) {
        AddWait(items);
      } else if (state == urnet::SidecarStorageRestoreUnfiled) {
        AddWordsAgain(items, asked, foot, Loc("storage_restore_unfiled"));
      } else if (state == urnet::SidecarStorageRestoreLapsed) {
        AddWordsAgain(items, asked, foot, Loc("storage_restore_lapsed"));
      } else if (state == urnet::SidecarStorageRestoreAdmitted) {
        AddWordsAgain(items, asked, foot, Loc("storage_restore_admitted_app"));
      } else if (state == urnet::SidecarStorageRestoreNewCode) {
        AddNewCode(items, foot);
      } else if (state == urnet::SidecarStorageRestoreNone) {
        items.push_back(WordsItem("none", IsOver() ? Loc("waiting_let_in") : Loc("storage_restore_in_use_app")));
      }
    }
    asked_->Show(std::move(items), std::move(asked), std::move(foot));
    DrawWords();
  }

  // ---- what runs ----

  void AddActivity(std::vector<kit::Item>& items, std::vector<kit::Action>& foot, const hstring& activity) {
    const Snapshot& now = *shown_;
    // the total isn't known at first
    const hstring words = now.total_byte_count == 0
                              ? hstring{}
                              : Say("program_status_progress_count", SizeInSentence(now.done_byte_count),
                                    SizeInSentence(now.total_byte_count));
    items.push_back(
        {.key = "progress",
         .part = kit::ProgressLines{
             .progress = kit::ProgressOfCount(now.done_byte_count, 0, now.total_byte_count),
             .words = words,
             .activity = activity}});
    if (now.act_id == urnet::SidecarStorageRestoreActRestore) {
      items.push_back(NoteItem("open", Loc("storage_restore_open_app")));
    }
    if (now.can_cancel) {
      foot.push_back({.label = Loc("cancel"), .run = [this] { Act([](const Controller& c) { c.cancel(); }); }});
    }
  }

  // ---- the export ----

  void AddExport(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {
    const Snapshot& now = *shown_;
    const bool stopped = now.state_id == urnet::SidecarStorageRestoreStopped;
    if (stopped) {
      items.push_back(WordsItem("stopped", Loc("storage_restore_stopped")));
      if (now.stopped_export_millis != 0) {
        items.push_back(NoteItem(
            "stopped-made", Say("storage_restore_stopped_made", InSentence(DayText(now.stopped_export_millis)))));
      }
    } else if (!now.export_) {
      items.push_back(WordsItem("about", Loc("storage_restore_about_app")));
    }
    AddSaid(asked.said, "error", ErrorSaid(), kit::Tone::Danger);
    kit::Action choose{.label = Loc("storage_restore_folder"), .run = [this] { ChooseFolder(); }};
    if (now.export_ && AddChosen(items, asked, *now.export_)) {
      foot.push_back({.label = Loc("storage_restore_enter"),
                      .run =
                          [this] {
                            entering_ = MayRestore();
                            DrawNow();
                          },
                      .enabled = noneLeft_,
                      .agrees = true});
      choose.plain = true;
    }
    foot.push_back(std::move(choose));
    if (now.can_give_up) {
      items.push_back({.key = "give-up",
                       .part = kit::Actions{.actions = {{.label = Loc("storage_restore_give_up"),
                                                         .run = [this] { AskGiveUp(); },
                                                         .danger = true,
                                                         .plain = true}}}});
    }
  }

  // What the export says of itself, and what follows from restoring it. False where it
  // can't be restored here.
  bool AddChosen(std::vector<kit::Item>& items, settings::Asked& asked, const Export& chosen) {
    if (0 < chosen.time_millis) {
      items.push_back(WordsItem("made", Say("storage_restore_made", InSentence(DayText(chosen.time_millis)))));
      items.push_back(WordsItem("erased", Loc("storage_restore_erased")));
    } else {
      // when it was made isn't known
      items.push_back(WordsItem("erased", Loc("storage_import_erased")));
    }
    // what the disk has free isn't always known
    items.push_back({.key = "size",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = "size",
                          .title = Loc("storage_move_size"),
                          .supporting = chosen.free_byte_count < 0
                                            ? hstring{}
                                            : Say("storage_restore_room", SizeInSentence(chosen.need_byte_count),
                                                  SizeInSentence(chosen.free_byte_count)),
                          .end = kit::End::Value(SizeText(chosen.byte_count))}}}});
    if (const hstring stops = ExportStops(chosen); !stops.empty()) {
      items.push_back(MessageItem("stops", stops));
      return false;
    }
    AddDevices(items, chosen);
    items.push_back(WordsItem("other-device", Loc("storage_restore_other_device_app")));
    if (const hstring dates = DatesWords(chosen.admits_at_millis, chosen.lapses_at_millis); !dates.empty()) {
      items.push_back(WordsItem("dates", dates));
    }
    items.push_back(WordsItem("meanwhile", Loc("storage_restore_meanwhile")));
    items.push_back(WordsItem("mail", Loc("storage_restore_mail")));
    // the same yes ends the sign-ins of the apps on those devices
    const hstring signsOut = chosen.sign_out_hint_id == urnet::SidecarSignOutHintEnds
                                 ? Loc("storage_restore_none_left_signs_out")
                                 : hstring{};
    items.push_back({.key = "none-left-card",
                     .part = kit::Group{std::vector<kit::Row>{{.key = "none-left",
                                                               .title = Loc("storage_restore_none_left"),
                                                               .whole = true,
                                                               .supporting = signsOut,
                                                               .end = kit::End::Switch(noneLeft_,
                                                                                       [this](bool on) {
                                                                                         noneLeft_ = on;
                                                                                         DrawNow();
                                                                                       }),
                                                               .agrees = true}}}});
    asked.request = Chosen();
    return true;
  }

  // They have no names: those are sealed until this device is let in.
  static void AddDevices(std::vector<kit::Item>& items, const Export& chosen) {
    kit::Group group;
    for (const auto& device : ValuesOf(chosen.devices)) {
      group.rows.push_back(
          {.key = "device-" + device.sidecar_id,
           .title = ShortId(device.sidecar_id),
           .supporting = FactsLine({Say("storage_restore_device", InSentence(DayText(device.admitted_millis))),
                                    device.ephemeral ? Loc("team_role_temporary_device") : hstring{}})});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "devices-title", .part = kit::SectionTitle{Loc("storage_restore_devices")}});
    items.push_back({.key = "devices", .part = std::move(group)});
  }

  void ChooseFolder() {
    PickFolder([this, weak = weak_from_this()](std::string path) {
      if (!weak.lock()) return;
      Act([path = std::move(path)](const Controller& c) { c.check(path); });
    });
  }

  void AskGiveUp() {
    Ask({.title = Loc("storage_restore_give_up_title"),
         .text = Say("storage_restore_give_up_body", SizeInSentence(shown_->stopped_byte_count)),
         .action = {.label = Loc("storage_restore_give_up"),
                    .run = [this] { Act([](const Controller& c) { c.giveUp(); }); },
                    .danger = true}});
  }

  // ---- the 12 words ----

  // On a page of their own over the export, once the person said that no device is left.
  void DrawWords() {
    if (!entering_ || !MayRestore()) {
      entering_ = false;
      code_.Clear();
      CloseInner();
      return;
    }
    OpenInner("none-left", Loc("storage_restore_enter"), [this] {
      entering_ = wrong_ = false;
      DrawNow();
    });
    std::vector<kit::Item> items;
    items.push_back(WordsField(code_));
    ShowInner(std::move(items));
    inner().SetFoot({{.label = Loc("bot_thr_restore"),
                      .run = [this] { Restore(); },
                      .enabled = !code_.empty() && !sending_,
                      .busy = sending_}});
  }

  kit::Item WordsField(const SecretField& field) const {
    return field.Of("code", Loc("recovery_code"), wrong_ ? Loc("storage_restore_words_wrong") : hstring{},
                    kit::Tone::Danger, !isBusy() && !sending_);
  }

  // Restored, and only the words are missing: before the wait, after it, or in place of one
  // that ran out.
  void AddWordsAgain(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot,
                     const hstring& line) {
    items.push_back(WordsItem("line", line));
    items.push_back(WordsField(again_));
    AddSaid(asked.said, "error", ErrorSaid(), kit::Tone::Danger);
    foot.push_back({.label = Loc("continue_txt"),
                    .run = [this] { GoOn(); },
                    .enabled = !again_.empty() && !isBusy() && !sending_,
                    .busy = sending_ || shown_->act_id == urnet::SidecarStorageRestoreActGoOn});
  }

  void Restore() {
    if (MayRestore()) Send(code_, [](const Controller& c, const std::string& words) { return c.restore(words); });
  }
  void GoOn() {
    if (!isBusy()) Send(again_, [](const Controller& c, const std::string& words) { return c.goOn(words); });
  }

  // Hands the words over. `act` says at once whether they are 12 words at all, and those
  // that aren't stay in the field to be corrected; whether they are the export's own shows
  // later.
  void Send(SecretField& field, std::function<bool(const Controller&, const std::string&)> act) {
    if (field.empty() || sending_) return;
    sending_ = true;
    wrong_ = false;
    Query<bool>(
        [secret = field.Read(), act = std::move(act)](const Controller& c) {
          std::string words(reinterpret_cast<const char*>(secret->data()), static_cast<size_t>(secret->size()));
          const bool are = act(c, words);
          apikeys::Wipe(words);
          return are;
        },
        [this, &field](const bool& are) {
          sending_ = false;
          wrong_ = !are;
          if (are) field.Clear();
          DrawNow();
        });
    DrawNow();
  }

  // ---- the three days ----

  void AddWait(std::vector<kit::Item>& items) const {
    items.push_back(WordsItem("line", Loc("storage_restore_waiting")));
    if (const hstring dates = DatesWords(shown_->admits_at_millis, shown_->lapses_at_millis); !dates.empty()) {
      items.push_back(WordsItem("dates", dates));
    }
    items.push_back(WordsItem("meanwhile", Loc("storage_restore_meanwhile")));
    items.push_back(NoteItem("mail", Loc("storage_restore_mail")));
  }

  // ---- the last step ----

  // The words no longer help, so none are asked for: the code's own page makes a new one, and
  // that ends the restore.
  void AddNewCode(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {
    items.push_back(WordsItem("line", Loc("storage_restore_new_code")));
    foot.push_back({.label = Loc("recovery_code_create_new"), .run = [this] { context().open({kRecoveryCode}); }});
  }

  // What was typed is new, so the last answer about it is over.
  void Typed() {
    if (!code_.empty() || !again_.empty()) wrong_ = false;
    DrawNow();
  }

  const std::shared_ptr<settings::AskedPage> asked_;
  std::optional<Snapshot> shown_;
  // a restore that this page has seen
  bool begun_ = false;
  bool left_ = false;
  KeepsAwake awake_;
  // the person said so, of the export that is shown
  bool noneLeft_ = false;
  // the page of the words is open over it
  bool entering_ = false;
  bool sending_ = false;
  // the last text wasn't 12 words of a recovery code
  bool wrong_ = false;
  std::string holderAsked_;
  SheetSlot holderSheet_;
  // the words that restore, and those that go on with it
  SecretField code_{{.changed = [this] { Typed(); }, .entered = [this] { Restore(); }, .canShow = true}};
  SecretField again_{{.changed = [this] { Typed(); }, .entered = [this] { GoOn(); }, .canShow = true}};
};

// ---- to look at with no account ------------------------------------------------

// The fields are drawn empty: a preview has no code, not even an invented one.
Snapshot Sample(const char* state) {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state_id = state;
  return now;
}

Snapshot SampleChosen() {
  Snapshot now = Sample(urnet::SidecarStorageRestoreReady);
  Export chosen;
  chosen.time_millis = 1'766'000'000'000;
  chosen.member_count = 1;
  chosen.has_code = chosen.has_room = true;
  chosen.byte_count = chosen.need_byte_count = 3'400'000'000;
  chosen.free_byte_count = 52'000'000'000;
  chosen.admits_at_millis = 1'766'836'380'000;
  chosen.lapses_at_millis = 1'767'441'180'000;
  urnet::SidecarStorageRestoreDeviceList devices(2);
  devices[0].sidecar_id = "0195b1c2";
  devices[0].admitted_millis = 1'740'000'000'000;
  devices[1].sidecar_id = "0197d4e6";
  devices[1].admitted_millis = 1'752'000'000'000;
  chosen.devices = std::move(devices);
  now.export_ = std::move(chosen);
  return now;
}

}  // namespace

RestoreEntry RestoreEntryOf(const Snapshot* now) {
  if (!now) return {};
  const std::string& state = now->state_id;
  // while something is done of it, there is nothing to do for the person
  const bool needsPerson = now->act_id.empty() && (state == urnet::SidecarStorageRestoreStopped ||
                                                   state == urnet::SidecarStorageRestoreUnfiled ||
                                                   state == urnet::SidecarStorageRestoreLapsed ||
                                                   state == urnet::SidecarStorageRestoreAdmitted ||
                                                   state == urnet::SidecarStorageRestoreNewCode);
  return {.offered = now->offered,
          .begun = now->begun,
          .needsPerson = now->begun && needsPerson,
          .newCode = now->begun && state == urnet::SidecarStorageRestoreNewCode};
}

kit::Item RestoreItem(const ScreenContext& context, bool offers) {
  return {.key = kRestore,
          .part = kit::Group{std::vector<kit::Row>{{.key = kRestore,
                                                    .title = Loc("storage_restore"),
                                                    .supporting = offers ? Loc("storage_restore_about_app") : hstring{},
                                                    .end = kit::End::Go(),
                                                    .press = [open = context.open] { open({kRestore}); }}}}};
}

void AddRestoreBegun(std::vector<kit::Item>& items, std::vector<kit::Action>& foot, const RestoreEntry& entry,
                     const ScreenContext& context) {
  AddSaid(items, "restore-line",
          entry.needsPerson ? Loc("storage_restore_needs_you") : Loc("storage_restore_under_way"), kit::Tone::Neutral);
  if (entry.needsPerson) {
    foot.push_back({.label = Loc("continue_txt"), .run = [open = context.open] { open({kRestore}); }});
  } else {
    // its dates, and how far it is
    items.push_back(RestoreItem(context, false));
  }
}

void AddRestore(Areas& areas) {
  areas.AddScreen(kRestore, MakesScreen<RestoreScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, bool words = false) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [sample = std::move(sample), words](const ScreenContext& context) {
                              auto screen = std::make_shared<RestoreScreen>(context);
                              screen->ShowSample(sample);
                              if (words) screen->OpenWords();
                              return screen;
                            }});
  };
  add("restore", Sample(urnet::SidecarStorageRestoreReady));
  add("restore-chosen", SampleChosen());
  add("restore-words", SampleChosen(), true);
  Snapshot members = SampleChosen();
  members.export_->member_count = 4;
  add("restore-members", std::move(members));
  Snapshot room = SampleChosen();
  room.export_->has_room = false;
  room.export_->free_byte_count = 1'200'000'000;
  add("restore-no-room", std::move(room));
  Snapshot running = Sample(urnet::SidecarStorageRestoreReady);
  running.act_id = urnet::SidecarStorageRestoreActRestore;
  running.done_byte_count = 1'100'000'000;
  running.total_byte_count = 3'400'000'000;
  running.can_cancel = true;
  add("restore-running", std::move(running));
  Snapshot stopped = Sample(urnet::SidecarStorageRestoreStopped);
  stopped.stopped_export_millis = 1'766'000'000'000;
  stopped.stopped_byte_count = 1'100'000'000;
  stopped.can_give_up = true;
  stopped.error_id = urnet::SidecarStorageRestoreErrorOtherExport;
  add("restore-stopped", std::move(stopped));
  Snapshot waiting = Sample(urnet::SidecarStorageRestoreWaiting);
  waiting.admits_at_millis = 1'766'836'380'000;
  waiting.lapses_at_millis = 1'767'441'180'000;
  add("restore-waiting", std::move(waiting));
  add("restore-admitted", Sample(urnet::SidecarStorageRestoreAdmitted));
  add("restore-new-code", Sample(urnet::SidecarStorageRestoreNewCode));
  add("restore-lapsed", Sample(urnet::SidecarStorageRestoreLapsed));
  add("restore-none", Sample(urnet::SidecarStorageRestoreNone));
}

}  // namespace urnw::sidecar::account
