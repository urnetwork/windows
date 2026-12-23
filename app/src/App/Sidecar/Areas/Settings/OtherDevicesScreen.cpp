// Other devices: the person's others, and taking one away. Why it goes, what that
// undoes, whole, and only then the button that does it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/TimeItem.h"
#include "StatsFormat.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarOtherDevicesViewController;
using Snapshot = urnet::SidecarOtherDevicesSnapshot;
using Device = urnet::SidecarOtherDeviceRow;
using Revocation = urnet::SidecarDeviceRevocation;
using Line = urnet::SidecarRevokeRow;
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
  return Loc("other_device_stands");
}

int64_t CountOf(const Revocation& revocation, const std::string& effect) {
  if (effect == urnet::SidecarRevokeEffectVoid) return revocation.void_count;
  if (effect == urnet::SidecarRevokeEffectPark) return revocation.park_count;
  if (effect == urnet::SidecarRevokeEffectReseal) return revocation.reseal_count;
  if (effect == urnet::SidecarRevokeEffectKey) return revocation.key_count;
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
  if (revocation.refusal_id == urnet::SidecarCodeRevokeParksSelf) return Loc("other_device_parks_self");
  if (revocation.refusal_id == urnet::SidecarCodeRevokeStale) return Loc("other_device_stale_plan");
  if (revocation.refusal_id == urnet::SidecarCodeUnavailable) return Loc("other_device_unreachable");
  return revocation.refusal_text.empty() ? Loc("other_device_refused") : winrt::to_hstring(revocation.refusal_text);
}

hstring ReasonWords(const std::string& reason) {
  return reason == urnet::SidecarRevokeCompromise ? Loc("other_device_compromise") : Loc("other_device_lost");
}

hstring TimeText(int64_t millis) { return winrt::to_hstring(FormatLocalDateTime(millis)); }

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
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> head;
    const hstring outcome = snapshot ? OutcomeWords(snapshot->outcome_id, snapshot->outcome_name) : hstring{};
    if (!outcome.empty()) {
      head.push_back(
          MessageItem("outcome", outcome, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                        Act([](const Controller& c) { c.dismissOutcome(); });
                                                      }}));
    }
    head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("other_devices_none")),
                                       .failed = std::wstring(Loc("manage_devices_load_failed"))}));
    ShowList(snapshot, std::move(head));

    if (!snapshot || !snapshot->revocation) {
      open_.reset();
      CloseInner();
      return;
    }
    const Revocation& revocation = *snapshot->revocation;
    if (!open_ || open_->device_key != revocation.device_key) {
      reason_ = revocation.reason_id.empty() ? urnet::SidecarRevokeLost : revocation.reason_id;
      heldAt_ = revocation.held_at_millis;
    }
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
  kit::Row RowOf(const Device& device) {
    kit::Row row{.key = device.key, .title = DeviceName(device.name)};
    if (device.changed_at_millis != 0) {
      row.supporting = Say("bot_sessions_last_active", InSentence(AgoText(device.changed_at_millis)));
    }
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

  // Why, and for a device someone may have used, since when.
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
    } else if (step != urnet::SidecarRevokeStepReason) {
      items.push_back({.key = "reading", .part = kit::Read{}});
    }
    if (step != urnet::SidecarRevokeStepReason) {
      ShowInner(std::move(items));
      inner().SetFoot({});
      return;
    }

    const bool used = reason_ == urnet::SidecarRevokeCompromise;
    const auto row = [this](const char* id, const hstring& effect) {
      return kit::Row{.key = id,
                      .title = ReasonWords(id),
                      .supporting = effect,
                      .end = kit::End::Choice(reason_ == id),
                      .press = [this, id] {
                        reason_ = id;
                        ShowReason();
                      }};
    };
    items.push_back({.key = "reasons",
                     .part = kit::Group{{row(urnet::SidecarRevokeLost, Loc("other_device_lost_effect")),
                                         row(urnet::SidecarRevokeCompromise, Loc("other_device_compromise_effect"))}}});
    if (used) {
      items.push_back(TimeItem("held", Loc("other_device_last_held"), heldAt_, TimeRange::Past, [this](int64_t held) {
        if (heldAt_ == held) return;
        heldAt_ = held;
        ShowReason();
      }));
    }
    ShowInner(std::move(items));
    inner().SetFoot({{.label = Loc("continue_txt"),
                     .run =
                         [this, held = used ? heldAt_ : 0] {
                           Act([reason = reason_, held](const Controller& c) { c.preview(reason, held, 0); });
                         },
                     .enabled = !used || heldAt_ != 0}});
  }

  // What taking it away does.
  void ShowPlan(const Revocation& revocation) {
    const bool used = revocation.reason_id == urnet::SidecarRevokeCompromise;
    const bool cosigned = 1 < revocation.signature_count;
    kit::Facts facts{{{Loc("approval_field_reason"), ReasonWords(revocation.reason_id)}}};
    if (used) facts.facts.push_back({Loc("other_device_last_held"), TimeText(revocation.held_at_millis)});
    if (revocation.since_at_millis != 0) {
      facts.facts.push_back({Loc("other_device_undone_from"), TimeText(revocation.since_at_millis)});
    }
    if (cosigned) {
      facts.facts.push_back({Loc("other_device_signatures"), winrt::to_hstring(revocation.signature_count)});
    }
    if (revocation.asks_presence) {
      facts.facts.push_back({Loc("approval_field_confirm"), Loc("other_device_presence_required")});
    }
    std::vector<kit::Item> head;
    if (revocation.no_presence) head.push_back(MessageItem("presence", Loc("other_device_no_key_here")));
    head.push_back({.key = "facts", .part = std::move(facts)});
    if (cosigned) head.push_back({.key = "cosign", .part = kit::Note{Loc("other_device_admin_approval")}});
    if (!used) head.push_back({.key = "lost", .part = kit::Note{Loc("other_device_lost_effect")}});

    // on the page before its rows, for a list that isn't in a window measures nothing
    OpenOver(plan_.root());
    plan_.ShowHead(std::move(head));
    plan_.Show(revocation.list, revocation.rows);
    if (std::exchange(drawnRevoking_, Revoking()) != Revoking()) plan_.Redraw();
    inner().SetFoot({{.label = Loc("agent_prefs_revoke"),
                     .run = [this, version = revocation.version] { AskRevoke(version); },
                     .danger = true,
                     .enabled = revocation.can_revoke,
                     .busy = Revoking()}});
  }

  // Each effect with how much it reaches, over its rows.
  hstring EffectTitle(const std::string& effect) const {
    if (!open_) return EffectWords(effect);
    return FactsLine({EffectWords(effect), winrt::to_hstring(CountOf(*open_, effect))});
  }

  kit::Row LineOf(const Line& line) {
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
    Ask({.title = Say("other_device_confirm", InSentence(DeviceName(open_->device_name))),
         .text = Loc("other_device_confirm_body"),
         .action = {.label = Loc("agent_prefs_revoke"),
                    // the version of the plan the person read
                    .run = [this, version] { Act([version](const Controller& c) { c.revoke(version); }); },
                    .danger = true}});
  }

  // the one that is taken away, without its rows
  std::optional<Revocation> open_;
  // chosen, until the plan is asked for
  std::string reason_;
  int64_t heldAt_ = 0;
  bool drawnRevoking_ = false;
  RowList<Line> plan_;
};

// ---- previews ------------------------------------------------------------------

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
    device.changed_at_millis = 1'766'000'000'000;
    rows.push_back(device);
  };
  add("1", "sam-phone", urnet::SidecarDeviceLive, true);
  add("2", "nas", urnet::SidecarDeviceLive, true);
  add("3", "travel-laptop-with-a-long-name-from-the-office", urnet::SidecarDeviceParked, true);
  add("4", "", urnet::SidecarDevicePending, false);
  add("5", "old-phone", urnet::SidecarDeviceRevoked, false);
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
  revocation.can_revoke = true;
  revocation.signature_count = 1;
  return snapshot;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<OtherDevicesScreen>(sample)});
  };
  add("devices", Sample());
  add("device-reason", SampleStep(urnet::SidecarRevokeStepReason, urnet::SidecarRevokeCompromise));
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
  SampleRows(plan.revocation->list, plan.revocation->rows, std::move(lines));
  add("device-plan", plan);
  Snapshot refused = SampleStep(urnet::SidecarRevokeStepRefused, urnet::SidecarRevokeLost);
  refused.revocation->refusal_id = urnet::SidecarCodeRevokeStale;
  add("device-refused", refused);
}

}  // namespace

void AddOtherDevices(Areas& areas) {
  areas.AddScreen("other_devices", MakesScreen<OtherDevicesScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
