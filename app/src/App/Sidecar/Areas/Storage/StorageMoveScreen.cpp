// ST7 to ST16: what moves and where to, a clash at a time, how it goes, and what came of
// it: to URnetwork for a Team or Pro, home to this device, to another one, or two storages
// into one. Every step is this one page. What it says and what the person can do is written
// by the sdk, line for line and button for button (StorageLines.h); the lists under it are
// the page's.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Areas/Storage/StorageLines.h"
#include "Sidecar/Areas/Support/SupportDraft.h"
#include "Sidecar/Shell/KeepsAwake.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageMoveViewController;
using Snapshot = urnet::SidecarStorageMoveSnapshot;
using Move = urnet::SidecarStorageMove;
using Clash = urnet::SidecarStorageMoveClash;
using Place = urnet::SidecarStorageMovePlace;
using Repo = urnet::SidecarStorageMoveRepoRow;
using Device = urnet::SidecarStorageMoveDeviceRow;
using Left = urnet::SidecarStorageMoveLeftRow;
using kit::hstring;

hstring PlaceName(const std::optional<Place>& place) {
  if (!place) return {};
  if (place->this_device) return Loc("manage_devices_this_device");
  if (!place->name.empty()) return NameText(place->name);
  // our servers, by the name that is on them
  if (place->store_id == urnet::SidecarStorageStoreHosted) return Loc("app_name");
  if (place->store_id == urnet::SidecarStorageStoreIsland) return Loc("manage_devices_this_device");
  if (place->store_id == urnet::SidecarStorageStoreExport) return Loc("storage_move_from_export");
  return Loc("storage_indexer");
}

std::wstring PlaceInSentence(const std::optional<Place>& place) { return InSentence(PlaceName(place)); }

// "This device" is a row's title. A sentence about it has its own words, since most
// languages bend them there.
bool IsHere(const std::optional<Place>& place) {
  return place && (place->this_device || (place->name.empty() && place->store_id == urnet::SidecarStorageStoreIsland));
}

hstring MoveName(const std::optional<Place>& from, const std::optional<Place>& to) {
  if (!to) return PlaceName(from);
  if (IsHere(from)) return Say("storage_move_from_here", PlaceInSentence(to));
  if (IsHere(to)) return Say("storage_move_to_here", PlaceInSentence(from));
  return Say("storage_move_from_to", PlaceInSentence(from), PlaceInSentence(to));
}

// What a repo is, where the person has a word for it.
hstring RepoKind(const std::string& kind) {
  if (kind == "general") return Loc("storage_kind_files");
  if (kind == "record" || kind == "team_record" || kind == "vault") return Loc("storage_kind_record");
  if (kind == "config") return Loc("settings");
  if (kind == "directory") return Loc("storage_kind_directory");
  if (kind == "mailcfg") return Loc("bot_agent_addresses");
  if (kind == "mailbox") return Loc("storage_kind_mail");
  if (kind == "secret") return Loc("storage_kind_secret");
  if (kind == "agents" || kind == "agent") return Loc("bot_agents_title");
  if (kind == "listeners") return Loc("storage_kind_listeners");
  return {};
}

hstring RepoKindOrFiles(const std::string& kind) {
  const hstring words = RepoKind(kind);
  return words.empty() ? Loc("storage_kind_files") : words;
}

hstring RepoState(const std::string& state) {
  if (state == urnet::SidecarStorageMoveRepoMoving) return Loc("storage_repo_moving");
  if (state == urnet::SidecarStorageMoveRepoFreeing) return Loc("storage_repo_checked");
  if (state == urnet::SidecarStorageMoveRepoMoved) return Loc("storage_repo_moved");
  if (state == urnet::SidecarStorageMoveRepoSkipped) return Loc("storage_repo_stays");
  if (state == urnet::SidecarStorageMoveRepoClash) return Loc("other_device_review");
  if (state == urnet::SidecarStorageMoveRepoReview) return Loc("bot_work_waiting");
  if (state == urnet::SidecarStorageMoveRepoElsewhere) return Loc("storage_repo_elsewhere");
  return {};
}

hstring ChoiceTitle(const std::string& choice) {
  if (choice == urnet::SidecarMigrationKeepBoth) return Loc("storage_clash_keep_both");
  if (choice == urnet::SidecarMigrationMerge) return Loc("agent_prefs_merge");
  if (choice == urnet::SidecarMigrationSkip) return Loc("skip");
  if (choice == urnet::SidecarMigrationRetry) return Loc("try_again");
  return winrt::to_hstring(choice);
}

hstring ChoiceMeans(const std::string& choice, const Clash& clash, const Move& move) {
  if (choice == urnet::SidecarMigrationKeepBoth) {
    return Say("storage_clash_keep_both_as", InSentence(clash.keep_both_name));
  }
  if (choice == urnet::SidecarMigrationMerge) {
    if (clash.kind_id == "general") return Loc("storage_merge_files");
    if (clash.kind_id == "mailbox") return Loc("storage_merge_mail");
    if (clash.kind_id == "listeners") return Loc("storage_merge_lists");
    if (clash.kind_id == "config") return Loc("storage_merge_settings");
    if (clash.kind_id == "mailcfg") return Loc("storage_merge_addresses");
    return Loc("storage_merge_entries");
  }
  if (choice == urnet::SidecarMigrationSkip) {
    return IsHere(move.from) ? Loc("storage_clash_skip_means_here")
                             : Say("storage_clash_skip_means", PlaceInSentence(move.from));
  }
  return {};
}

hstring ClashReason(const std::string& reason) {
  if (reason == "singleton") return Loc("storage_clash_singleton");
  if (reason == "name") return Loc("storage_clash_name");
  if (reason == "git") return Loc("storage_clash_git");
  if (reason == "no_admin") return Loc("storage_clash_no_admin");
  if (reason == "mismatch") return Loc("storage_clash_mismatch");
  if (reason == "no_room") return Loc("storage_move_no_room");
  return Loc("storage_clash_changed");
}

// "about 12 min left", in whole minutes and past ninety of them in hours. "" while
// it isn't known.
hstring TimeLeft(const Move& move) {
  if (move.remaining_millis <= 0) return {};
  const int64_t minutes = (move.remaining_millis + 59'999) / 60'000;
  if (minutes <= 90) return SayCount("bot_work_minutes_left", minutes, minutes);
  const int64_t hours = (minutes + 30) / 60;
  return SayCount("bot_work_hours_left", hours, hours);
}

bool Runs(const Move& move) {
  return move.step_id == urnet::SidecarStorageMoveStepAccount || move.step_id == urnet::SidecarStorageMoveStepMoving;
}

// Another device does the moving. This page only says how it goes there.
bool IsElsewhere(const Move& move) { return !move.done_by_name.empty(); }

hstring HeardText(int64_t heardAtMillis) {
  if (heardAtMillis <= 0) return {};
  return Say("storage_move_heard", InSentence(DateTimeText(heardAtMillis)));
}

// How far a device is with its part.
kit::End PartOf(const Device& device) {
  const std::string& state = device.state_id;
  if (state == urnet::SidecarStorageMoveDeviceMoving) {
    if (device.byte_count <= 0) return kit::End::Value(Loc("storage_repo_moving"));
    return kit::End::Value(Say("storage_move_device_progress", SizeInSentence(device.moved_byte_count),
                               SizeInSentence(device.byte_count)));
  }
  if (state == urnet::SidecarStorageMoveDeviceMoved) return kit::End::Value(Loc("storage_repo_moved"));
  if (state == urnet::SidecarStorageMoveDevicePaused) return kit::End::Value(Loc("burner_paused"));
  return {};
}

kit::Row DeviceRowOf(const Device& device) {
  // whole sentences, which the end of a row has no room for
  hstring under;
  if (device.state_id == urnet::SidecarStorageMoveDeviceWaiting) {
    under = Loc(device.waits_for_id == urnet::SidecarStorageMoveWaitsForDevice ? "storage_move_device_waits"
                                                                               : "storage_move_device_waits_payment");
  } else if (device.state_id == urnet::SidecarStorageMoveDeviceFailed) {
    under = Loc("storage_move_stopped");
  }
  return {.key = "device-" + device.key,
          .title = device.this_device || device.name.empty() ? Loc("manage_devices_this_device") : NameText(device.name),
          .supporting = under,
          .end = PartOf(device)};
}

// Contact Support's text, which the person reads and sends. It goes out as it stands, so it
// has none of the marks that keep a name's direction on this page.
std::string SupportText(const Move& move) {
  const std::wstring device{IsElsewhere(move) ? NameText(move.done_by_name) : Loc("manage_devices_this_device")};
  const std::wstring reason{winrt::to_hstring(move.support_id)};
  return winrt::to_string(hstring{Format("storage_move_support_text", device, reason)});
}

kit::Facts PlanFacts(const Move& move) {
  kit::Facts plan{{{Loc("bot_sessions_switch_from"), PlaceName(move.from)}}};
  if (move.to) plan.facts.push_back({Loc("bot_sessions_switch_to"), PlaceName(move.to)});
  plan.facts.push_back({Loc("storage_move_size"), FactsLine({SizeText(move.byte_count), TimeLeft(move)})});
  if (0 <= move.room_byte_count) plan.facts.push_back({Loc("storage_move_room"), SizeText(move.room_byte_count)});
  return plan;
}

kit::Facts ClashFacts(const Clash& clash, const Move& move) {
  return {{{Loc("storage_clash_choice"),
            Say("program_status_progress_count", clash.number, clash.count)},
           {RepoKindOrFiles(clash.kind_id), NameText(clash.repo_name)},
           {PlaceName(move.from), SizeText(clash.byte_count)},
           {Loc("approval_field_reason"), ClashReason(clash.reason_id)}}};
}

hstring RepoName(const Repo& repo) {
  return repo.name.empty() ? RepoKindOrFiles(repo.kind_id) : NameText(repo.name);
}

kit::Row RowOf(const Repo& repo) {
  return {.key = repo.key,
          .title = RepoName(repo),
          .supporting = FactsLine({RepoKind(repo.kind_id), SizeText(repo.byte_count), NameText(repo.text)}),
          .end = kit::End::Value(RepoState(repo.state_id))};
}

// "CellPhone" and "DeviceLaptop"
constexpr const wchar_t* kPhoneGlyph = L"\xE8EA";
constexpr const wchar_t* kComputerGlyph = L"\xE7F8";
// "Cloud": URnetwork's own servers, and "Lock": an enclave
constexpr const wchar_t* kServersGlyph = L"\xE753";
constexpr const wchar_t* kEnclaveGlyph = L"\xE72E";

const wchar_t* GlyphOf(const Place& place) {
  if (place.store_id == urnet::SidecarStorageStoreHosted) return kServersGlyph;
  if (place.enclave) return kEnclaveGlyph;
  return place.phone ? kPhoneGlyph : kComputerGlyph;
}

// Steps whose words are this page's: the sdk writes no lines for them.
bool IsOwnStep(const Move& move) {
  return move.step_id == urnet::SidecarStorageMoveStepClash || move.step_id == urnet::SidecarStorageMoveStepSettings;
}

// Nothing has moved: the page asks for a yes to all that it says, and has no list of repos.
bool IsOffer(const Move& move) {
  return move.step_id == urnet::SidecarStorageMoveStepOffer || move.step_id == urnet::SidecarStorageMoveStepAsk;
}

// What Start agrees to: another plan is another question. "" where it can't be pressed.
std::string RequestOf(const Move& move) {
  for (const SaidButton& button : ValuesOf(move.buttons)) {
    if (button.primary && button.enabled && button.action_id == urnet::SidecarStorageActionStart) {
      return move.key + " " + move.step_id + " " + std::to_string(move.plan_version);
    }
  }
  return {};
}

class StorageMoveScreen final : public ListScreen<Controller, Snapshot, Repo> {
 public:
  explicit StorageMoveScreen(const ScreenContext& context)
      : ListScreen(context, Loc("storage_move_title"), Loc("storage_unread"), {.row = RowOf}) {
    // the page is of the one move that it was opened for
    Open([of = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openStorageMoveViewController(api);
      if (!controller) return controller;
      if (of == kMoveForTeam) controller.lookForTeam();
      if (of == kMoveForPro) controller.lookForPro();
      if (of == kMoveHome) controller.lookForHome();
      if (of == kMoveToDevice) controller.lookForDevice();
      return controller;
    });
  }

  // for a preview, before the move's own: what the enclave of the move says
  void SampleOfEnclave(const EnclaveSnapshot& sample) { enclaveSample_ = sample; }
  // for a preview: the person pressed a button that asks once more
  void AskFirst(const std::string& actionId) {
    asks_ = actionId;
    ShowMove();
  }

 protected:
  void OnSight(const Sight& sight) override {
    inFront_ = sight.shown && !sight.minimized;
    KeepAwake();
  }

  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    ReadEnclave();
    ShowMove();
    // the question goes with the move
    holderAsk_.Draw(root(), context(), enclave(), enclave_);
    if (!shown_) return;
    list().Show(shown_->list, shown_->rows);
    // the rows are the list's
    shown_->rows.reset();
  }

 private:
  // From the page where a Team is bought.
  bool ForTeam() const { return route().argument == kMoveForTeam; }
  // From Storage, with nothing to buy.
  bool ForPro() const { return route().argument == kMoveForPro; }
  const Move* move() const { return shown_ && shown_->move ? &*shown_->move : nullptr; }
  // No answer is taken for a move another device does.
  const Clash* clash() const {
    const Move* move = this->move();
    return move && !move->not_here && !move->waits && shown_->clash ? &*shown_->clash : nullptr;
  }
  bool Idle() const { return shown_ && shown_->act_id.empty(); }
  SaidPlace To() const {
    const Move* move = this->move();
    return move ? SaidPlace{PlaceName(move->to), IsHere(move->to), PlaceName(move->from)} : SaidPlace{};
  }

  // The enclave that the storage moves into or out of. Its controller is opened with the first
  // move, which reads it, and has it read once more as the move's Unlock comes: its last reading
  // can be a minute old, from before it started again, and Unlock would stay off until the next one.
  void ReadEnclave() {
    const bool unlocks = OffersUnlock();
    const bool came = !std::exchange(offersUnlock_, unlocks) && unlocks;
    if (!move() || enclaveSample_) return;
    if (enclave_) {
      if (came) enclave_->Act([](const EnclaveController& c) { c.refresh(); });
      return;
    }
    enclave_ = &Hold<EnclaveController, EnclaveSnapshot>(OpenEnclave, [this](const EnclaveSnapshot*) {
      ShowMove();
      holderAsk_.Draw(root(), context(), enclave(), enclave_);
    });
  }

  // Whether the move has the button that unlocks it: where it waits for the storage's new computer,
  // which restarted.
  bool OffersUnlock() const {
    if (!move()) return false;
    const std::vector<SaidButton>& buttons = ValuesOf(move()->buttons);
    return std::any_of(buttons.begin(), buttons.end(), [](const SaidButton& button) {
      return button.action_id == urnet::SidecarStorageActionUnlockEnclave;
    });
  }
  const EnclaveSnapshot* enclave() const {
    if (!move()) return nullptr;
    if (enclaveSample_) return &*enclaveSample_;
    return enclave_ ? enclave_->snapshot().get() : nullptr;
  }
  UnlockStands Unlocks() const {
    const EnclaveSnapshot* now = enclave();
    return now ? UnlockStands{now->can_unlock, now->is_unlocking} : UnlockStands{};
  }
  // Under the move's lines, whatever it waits for: one out of a locked enclave waits for a device,
  // and nothing else here would unlock it. The button for that is the move's where it has one.
  void AddEnclaveLine(std::vector<kit::Item>& head) {
    EnclaveActs acts =
        EnclaveActsOf(enclave_, {}, [this](const std::string& key) { context().open({"CL10", key}); });
    if (OffersUnlock()) acts.unlock = {};
    AddEnclave(head, enclave(), acts);
  }

  // Only what this app sends itself needs the computer.
  void KeepAwake() {
    const Move* move = this->move();
    awake_.Set(inFront_ && move && move->keep_open && Runs(*move) && move->waits_for_id.empty());
  }

  void ShowMove() {
    const Move* move = this->move();
    const Clash* clash = this->clash();
    KeepAwake();
    // the choice doesn't outlive what it was made of
    const int64_t clashVersion = clash ? clash->version : 0;
    if (clashVersion != choiceOf_) {
      choiceOf_ = clashVersion;
      choice_.clear();
    }

    std::vector<kit::Item> head;
    if (shown_) {
      AddNotice(head, shown_->notice_id, shown_->notice_text,
                [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    head.push_back(ReadItem(
        shown_ ? &*shown_ : nullptr,
        {.empty = std::wstring(Loc("storage_move_none")), .failed = std::wstring(Loc("storage_unread"))}));
    // the one that is offered is what was asked for
    if (!move || move->step_id != urnet::SidecarStorageMoveStepOffer) AddMoves(head);
    SaidActions actions;
    if (move && clash) {
      head.push_back({.key = "clash", .part = ClashFacts(*clash, *move)});
      AddChoices(head, *clash, *move);
    } else if (move) {
      actions = IsOwnStep(*move) ? OwnActions(*move)
                                 : ActionsOf(ValuesOf(move->buttons), shown_->act_id,
                                             [this](const SaidButton& button) { Press(button); }, Unlocks());
      AddLinesOf(head, *move);
      AddEnclaveLine(head);
      AddFacts(head, *move);
      AddPlaces(head, *move);
      if (move->step_id == urnet::SidecarStorageMoveStepLost) {
        AddLeft(head, *move);
        AddTurnOn(head, *move);
      }
      if (!actions.quiet.empty()) {
        head.push_back({.key = "acts", .part = kit::Actions{std::move(actions.quiet)}});
      }
      AddDevices(head, *move);
    }
    ShowBody(move && !clash && IsOffer(*move));
    if (offer_) {
      settings::Asked asked;
      asked.request = RequestOf(*move);
      // only the yes waits: "Not now" never does
      for (kit::Action& action : actions.foot) action.agrees = !asked.request.empty() && !action.plain;
      offer_->Show(std::move(head), std::move(asked), std::move(actions.foot));
      ShowQuestion();
      return;
    }
    list().ShowHead(std::move(head));
    if (clash) {
      page().SetFoot({{.label = Loc("continue_txt"),
                       .run =
                           [this, version = clash->version] {
                             Act([version, id = choice_](const Controller& c) { c.answer(version, id); });
                           },
                       .enabled = !choice_.empty(),
                       .busy = !Idle()}});
    } else {
      page().SetFoot(std::move(actions.foot));
    }
    ShowQuestion();
  }

  // An offer stands over its buttons and is read to its end before the yes. Each has a page
  // of its own, which begins at its top; any other step is the list.
  void ShowBody(bool offers) {
    if (offers == (offer_ != nullptr)) return;
    const auto setFoot = [this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); };
    offer_ = offers ? settings::AskedPage::Make(setFoot) : nullptr;
    SetBody(offer_ ? offer_->root() : list().root());
  }

  void AddMoves(std::vector<kit::Item>& head) {
    if (!shown_ || ValuesOf(shown_->moves).size() < 2) return;
    std::vector<kit::Row> rows;
    for (const auto& each : *shown_->moves) {
      rows.push_back(
          {.key = each.key,
           .title = MoveName(each.from, each.to),
           .supporting = SizeText(each.byte_count),
           .end = kit::End::Choice(move() && each.key == move()->key),
           .press = [this, key = each.key] { Act([key](const Controller& c) { c.choose(key); }); }});
    }
    head.push_back({.key = "moves-title", .part = kit::SectionTitle{Loc("storage_move_which")}});
    head.push_back({.key = "moves", .part = kit::Group{std::move(rows)}});
  }

  void AddLinesOf(std::vector<kit::Item>& head, const Move& move) {
    std::vector<SaidLine> lines = ValuesOf(move.lines);
    // the page's bar says it
    if (!lines.empty() && lines.front().word_id == "storage_move_title") lines.erase(lines.begin());
    AddLines(head, "line", lines, To());
  }

  // What it is about, before it starts and where it waits for a person's answer.
  void AddFacts(std::vector<kit::Item>& head, const Move& move) {
    const bool own = IsOwnStep(move);
    if (!own && move.step_id != urnet::SidecarStorageMoveStepNew &&
        move.step_id != urnet::SidecarStorageMoveStepReview) {
      return;
    }
    head.push_back({.key = "plan", .part = PlanFacts(move)});
    if (move.grace_ends_at_millis != 0) {
      head.push_back(
          {.key = "ends", .part = kit::Note{Say("storage_ends_on", InSentence(DayText(move.grace_ends_at_millis)))}});
    }
    if (!own) return;
    if (move.step_id == urnet::SidecarStorageMoveStepSettings) {
      head.push_back({.key = "settings", .part = kit::Note{Loc("storage_move_settings")}});
    }
    if (move.no_room) head.push_back(MarkedItem("no-room", kit::Dot::Caution, Loc("storage_move_no_room")));
    if (IsElsewhere(move)) {
      const std::wstring by = InSentence(move.done_by_name);
      const hstring words =
          move.done_by_phone ? Say("storage_move_done_by_phone", by) : Say("storage_move_done_by", by);
      head.push_back({.key = "there", .part = kit::Note{words}});
      if (const hstring heard = HeardText(move.heard_at_millis); !heard.empty()) {
        head.push_back({.key = "heard", .part = kit::Note{heard}});
      }
    } else if (move.not_here) {
      head.push_back({.key = "there", .part = kit::Note{Loc("storage_move_not_here")}});
    }
  }

  // Where it can go: the sdk's list in its order. One that can't take it now says why it isn't
  // there, and can't be chosen.
  void AddPlaces(std::vector<kit::Item>& head, const Move& move) {
    if (ValuesOf(move.places).size() < 2) return;
    // of the person's own, where an indexer is among the others
    const bool devices = move.direction_id == urnet::SidecarStorageMoveDirectionDevice ||
                         move.direction_id == urnet::SidecarStorageMoveDirectionEnclave;
    const auto unnamed = [devices](const Place& place) {
      return devices && place.name.empty() && !place.this_device && place.store_id != urnet::SidecarStorageStoreHosted;
    };
    std::vector<kit::Row> rows;
    for (const Place& place : *move.places) {
      rows.push_back({.key = "place-" + place.key,
                      .title = unnamed(place) ? Loc("remote_harnesses_unnamed") : PlaceName(place),
                      .whole = true,
                      .pill = place.enclave ? kit::Pill{Loc("cloud_machines_title")} : kit::Pill{},
                      .supporting = HeardText(place.heard_at_millis),
                      .glyph = GlyphOf(place),
                      .end = kit::End::Choice(move.to && place.key == move.to->key),
                      .enabled = Idle() && place.blocked_id.empty(),
                      .press = [this, key = place.key] {
                        Act([key](const Controller& c) { c.choosePlace(key); });
                      }});
    }
    head.push_back({.key = "places-title", .part = kit::SectionTitle{Loc("storage_move_where")}});
    head.push_back({.key = "places", .part = kit::Group{std::move(rows)}});
  }

  // What the lost device brought that can't be kept, once a yes to go on was refused for it.
  void AddLeft(std::vector<kit::Item>& head, const Move& move) {
    const std::vector<Left> left = ValuesOf(move.left);
    if (left.empty()) return;
    const std::wstring device = InSentence(move.done_by_name);
    std::vector<kit::Row> rows;
    for (const Left& repo : left) {
      rows.push_back({.key = "left-" + repo.key,
                      .title = NameText(repo.name.empty() ? repo.key : repo.name),
                      .whole = true,
                      .supporting = repo.keyless ? Say("storage_move_left_keyless", device)
                                                 : Loc("storage_move_left_broken")});
    }
    head.push_back({.key = "left-title", .part = kit::SectionTitle{Say("storage_move_left_title", device)}});
    head.push_back({.key = "left", .part = kit::Group{std::move(rows)}});
  }

  // A yes to go on was refused: these may still have the keys of what the lost device
  // brought. Nothing is given up before they were on, and the same button tries again.
  void AddTurnOn(std::vector<kit::Item>& head, const Move& move) {
    std::vector<kit::Row> rows;
    for (const auto& device : ValuesOf(move.turn_on)) {
      rows.push_back({.key = "turn-on-" + device.key,
                      .title = device.name.empty() ? Loc("remote_harnesses_unnamed") : NameText(device.name),
                      // a phone answers only while its app is open
                      .supporting = FactsLine({device.phone ? Loc("storage_move_turn_on_phone") : hstring{},
                                               HeardText(device.heard_at_millis)})});
    }
    if (rows.empty()) return;
    head.push_back({.key = "turn-on-title", .part = kit::Words{Loc("storage_move_turn_on_first")}});
    head.push_back({.key = "turn-on", .part = kit::Group{std::move(rows)}});
    // where one that won't come back is removed
    head.push_back({.key = "turn-on-devices",
                    .part = kit::Actions{{{.label = Loc("other_device_title"),
                                           .run = [this] { context().open({"other_devices", ""}); },
                                           .plain = true}}}});
  }

  // Each device that brings a storage in, once there is more than the one that moves. An offer
  // names them in its lines.
  void AddDevices(std::vector<kit::Item>& head, const Move& move) {
    const std::vector<Device> devices = ValuesOf(move.devices);
    if (IsOffer(move) || devices.size() < 2) return;
    std::vector<kit::Row> rows;
    for (const Device& device : devices) rows.push_back(DeviceRowOf(device));
    head.push_back({.key = "devices-title", .part = kit::SectionTitle{Loc("storage_move_devices_title")}});
    head.push_back({.key = "devices", .part = kit::Group{std::move(rows)}});
  }

  void AddChoices(std::vector<kit::Item>& head, const Clash& clash, const Move& move) {
    std::vector<kit::Row> rows;
    for (const std::string& choice : ValuesOf(clash.choice_ids)) {
      rows.push_back({.key = "choice-" + choice,
                      .title = ChoiceTitle(choice),
                      .supporting = ChoiceMeans(choice, clash, move),
                      .end = kit::End::Choice(choice == choice_),
                      .enabled = Idle(),
                      .press = [this, choice] {
                        choice_ = choice;
                        ShowMove();
                      }});
    }
    head.push_back({.key = "choices", .part = kit::Group{std::move(rows)}});
  }

  // At a step without lines the sdk writes no buttons either.
  SaidActions OwnActions(const Move& move) {
    std::vector<SaidButton> buttons;
    const auto add = [&buttons](const char* actionId, const char* wordId, bool primary) {
      SaidButton button;
      button.action_id = actionId;
      button.word_id = wordId;
      button.primary = primary;
      button.enabled = true;
      buttons.push_back(std::move(button));
    };
    if (move.can_start) add(urnet::SidecarStorageActionStart, "storage_move_title", true);
    if (move.can_resume) add(urnet::SidecarStorageActionResume, "templates_resume", !move.can_start);
    if (move.can_pause) add(urnet::SidecarStorageActionPause, "storage_move_pause", false);
    return ActionsOf(buttons, shown_->act_id, [this](const SaidButton& button) { Press(button); });
  }

  // The sdk does it, or it opens a page of the app's. What asks once more asks first.
  void Press(const SaidButton& button) {
    const Move* move = this->move();
    if (!move) return;
    switch (StorageActOf(button.action_id)) {
      case StorageAct::Press:
        if (!ValuesOf(button.confirm_lines).empty()) {
          AskFirst(button.action_id);
        } else {
          Send(move->plan_version, move->key, button.action_id);
        }
        return;
      case StorageAct::Leave:
        if (canGoBack()) context().back();
        return;
      case StorageAct::Payment:
        GoToPayment(move->plan_id);
        return;
      case StorageAct::Support:
        // Support's page has the text in its field, and nothing goes out before it is sent there
        support::ProposedDraft() = SupportText(*move);
        context().follow(Section::Support, {});
        return;
      case StorageAct::Unlock:
        if (enclave_) enclave_->Act([](const EnclaveController& c) { c.unlock(); });
        return;
      default:
        OpenPageOf(context(), button.action_id);
    }
  }

  // Names the plan that was shown, so a press on an older one does nothing.
  void Send(int64_t version, const std::string& key, const std::string& actionId) {
    Act([version, key, actionId](const Controller& c) { c.press(version, key, actionId); });
  }

  // The question of the button that was pressed, from the lines that it has now. It goes as
  // the button does.
  void ShowQuestion() {
    const Move* move = asks_.empty() ? nullptr : this->move();
    const std::vector<SaidButton> buttons = move ? ValuesOf(move->buttons) : std::vector<SaidButton>{};
    const auto button = std::find_if(buttons.begin(), buttons.end(), [this](const SaidButton& each) {
      return each.action_id == asks_ && each.enabled && !ValuesOf(each.confirm_lines).empty();
    });
    if (button == buttons.end()) {
      asks_.clear();
      question_.Close();
      return;
    }
    SheetParts parts = QuestionOf(*button, move->plan_version, To(),
                                  [this, version = move->plan_version, key = move->key, id = button->action_id] {
                                    // the page shows how it goes, and why it didn't
                                    asks_.clear();
                                    question_.Close();
                                    Send(version, key, id);
                                  });
    // what can't be kept stands in the question about it
    if (button->action_id == urnet::SidecarStorageActionGoOnWithout) AddLeft(parts.items, *move);
    question_.Show(root(), context(), std::move(parts), [this] { asks_.clear(); });
  }

  // Where `plan` is paid: the page where the Team is bought, under this one where it was opened
  // from there, or Account's plans for Pro. A network without a plan goes by what opened the page.
  void GoToPayment(const std::string& plan) {
    if (ForTeam() && canGoBack()) {
      context().back();
    } else if (plan.empty() ? ForPro() : plan == urnet::SidecarStorageMovePlanPro) {
      OpenPlan(context());
    } else {
      context().follow(Section::Account, {{account::kTeam, ""}, {account::kTeamPlan, ""}});
    }
  }

  std::optional<Snapshot> shown_;
  bool inFront_ = false;
  KeepsAwake awake_;
  // the answer chosen to the clash of that version
  std::string choice_;
  int64_t choiceOf_ = 0;
  // the action whose button asks once more, "" for none
  std::string asks_;
  // the page's body while it asks for a yes, null at any other step
  std::shared_ptr<settings::AskedPage> offer_;
  // from the first time that a move here waits for its enclave
  EnclaveHolder* enclave_ = nullptr;
  // whether the move waited for it when it was drawn last
  bool offersUnlock_ = false;  // when the move was drawn last
  std::optional<EnclaveSnapshot> enclaveSample_;
  // last, so it closes while what it draws still stands
  SheetSlot question_;
  EnclaveHolderAsk holderAsk_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(const char* step, int repoCount) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.move = Move{};
  Move& move = *snapshot.move;
  move.key = "m";
  move.step_id = step;
  move.from = Place{"a", urnet::SidecarStorageStoreIsland, ""};
  move.to = Place{"b", urnet::SidecarStorageStoreNetwork, "nas"};
  move.byte_count = 12'400'000'000;
  move.moved_byte_count = 4'100'000'000;
  move.room_byte_count = 201'000'000'000;
  move.remaining_millis = 12 * 60'000;
  urnet::SidecarStorageMoveRepoRowList rows;
  const char* names[] = {"api", "docs", "", "site", "limiter-fix"};
  const char* kinds[] = {"general", "general", "mailbox", "record", "config"};
  const char* states[] = {"moved", "freeing", "moving", "waiting", "clash"};
  for (int i = 0; i < repoCount; ++i) {
    Repo repo;
    repo.key = std::to_string(i);
    repo.name = names[i % 5];
    if (5 <= i && !repo.name.empty()) repo.name += "-" + std::to_string(i);
    repo.kind_id = kinds[i % 5];
    repo.state_id = states[i % 5];
    repo.byte_count = 40'000'000LL * (i + 1);
    rows.push_back(repo);
  }
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

using Lines = std::vector<SaidLine>;
using Buttons = std::vector<SaidButton>;

constexpr const char* kTitle = urnet::SidecarStorageLineToneTitle;
constexpr const char* kQuiet = urnet::SidecarStorageLineToneQuiet;
constexpr const char* kCaution = urnet::SidecarStorageLineToneCaution;
constexpr const char* kGood = urnet::SidecarStorageLineToneGood;
constexpr const char* kWaiting = urnet::SidecarStorageLineToneWaiting;
constexpr const char* kBar = urnet::SidecarStorageLineToneProgress;
constexpr const char* kCard = urnet::SidecarStorageLineToneCard;

// A page as the sdk writes it (sidecar_storage_move_words.go).
Snapshot SamplePage(const char* step, Lines lines, Buttons buttons = {}, int repoCount = 0) {
  Snapshot snapshot = Sample(step, repoCount);
  snapshot.move->plan_version = 7;
  snapshot.move->lines = std::move(lines);
  snapshot.move->buttons = std::move(buttons);
  return snapshot;
}

Device SampleDevice(const char* key, const char* name, const char* state) {
  Device device;
  device.key = key;
  device.name = name;
  device.this_device = device.name.empty();
  device.state_id = state;
  device.byte_count = 12'400'000'000;
  device.moved_byte_count = 4'100'000'000;
  return device;
}

// This computer, another that has a storage too, and a phone that has none.
urnet::SidecarStorageMoveDeviceRowList SampleDevices(const char* here, const char* there) {
  Device other = SampleDevice("b", "nas", there);
  other.waits_for_id = urnet::SidecarStorageMoveWaitsForDevice;
  Device phone = SampleDevice("c", "sam-phone", urnet::SidecarStorageMoveDeviceNone);
  phone.phone = true;
  return {SampleDevice("a", "", here), other, phone};
}

SaidButton SampleNotNow() { return SampleButton(urnet::SidecarStorageActionLeave, "not_now"); }
SaidButton SamplePause() { return SampleButton(urnet::SidecarStorageActionPause, "storage_move_pause"); }
SaidButton SampleCancel() {
  SaidButton cancel = SampleButton(urnet::SidecarStorageActionCancel, "storage_move_cancel");
  cancel.confirm_lines = Lines{SampleLine("storage_move_cancel_title", kTitle), SampleLine("storage_move_cancel_body")};
  return cancel;
}

using AddSample = std::function<void(const std::string& name, Snapshot sample, const char* asks)>;

// Home to this computer, and to another device.
void AddHomeSamples(const AddSample& add) {
  const char* offer = urnet::SidecarStorageMoveStepOffer;
  const char* moving = urnet::SidecarStorageMoveStepMoving;
  const SaidButton start = SampleButton(urnet::SidecarStorageActionStart, "storage_move_title", true);
  const SaidButton again = SampleButton(urnet::SidecarStorageActionRefresh, "retry");
  const auto home = [](Snapshot page) {
    page.move->direction_id = urnet::SidecarStorageMoveDirectionHome;
    page.move->from = Place{"hosted", urnet::SidecarStorageStoreHosted, ""};
    page.move->to = Place{"a", urnet::SidecarStorageStoreIsland, ""};
    page.move->to->this_device = true;
    return page;
  };
  add("home",
      home(SamplePage(offer,
                      {SampleLine("storage_home_row", kTitle), SampleLine("storage_home_offer_size"),
                       SampleLine("storage_home_offer_time"), SampleLine("storage_move_offer_keep_on"),
                       SampleLine("storage_home_offer_one_copy", kCaution), SampleLine("storage_home_second_copy"),
                       SampleLine("storage_home_offer_reach"), SampleLine("storage_home_offer_proof")},
                      {start, SampleNotNow()})),
      nullptr);
  add("home-plan",
      home(SamplePage(offer, {SampleLine("storage_home_row", kTitle), SampleLine("storage_home_blocked_plan")},
                      {again})),
      nullptr);
  add("home-room",
      home(SamplePage(offer, {SampleLine("storage_home_row", kTitle), SampleLine("storage_move_blocked_room")},
                      {again})),
      nullptr);

  // the choice, with one that hasn't been heard from; then a phone and a cloud computer chosen
  SaidButton unready = start;
  unready.enabled = false;
  Snapshot choice = SamplePage(
      offer, {SampleLine("storage_device_row", kTitle), SampleLine("storage_device_choose")}, {unready, SampleNotNow()});
  choice.move->direction_id = urnet::SidecarStorageMoveDirectionDevice;
  choice.move->to.reset();
  Place phone{"c", urnet::SidecarStorageStoreNetwork, "sam-phone"};
  phone.phone = true;
  Place cloud{"d", urnet::SidecarStorageStoreNetwork, "cloud-1"};
  cloud.enclave = true;
  Place away{"e", urnet::SidecarStorageStoreNetwork, "the-computer-in-the-attic-with-a-long-name"};
  away.blocked_id = urnet::SidecarStorageMoveBlockedAway;
  away.heard_at_millis = 1'765'000'000'000;
  choice.move->places = urnet::SidecarStorageMovePlaceList{Place{"b", urnet::SidecarStorageStoreNetwork, "nas"}, phone,
                                                           cloud, away, Place{"f", urnet::SidecarStorageStoreHosted, ""}};
  add("device", choice, nullptr);
  Snapshot chosen = choice;
  chosen.move->to = phone;
  chosen.move->lines =
      Lines{SampleLine("storage_device_row", kTitle),
            SampleLine("storage_device_offer_size", "", "sam-phone"),
            SampleLine("storage_home_offer_time"),
            SampleLine("storage_move_open_there", "", "sam-phone"),
            SampleLine("storage_device_offer_one_copy", kCaution, "sam-phone"),
            SampleLine("storage_home_second_copy"),
            SampleLine("storage_device_offer_reach_phone", "", "sam-phone"),
            SampleLine("storage_home_offer_proof")};
  chosen.move->buttons = Buttons{start, SampleNotNow()};
  add("device-chosen", chosen, nullptr);
  chosen.move->direction_id = urnet::SidecarStorageMoveDirectionEnclave;
  chosen.move->to = cloud;
  chosen.move->to->ends_at_millis = 1'768'000'000'000;
  chosen.move->lines = Lines{SampleLine("storage_device_row", kTitle),
                             SampleLine("storage_device_offer_size", "", "cloud-1"),
                             SampleLine("storage_device_offer_enclave_keep_on"),
                             SampleLine("storage_device_offer_enclave_restart", "", "cloud-1"),
                             SampleLine("storage_device_offer_enclave", kCaution, "cloud-1"),
                             SampleLine("storage_device_offer_enclave_locks", kCaution, "cloud-1"),
                             SampleLine("storage_device_offer_enclave_two_devices", kCaution),
                             SampleLine("storage_device_offer_enclave_ends", kCaution, "cloud-1"),
                             SampleLine("storage_home_offer_proof")};
  // its yes names the day once more
  SaidButton into = start;
  into.confirm_lines = Lines{SampleLine("storage_device_offer_enclave_ends_title", kTitle),
                             SampleLine("storage_device_offer_enclave_ends", kCaution, "cloud-1")};
  chosen.move->buttons =
      Buttons{into,
              SampleButton(urnet::SidecarStorageActionOpenDevices, "storage_device_offer_enclave_add_device"),
              SampleButton(urnet::SidecarStorageActionOpenExport, "storage_home_second_export"), SampleNotNow()};
  add("device-cloud", chosen, nullptr);
  add("device-cloud-ask", chosen, urnet::SidecarStorageActionStart);
  add("device-cloud-stopped",
      SamplePage(urnet::SidecarStorageMoveStepFailed,
                 {SampleLine("storage_move_enclave_unconfirmed", kTitle, "cloud-1"),
                  SampleLine("storage_move_place_lost", kQuiet, "cloud-1")},
                 {SampleButton(urnet::SidecarStorageActionResume, "try_again", true),
                  SampleButton(urnet::SidecarStorageActionOpenCopies, "storage_copy_title"), SampleCancel()}),
      nullptr);

  const auto runs = [&](const char* name, const char* word, const char* tone, bool cancels) {
    const SaidLine bar = SampleLine("storage_move_device_progress", kBar);
    Lines lines{SampleLine(word, tone, "nas"), bar};
    if (std::string_view(tone) == kTitle) lines.push_back(SampleLine("storage_move_time_left", kQuiet));
    lines.push_back(SampleLine("storage_move_kept_until", kQuiet));
    lines.push_back(SampleLine("storage_export_open_app", kQuiet));
    add(name, home(SamplePage(moving, lines, cancels ? Buttons{SamplePause(), SampleCancel()} : Buttons{SamplePause()}, 400)), nullptr);
  };
  runs("home-copying", "storage_move_copying", kTitle, true);
  runs("home-offline", "storage_move_wait_connection", kWaiting, true);
  runs("home-full", "storage_move_wait_room", kWaiting, true);
  runs("home-device-away", "storage_device_wait", kWaiting, true);
  runs("home-changing-over", "storage_move_changing_over", kTitle, false);
  runs("home-checking", "storage_move_checking", kTitle, false);
  add("home-clearing", home(SamplePage(moving, {SampleLine("storage_move_clearing", kTitle)})), nullptr);
  const Snapshot copying = home(
      SamplePage(moving, {SampleLine("storage_move_copying", kTitle), SampleLine("storage_move_device_progress", kBar)},
                 {SamplePause(), SampleCancel()}));
  add("home-cancel", copying, urnet::SidecarStorageActionCancel);
  add("home-stopped",
      home(SamplePage(urnet::SidecarStorageMoveStepFailed,
                      {SampleLine("storage_move_stopped", kTitle), SampleLine("storage_move_device_progress", kBar),
                       SampleLine("storage_move_kept_until", kQuiet)},
                      {SampleButton(urnet::SidecarStorageActionResume, "try_again", true), SampleCancel(),
                       SampleButton(urnet::SidecarStorageActionOpenSupport, "storage_move_support")})),
      nullptr);
  add("home-done",
      home(SamplePage(urnet::SidecarStorageMoveStepDone,
                      {SampleLine("storage_home_done", kGood), SampleLine("storage_home_second_title", kTitle),
                       SampleLine("storage_home_second_copy")},
                      {SampleButton(urnet::SidecarStorageActionOpenExport, "storage_home_second_export", true),
                       SampleButton(urnet::SidecarStorageActionLeave, "done")})),
      nullptr);
}

// The move that a Team or Pro needs.
void AddPlanSamples(const AddSample& add) {
  const auto up = [](Snapshot page) {
    page.move->direction_id = urnet::SidecarStorageMoveDirectionUp;
    page.move->reason_id = "upgrade";
    page.move->to = Place{"hosted", urnet::SidecarStorageStoreHosted, ""};
    return page;
  };
  const char* offer = urnet::SidecarStorageMoveStepOffer;
  const SaidButton start = SampleButton(urnet::SidecarStorageActionStart, "storage_move_offer_action", true);
  add("team-offer",
      up(SamplePage(offer,
                    {SampleLine("storage_move_offer_title", kTitle), SampleLine("storage_move_offer_here"),
                     SampleLine("storage_move_offer_settings"), SampleLine("storage_move_offer_files_time"),
                     SampleLine("storage_move_offer_keep_open"), SampleLine("storage_move_offer_included"),
                     SampleLine("storage_move_offer_cost"), SampleLine("storage_move_offer_plan_end"),
                     SampleLine("storage_move_offer_follows", "", "nas"),
                     SampleLine("storage_move_offer_let_in", kCaution, "sam-phone"),
                     SampleLine("storage_move_offer_paired", kQuiet), SampleLine("storage_move_offer_second"),
                     SampleLine("storage_move_offer_way_back"), SampleLine("storage_move_offer_no_charge")},
                    {start, SampleNotNow()})),
      nullptr);
  add("team-blocked",
      up(SamplePage(offer,
                    {SampleLine("storage_move_offer_title", kTitle),
                     SampleLine("storage_move_offer_there", "", "sam-phone"),
                     SampleLine("storage_move_blocked_device", "", "sam-phone")},
                    {SampleButton(urnet::SidecarStorageActionRefresh, "retry")})),
      nullptr);
  const Snapshot ask =
      up(SamplePage(urnet::SidecarStorageMoveStepAsk,
                    {SampleLine("storage_move_ask_title", kTitle), SampleLine("storage_move_ask_body"),
                     SampleLine("storage_move_trash", kCard), SampleLine("storage_move_reconnect", kCard),
                     SampleLine("storage_move_readers", kCard), SampleLine("storage_move_offer_keep_on")},
                    {SampleButton(urnet::SidecarStorageActionStart, "storage_move_ask_action", true), SampleNotNow()}));
  add("team-ask", ask, nullptr);
  // no window of this computer could ask for its password, so the yes did nothing
  Snapshot locked = ask;
  locked.notice_id = urnet::SidecarStorageNoticeNoUnlock;
  add("team-no-unlock", std::move(locked), nullptr);
  const SaidButton pay = SampleButton(urnet::SidecarStorageActionOpenPayment, "storage_move_unpaid_action", true);
  add("team-unpaid",
      up(SamplePage(urnet::SidecarStorageMoveStepUnpaid, {SampleLine("storage_move_unpaid", kGood)}, {pay})), nullptr);
  const char* moving = urnet::SidecarStorageMoveStepMoving;
  Snapshot running = up(SamplePage(moving,
                                   {SampleLine("storage_move_now", kTitle, "limiter-fix"),
                                    SampleLine("storage_move_device_progress", kBar),
                                    SampleLine("storage_move_time_left", kQuiet)},
                                   {SamplePause()}));
  running.move->devices =
      SampleDevices(urnet::SidecarStorageMoveDeviceMoving, urnet::SidecarStorageMoveDeviceWaiting);
  add("team-moving", running, nullptr);
  const auto waits = [&](const char* name, SaidLine line, SaidButton button) {
    add(name,
        up(SamplePage(moving, {std::move(line), SampleLine("storage_move_device_progress", kBar)},
                      {std::move(button), SamplePause()})),
        nullptr);
  };
  waits("team-credit", SampleLine("storage_move_wait_credit", kWaiting),
        SampleButton(urnet::SidecarStorageActionOpenCredit, "account_compute_balance", true));
  waits("team-payment", SampleLine("storage_move_wait_payment", kWaiting), pay);
  waits("team-session", SampleLine("storage_move_wait_session_more", kWaiting, "Fix the limiter"),
        SampleButton(urnet::SidecarStorageActionPauseSession, "storage_move_pause_session", true));
  add("team-removed",
      up(SamplePage(moving,
                    {SampleLine("storage_move_removed_title", kTitle, "nas"),
                     SampleLine("storage_move_removed_body", "", "nas")},
                    {SampleButton(urnet::SidecarStorageActionRemoveDevice, "storage_move_removed_remove"),
                     SampleButton(urnet::SidecarStorageActionKeepDevice, "storage_move_removed_keep")})),
      nullptr);
  add("team-done",
      up(SamplePage(urnet::SidecarStorageMoveStepDone,
                    {SampleLine("storage_move_done", kGood), SampleLine("storage_move_kept", kCaution),
                     SampleLine("storage_move_reconnect", kCard)})),
      nullptr);

  // the device that moves it is lost: the page, its question, and the question once more
  // where some of what it brought can't be kept
  SaidButton without = SampleButton(urnet::SidecarStorageActionGoOnWithout, "storage_move_lost_go_on");
  without.danger = true;
  without.stay_word_id = "storage_move_lost_wait";
  without.confirm_lines = Lines{SampleLine("storage_move_lost_title", kTitle, "sam-phone"),
                                SampleLine("storage_move_lost_body", "", "sam-phone"),
                                SampleLine("other_device_signs_out"),
                                SampleLine("storage_move_lost_gone", kCaution, "sam-phone"),
                                SampleLine("storage_move_lost_changes")};
  Snapshot lost = up(SamplePage(urnet::SidecarStorageMoveStepLost,
                                {SampleLine("storage_device_wait", kWaiting, "sam-phone"),
                                 SampleLine("storage_move_device_progress", kBar),
                                 SampleLine("storage_move_heard", kQuiet)},
                                {without}));
  lost.move->done_by_name = "sam-phone";
  lost.move->done_by_phone = lost.move->not_here = true;
  add("team-lost", lost, nullptr);
  add("team-lost-ask", lost, urnet::SidecarStorageActionGoOnWithout);
  urnet::SidecarStorageMoveTurnOnRow nas;
  nas.key = "0195b1c2-7a90-4a3e-9a55-0d9f1c2b3a40";
  nas.name = "nas";
  nas.heard_at_millis = 1'765'900'000'000;
  // nothing is known of the other but its id
  urnet::SidecarStorageMoveTurnOnRow other;
  other.key = "0197d4e6-1b2c-4d3e-8f90-112233445566";
  other.phone = true;
  Snapshot turnOn = lost;
  turnOn.move->turn_on = urnet::SidecarStorageMoveTurnOnRowList{nas, other};
  add("team-lost-turn-on", std::move(turnOn), nullptr);
  Left photos;
  photos.key = "4d5b2c1e-7a90-4a3e-9a55-0d9f1c2b3a40";
  photos.name = "photos";
  Left keyless;
  keyless.key = "a1f0c3d2-1b2c-4d3e-8f90-112233445566";
  keyless.keyless = true;
  lost.move->left = urnet::SidecarStorageMoveLeftRowList{photos, keyless};
  lost.move->buttons->front().confirm_lines =
      Lines{SampleLine("storage_move_left_ask", kTitle), SampleLine("storage_move_left_body", "", "sam-phone")};
  add("team-lost-left", lost, nullptr);
  add("team-lost-left-ask", lost, urnet::SidecarStorageActionGoOnWithout);
}

// The move waits until its enclave is unlocked, which failed once.
void AddEnclaveSample(Areas& areas) {
  Snapshot waits = SamplePage(urnet::SidecarStorageMoveStepMoving,
                              {SampleLine("storage_move_wait_enclave", kWaiting, "cloud-1"),
                               SampleLine("storage_move_device_progress", kBar)},
                              {SampleButton(urnet::SidecarStorageActionUnlockEnclave, "enclave_reopen_unlock", true),
                               SamplePause()});
  waits.move->direction_id = urnet::SidecarStorageMoveDirectionEnclave;
  waits.move->waits_for_id = urnet::SidecarStorageMoveWaitsForEnclave;
  EnclaveSnapshot enclave = SampleEnclave(urnet::SidecarStorageEnclaveReady);
  enclave.error_id = urnet::SidecarStorageEnclaveErrorLate;
  areas.AddPreview("storage-enclave-waits",
                   {.section = Section::Account, .detail = [waits, enclave](const ScreenContext& context) {
                      auto screen = std::make_shared<StorageMoveScreen>(context);
                      screen->SampleOfEnclave(enclave);
                      screen->ShowSample(waits);
                      return screen;
                    }});
}

void AddSamples(Areas& areas) {
  const AddSample add = [&areas](const std::string& name, Snapshot sample, const char* asks) {
    areas.AddPreview("storage-" + name, {.section = Section::Account,
                                         .detail = [sample = std::move(sample),
                                                    asks = std::string(asks ? asks : "")](const ScreenContext& context) {
                                           auto screen = std::make_shared<StorageMoveScreen>(context);
                                           screen->ShowSample(sample);
                                           if (!asks.empty()) screen->AskFirst(asks);
                                           return screen;
                                         }});
  };
  AddEnclaveSample(areas);
  SaidButton start = SampleButton(urnet::SidecarStorageActionStart, "storage_move_title", true);
  start.enabled = false;
  Snapshot begin = SamplePage(urnet::SidecarStorageMoveStepNew,
                              {SampleLine("storage_move_title", kTitle), SampleLine("storage_move_listed_first"),
                               SampleLine("storage_move_kept_until", kQuiet)},
                              {start}, 5);
  begin.move->to.reset();
  begin.move->can_start = true;
  begin.move->places = urnet::SidecarStorageMovePlaceList{Place{"b", urnet::SidecarStorageStoreNetwork, "nas"},
                                                          Place{"c", urnet::SidecarStorageStoreHosted, ""}};
  add("move", begin, nullptr);
  add("moving",
      SamplePage(urnet::SidecarStorageMoveStepMoving,
                 {SampleLine("storage_move_now", kTitle, "limiter-fix"),
                  SampleLine("storage_move_device_progress", kBar), SampleLine("storage_move_kept_until", kQuiet)},
                 {SamplePause()}, 400),
      nullptr);
  Snapshot clash = Sample(urnet::SidecarStorageMoveStepClash, 5);
  clash.clash = Clash{};
  clash.clash->version = 3;
  clash.clash->number = 1;
  clash.clash->count = 2;
  clash.clash->repo_name = "api";
  clash.clash->kind_id = "general";
  clash.clash->reason_id = "name";
  clash.clash->byte_count = 400'000'000;
  clash.clash->keep_both_name = "api-2";
  clash.clash->choice_ids =
      urnet::StringList{urnet::SidecarMigrationKeepBoth, urnet::SidecarMigrationMerge, urnet::SidecarMigrationSkip};
  add("clash", clash, nullptr);
  Snapshot settings = Sample(urnet::SidecarStorageMoveStepSettings, 5);
  settings.move->can_resume = true;
  add("move-settings", settings, nullptr);
  add("move-done", SamplePage(urnet::SidecarStorageMoveStepDone,
                              {SampleLine("storage_move_done", kGood), SampleLine("storage_move_readmit", kCaution)}, {}, 5),
      nullptr);
  Snapshot none;
  none.read = SampleRead("empty");
  add("move-none", none, nullptr);
  AddHomeSamples(add);
  AddPlanSamples(add);
}

}  // namespace

void AddStorageMove(Areas& areas) {
  areas.AddScreen("ST7", MakesScreen<StorageMoveScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
