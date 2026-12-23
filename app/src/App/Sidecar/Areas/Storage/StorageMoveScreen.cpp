// ST7 to ST16: what moves and where to, a clash at a time, how it goes, and what
// came of it. Every step is this one page; the controller says which it is at.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Storage/Storage.h"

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

// What the person is to know at this step, each in its own words.
std::vector<hstring> NotesOf(const Move& move) {
  std::vector<hstring> notes;
  if (move.step_id == urnet::SidecarStorageMoveStepNew) {
    if (move.can_start) notes.push_back(Loc("storage_move_listed_first"));
  } else if (move.step_id == urnet::SidecarStorageMoveStepReview) {
    notes.push_back(Loc("storage_move_kept_until"));
  } else if (move.step_id == urnet::SidecarStorageMoveStepSettings) {
    notes.push_back(Loc("storage_move_settings"));
  }
  if (move.no_room) notes.push_back(Loc("storage_move_no_room"));
  if (!move.done_by_name.empty()) {
    const std::wstring by = InSentence(move.done_by_name);
    notes.push_back(move.waits ? Say("storage_export_waits", by) : Say("storage_move_done_by", by));
  } else if (move.not_here) {
    notes.push_back(Loc("storage_move_not_here"));
  } else if (move.can_pause) {
    notes.push_back(Loc("storage_export_open_app"));
  }
  if (move.grace_ends_at_millis != 0) {
    notes.push_back(Say("storage_ends_on", InSentence(DayText(move.grace_ends_at_millis))));
  }
  if (move.readmit_count != 0) notes.push_back(Loc("storage_move_readmit"));
  return notes;
}

hstring Doing(const Move& move) {
  if (move.waits) return Say("storage_export_waits", InSentence(move.done_by_name));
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
            Say("program_status_progress_count", std::to_wstring(clash.number), std::to_wstring(clash.count))},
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
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStorageMoveViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    ShowMove();
    if (!shown_) return;
    list().Show(shown_->list, shown_->rows);
    // the rows are the list's
    shown_->rows.reset();
  }

 private:
  const Move* move() const { return shown_ && shown_->move ? &*shown_->move : nullptr; }
  // No answer is taken for a move another device does.
  const Clash* clash() const {
    const Move* move = this->move();
    return move && !move->not_here && !move->waits && shown_->clash ? &*shown_->clash : nullptr;
  }
  bool Idle() const { return shown_ && shown_->act_id.empty(); }

  void ShowMove() {
    const Move* move = this->move();
    const Clash* clash = this->clash();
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
    AddMoves(head);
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

  void AddState(std::vector<kit::Item>& head, const Move& move) {
    const hstring moved = FactsLine({Say("program_status_progress_count", SizeInSentence(move.moved_byte_count),
                                         SizeInSentence(move.byte_count)),
                                     TimeLeft(move)});
    const kit::Progress bar = kit::ProgressOfCount(move.moved_byte_count, 0, move.byte_count);
    if (move.step_id == urnet::SidecarStorageMoveStepMoving) {
      head.push_back(
          {.key = "progress", .part = kit::ProgressLines{.progress = bar, .words = moved, .activity = Doing(move)}});
    } else if (move.step_id == urnet::SidecarStorageMoveStepPaused) {
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.progress = bar, .words = FactsLine({Loc("burner_paused"), moved})}});
    } else if (move.step_id == urnet::SidecarStorageMoveStepFailed) {
      head.push_back({.key = "progress", .part = kit::ProgressLines{.progress = bar, .words = moved}});
      head.push_back(MessageItem("stopped", move.error_text.empty() ? Loc("storage_move_stopped")
                                                                    : winrt::to_hstring(move.error_text)));
    } else if (move.step_id == urnet::SidecarStorageMoveStepDone) {
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.progress = kit::ProgressOfCount(1, 0, 1),
                                                 .words = MovedWords(move)}});
    } else {
      head.push_back({.key = "plan", .part = PlanFacts(move)});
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
      page().SetFoot({{.label = Loc("templates_resume"),
                       .run = [this, key = move->key] { Act([key](const Controller& c) { c.resume(key); }); },
                       .busy = waiting}});
    } else {
      page().SetFoot({});
    }
  }

  std::optional<Snapshot> shown_;
  // the place chosen, and the move and place it was chosen over
  std::string placeKey_;
  std::string placeOf_;
  // the answer chosen to the clash of that version
  std::string choice_;
  int64_t choiceOf_ = 0;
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
}

}  // namespace

void AddStorageMove(Areas& areas) {
  areas.AddScreen("ST7", MakesScreen<StorageMoveScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
