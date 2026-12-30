// Other devices: those that wait to be let in, the person's others, and taking one away.
// Whether the person still has it, what removing it undoes, whole, and only then the
// button that does it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/InboxKeys.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/ConnectionReplaces.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Areas/Settings/HiddenTexts.h"
#include "Sidecar/Areas/Settings/RemovedDeletions.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Core/RemovalWords.h"
#include "Sidecar/Shell/TimeItem.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarOtherDevicesViewController;
using Snapshot = urnet::SidecarOtherDevicesSnapshot;
using Device = urnet::SidecarOtherDeviceRow;
using Revocation = urnet::SidecarDeviceRevocation;
using Line = urnet::SidecarRevokeRow;
using WaitingController = urnet::SidecarWaitingDevicesViewController;
using Waiting = urnet::SidecarWaitingDevicesSnapshot;
using kit::hstring;

hstring DeviceName(const std::string& name) {
  return name.empty() ? Loc("remote_harnesses_unnamed") : NameText(name);
}

hstring StateWords(const std::string& state) {
  if (state == urnet::SidecarDevicePending) return Loc("other_device_pending");
  if (state == urnet::SidecarDeviceParked) return Loc("other_device_park");
  if (state == urnet::SidecarDeviceRevoked) return Loc("other_device_revoked");
  if (state == urnet::SidecarDeviceLive) return Loc("other_device_live");
  return Loc("other_device_inactive");
}

hstring OutcomeWords(const std::string& outcome, const std::string& device) {
  if (outcome.empty()) return {};
  const std::wstring name = InSentence(DeviceName(device));
  if (outcome == urnet::SidecarRevokeOutcomeDone) return Say("other_device_done", name);
  if (outcome == urnet::SidecarRevokeOutcomeCosign) return Say("other_device_cosign", name);
  if (outcome == urnet::SidecarRevokeOutcomeSending) return Say("other_device_sending", name);
  return Loc("other_device_unknown");
}

hstring EffectWords(const std::string& effect) {
  if (effect == urnet::SidecarRevokeEffectVoid) return Loc("other_device_void");
  if (effect == urnet::SidecarRevokeEffectPark) return Loc("other_device_park");
  if (effect == urnet::SidecarRevokeEffectReseal) return Loc("other_device_reseal");
  if (effect == urnet::SidecarRevokeEffectKey) return Loc("other_device_keys_removed");
  if (effect == urnet::SidecarRevokeEffectLose) return Loc("other_device_lose");
  return Loc("other_device_stands");
}

int64_t CountOf(const Revocation& revocation, const std::string& effect) {
  if (effect == urnet::SidecarRevokeEffectVoid) return revocation.void_count;
  if (effect == urnet::SidecarRevokeEffectPark) return revocation.park_count;
  if (effect == urnet::SidecarRevokeEffectReseal) return revocation.reseal_count;
  if (effect == urnet::SidecarRevokeEffectKey) return revocation.key_count;
  if (effect == urnet::SidecarRevokeEffectLose) return revocation.lose_count;
  return revocation.stands_count;
}

// A kind this build has no words for shows its own name.
hstring KindWords(const std::string& kind) {
  if (kind == "device") return Loc("device");
  if (kind == "key") return Loc("other_device_key");
  if (kind == "recovery_binding") return Loc("other_device_kind_recovery");
  if (kind == "evs_share") return Loc("other_device_kind_share");
  if (kind == "delegation") return Loc("other_device_kind_delegation");
  return winrt::to_hstring(kind);
}

hstring RefusalWords(const Revocation& revocation) {
  if (revocation.refusal_id == urnet::SidecarCodeRevokeMoving) return Say("other_device_moving", InSentence(DeviceName(revocation.device_name)));
  if (revocation.refusal_id == urnet::SidecarCodeRevokeParksSelf) {
    return revocation.another_can_revoke ? Loc("other_device_parks_self_another") : Loc("other_device_parks_self");
  }
  if (revocation.refusal_id == urnet::SidecarCodeRevokeStale ||
      revocation.refusal_id == urnet::SidecarCodeRevokeLosesFiles) {
    return Loc("other_device_stale_plan");
  }
  if (revocation.refusal_id == urnet::SidecarCodeUnavailable) return Loc("other_device_unreachable");
  return revocation.refusal_text.empty() ? Loc("other_device_refused") : winrt::to_hstring(revocation.refusal_text);
}

hstring ReasonWords(const std::string& reason) {
  return reason == urnet::SidecarRevokeCompromise ? Loc("other_device_gone") : Loc("other_device_removal_ordinary");
}

// The day it was added: when it was last used nobody knows.
hstring AddedText(int64_t atMillis) {
  return atMillis == 0 ? hstring{} : Say("approval_device_added", InSentence(DayText(atMillis)));
}

// What came of the notes and settings that the person kept.
hstring KeptWords(const std::string& kept) {
  if (kept == urnet::SidecarRevokeKeptAll) return Loc("other_device_keep_done");
  if (kept == urnet::SidecarRevokeKeptSaving) return Loc("other_device_keep_saving");
  if (kept == urnet::SidecarRevokeKeptNot) return Loc("other_device_keep_not_now");
  return {};
}

// Why the last press led to no request.
hstring WaitingErrorWords(const std::string& error) {
  if (error == urnet::SidecarWaitingDeviceApproved) return Loc("team_wait_admitted");
  if (error == urnet::SidecarWaitingDeviceGone) return Loc("team_wait_gone");
  if (error == urnet::SidecarWaitingDeviceOther) return Loc("team_wait_other");
  if (error == urnet::SidecarWaitingDeviceUnproven) return Loc("waiting_device_not_provable");
  if (error == urnet::SidecarWaitingDeviceOffline) return Loc("load_failed");
  return Loc("something_went_wrong");
}

std::string WaitingKey(const std::string& device) { return "waiting:" + device; }

class OtherDevicesScreen final : public ListScreen<Controller, Snapshot, Device> {
 public:
  explicit OtherDevicesScreen(const ScreenContext& context)
      : ListScreen(context, Loc("other_device_title"), Loc("manage_devices_load_failed"),
                   {.row = [this](const Device& device) { return RowOf(device); }}),
        plan_(Loc("other_device_title"), Loc("other_device_plan_failed"),
              {.row = [this](const Line& line) { return LineOf(line); },
               .group = [](const Line& line) { return line.effect_id; },
               .title = [this](const Line& line) { return EffectTitle(line.effect_id); }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadMorePlan(); }); },
               .loadNewer = [this] { Act([](const Controller& c) { c.loadPlanBefore(); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openOtherDevicesViewController(api);
    });
    // from an alarm whose answer takes files with it
    if (const std::vector<std::string> ids = bot::IdsOf(route().argument); ids.size() == 2) {
      Act([alarm = ids[0], device = ids[1]](const Controller& c) { c.chooseAlarm(alarm, device); });
    }
    waitingHolder_ = &Hold<WaitingController, Waiting>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openWaitingDevicesViewController(api);
        },
        [this](const Waiting* waiting) { ShowWaiting(waiting); });
    deletionsHolder_ = &Hold<RemovedDeletions, RemovedDeletionsSnapshot>(
        OpenRemovedDeletions, [this](const RemovedDeletionsSnapshot* deletions) { ShowDeletions(deletions); });
    hiddenHolder_ = &Hold<HiddenTexts, HiddenTextsSnapshot>(
        OpenHiddenTexts, [this](const HiddenTextsSnapshot* hidden) { ShowHidden(hidden); });
  }

  // What a removed device erased of the conversations, which has a page of its own too.
  void ShowHidden(const HiddenTextsSnapshot* hidden) {
    hidden_ = hidden ? std::optional(*hidden) : std::nullopt;
    list().ShowHead(Head());
  }

  // What a removed device had deleted, which has a page of its own.
  void ShowDeletions(const RemovedDeletionsSnapshot* deletions) {
    deletions_ = deletions ? std::optional(*deletions) : std::nullopt;
    list().ShowHead(Head());
  }

  // The devices that wait, which have a controller of their own.
  void ShowWaiting(const Waiting* waiting) {
    waiting_ = waiting ? std::optional(*waiting) : std::nullopt;
    const std::string approval = waiting_ ? waiting_->approval_id : std::string();
    if (approval != approval_) {
      approval_ = approval;
      if (!approval.empty()) {
        // told before the page goes, so that coming back doesn't open it again
        ActOnWaiting([](const WaitingController& c) { c.shown(); });
        context().open({account::kDeviceApproval, approval + "/" + waiting_->approval_key});
      }
    }
    list().ShowHead(Head());
  }

  bool FocusRow(const Route& closed) override {
    const size_t slash = closed.argument.find('/');
    if (closed.screen != account::kDeviceApproval || slash == std::string::npos) return ListScreen::FocusRow(closed);
    return list().view().Focus(WaitingKey(closed.argument.substr(slash + 1)));
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    read_ = snapshot ? snapshot->read : std::nullopt;
    thisLetIn_ = snapshot ? snapshot->this_let_in : std::nullopt;
    outcome_ = snapshot ? OutcomeWords(snapshot->outcome_id, snapshot->outcome_name) : hstring{};
    stillSignedIn_ = snapshot && snapshot->outcome_still_signed_in;
    kept_ = snapshot ? KeptWords(snapshot->outcome_kept_id) : hstring{};
    setAgain_ = snapshot ? ValuesOf(snapshot->outcome_set_again) : std::vector<std::string>{};
    replacesRead_ = snapshot ? snapshot->replaces_read : std::nullopt;
    replaces_ = snapshot ? ValuesOf(snapshot->replaces) : std::vector<Replace>{};
    ShowList(snapshot, Head());

    if (!snapshot || !snapshot->revocation) {
      open_.reset();
      CloseInner();
      return;
    }
    const Revocation& revocation = *snapshot->revocation;
    open_ = revocation;
    open_->rows.reset();
    const std::string& step = revocation.step_id;
    if (step == urnet::SidecarRevokeStepPlan || step == urnet::SidecarRevokeStepRevoking) {
      ShowPlan(revocation);
    } else {
      ShowReason();
    }
  }

 private:
  std::vector<kit::Item> Head() {
    std::vector<kit::Item> head;
    if (!outcome_.empty()) {
      head.push_back(
          MessageItem("outcome", outcome_, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                         Act([](const Controller& c) { c.dismissOutcome(); });
                                                       }}));
    }
    // its app goes on, which this device can't end
    if (stillSignedIn_) head.push_back({.key = "signed-in", .part = kit::Note{Loc("other_device_still_signed_in")}});
    if (!kept_.empty()) head.push_back({.key = "kept", .part = kit::Note{kept_}});
    if (!setAgain_.empty()) {
      // each is set on its own page
      std::vector<hstring> names;
      for (const std::string& setting : setAgain_) names.push_back(SettingName(setting));
      head.push_back({.key = "set-again", .part = kit::Note{Loc("other_device_set_again")}});
      head.push_back({.key = "set-again-names", .part = kit::Words{bot::RowLines(names)}});
    }
    AddReplacesRow(head, replacesRead_, replaces_, PartReadItem("replaces-read", replacesRead_, ReplacesWords()),
                   [this] { context().open({"connected_services", ""}); });
    AddRemovedDeletionsRow(head, deletions_, [this] { context().open({kRemovedDeletions, ""}); },
                           [this] {
                             if (deletionsHolder_) deletionsHolder_->Act([](const RemovedDeletions& c) { c.refresh(); });
                           });
    AddHiddenTextsRow(head, hidden_, [this] { context().open({kHiddenTexts, ""}); },
                      [this] {
                        if (hiddenHolder_) hiddenHolder_->Act([](const HiddenTexts& c) { c.refresh(); });
                      });
    AddWaiting(head);
    if (const hstring thisOne = account::LetInWords(thisLetIn_); !thisOne.empty()) {
      head.push_back({.key = "this-device",
                      .part = kit::Group{{{.key = "this-device",
                                           .title = Loc("manage_devices_this_device"),
                                           .supporting = thisOne}}}});
    }
    head.push_back(PartReadItem("read", read_,
                                {.empty = std::wstring(Loc("other_devices_none")),
                                 .failed = std::wstring(Loc("manage_devices_load_failed"))}));
    return head;
  }

  void AddWaiting(std::vector<kit::Item>& head) {
    if (!waiting_) return;
    const std::vector<urnet::SidecarWaitingDeviceRow>& rows = ValuesOf(waiting_->rows);
    if (rows.empty() && waiting_->error_id.empty()) return;
    head.push_back({.key = "waiting-title", .part = kit::SectionTitle{Loc("waiting_for_approval")}});
    kit::Group group;
    for (const urnet::SidecarWaitingDeviceRow& device : rows) group.rows.push_back(WaitingRowOf(device));
    if (!group.rows.empty()) head.push_back({.key = "waiting", .part = std::move(group)});
    if (!waiting_->error_id.empty()) {
      head.push_back(MessageItem("waiting-error", Say("waiting_device_says", InSentence(DeviceName(waiting_->error_name)),
                                                      std::wstring(WaitingErrorWords(waiting_->error_id)))));
    }
    // the others have a name of their own only beside these
    head.push_back({.key = "devices-title", .part = kit::SectionTitle{Loc("other_device_title")}});
  }

  // Whose it is nobody has signed, so the row doesn't say: the request's page does, with
  // the number.
  kit::Row WaitingRowOf(const urnet::SidecarWaitingDeviceRow& device) {
    kit::Row row{.key = WaitingKey(device.key),
                 .title = DeviceName(device.name),
                 .supporting = FactsLine({device.browser ? Loc("waiting_device_browser") : hstring{},
                                          AddedText(device.created_at_millis)})};
    row.end = device.key == waiting_->opening_key ? kit::End::Busy(Loc("loading")) : kit::End::Go();
    if (waiting_->opening_key.empty()) {
      row.press = [this, key = device.key] { ActOnWaiting([key](const WaitingController& c) { c.open(key); }); };
    }
    return row;
  }

  void ActOnWaiting(std::function<void(const WaitingController&)> act) {
    if (waitingHolder_) waitingHolder_->Act(std::move(act));
  }

  kit::Row RowOf(const Device& device) {
    kit::Row row{.key = device.key,
                 .title = DeviceName(device.name),
                 .supporting = AddedText(device.admitted_at_millis)};
    if (device.keep_saving) {
      row.supporting = FactsLine({row.supporting, Loc("other_device_keep_saving")});
    } else if (device.not_kept) {
      row.supporting = FactsLine({row.supporting, Say("other_device_keep_not", InSentence(DeviceName(device.name)))});
    }
    row.supporting = bot::RowLines({row.supporting, account::LetInWords(device.let_in)});
    if (device.can_revoke) {
      row.end = kit::End::Go(device.state_id == urnet::SidecarDeviceLive ? hstring{} : StateWords(device.state_id));
      row.press = [this, key = device.key] { Act([key](const Controller& c) { c.choose(key); }); };
    } else {
      row.end = kit::End::Value(StateWords(device.state_id));
    }
    return row;
  }

  bool Revoking() const { return open_ && open_->step_id == urnet::SidecarRevokeStepRevoking; }

  void OpenOver(const kit::FrameworkElement& body = nullptr) {
    OpenInner(open_->device_key, DeviceName(open_->device_name), [this] { Act([](const Controller& c) { c.back(); }); }, body);
  }

  // What the person can do about a device that their storage still comes from: go on without
  // it, or remove it as lost or stolen, which always works and asks since when.
  kit::Item WaysItem(const Revocation& revocation) {
    return {.key = "ways",
            .part = kit::Group{
                {{.key = "without",
                  .title = Loc("storage_move_lost_go_on"),
                  .whole = true,
                  .supporting = Say("storage_move_lost_gone", InSentence(DeviceName(revocation.device_name))),
                  .end = kit::End::Go(),
                  .press = [this] { context().open({"ST7", ""}); }},
                 {.key = "gone",
                  .title = Loc("other_device_gone"),
                  .whole = true,
                  .supporting = Loc("other_device_compromise_effect"),
                  .end = kit::End::Go(),
                  .press =
                      [this] {
                        Act([](const Controller& c) {
                          c.back();
                          c.answer(urnet::SidecarRevokeCompromise);
                        });
                      }}}}};
  }

  // Whether the person still has it, and for one that is lost or stolen, since when. The
  // controller holds the answers: none is chosen before the person gives it.
  void ShowReason() {
    if (!open_) return;
    const Revocation& revocation = *open_;
    const std::string& step = revocation.step_id;
    OpenOver();
    std::vector<kit::Item> items;
    if (step == urnet::SidecarRevokeStepRefused) {
      std::optional<kit::Action> again;
      // the same question to this one has the same answer
      if (revocation.refusal_id != urnet::SidecarCodeRevokeParksSelf) {
        again = kit::Action{.label = Loc("retry"),
                            .run = [this] { Act([](const Controller& c) { c.previewAgain(); }); }};
      }
      items.push_back(MessageItem("refusal", RefusalWords(revocation), std::move(again)));
      // the network's storage still comes from this device
      if (revocation.refusal_id == urnet::SidecarCodeRevokeMoving) items.push_back(WaysItem(revocation));
    } else if (step != urnet::SidecarRevokeStepReason) {
      items.push_back({.key = "reading", .part = kit::Read{}});
    }
    if (step != urnet::SidecarRevokeStepReason) {
      ShowInner(std::move(items));
      inner().SetFoot({});
      return;
    }

    if (revocation.removed) {
      items.push_back({.key = "question", .part = kit::SectionTitle{Loc("other_device_was_gone")}});
      items.push_back({.key = "gone", .part = kit::Note{Loc("other_device_compromise_effect")}});
    } else {
      items.push_back({.key = "question", .part = kit::SectionTitle{Loc("other_device_question")}});
      const auto row = [this, &revocation](const char* id, const hstring& answer, const hstring& effect) {
        return kit::Row{.key = id,
                        .title = answer,
                        .supporting = effect,
                        .end = kit::End::Choice(revocation.reason_id == id),
                        .press = [this, id] { Act([id](const Controller& c) { c.answer(id); }); }};
      };
      items.push_back(
          {.key = "reasons",
           .part = kit::Group{
               {row(urnet::SidecarRevokeCompromise, Loc("other_device_gone"), Loc("other_device_compromise_effect")),
                row(urnet::SidecarRevokeLost, Loc("other_device_have"), Loc("other_device_lost_effect"))}}});
    }
    if (revocation.reason_id == urnet::SidecarRevokeCompromise) {
      items.push_back(TimeItem("held", Loc("other_device_last_held"), revocation.held_at_millis, TimeRange::Past,
                               [this](int64_t held) { Act([held](const Controller& c) { c.setHeldAt(held); }); },
                               // a time that nobody chose takes no files with it
                               revocation.keeps_from_millis));
      items.push_back({.key = "not-sure", .part = kit::Note{Loc("other_device_not_sure")}});
    }
    ShowInner(std::move(items));
    inner().SetFoot({{.label = Loc("continue_txt"),
                     .run = [this] { Act([](const Controller& c) { c.preview(0); }); },
                     .enabled = revocation.can_preview}});
  }

  // What taking it away does.
  void ShowPlan(const Revocation& revocation) {
    const bool used = revocation.reason_id == urnet::SidecarRevokeCompromise;
    const bool cosigned = 1 < revocation.signature_count;
    kit::Facts facts{{{Loc("approval_field_reason"), ReasonWords(revocation.reason_id)}}};
    if (used) facts.facts.push_back({Loc("other_device_last_held"), DateTimeText(revocation.held_at_millis)});
    if (revocation.since_at_millis != 0) {
      facts.facts.push_back({Loc("other_device_undone_from"), DateTimeText(revocation.since_at_millis)});
    }
    if (cosigned) {
      facts.facts.push_back({Loc("other_device_signatures"), CountText(revocation.signature_count)});
    }
    if (revocation.asks_presence) {
      facts.facts.push_back({Loc("approval_field_confirm"), Loc("other_device_presence_required")});
    }
    std::vector<kit::Item> head;
    if (revocation.no_presence) head.push_back(MessageItem("presence", Loc("other_device_no_key_here")));
    head.push_back({.key = "facts", .part = std::move(facts)});
    if (cosigned) head.push_back({.key = "cosign", .part = kit::Note{Loc("other_device_admin_approval")}});
    if (!used) head.push_back({.key = "lost", .part = kit::Note{Loc("other_device_lost_effect")}});
    if (const char* hint = SignOutHintKey(revocation.sign_out_hint_id)) {
      head.push_back({.key = "signs-out", .part = kit::Note{Loc(hint)}});
    }
    // a plan's sign-in was on that device alone: only its company can end it
    if (used) head.push_back({.key = "plans", .part = kit::Note{Loc("plans_lost_device")}});
    if (revocation.asks_keep) AddKeep(head, revocation);
    if (!revocation.loss_id.empty()) AddLoss(head, revocation);

    // on the page before its rows, for a list that isn't in a window measures nothing
    OpenOver(plan_.root());
    plan_.ShowHead(std::move(head));
    plan_.Show(revocation.list, revocation.rows);
    if (std::exchange(drawnRevoking_, Revoking()) != Revoking()) plan_.Redraw();
    inner().SetFoot({{.label = revocation.loss_id.empty() ? Loc("agent_prefs_revoke") : Loc("other_device_files_confirm"),
                     .run = [this, version = revocation.version] { AskRevoke(version); },
                     .danger = true,
                     .enabled = revocation.can_revoke,
                     .busy = Revoking()}});
  }

  // What no device opens any more once it is gone, for good (decision 1439).
  void AddLoss(std::vector<kit::Item>& head, const Revocation& revocation) {
    kit::Attention lost{.title = Loc("other_device_files_title"), .text = Loc("other_device_files_body")};
    const bool later = revocation.loss_hint_id == urnet::SidecarRevokeLossHintLater;
    if (later) {
      lost.actions.push_back({.label = Loc("other_device_files_choose"),
                              .run = [this] { Act([](const Controller& c) { c.back(); }); },
                              .enabled = !Revoking()});
    }
    head.push_back({.key = "loss", .part = std::move(lost)});
    kit::Facts counts;
    const auto count = [&counts](const hstring& what, int64_t number) {
      if (0 < number) counts.facts.push_back({what, CountText(number)});
    };
    count(Loc("other_device_files_projects"), revocation.lost_project_count);
    count(Loc("other_device_files_vaults"), revocation.lost_vault_count);
    count(Loc("other_device_files_other"), revocation.lost_other_count);
    head.push_back({.key = "loss-counts", .part = std::move(counts)});
    if (later) {
      head.push_back({.key = "loss-keep",
                      .part = kit::Words{Say("other_device_files_keep", InSentence(DateTimeText(revocation.keeps_from_millis)))}});
    } else if (revocation.loss_hint_id == urnet::SidecarRevokeLossHintForeign) {
      head.push_back({.key = "loss-foreign", .part = kit::Words{Loc("other_device_files_foreign")}});
    }
  }

  // What it wrote last of the person's notes and settings counts no more once it is gone,
  // unless they keep it. Neither answer is chosen for them, and nothing is removed before.
  void AddKeep(std::vector<kit::Item>& head, const Revocation& revocation) {
    const std::wstring device = InSentence(DeviceName(revocation.device_name));
    head.push_back({.key = "keep-title", .part = kit::SectionTitle{Say("other_device_keep_question", device)}});
    if (revocation.keep_unread) {
      head.push_back(MessageItem("keep-unread", Say("other_device_keep_unread", device),
                                 kit::Action{.label = Loc("try_again"), .run = [this] {
                                               Act([](const Controller& c) { c.previewAgain(); });
                                             }}));
    } else if (revocation.keep_at_millis != 0) {
      head.push_back({.key = "keep-line",
                      .part = kit::Note{Say("other_device_keep_line", InSentence(DateTimeText(revocation.keep_at_millis)))}});
    }
    const auto answer = [&](const char* id, const hstring& title, const hstring& line) {
      return kit::Row{.key = std::string("keep-") + id,
                      .title = title,
                      .whole = true,
                      .supporting = line,
                      .end = kit::End::Choice(revocation.keep_id == id),
                      .enabled = !Revoking(),
                      .press = [this, id] { Act([id](const Controller& c) { c.setKeep(id); }); }};
    };
    kit::Group answers;
    if (!revocation.keep_unread) answers.rows.push_back(answer(urnet::SidecarRevokeKeepAll, Loc("other_device_keep_yes"), {}));
    answers.rows.push_back(
        answer(urnet::SidecarRevokeKeepLeave, Loc("other_device_keep_no"), Loc("other_device_keep_no_line")));
    head.push_back({.key = "keep", .part = std::move(answers)});
  }

  // Each effect with how much it reaches, over its rows.
  hstring EffectTitle(const std::string& effect) const {
    if (!open_) return EffectWords(effect);
    return FactsLine({EffectWords(effect), CountText(CountOf(*open_, effect))});
  }

  kit::Row LineOf(const Line& line) {
    if (line.effect_id == urnet::SidecarRevokeEffectLose) {
      return {.key = line.key,
              .title = account::InboxKeysName(line.inbox_id, line.name),
              .whole = true,
              .supporting = account::InboxKeysText(line.inbox_id, line.keys_id),
              .enabled = !Revoking()};
    }
    const hstring kind = KindWords(line.kind_id);
    kit::Row row{.key = line.key,
                 .title = line.name.empty() ? kind : NameText(line.name),
                 .whole = true,
                 .supporting = line.name.empty() ? winrt::to_hstring(line.id_text) : kind,
                 .enabled = !Revoking()};
    if (line.can_choose) {
      row.end = kit::End::Switch(line.on, [this, key = line.key](bool on) {
        Act([key, on](const Controller& c) { c.setKeyOn(key, on); });
      });
    }
    return row;
  }

  void AskRevoke(int64_t version) {
    if (!open_) return;
    const bool removed = open_->removed;
    if (const std::string loss = open_->loss_id; !loss.empty()) {
      // the plan and the files that the person read
      Ask({.title = Say("other_device_confirm", InSentence(DeviceName(open_->device_name))),
           .text = Loc("other_device_files_body"),
           .action = {.label = Loc("other_device_files_confirm"),
                      .run = [this, version, loss] {
                        Act([version, loss](const Controller& c) { c.revokeLosing(version, loss); });
                      },
                      .danger = true}});
      return;
    }
    Ask({.title = removed ? Loc("other_device_was_gone")
                          : Say("other_device_confirm", InSentence(DeviceName(open_->device_name))),
         .text = removed ? Loc("other_device_compromise_effect") : Loc("other_device_confirm_body"),
         .action = {.label = Loc("agent_prefs_revoke"),
                    // the version of the plan the person read
                    .run = [this, version] { Act([version](const Controller& c) { c.revoke(version); }); },
                    .danger = true}});
  }

  // the last snapshot's, for a head that is drawn again without it
  std::optional<urnet::SidecarReadState> read_;
  // what let this device in, "" for none
  std::optional<urnet::SidecarDeviceLetIn> thisLetIn_;
  hstring outcome_;
  bool stillSignedIn_ = false;
  hstring kept_;
  std::vector<std::string> setAgain_;
  // what a removed device may still open, which Connected services sees to
  std::optional<urnet::SidecarReadState> replacesRead_;
  std::vector<Replace> replaces_;
  ControllerHolder<WaitingController, Waiting>* waitingHolder_ = nullptr;
  std::optional<Waiting> waiting_;
  ControllerHolder<RemovedDeletions, RemovedDeletionsSnapshot>* deletionsHolder_ = nullptr;
  std::optional<RemovedDeletionsSnapshot> deletions_;
  ControllerHolder<HiddenTexts, HiddenTextsSnapshot>* hiddenHolder_ = nullptr;
  std::optional<HiddenTextsSnapshot> hidden_;
  // the request whose page was opened
  std::string approval_;
  // the one that is taken away, without its rows
  std::optional<Revocation> open_;
  bool drawnRevoking_ = false;
  RowList<Line> plan_;
};

// ---- previews ------------------------------------------------------------------

urnet::SidecarDeviceLetIn SampleLetIn(const char* way) {
  urnet::SidecarDeviceLetIn letIn;
  letIn.way_id = way;
  letIn.person = "sam@example.com";
  if (letIn.way_id == urnet::SidecarLetInKey) {
    letIn.key_name = "Servers in the office";
    letIn.role = "Builds";
    letIn.key_stands = true;
  }
  return letIn;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  urnet::SidecarOtherDeviceRowList rows;
  const auto add = [&rows](const char* row, const char* name, const char* state, bool can) {
    Device device;
    device.key = row;
    device.name = name;
    device.state_id = state;
    device.can_revoke = can;
    device.admitted_at_millis = 1'766'000'000'000;
    rows.push_back(device);
  };
  add("1", "sam-phone", urnet::SidecarDeviceLive, true);
  add("2", "nas", urnet::SidecarDeviceLive, true);
  add("3", "travel-laptop-with-a-long-name-from-the-office", urnet::SidecarDeviceParked, true);
  add("4", "", urnet::SidecarDevicePending, false);
  add("5", "old-phone", urnet::SidecarDeviceRevoked, true);
  rows[0].let_in = SampleLetIn(urnet::SidecarLetInKey);
  rows[1].let_in = SampleLetIn(urnet::SidecarLetInPerson);
  snapshot.this_let_in = SampleLetIn(urnet::SidecarLetInFirst);
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

Snapshot SampleStep(const char* step, const char* reason) {
  Snapshot snapshot = Sample();
  snapshot.revocation = Revocation{};
  Revocation& revocation = *snapshot.revocation;
  revocation.version = 7;
  revocation.device_key = "1";
  revocation.device_name = "sam-phone";
  revocation.step_id = step;
  revocation.reason_id = reason;
  revocation.held_at_millis = 1'765'900'000'000;
  revocation.can_preview = revocation.can_revoke = true;
  revocation.signature_count = 1;
  return snapshot;
}

Waiting SampleWaiting() {
  Waiting waiting;
  urnet::SidecarWaitingDeviceRowList rows;
  for (const auto& [key, name] : std::initializer_list<std::pair<const char*, const char*>>{
           {"11", "sam-laptop"}, {"12", "a-new-phone-with-a-long-name-from-the-office"}, {"13", ""}}) {
    urnet::SidecarWaitingDeviceRow device;
    device.key = key;
    device.name = name;
    device.created_at_millis = 1'766'000'000'000;
    rows.push_back(std::move(device));
  }
  waiting.rows = std::move(rows);
  return waiting;
}

Waiting SampleBrowser() {
  Waiting waiting = SampleWaiting();
  waiting.rows->resize(1);
  waiting.rows->front().name = "Firefox on sam-laptop";
  waiting.rows->front().browser = true;
  return waiting;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<OtherDevicesScreen>(sample)});
  };
  const auto addWaiting = [&areas](const char* name, Waiting waiting) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [waiting = std::move(waiting)](const ScreenContext& context) {
                              auto screen = std::make_shared<OtherDevicesScreen>(context);
                              screen->ShowSample(Sample());
                              screen->ShowWaiting(&waiting);
                              return screen;
                            }});
  };
  add("devices", Sample());
  addWaiting("devices-waiting", SampleWaiting());
  addWaiting("devices-waiting-browser", SampleBrowser());
  const auto addDeletions = [&areas](const char* name, const char* read) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [read](const ScreenContext& context) {
                              auto screen = std::make_shared<OtherDevicesScreen>(context);
                              RemovedDeletionsSnapshot deletions = SampleRemovedDeletions();
                              deletions.read = SampleRead(read);
                              screen->ShowSample(Sample());
                              screen->ShowDeletions(&deletions);
                              return screen;
                            }});
  };
  addDeletions("devices-deletions", "content");
  addDeletions("devices-deletions-failed", "failed");
  const auto addHidden = [&areas](const char* name, const char* read) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [read](const ScreenContext& context) {
                              auto screen = std::make_shared<OtherDevicesScreen>(context);
                              HiddenTextsSnapshot hidden = SampleHiddenTexts();
                              hidden.read = SampleRead(read);
                              screen->ShowSample(Sample());
                              screen->ShowHidden(&hidden);
                              return screen;
                            }});
  };
  addHidden("devices-hidden-texts", "content");
  addHidden("devices-hidden-texts-failed", "failed");
  Waiting opening = SampleWaiting();
  opening.opening_key = "11";
  addWaiting("devices-waiting-opening", std::move(opening));
  Waiting gone = SampleWaiting();
  gone.error_id = urnet::SidecarWaitingDeviceUnproven;
  gone.error_name = "sam-laptop";
  addWaiting("devices-waiting-refused", std::move(gone));
  Snapshot question = SampleStep(urnet::SidecarRevokeStepReason, "");
  question.revocation->can_preview = false;
  question.revocation->held_at_millis = 0;
  add("device-question", question);
  add("device-reason", SampleStep(urnet::SidecarRevokeStepReason, urnet::SidecarRevokeCompromise));
  Snapshot removed = SampleStep(urnet::SidecarRevokeStepReason, urnet::SidecarRevokeCompromise);
  removed.revocation->removed = true;
  removed.revocation->can_preview = false;
  removed.revocation->held_at_millis = 0;
  add("device-was-gone", removed);
  Snapshot plan = SampleStep(urnet::SidecarRevokeStepPlan, urnet::SidecarRevokeCompromise);
  plan.revocation->asks_presence = true;
  plan.revocation->signature_count = 2;
  plan.revocation->since_at_millis = 1'765'900'000'000;
  plan.revocation->void_count = 2;
  plan.revocation->key_count = 1;
  urnet::SidecarRevokeRowList lines;
  const auto line = [&lines](const char* effect, const char* kind, const char* name, bool choose) {
    Line made;
    made.key = std::string(effect) + "-" + kind;
    made.effect_id = effect;
    made.kind_id = kind;
    made.name = name;
    made.id_text = "a81f27c0-88f1-4a4f";
    made.can_choose = choose;
    lines.push_back(made);
  };
  line(urnet::SidecarRevokeEffectVoid, "device", "added-by-it", false);
  line(urnet::SidecarRevokeEffectVoid, "delegation", "", false);
  line(urnet::SidecarRevokeEffectKey, "key", "Laptop key", true);
  line(urnet::SidecarRevokeEffectLose, "", "", false);
  lines.back().inbox_id = urnet::SidecarInboxKindGroup;
  lines.back().keys_id = urnet::SidecarInboxKeysNobody;
  plan.revocation->lose_count = 1;
  plan.revocation->sign_out_hint_id = urnet::SidecarSignOutHintUnless;
  SampleRows(plan.revocation->list, plan.revocation->rows, std::move(lines));
  add("device-plan", plan);
  Snapshot loses = plan;
  loses.revocation->loss_id = "1";
  loses.revocation->lost_project_count = 3;
  loses.revocation->lost_vault_count = 1;
  loses.revocation->loss_hint_id = urnet::SidecarRevokeLossHintLater;
  loses.revocation->keeps_from_millis = 1'765'990'000'000;
  add("device-loses-files", loses);
  loses.revocation->loss_hint_id = urnet::SidecarRevokeLossHintForeign;
  loses.revocation->keeps_from_millis = 0;
  add("device-loses-files-alarm", loses);
  Snapshot keep = SampleStep(urnet::SidecarRevokeStepPlan, urnet::SidecarRevokeLost);
  keep.revocation->asks_keep = true;
  keep.revocation->keep_at_millis = 1'765'900'000'000;
  keep.revocation->can_revoke = false;
  add("device-keep", keep);
  keep.revocation->keep_unread = true;
  add("device-keep-unread", keep);
  Snapshot kept = Sample();
  kept.outcome_id = urnet::SidecarRevokeOutcomeDone;
  kept.outcome_name = "old-laptop";
  kept.outcome_kept_id = urnet::SidecarRevokeKeptAll;
  kept.outcome_still_signed_in = true;
  kept.outcome_set_again = urnet::StringList{urnet::SidecarSettingModelsAnySeller, urnet::SidecarSettingApprovals};
  add("device-kept", kept);
  Snapshot refused = SampleStep(urnet::SidecarRevokeStepRefused, urnet::SidecarRevokeLost);
  refused.revocation->refusal_id = urnet::SidecarCodeRevokeStale;
  add("device-refused", refused);
  Snapshot parks = SampleStep(urnet::SidecarRevokeStepRefused, urnet::SidecarRevokeCompromise);
  parks.revocation->refusal_id = urnet::SidecarCodeRevokeParksSelf;
  parks.revocation->another_can_revoke = true;
  add("device-refused-here", parks);
  Snapshot moving = SampleStep(urnet::SidecarRevokeStepRefused, urnet::SidecarRevokeLost);
  moving.revocation->refusal_id = urnet::SidecarCodeRevokeMoving;
  add("device-refused-moving", moving);
}

}  // namespace

void AddOtherDevices(Areas& areas) {
  areas.AddScreen("other_devices", MakesScreen<OtherDevicesScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
