// ST7 to ST16: what moves and where to, a clash at a time, how it goes, and what
// came of it. Every step is this one page; the controller says which it is at. A Team's
// storage is with URnetwork: whoever has it on their own devices moves it here first
// (plan/PORTING-MOVE.md).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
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
using kit::hstring;

hstring PlaceName(const std::optional<Place>& place) {
  if (!place) return {};
  if (!place->name.empty()) return NameText(place->name);
  if (place->store_id == urnet::SidecarStorageStoreHosted) return Loc("storage_hosted");
  if (place->store_id == urnet::SidecarStorageStoreIsland) return Loc("manage_devices_this_device");
  if (place->store_id == urnet::SidecarStorageStoreExport) return Loc("storage_move_from_export");
  return Loc("storage_indexer");
}

std::wstring PlaceInSentence(const std::optional<Place>& place) { return InSentence(PlaceName(place)); }

// "This device" is a row's title. A sentence about it has its own words, since most
// languages bend them there.
bool IsHere(const std::optional<Place>& place) {
  return place && place->name.empty() && place->store_id == urnet::SidecarStorageStoreIsland;
}

hstring MoveName(const std::optional<Place>& from, const std::optional<Place>& to) {
  if (!to) return PlaceName(from);
  if (IsHere(from)) return Say("storage_move_from_here", PlaceInSentence(to));
  if (IsHere(to)) return Say("storage_move_to_here", PlaceInSentence(from));
  return Say("storage_move_from_to", PlaceInSentence(from), PlaceInSentence(to));
}

hstring MovedWords(const Move& move) {
  const std::wstring size = SizeInSentence(move.moved_byte_count);
  if (IsHere(move.to)) return Say("storage_move_done_here", size);
  return Say("storage_move_done", size, InSentence(move.to ? PlaceName(move.to) : Loc("storage_hosted")));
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

// "12 min", as TimeLeft rounds it. "" while it isn't known.
hstring LengthText(const Move& move) {
  if (move.remaining_millis <= 0) return {};
  const int64_t minutes = (move.remaining_millis + 59'999) / 60'000;
  if (minutes <= 90) return bot::MinutesText(minutes);
  return bot::DurationText((minutes + 30) / 60 * 3600);
}

// The missing credit in whole cents, rounded up: adding what is said is enough.
hstring NeedText(int64_t nanoUsd) {
  constexpr int64_t kCent = 10'000'000;
  return kit::MoneyText((nanoUsd + kCent - 1) / kCent * kCent, kit::MoneyForm::Balance);
}

bool Runs(const Move& move) {
  return move.step_id == urnet::SidecarStorageMoveStepAccount || move.step_id == urnet::SidecarStorageMoveStepMoving;
}

// The device that does the moving hasn't been heard from.
bool IsAway(const Move& move) {
  return move.waits || move.waits_for_id == urnet::SidecarStorageMoveWaitsForDevice ||
         move.step_id == urnet::SidecarStorageMoveStepLost;
}

// ---- the offer: what goes to URnetwork, before anything is paid ----

hstring BlockedText(const Move& move) {
  const std::string& id = move.blocked_id;
  if (id == urnet::SidecarStorageMoveBlockedDevice) {
    return Say("storage_move_blocked_device", InSentence(move.blocked_name));
  }
  if (id == urnet::SidecarStorageMoveBlockedOwner) return Loc("storage_move_blocked_owner");
  if (id == urnet::SidecarStorageMoveBlockedUpdate) {
    return Say("storage_move_blocked_update", InSentence(move.blocked_name));
  }
  if (id == urnet::SidecarStorageMoveBlockedBusy) return Loc("storage_move_blocked_busy");
  if (id == urnet::SidecarStorageMoveBlockedConnection) return Loc("storage_move_wait_connection");
  if (id == urnet::SidecarStorageMoveBlockedServer) return Loc("storage_move_wait_server");
  return Loc("storage_move_blocked_refused");
}

std::vector<hstring> OfferLines(const Move& move) {
  const std::wstring size = SizeInSentence(move.byte_count);
  std::vector<hstring> lines;
  lines.push_back(move.blocked_id == urnet::SidecarStorageMoveBlockedDevice
                      ? Say("storage_move_offer_there", InSentence(move.blocked_name))
                      : Say("storage_move_offer_here", size));
  if (!move.blocked_id.empty()) return lines;
  lines.push_back(Loc("storage_move_offer_settings"));
  const hstring length = LengthText(move);
  lines.push_back(length.empty() ? Loc("storage_move_offer_files")
                                 : Say("storage_move_offer_files_time", InSentence(length)));
  // where the app has the storage itself, it goes on only while the app is open
  lines.push_back(move.keep_open ? Loc("storage_move_offer_keep_open") : Loc("storage_move_offer_keep_on"));
  if (0 < move.month_nano_usd) {
    lines.push_back(Say("storage_move_offer_cost",
                        InSentence(kit::MoneyText(move.month_nano_usd, kit::MoneyForm::Price)), size));
  }
  lines.push_back(Loc("storage_move_offer_no_way_back"));
  return lines;
}

// ---- while it goes ----

// What a running move waits for, "" where it doesn't. Wi-Fi is a phone's to wait for.
hstring WaitText(const Move& move) {
  if (IsAway(move)) {
    const std::wstring device = InSentence(move.done_by_name);
    return move.done_by_phone ? Say("storage_move_open_there", device) : Say("storage_moving_waits", device);
  }
  if (!Runs(move)) return {};
  const std::string& id = move.waits_for_id;
  if (id == urnet::SidecarStorageMoveWaitsForConnection) return Loc("storage_move_wait_connection");
  if (id == urnet::SidecarStorageMoveWaitsForRoom) return Loc("storage_move_wait_room");
  if (id == urnet::SidecarStorageMoveWaitsForServer) return Loc("storage_move_wait_server");
  if (id == urnet::SidecarStorageMoveWaitsForCredit) {
    return Say("storage_move_wait_credit", InSentence(NeedText(move.need_nano_usd)));
  }
  return {};
}

hstring HeardText(const Move& move) {
  if (move.heard_at_millis <= 0) return {};
  return Say("storage_move_heard", InSentence(DateTimeText(move.heard_at_millis)));
}

hstring FailedText(const Move& move) {
  if (move.error_id == "STORAGE_NO_ROOM") return Loc("storage_move_no_room");
  if (move.error_id == "STORAGE_REFUSED") return Loc("storage_move_blocked_refused");
  // the core's own words are English
  if (move.reason_id == "upgrade" || move.error_text.empty()) return Loc("storage_move_stopped");
  return winrt::to_hstring(move.error_text);
}

// A sentence with its mark: what it waits for, or that a step is behind it.
kit::Item MarkedItem(const std::string& key, kit::Dot dot, const hstring& words, const hstring& under = {}) {
  return {.key = key,
          .part = kit::Group{{{.key = key,
                               .title = words,
                               .whole = true,
                               .supporting = under,
                               .end = kit::End::Status(dot, {})}}}};
}

// What the person is to know at this step, each in its own words.
std::vector<hstring> NotesOf(const Move& move) {
  std::vector<hstring> notes;
  // these say all of it themselves
  if (move.step_id == urnet::SidecarStorageMoveStepOffer || move.step_id == urnet::SidecarStorageMoveStepUnpaid) {
    return notes;
  }
  if (move.step_id == urnet::SidecarStorageMoveStepNew) {
    if (move.can_start) notes.push_back(Loc("storage_move_listed_first"));
  } else if (move.step_id == urnet::SidecarStorageMoveStepReview) {
    notes.push_back(Loc("storage_move_kept_until"));
  } else if (move.step_id == urnet::SidecarStorageMoveStepSettings) {
    notes.push_back(Loc("storage_move_settings"));
  }
  if (move.no_room && move.step_id != urnet::SidecarStorageMoveStepFailed) {
    notes.push_back(Loc("storage_move_no_room"));
  }
  if (!move.done_by_name.empty()) {
    if (IsAway(move)) {
      // while it moves, the line of what it waits for says so
      if (!Runs(move) && move.step_id != urnet::SidecarStorageMoveStepLost) notes.push_back(WaitText(move));
    } else if (move.step_id != urnet::SidecarStorageMoveStepDone) {
      const std::wstring by = InSentence(move.done_by_name);
      notes.push_back(move.done_by_phone ? Say("storage_move_done_by_phone", by) : Say("storage_move_done_by", by));
      if (const hstring heard = HeardText(move); !heard.empty()) notes.push_back(heard);
    }
  } else if (move.not_here) {
    notes.push_back(Loc("storage_move_not_here"));
  } else if (move.keep_open && Runs(move)) {
    notes.push_back(Loc("storage_export_open_app"));
  }
  if (move.grace_ends_at_millis != 0) {
    notes.push_back(Say("storage_ends_on", InSentence(DayText(move.grace_ends_at_millis))));
  }
  if (move.readmit_count != 0) notes.push_back(Loc("storage_move_readmit"));
  return notes;
}

hstring Doing(const Move& move) {
  if (move.now_repo_name.empty()) return {};
  const std::wstring repo = InSentence(move.now_repo_name);
  if (move.now_repo_state == urnet::SidecarStorageMoveRepoFreeing) {
    return IsHere(move.from) ? Say("storage_move_freeing_here", repo)
                             : Say("storage_move_freeing", repo, PlaceInSentence(move.from));
  }
  return Say("storage_move_now", repo);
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

kit::Row RowOf(const Repo& repo) {
  return {.key = repo.key,
          .title = repo.name.empty() ? RepoKindOrFiles(repo.kind_id) : NameText(repo.name),
          .supporting = FactsLine({RepoKind(repo.kind_id), SizeText(repo.byte_count), NameText(repo.text)}),
          .end = kit::End::Value(RepoState(repo.state_id))};
}

class StorageMoveScreen final : public ListScreen<Controller, Snapshot, Repo> {
 public:
  explicit StorageMoveScreen(const ScreenContext& context)
      : ListScreen(context, Loc("storage_move_title"), Loc("storage_unread"), {.row = RowOf}) {
    Open([forTeam = ForTeam()](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openStorageMoveViewController(api);
      if (controller && forTeam) controller.lookForTeam();
      return controller;
    });
  }

  // for a preview: the person is asked whether to go on without the device
  void AskLost() {
    asksLost_ = true;
    ShowMove();
  }

 protected:
  void OnSight(const Sight& sight) override {
    inFront_ = sight.shown && !sight.minimized;
    KeepAwake();
  }

  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    ShowMove();
    if (!shown_) return;
    list().Show(shown_->list, shown_->rows);
    // the rows are the list's
    shown_->rows.reset();
  }

 private:
  // From the page where a Team is bought.
  bool ForTeam() const { return route().argument == kMoveForTeam; }
  const Move* move() const { return shown_ && shown_->move ? &*shown_->move : nullptr; }
  // No answer is taken for a move another device does.
  const Clash* clash() const {
    const Move* move = this->move();
    return move && !move->not_here && !move->waits && shown_->clash ? &*shown_->clash : nullptr;
  }
  bool Idle() const { return shown_ && shown_->act_id.empty(); }

  // Only what this app sends itself needs the computer.
  void KeepAwake() {
    const Move* move = this->move();
    awake_.Set(inFront_ && move && move->keep_open && Runs(*move) && move->waits_for_id.empty());
  }

  void ShowMove() {
    const Move* move = this->move();
    const Clash* clash = this->clash();
    const bool offers = move && move->step_id == urnet::SidecarStorageMoveStepOffer;
    SetTitle(offers ? Loc("storage_move_offer_title") : Loc("storage_move_title"));
    KeepAwake();
    // neither choice outlives what it was made of
    const std::string of = move ? move->key + "/" + (move->to ? move->to->key : std::string()) : std::string();
    if (of != placeOf_) {
      placeOf_ = of;
      placeKey_.clear();
      if (move && move->to) {
        placeKey_ = move->to->key;
      } else if (move && ValuesOf(move->places).size() == 1) {
        placeKey_ = move->places->front().key;
      }
    }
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
    if (!offers) AddMoves(head);
    if (move && clash) {
      head.push_back({.key = "clash", .part = ClashFacts(*clash, *move)});
      AddChoices(head, *clash, *move);
    } else if (move) {
      AddState(head, *move);
      AddPlaces(head, *move);
    }
    if (move) {
      const std::vector<hstring> notes = NotesOf(*move);
      for (size_t i = 0; i < notes.size(); ++i) {
        head.push_back({.key = "note-" + std::to_string(i), .part = kit::Note{notes[i]}});
      }
    }
    list().ShowHead(std::move(head));
    ShowAct();
    ShowLost();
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

  void AddOffer(std::vector<kit::Item>& head, const Move& move) {
    const std::vector<hstring> lines = OfferLines(move);
    for (size_t i = 0; i < lines.size(); ++i) {
      head.push_back({.key = "offer-" + std::to_string(i), .part = kit::Words{lines[i]}});
    }
    if (move.blocked_id.empty()) {
      head.push_back({.key = "no-charge", .part = kit::Words{Loc("storage_move_offer_no_charge")}});
      return;
    }
    head.push_back(MessageItem("blocked", BlockedText(move),
                               kit::Action{.label = Loc("retry"),
                                           .run = [this] { Act([](const Controller& c) { c.refresh(); }); },
                                           .busy = !Idle()}));
  }

  // What it waits for, with what the person can do about it.
  void AddWait(std::vector<kit::Item>& head, const Move& move) {
    const hstring words = WaitText(move);
    if (words.empty()) return;
    head.push_back(MarkedItem("wait", kit::Dot::Waiting, words, IsAway(move) ? HeardText(move) : hstring{}));
    if (!IsAway(move) && move.waits_for_id == urnet::SidecarStorageMoveWaitsForCredit) {
      head.push_back({.key = "credit",
                      .part = kit::Actions{{{.label = Loc("compute_add_credit"),
                                             .run = [this] { context().open({"T7", ""}); }}}}});
    }
    if (move.step_id != urnet::SidecarStorageMoveStepLost) return;
    if (!move.blocked_id.empty()) {
      head.push_back({.key = "lost-blocked", .part = kit::Note{BlockedText(move)}});
      return;
    }
    head.push_back({.key = "lost",
                    .part = kit::Actions{{{.label = Loc("storage_move_lost_go_on"),
                                           .run = [this] { AskLost(); },
                                           .busy = !Idle(),
                                           .plain = true}}}});
  }

  // The device is taken out of the network, and what it alone had is gone. A yes names
  // what was shown, so one to an older plan does nothing.
  void ShowLost() {
    const Move* move = this->move();
    if (!asksLost_ || !move || move->step_id != urnet::SidecarStorageMoveStepLost || !move->blocked_id.empty()) {
      asksLost_ = false;
      lost_.Close();
      return;
    }
    const std::wstring device = InSentence(move->done_by_name);
    const std::wstring when = InSentence(DateTimeText(move->heard_at_millis));
    SheetParts parts{.title = Say("storage_move_lost_title", device)};
    parts.items.push_back({.key = "body", .part = kit::Words{Say("storage_move_lost_body", device, when)}});
    AddSaid(parts.items, "gone", Say("storage_move_lost_gone", device), kit::Tone::Danger);
    if (move->lost_changes) {
      parts.items.push_back({.key = "changes", .part = kit::Words{Say("storage_move_lost_changes", when)}});
    }
    parts.action = {.label = Loc("storage_move_lost_go_on"),
                    .run =
                        [this, version = move->plan_version] {
                          // the page shows how it goes, and why it didn't
                          asksLost_ = false;
                          lost_.Close();
                          Act([version](const Controller& c) { c.goOnWithout(version); });
                        },
                    .danger = true,
                    .agrees = true};
    parts.asked = std::to_string(move->plan_version) + (move->lost_changes ? "/changes/" : "/") +
                  winrt::to_string(hstring(device + L"/" + when));
    parts.leave = Loc("storage_move_lost_wait");
    lost_.Show(root(), context(), std::move(parts), [this] { asksLost_ = false; });
  }

  void AddState(std::vector<kit::Item>& head, const Move& move) {
    const hstring moved = FactsLine({Say("program_status_progress_count", SizeInSentence(move.moved_byte_count),
                                         SizeInSentence(move.byte_count)),
                                     TimeLeft(move)});
    const kit::Progress bar = kit::ProgressOfCount(move.moved_byte_count, 0, move.byte_count);
    const auto isAt = [&move](const char* step) { return move.step_id == step; };
    if (isAt(urnet::SidecarStorageMoveStepOffer)) {
      AddOffer(head, move);
      return;
    }
    if (isAt(urnet::SidecarStorageMoveStepUnpaid)) {
      head.push_back(MarkedItem("unpaid", kit::Dot::Good,
                                move.done_by_name.empty()
                                    ? Loc("storage_move_unpaid")
                                    : Say("storage_move_unpaid_there", InSentence(move.done_by_name))));
      return;
    }
    if (isAt(urnet::SidecarStorageMoveStepAccount)) {
      // a minute at most, whose end isn't known
      const bool waits = !WaitText(move).empty();
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.words = waits ? Loc("storage_move_account") : hstring{},
                                                 .activity = waits ? hstring{} : Loc("storage_move_account")}});
      AddWait(head, move);
      return;
    }
    if (isAt(urnet::SidecarStorageMoveStepMoving) || isAt(urnet::SidecarStorageMoveStepLost)) {
      const bool waits = !WaitText(move).empty();
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{
                          .progress = bar, .words = moved, .activity = waits ? hstring{} : Doing(move)}});
      AddWait(head, move);
    } else if (move.step_id == urnet::SidecarStorageMoveStepFailed) {
      head.push_back({.key = "progress", .part = kit::ProgressLines{.progress = bar, .words = moved}});
      head.push_back(MessageItem("stopped", FailedText(move)));
    } else if (move.step_id == urnet::SidecarStorageMoveStepDone) {
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.progress = kit::ProgressOfCount(1, 0, 1),
                                                 .words = MovedWords(move)}});
    } else if (isAt(urnet::SidecarStorageMoveStepNew) || isAt(urnet::SidecarStorageMoveStepReview) ||
               isAt(urnet::SidecarStorageMoveStepClash) || isAt(urnet::SidecarStorageMoveStepSettings)) {
      head.push_back({.key = "plan", .part = PlanFacts(move)});
    } else {
      // paused, or at a step this version doesn't know: then nothing is offered
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.progress = bar, .words = FactsLine({Loc("burner_paused"), moved})}});
      if (!isAt(urnet::SidecarStorageMoveStepPaused)) return;
    }
    if (!move.can_pause || move.can_start || move.can_resume) return;
    // not the page's filled button: it is no step forward
    head.push_back({.key = "pause",
                    .part = kit::Actions{{{.label = Loc("storage_move_pause"),
                                           .run =
                                               [this, key = move.key] {
                                                 Act([key](const Controller& c) { c.pause(key); });
                                               },
                                           .busy = !Idle()}}}});
  }

  void AddPlaces(std::vector<kit::Item>& head, const Move& move) {
    if (!move.can_start || ValuesOf(move.places).size() < 2) return;
    std::vector<kit::Row> rows;
    for (const Place& place : *move.places) {
      rows.push_back({.key = "place-" + place.key,
                      .title = PlaceName(place),
                      .end = kit::End::Choice(place.key == placeKey_),
                      .enabled = Idle(),
                      .press = [this, key = place.key] {
                        placeKey_ = key;
                        ShowMove();
                      }});
    }
    head.push_back({.key = "places-title", .part = kit::SectionTitle{Loc("storage_move_where")}});
    head.push_back({.key = "places", .part = kit::Group{std::move(rows)}});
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

  // The one act that takes the step it is at further.
  void ShowAct() {
    const Move* move = this->move();
    const bool waiting = !Idle();
    if (!move) {
      page().SetFoot({});
    } else if (const Clash* clash = this->clash()) {
      page().SetFoot({{.label = Loc("continue_txt"),
                       .run =
                           [this, version = clash->version] {
                             Act([version, id = choice_](const Controller& c) { c.answer(version, id); });
                           },
                       .enabled = !choice_.empty(),
                       .busy = waiting}});
    } else if (move->step_id == urnet::SidecarStorageMoveStepOffer) {
      if (!move->can_start) {
        page().SetFoot({});
        return;
      }
      page().SetFoot({{.label = Loc("storage_move_offer_action"),
                       .run =
                           [this, version = move->plan_version] {
                             Act([version](const Controller& c) { c.startMove(version, ""); });
                           },
                       .busy = waiting},
                      {.label = Loc("not_now"), .run = [this] { Leave(); }, .plain = true}});
    } else if (move->step_id == urnet::SidecarStorageMoveStepUnpaid) {
      page().SetFoot({{.label = Loc("storage_move_unpaid_action"), .run = [this] { GoToPayment(); }}});
    } else if (move->can_start) {
      // a yes names what was shown, so one to an older plan does nothing
      page().SetFoot({{.label = Loc("migration_bar_move"),
                       .run =
                           [this, version = move->plan_version] {
                             Act([version, key = placeKey_](const Controller& c) { c.startMove(version, key); });
                           },
                       .enabled = move->to || !placeKey_.empty(),
                       .busy = waiting}});
    } else if (move->can_resume) {
      const bool failed = move->step_id == urnet::SidecarStorageMoveStepFailed;
      page().SetFoot({{.label = failed ? Loc("try_again") : Loc("templates_resume"),
                       .run = [this, key = move->key] { Act([key](const Controller& c) { c.resume(key); }); },
                       .busy = waiting}});
    } else {
      page().SetFoot({});
    }
  }

  void Leave() {
    if (canGoBack()) context().back();
  }

  // The page where the Team is bought, under this one where it was opened from there.
  void GoToPayment() {
    if (ForTeam() && canGoBack()) {
      context().back();
    } else {
      context().follow(Section::Account, {{account::kTeam, ""}, {account::kTeamPlan, ""}});
    }
  }

  std::optional<Snapshot> shown_;
  bool inFront_ = false;
  KeepsAwake awake_;
  // the place chosen, and the move and place it was chosen over
  std::string placeKey_;
  std::string placeOf_;
  // the answer chosen to the clash of that version
  std::string choice_;
  int64_t choiceOf_ = 0;
  // whether to go on without the device that does the moving
  bool asksLost_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot lost_;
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

// The move that a Team needs, from this computer unless `change` says otherwise.
Snapshot SampleForTeam(const char* step, const std::function<void(Move&)>& change = {}) {
  Snapshot snapshot = Sample(step, 0);
  Move& move = *snapshot.move;
  move.reason_id = "upgrade";
  move.to = Place{"hosted", urnet::SidecarStorageStoreHosted, ""};
  move.keep_open = true;
  move.month_nano_usd = 620'000'000;
  if (change) change(move);
  return snapshot;
}

void AddTeamSamples(Areas& areas) {
  const auto add = [&areas](const std::string& name, Snapshot sample, bool asks = false) {
    areas.AddPreview("storage-team-" + name, {.section = Section::Account,
                                              .detail = [sample = std::move(sample), asks](const ScreenContext& context) {
                                                auto screen = std::make_shared<StorageMoveScreen>(context);
                                                screen->ShowSample(sample);
                                                if (asks) screen->AskLost();
                                                return screen;
                                              }});
  };
  const char* offer = urnet::SidecarStorageMoveStepOffer;
  const char* moving = urnet::SidecarStorageMoveStepMoving;
  add("offer", SampleForTeam(offer, [](Move& move) { move.can_start = true; }));
  add("offer-plain", SampleForTeam(offer, [](Move& move) {
        move.can_start = true;
        move.month_nano_usd = move.remaining_millis = 0;
        move.keep_open = false;
      }));
  for (const char* id : {urnet::SidecarStorageMoveBlockedDevice, urnet::SidecarStorageMoveBlockedOwner,
                         urnet::SidecarStorageMoveBlockedUpdate, urnet::SidecarStorageMoveBlockedBusy,
                         urnet::SidecarStorageMoveBlockedConnection, urnet::SidecarStorageMoveBlockedServer,
                         urnet::SidecarStorageMoveBlockedRefused}) {
    add(std::string("blocked-") + id, SampleForTeam(offer, [id](Move& move) {
          move.blocked_id = id;
          move.blocked_name = "sam-phone";
        }));
  }
  add("account", SampleForTeam(urnet::SidecarStorageMoveStepAccount));
  add("unpaid", SampleForTeam(urnet::SidecarStorageMoveStepUnpaid));
  add("moving", SampleForTeam(moving, [](Move& move) {
        move.can_pause = true;
        move.now_repo_name = "limiter-fix";
      }));
  for (const char* id : {urnet::SidecarStorageMoveWaitsForConnection, urnet::SidecarStorageMoveWaitsForRoom,
                         urnet::SidecarStorageMoveWaitsForServer, urnet::SidecarStorageMoveWaitsForCredit}) {
    add(std::string("waits-") + id, SampleForTeam(moving, [id](Move& move) {
          move.can_pause = true;
          move.waits_for_id = id;
          move.need_nano_usd = 1'234'000'000;
        }));
  }
  add("failed", SampleForTeam(urnet::SidecarStorageMoveStepFailed, [](Move& move) {
        move.can_resume = true;
        move.error_id = "STORAGE_REFUSED";
      }));
  add("done", SampleForTeam(urnet::SidecarStorageMoveStepDone));
  // another device does it, a computer or a phone, and is there or away
  for (const bool phone : {false, true}) {
    for (const bool away : {false, true}) {
      add(std::string(phone ? "phone" : "computer") + (away ? "-away" : ""), SampleForTeam(moving, [=](Move& move) {
            move.keep_open = false;
            move.not_here = true;
            move.not_here_id = urnet::SidecarStorageMoveNotHereDevice;
            move.done_by_name = phone ? "sam-phone" : "nas";
            move.done_by_phone = phone;
            move.heard_at_millis = 1'766'000'000'000;
            if (away) move.waits_for_id = urnet::SidecarStorageMoveWaitsForDevice;
          }));
    }
  }
  const auto lost = [](Move& move) {
    move.keep_open = false;
    move.done_by_name = "sam-phone";
    move.done_by_phone = move.lost_changes = true;
    move.heard_at_millis = 1'766'000'000'000;
  };
  add("lost", SampleForTeam(urnet::SidecarStorageMoveStepLost, lost));
  add("lost-ask", SampleForTeam(urnet::SidecarStorageMoveStepLost, lost), true);
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StorageMoveScreen>(sample)});
  };
  Snapshot start = Sample(urnet::SidecarStorageMoveStepNew, 5);
  start.move->to.reset();
  start.move->can_start = true;
  start.move->places = urnet::SidecarStorageMovePlaceList{Place{"b", urnet::SidecarStorageStoreNetwork, "nas"},
                                                          Place{"c", urnet::SidecarStorageStoreHosted, ""}};
  add("storage-move", start);
  Snapshot moving = Sample(urnet::SidecarStorageMoveStepMoving, 400);
  moving.move->can_pause = true;
  moving.move->now_repo_name = "limiter-fix";
  add("storage-moving", moving);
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
  add("storage-clash", clash);
  Snapshot failed = Sample(urnet::SidecarStorageMoveStepFailed, 5);
  failed.move->can_resume = true;
  add("storage-move-failed", failed);
  add("storage-move-done", Sample(urnet::SidecarStorageMoveStepDone, 5));
  Snapshot none;
  none.read = SampleRead("empty");
  add("storage-move-none", none);
  AddTeamSamples(areas);
}

}  // namespace

void AddStorageMove(Areas& areas) {
  areas.AddScreen("ST7", MakesScreen<StorageMoveScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
