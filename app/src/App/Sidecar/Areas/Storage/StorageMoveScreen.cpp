// ST7 to ST16: what moves and where to, a clash at a time, how it goes, and what
// came of it. Every step is this one page; the controller says which it is at. A Team's
// storage is with URnetwork, and a Pro's may be: whoever has it on their own devices moves
// it here (plan/PORTING-MOVE.md).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Compute/PlanSheet.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Storage/Storage.h"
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

// Another device does the moving. This page only says how it goes there.
bool IsElsewhere(const Move& move) { return !move.done_by_name.empty(); }

// The device that does the moving hasn't been heard from.
bool IsAway(const Move& move) {
  return move.waits || move.waits_for_id == urnet::SidecarStorageMoveWaitsForDevice ||
         move.step_id == urnet::SidecarStorageMoveStepLost;
}

// To our servers for a plan, and no other kind of move.
bool IsForPlan(const Move& move) { return move.reason_id == "upgrade"; }

// A sentence with its mark: what it waits for, or that a step is behind it.
kit::Item MarkedItem(const std::string& key, kit::Dot dot, const hstring& words, const hstring& under = {}) {
  return {.key = key,
          .part = kit::Group{{{.key = key,
                               .title = words,
                               .whole = true,
                               .supporting = under,
                               .end = kit::End::Status(dot, {})}}}};
}

// A sentence on a card of its own.
kit::Item CardItem(const std::string& key, const hstring& words) {
  return {.key = key, .part = kit::Group{{{.key = key, .title = words, .whole = true}}}};
}

// ---- the offer: what goes to URnetwork, before anything is paid ----

// The plan it is offered for, and after the offer the one that the network has.
bool IsForPro(const Move& move) { return move.plan_id == urnet::SidecarStorageMovePlanPro; }

bool IsOffer(const Move& move) { return move.step_id == urnet::SidecarStorageMoveStepOffer; }
// The person's second device: what is on it goes nowhere before their yes on it.
bool IsAsk(const Move& move) { return move.step_id == urnet::SidecarStorageMoveStepAsk; }

hstring TitleOf(const Move& move) {
  if (IsAsk(move)) return Loc("storage_move_ask_title");
  if (!IsOffer(move)) return Loc("storage_move_title");
  return IsForPro(move) ? Loc("storage_move_offer_title_pro") : Loc("storage_move_offer_title");
}
// What the button of an offer or of `ask` says, and the sentence that names it.
hstring OfferAct(const Move& move) {
  if (IsAsk(move)) return Loc("storage_move_ask_action");
  return IsForPro(move) ? Loc("storage_move_title") : Loc("storage_move_offer_action");
}

hstring BlockedText(const Move& move) {
  const std::string& id = move.blocked_id;
  const std::wstring device = InSentence(move.blocked_name);
  if (id == urnet::SidecarStorageMoveBlockedDevice) {
    return IsForPro(move) ? Say("storage_move_blocked_device_pro", device, InSentence(Loc("storage_move_to_urnetwork")))
                          : Say("storage_move_blocked_device", device);
  }
  if (id == urnet::SidecarStorageMoveBlockedOwner) return Loc("storage_move_blocked_owner");
  if (id == urnet::SidecarStorageMoveBlockedUpdate) return Say("storage_move_blocked_update", device);
  if (id == urnet::SidecarStorageMoveBlockedLetIn) return Say("storage_move_blocked_let_in", device);
  if (id == urnet::SidecarStorageMoveBlockedRepoAdmin) return Say("storage_move_blocked_repo_admin", device);
  if (id == urnet::SidecarStorageMoveBlockedRoom) {
    return 0 < move.need_byte_count ? Say("storage_move_blocked_room", SizeInSentence(move.need_byte_count))
                                    : Loc("storage_move_wait_room");
  }
  if (id == urnet::SidecarStorageMoveBlockedBusy) return Loc("storage_move_blocked_busy");
  if (id == urnet::SidecarStorageMoveBlockedConnection) return Loc("storage_move_wait_connection");
  if (id == urnet::SidecarStorageMoveBlockedServer) return Loc("storage_move_wait_server");
  return Loc("storage_move_blocked_refused");
}

// Where the storage is now, when only that device can move it. "" for nothing to say.
hstring ThereText(const Move& move) {
  const std::wstring device = InSentence(move.blocked_name);
  if (!IsForPro(move)) return Say("storage_move_offer_there", device);
  if (move.included_byte_count <= 0) return {};
  return Say("storage_move_offer_there_pro", SizeInSentence(move.included_byte_count), device);
}

// Where the app has the storage itself, it goes on only while the app is open.
hstring KeepText(const Move& move) {
  return move.keep_open ? Loc("storage_move_offer_keep_open") : Loc("storage_move_offer_keep_on");
}

// All that the yes says yes to, in this order. The devices stand in it whole: it is the
// yes that gives them full access.
std::vector<kit::Item> OfferItems(const Move& move) {
  std::vector<kit::Item> items;
  const auto add = [&items](const hstring& words) {
    items.push_back({.key = "offer-" + std::to_string(items.size()), .part = kit::Words{words}});
  };
  const bool pro = IsForPro(move);
  const std::wstring size = SizeInSentence(move.byte_count);
  const std::wstring included = SizeInSentence(move.included_byte_count);
  if (!pro) {
    add(Say("storage_move_offer_here", size));
  } else if (0 < move.included_byte_count) {
    add(Say("storage_move_offer_here_pro", included, size));
  }
  add(Loc("storage_move_offer_settings"));
  if (const hstring length = LengthText(move); length.empty()) {
    add(Loc(pro ? "storage_move_offer_files_pro" : "storage_move_offer_files"));
  } else {
    add(Say(pro ? "storage_move_offer_files_time_pro" : "storage_move_offer_files_time", InSentence(length)));
  }
  add(KeepText(move));
  if (!pro && 0 < move.included_byte_count) add(Say("storage_move_offer_included", included));
  if (0 < move.month_nano_usd) {
    add(Say("storage_move_offer_cost", InSentence(kit::MoneyText(move.month_nano_usd, kit::MoneyForm::Price))));
  }
  add(Loc("storage_move_offer_plan_end"));
  const std::vector<Device> devices = ValuesOf(move.devices);
  for (const Device& device : devices) {
    if (device.this_device || device.state_id != urnet::SidecarStorageMoveDeviceWaiting) continue;
    add(Say("storage_move_offer_follows", InSentence(device.name)));
  }
  for (const Device& device : devices) {
    if (!device.lets_in) continue;
    add(Say("storage_move_offer_let_in", InSentence(device.name)));
    if (0 < device.paired_at_millis) {
      const std::wstring day = InSentence(DayText(device.paired_at_millis));
      items.push_back({.key = "paired-" + device.key, .part = kit::Note{Say("storage_move_offer_paired", day)}});
    }
  }
  if (move.needs_second) add(Loc("storage_move_offer_second"));
  add(Loc("storage_move_offer_no_way_back"));
  add(Say(pro ? "storage_move_offer_nothing_yet" : "storage_move_offer_no_charge", InSentence(OfferAct(move))));
  return items;
}

// ---- while it goes ----

// It asks the person about a device that was removed here: a card has the question.
bool AsksRemoved(const Move& move) {
  return Runs(move) && !IsElsewhere(move) && move.waits_for_id == urnet::SidecarStorageMoveWaitsForRemovedDevice;
}

// What a running move waits for, "" where it doesn't.
hstring WaitText(const Move& move) {
  const std::wstring device = InSentence(move.done_by_name);
  if (IsAway(move)) {
    return move.done_by_phone ? Say("storage_move_open_there", device) : Say("storage_moving_waits", device);
  }
  if (!Runs(move)) return {};
  const std::string& id = move.waits_for_id;
  // Wi-Fi is a phone's to wait for, and a computer whose connection costs says it is offline
  if (id == urnet::SidecarStorageMoveWaitsForConnection || id == urnet::SidecarStorageMoveWaitsForUnmetered) {
    return Loc("storage_move_wait_connection");
  }
  if (id == urnet::SidecarStorageMoveWaitsForRoom) {
    return IsElsewhere(move) ? Say("storage_move_wait_room_there", device) : Loc("storage_move_wait_room");
  }
  if (id == urnet::SidecarStorageMoveWaitsForServer) return Loc("storage_move_wait_server");
  if (id == urnet::SidecarStorageMoveWaitsForCredit) {
    return Say("storage_move_wait_credit", InSentence(NeedText(move.need_nano_usd)));
  }
  if (id == urnet::SidecarStorageMoveWaitsForPayment) return Loc("storage_move_wait_payment");
  if (id == urnet::SidecarStorageMoveWaitsForApproval) return Loc("storage_move_wait_approval");
  if (id == urnet::SidecarStorageMoveWaitsForSession) {
    const std::wstring name = InSentence(move.waits_for_name);
    return move.waits_for_count <= 1 ? Say("storage_move_wait_session", name)
                                     : Say("storage_move_wait_session_more", name, move.waits_for_count - 1);
  }
  if (id.empty() && move.phase_id == urnet::SidecarStorageMovePhaseWait) return Loc("storage_move_wait_first");
  return {};
}

hstring HeardText(int64_t heardAtMillis) {
  if (heardAtMillis <= 0) return {};
  return Say("storage_move_heard", InSentence(DateTimeText(heardAtMillis)));
}

hstring FailedText(const Move& move) {
  if (move.error_id == "STORAGE_NO_ROOM") return Loc("storage_move_no_room");
  if (move.error_id == "STORAGE_REFUSED") return Loc("storage_move_blocked_refused");
  // the core's own words are English
  if (IsForPlan(move) && IsElsewhere(move)) return Say("storage_move_stopped_there", InSentence(move.done_by_name));
  if (IsForPlan(move) || move.error_text.empty()) return Loc("storage_move_stopped");
  return winrt::to_hstring(move.error_text);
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

// What the person is to know at this step, each in its own words.
std::vector<hstring> NotesOf(const Move& move) {
  std::vector<hstring> notes;
  // these say all of it themselves
  if (IsOffer(move) || IsAsk(move) || move.step_id == urnet::SidecarStorageMoveStepUnpaid) return notes;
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
  if (IsElsewhere(move)) {
    const std::wstring by = InSentence(move.done_by_name);
    const bool stopped = move.step_id == urnet::SidecarStorageMoveStepFailed;
    // while it moves, the line of what it waits for says that the device is away
    const bool said = IsAway(move) && (Runs(move) || move.step_id == urnet::SidecarStorageMoveStepLost);
    if (!said && move.step_id != urnet::SidecarStorageMoveStepDone) {
      if (move.step_id == urnet::SidecarStorageMoveStepPaused && IsForPlan(move)) {
        notes.push_back(Say("storage_move_open_there", by));
      } else if (IsAway(move)) {
        notes.push_back(WaitText(move));
      } else if (!stopped || !IsForPlan(move)) {
        notes.push_back(move.done_by_phone ? Say("storage_move_done_by_phone", by) : Say("storage_move_done_by", by));
      }
      if (const hstring heard = HeardText(move.heard_at_millis); !heard.empty()) notes.push_back(heard);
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
  if (move.step_id == urnet::SidecarStorageMoveStepDone && 0 < move.kept_byte_count) {
    notes.push_back(Say("storage_move_kept", SizeInSentence(move.kept_byte_count)));
  }
  return notes;
}

hstring Doing(const Move& move) {
  if (move.phase_id == urnet::SidecarStorageMovePhaseTogether) return Loc("storage_move_together");
  if (move.phase_id == urnet::SidecarStorageMovePhaseSwitch || move.now_repo_name.empty()) return {};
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

hstring RepoName(const Repo& repo) {
  return repo.name.empty() ? RepoKindOrFiles(repo.kind_id) : NameText(repo.name);
}

kit::Row RowOf(const Repo& repo) {
  return {.key = repo.key,
          .title = RepoName(repo),
          .supporting = FactsLine({RepoKind(repo.kind_id), SizeText(repo.byte_count), NameText(repo.text)}),
          .end = kit::End::Value(RepoState(repo.state_id))};
}

class StorageMoveScreen final : public ListScreen<Controller, Snapshot, Repo> {
 public:
  explicit StorageMoveScreen(const ScreenContext& context)
      : ListScreen(context, Loc("storage_move_title"), Loc("storage_unread"), {.row = RowOf}) {
    // an offer's title is a sentence
    page().SetTitleWhole(true);
    Open([forTeam = ForTeam(), forPro = ForPro()](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openStorageMoveViewController(api);
      if (controller && forTeam) controller.lookForTeam();
      if (controller && forPro) controller.lookForPro();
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
    // the head names some of them
    std::vector<hstring> names;
    for (size_t i = 0; i < list().count(); ++i) {
      if (const Repo& repo = list().At(i); repo.whole_arrival) names.push_back(RepoName(repo));
    }
    if (std::exchange(wholeNames_, names) != names) ShowMove();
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

  // Only what this app sends itself needs the computer.
  void KeepAwake() {
    const Move* move = this->move();
    awake_.Set(inFront_ && move && move->keep_open && Runs(*move) && move->waits_for_id.empty());
  }

  void ShowMove() {
    const Move* move = this->move();
    const Clash* clash = this->clash();
    SetTitle(move ? TitleOf(*move) : Loc("storage_move_title"));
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
    if (!move || !IsOffer(*move)) AddMoves(head);
    if (move && clash) {
      head.push_back({.key = "clash", .part = ClashFacts(*clash, *move)});
      AddChoices(head, *clash, *move);
    } else if (move) {
      AddState(head, *move);
      AddNames(head, *move);
      AddWhole(head, *move);
      if (IsAsk(*move)) head.push_back({.key = "keep", .part = kit::Words{KeepText(*move)}});
      AddDevices(head, *move);
      AddPlaces(head, *move);
    }
    if (move) {
      const std::vector<hstring> notes = NotesOf(*move);
      for (size_t i = 0; i < notes.size(); ++i) {
        head.push_back({.key = "note-" + std::to_string(i), .part = kit::Note{notes[i]}});
      }
      AddSupport(head, *move);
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
    if (move.blocked_id.empty()) {
      for (kit::Item& item : OfferItems(move)) head.push_back(std::move(item));
      return;
    }
    if (move.blocked_id == urnet::SidecarStorageMoveBlockedDevice) {
      if (const hstring there = ThereText(move); !there.empty()) {
        head.push_back({.key = "offer-there", .part = kit::Words{there}});
      }
    }
    head.push_back(MessageItem("blocked", BlockedText(move),
                               kit::Action{.label = Loc("retry"),
                                           .run = [this] { Act([](const Controller& c) { c.refresh(); }); },
                                           .busy = !Idle()}));
  }

  // A device that was removed here and still stands in the network's list. Both answers look
  // alike: neither is the one to take.
  void AddRemoved(std::vector<kit::Item>& head, const Move& move) {
    const std::wstring device = InSentence(move.waits_for_name);
    const auto answer = [this, key = move.key](const char* words, bool remove) {
      return kit::Action{.label = Loc(words),
                         .run =
                             [this, key, remove] {
                               Act([key, remove](const Controller& c) { c.answerRemovedDevice(key, remove); });
                             },
                         .danger = remove,
                         .busy = !Idle()};
    };
    head.push_back({.key = "removed",
                    .part = kit::Group{{{.key = "removed",
                                         .title = Say("storage_move_removed_title", device),
                                         .whole = true,
                                         .supporting = Say("storage_move_removed_body", device),
                                         .end = kit::End::Status(kit::Dot::Waiting, {})}}}});
    head.push_back({.key = "removed-acts",
                    .part = kit::Actions{.actions = {answer("storage_move_removed_remove", true),
                                                     answer("storage_move_removed_keep", false)},
                                         .equal = true}});
  }

  // What this device alone has to say before and after it changes over. At `ask` the person
  // loses it with the yes.
  void AddNames(std::vector<kit::Item>& head, const Move& move) {
    const std::string& phase = move.phase_id;
    const bool before = IsAsk(move) || (move.step_id == urnet::SidecarStorageMoveStepMoving &&
                                        (phase.empty() || phase == urnet::SidecarStorageMovePhaseWait ||
                                         phase == urnet::SidecarStorageMovePhaseFiles));
    if (before && !ValuesOf(move.trash_names).empty()) {
      head.push_back(CardItem("trash", Say("storage_move_trash", std::wstring(bot::NamesText(move.trash_names)))));
    }
    if ((before || move.step_id == urnet::SidecarStorageMoveStepDone) && !ValuesOf(move.reconnect_names).empty()) {
      head.push_back(
          CardItem("reconnect", Say("storage_move_reconnect", std::wstring(bot::NamesText(move.reconnect_names)))));
    }
    if ((before || move.step_id == urnet::SidecarStorageMoveStepDone) && !ValuesOf(move.depositing_names).empty()) {
      head.push_back(CardItem("depositing", Say("storage_move_depositing",
                                                std::wstring(bot::NamesText(move.depositing_names)))));
    }
    if (IsAsk(move) && !ValuesOf(move.reader_names).empty()) {
      head.push_back(
          CardItem("readers", Say("storage_move_readers", std::wstring(bot::NamesText(move.reader_names)))));
    }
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

  // Before the yes, what can't be changed until all of it has arrived.
  void AddWhole(std::vector<kit::Item>& head, const Move& move) {
    if (wholeNames_.empty() || (!move.can_start && !IsAsk(move))) return;
    head.push_back({.key = "whole",
                    .part = kit::Words{Say("storage_move_whole_arrival", InSentence(bot::ListedText(wholeNames_)))}});
  }

  // Each device that brings a storage in, once there is more than the one that moves.
  void AddDevices(std::vector<kit::Item>& head, const Move& move) {
    const std::vector<Device> devices = ValuesOf(move.devices);
    if (IsOffer(move) || IsAsk(move) || devices.size() < 2) return;
    std::vector<kit::Row> rows;
    for (const Device& device : devices) rows.push_back(DeviceRowOf(device));
    head.push_back({.key = "devices-title", .part = kit::SectionTitle{Loc("storage_move_devices_title")}});
    head.push_back({.key = "devices", .part = kit::Group{std::move(rows)}});
  }

  // Where only a person at URnetwork can help. Support's page has the text in its field, and
  // nothing goes out before it is sent there.
  void AddSupport(std::vector<kit::Item>& head, const Move& move) {
    if (move.support_id.empty()) return;
    head.push_back({.key = "support",
                    .part = kit::Actions{{{.label = Loc("storage_move_support"),
                                           .run =
                                               [this, text = SupportText(move)] {
                                                 support::ProposedDraft() = text;
                                                 context().follow(Section::Support, {});
                                               },
                                           .plain = true}}}});
  }

  // What it waits for, with what the person can do about it.
  void AddWait(std::vector<kit::Item>& head, const Move& move) {
    if (AsksRemoved(move)) {
      AddRemoved(head, move);
      return;
    }
    const hstring words = WaitText(move);
    if (words.empty()) return;
    head.push_back(MarkedItem("wait", kit::Dot::Waiting, words, IsAway(move) ? HeardText(move.heard_at_millis) : hstring{}));
    // one folder's changes wait with it, until what the line above names
    if (!move.closed_name.empty() && !move.waits_for_id.empty()) {
      head.push_back({.key = "closed", .part = kit::Note{Say("storage_move_closed", InSentence(move.closed_name))}});
    }
    if (!IsAway(move) && move.waits_for_id == urnet::SidecarStorageMoveWaitsForCredit) {
      head.push_back({.key = "credit",
                      .part = kit::Actions{{{.label = Loc("compute_add_credit"),
                                             .run = [this] { context().open({"T7", ""}); }}}}});
    }
    if (!IsAway(move) && move.waits_for_id == urnet::SidecarStorageMoveWaitsForPayment) {
      head.push_back({.key = "payment",
                      .part = kit::Actions{{{.label = Loc("storage_move_unpaid_action"),
                                             .run = [this, plan = move.plan_id] { GoToPayment(plan); }}}}});
    }
    if (!IsElsewhere(move) && move.waits_for_id == urnet::SidecarStorageMoveWaitsForSession) {
      head.push_back({.key = "pause-session",
                      .part = kit::Actions{{{.label = Loc("storage_move_pause_session"),
                                             .run =
                                                 [this, key = move.key] {
                                                   Act([key](const Controller& c) { c.pauseSession(key); });
                                                 },
                                             .busy = !Idle(),
                                             .plain = true}}}});
    }
    if (move.step_id != urnet::SidecarStorageMoveStepLost) return;
    AddLeft(head, move);
    AddTurnOn(head, move);
    if (!move.blocked_id.empty()) {
      head.push_back({.key = "lost-blocked", .part = kit::Note{BlockedText(move)}});
      return;
    }
    head.push_back({.key = "lost",
                    .part = kit::Actions{{{.label = Loc("storage_move_lost_go_on"),
                                           .run =
                                               [this, again = !ValuesOf(move.turn_on).empty(),
                                                version = move.plan_version] {
                                                 // they said yes already, and it gives nothing up yet
                                                 if (again) {
                                                   GoOnWithout(version);
                                                 } else {
                                                   AskLost();
                                                 }
                                               },
                                           .busy = !Idle(),
                                           .plain = true}}}});
  }

  void GoOnWithout(int64_t version) {
    Act([version](const Controller& c) { c.goOnWithout(version); });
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
    // the first yes was given, and the page names what can't be kept
    const bool again = !ValuesOf(move->left).empty();
    SheetParts parts{.title = again ? Loc("storage_move_left_ask") : Say("storage_move_lost_title", device)};
    if (again) {
      AddLeft(parts.items, *move);
      parts.items.push_back({.key = "body", .part = kit::Words{Say("storage_move_left_body", device)}});
    } else {
      parts.items.push_back({.key = "body", .part = kit::Words{Say("storage_move_lost_body", device, when)}});
      AddSaid(parts.items, "gone", Say("storage_move_lost_gone", device), kit::Tone::Danger);
      if (move->lost_changes) {
        parts.items.push_back({.key = "changes", .part = kit::Words{Say("storage_move_lost_changes", when)}});
      }
    }
    parts.action = {.label = Loc("storage_move_lost_go_on"),
                    .run =
                        [this, version = move->plan_version] {
                          // the page shows how it goes, and why it didn't
                          asksLost_ = false;
                          lost_.Close();
                          GoOnWithout(version);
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
    if (IsOffer(move)) {
      AddOffer(head, move);
      return;
    }
    if (IsAsk(move)) {
      if (0 < move.byte_count) {
        const hstring words = Say("storage_move_ask_body", SizeInSentence(move.byte_count));
        head.push_back({.key = "ask", .part = kit::Words{words}});
      }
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
      const bool waits = AsksRemoved(move) || !WaitText(move).empty();
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{.words = waits ? Loc("storage_move_account") : hstring{},
                                                 .activity = waits ? hstring{} : Loc("storage_move_account")}});
      AddWait(head, move);
      return;
    }
    if (isAt(urnet::SidecarStorageMoveStepMoving) || isAt(urnet::SidecarStorageMoveStepLost)) {
      const bool waits = AsksRemoved(move) || !WaitText(move).empty();
      head.push_back({.key = "progress",
                      .part = kit::ProgressLines{
                          .progress = bar, .words = moved, .activity = waits ? hstring{} : Doing(move)}});
      // too long for the line under the bar
      if (!waits && move.phase_id == urnet::SidecarStorageMovePhaseSwitch) {
        head.push_back(MarkedItem("switch", kit::Dot::Working, Loc("storage_move_switch")));
      }
      AddWait(head, move);
    } else if (move.step_id == urnet::SidecarStorageMoveStepFailed) {
      head.push_back({.key = "progress", .part = kit::ProgressLines{.progress = bar, .words = moved}});
      head.push_back(MessageItem("stopped", FailedText(move)));
      if (IsForPlan(move)) {
        head.push_back({.key = "still-works",
                        .part = kit::Words{IsElsewhere(move)
                                               ? Say("storage_move_still_works_there", InSentence(move.done_by_name))
                                               : Loc("storage_move_still_works")}});
      }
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
    } else if (IsOffer(*move) || IsAsk(*move)) {
      if (!move->can_start) {
        page().SetFoot({});
        return;
      }
      page().SetFoot({{.label = OfferAct(*move),
                       .run =
                           [this, version = move->plan_version] {
                             Act([version](const Controller& c) { c.startMove(version, ""); });
                           },
                       .busy = waiting},
                      {.label = Loc("not_now"), .run = [this] { Leave(); }, .plain = true}});
    } else if (move->step_id == urnet::SidecarStorageMoveStepUnpaid) {
      page().SetFoot({{.label = Loc("storage_move_unpaid_action"),
                       .run = [this, plan = move->plan_id] { GoToPayment(plan); }}});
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

  // Where `plan` is paid: the page where the Team is bought, under this one where it was opened
  // from there, or Account's plans for Pro. A network without a plan goes by what opened the page.
  void GoToPayment(const std::string& plan) {
    if (ForTeam() && canGoBack()) {
      context().back();
    } else if (plan.empty() ? ForPro() : plan == urnet::SidecarStorageMovePlanPro) {
      context().plans->Open(urnet::SidecarComputeSheetPlans, "storage");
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
  // the folders in the list that can't be changed until all of them has arrived
  std::vector<hstring> wholeNames_;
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
    repo.whole_arrival = i == 2 || i == 4;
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
  move.included_byte_count = 10'000'000'000;
  if (change) change(move);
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
        move.month_nano_usd = move.remaining_millis = move.included_byte_count = 0;
        move.keep_open = false;
      }));
  const auto devices = [](Move& move) {
    move.can_start = move.needs_second = true;
    auto rows = SampleDevices(urnet::SidecarStorageMoveDeviceWaiting, urnet::SidecarStorageMoveDeviceWaiting);
    rows.back().lets_in = true;
    rows.back().paired_at_millis = 1'766'000'000'000;
    move.devices = std::move(rows);
  };
  const auto pro = [](Move& move) { move.plan_id = urnet::SidecarStorageMovePlanPro; };
  add("offer-devices", SampleForTeam(offer, devices));
  add("offer-pro", SampleForTeam(offer, [=](Move& move) {
        pro(move);
        move.can_start = true;
      }));
  add("offer-pro-devices", SampleForTeam(offer, [=](Move& move) {
        pro(move);
        devices(move);
        move.remaining_millis = 0;
      }));
  add("blocked-pro", SampleForTeam(offer, [=](Move& move) {
        pro(move);
        move.blocked_id = urnet::SidecarStorageMoveBlockedDevice;
        move.blocked_name = "sam-phone";
      }));
  for (const char* id : {urnet::SidecarStorageMoveBlockedDevice, urnet::SidecarStorageMoveBlockedOwner,
                         urnet::SidecarStorageMoveBlockedUpdate, urnet::SidecarStorageMoveBlockedLetIn,
                         urnet::SidecarStorageMoveBlockedRepoAdmin, urnet::SidecarStorageMoveBlockedRoom,
                         urnet::SidecarStorageMoveBlockedBusy,
                         urnet::SidecarStorageMoveBlockedConnection, urnet::SidecarStorageMoveBlockedServer,
                         urnet::SidecarStorageMoveBlockedRefused}) {
    add(std::string("blocked-") + id, SampleForTeam(offer, [id](Move& move) {
          move.blocked_id = id;
          move.blocked_name = "sam-phone";
          move.need_byte_count = 1'200'000'000;
        }));
  }
  const char* ask = urnet::SidecarStorageMoveStepAsk;
  add("ask", SampleForTeam(ask, [](Move& move) { move.can_start = true; }));
  add("ask-names", SampleForTeam(ask, [](Move& move) {
        move.can_start = true;
        move.keep_open = false;
        move.trash_names = urnet::StringList{"old-notes", "site"};
        move.reconnect_names = urnet::StringList{"checker", "build1"};
        move.depositing_names = urnet::StringList{"checker"};
        move.reader_names = urnet::StringList{"mara-laptop"};
      }));
  add("account", SampleForTeam(urnet::SidecarStorageMoveStepAccount));
  add("unpaid", SampleForTeam(urnet::SidecarStorageMoveStepUnpaid));
  add("unpaid-pro", SampleForTeam(urnet::SidecarStorageMoveStepUnpaid, pro));
  // no window of this computer could ask for its password, so the yes did nothing
  Snapshot locked = SampleForTeam(ask, [](Move& move) { move.can_start = true; });
  locked.notice_id = urnet::SidecarStorageNoticeNoUnlock;
  add("no-unlock", std::move(locked));
  add("moving", SampleForTeam(moving, [](Move& move) {
        move.can_pause = true;
        move.now_repo_name = "limiter-fix";
      }));
  for (const char* id : {urnet::SidecarStorageMoveWaitsForConnection, urnet::SidecarStorageMoveWaitsForRoom,
                         urnet::SidecarStorageMoveWaitsForServer, urnet::SidecarStorageMoveWaitsForCredit,
                         urnet::SidecarStorageMoveWaitsForPayment, urnet::SidecarStorageMoveWaitsForApproval,
                         urnet::SidecarStorageMoveWaitsForSession, urnet::SidecarStorageMoveWaitsForRemovedDevice}) {
    add(std::string("waits-") + id, SampleForTeam(moving, [id](Move& move) {
          move.can_pause = true;
          move.waits_for_id = id;
          move.need_nano_usd = 1'234'000'000;
          const bool session = move.waits_for_id == urnet::SidecarStorageMoveWaitsForSession;
          move.waits_for_name = session ? "Fix the limiter" : "nas";
          move.waits_for_count = 3;
          if (move.waits_for_id == urnet::SidecarStorageMoveWaitsForServer) move.closed_name = "limiter-fix";
        }));
  }
  for (const char* id : {urnet::SidecarStorageMovePhaseWait, urnet::SidecarStorageMovePhaseFiles,
                         urnet::SidecarStorageMovePhaseSwitch, urnet::SidecarStorageMovePhaseTogether}) {
    add(std::string("phase-") + id, SampleForTeam(moving, [id](Move& move) {
          move.phase_id = id;
          move.now_repo_name = "limiter-fix";
          move.trash_names = urnet::StringList{"old-notes", "site"};
          move.reconnect_names = urnet::StringList{"checker", "build1"};
          move.devices = SampleDevices(urnet::SidecarStorageMoveDeviceMoving, urnet::SidecarStorageMoveDeviceMoved);
        }));
  }
  add("devices", SampleForTeam(moving, [](Move& move) {
        move.can_pause = true;
        move.now_repo_name = "limiter-fix";
        move.devices = SampleDevices(urnet::SidecarStorageMoveDeviceMoving, urnet::SidecarStorageMoveDeviceWaiting);
      }));
  add("failed", SampleForTeam(urnet::SidecarStorageMoveStepFailed, [](Move& move) {
        move.can_resume = true;
        move.error_id = "STORAGE_REFUSED";
        move.support_id = "refused";
      }));
  add("failed-there", SampleForTeam(urnet::SidecarStorageMoveStepFailed, [](Move& move) {
        move.keep_open = false;
        move.not_here = true;
        move.done_by_name = "nas";
        move.support_id = "failed";
        move.heard_at_millis = 1'766'000'000'000;
      }));
  add("done", SampleForTeam(urnet::SidecarStorageMoveStepDone));
  add("done-kept", SampleForTeam(urnet::SidecarStorageMoveStepDone, [](Move& move) {
        move.kept_byte_count = 3'200'000;
        move.kept_count = 2;
        move.reconnect_names = urnet::StringList{"checker"};
        move.devices = SampleDevices(urnet::SidecarStorageMoveDeviceMoved, urnet::SidecarStorageMoveDeviceMoved);
      }));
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
  const auto left = [lost](Move& move) {
    lost(move);
    Left photos;
    photos.key = "4d5b2c1e-7a90-4a3e-9a55-0d9f1c2b3a40";
    photos.name = "photos";
    Left keyless;
    keyless.key = "a1f0c3d2-1b2c-4d3e-8f90-112233445566";
    keyless.keyless = true;
    move.left = urnet::SidecarStorageMoveLeftRowList{photos, keyless};
  };
  add("lost-left", SampleForTeam(urnet::SidecarStorageMoveStepLost, left));
  add("lost-left-ask", SampleForTeam(urnet::SidecarStorageMoveStepLost, left), true);
  add("lost-turn-on", SampleForTeam(urnet::SidecarStorageMoveStepLost, [lost](Move& move) {
        lost(move);
        urnet::SidecarStorageMoveTurnOnRow nas;
        nas.key = "0195b1c2-7a90-4a3e-9a55-0d9f1c2b3a40";
        nas.name = "nas";
        nas.heard_at_millis = 1'765'900'000'000;
        // nothing is known of the other but its id
        urnet::SidecarStorageMoveTurnOnRow other;
        other.key = "0197d4e6-1b2c-4d3e-8f90-112233445566";
        other.phone = true;
        move.turn_on = urnet::SidecarStorageMoveTurnOnRowList{nas, other};
      }));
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
