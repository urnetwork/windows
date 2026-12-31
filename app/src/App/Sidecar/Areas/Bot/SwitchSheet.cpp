// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/SwitchSheet.h"

#include <utility>

#include "Sidecar/Areas/Bot/RemoteScreen.h"

namespace urnw::sidecar::bot {

namespace {

// Why it can't be switched to, with the device that works on it where one is named.
hstring RefusedWords(const urnet::SidecarSessionSwitch& switching, const hstring& other) {
  if (switching.error_id == urnet::SidecarSessionErrorLive && !switching.here && !switching.device_name.empty()) {
    return Say("bot_sessions_switch_live_on", InSentence(switching.device_name));
  }
  return SessionErrorWords(switching.error_id, other);
}

// The part that was checked is older than what stays behind, and when it is from.
hstring LastCheckedWords(const urnet::SidecarSessionSwitch& switching) {
  return Say("sessions_not_checked_last", InSentence(DateTimeText(switching.last_checked->time_millis)));
}

// A removed device wrote its end, and none of the person's devices had read that. Only a
// press of the button goes on from the last part that was checked.
void AddNotChecked(SheetParts& sheet, const urnet::SidecarSessionSwitch& switching, const AsksSessions& ask) {
  sheet.title = Loc("sessions_not_checked_title");
  sheet.items.push_back(
      MessageItem("refused", Say("sessions_not_checked_body", InSentence(switching.not_checked_device_name))));
  if (!switching.last_checked) {
    sheet.items.push_back({.key = "none", .part = kit::Note{Loc("sessions_not_checked_none")}});
    return;
  }
  sheet.items.push_back({.key = "last", .part = kit::Note{LastCheckedWords(switching)}});
  sheet.action = {.label =
                      Say("sessions_not_checked_start", InSentence(DateTimeText(switching.last_checked->time_millis))),
                  .run = [ask] { ask([](const urnet::SidecarSessionsViewController& c) { c.planFromLastChecked(); }); }};
}

// `model` opens the choice of another model.
SheetParts SwitchSheet(const urnet::SidecarSessionSwitch& switching, const AsksSessions& ask,
                       std::function<void()> model) {
  const std::string& state = switching.state;
  const bool sending = state == urnet::SidecarSessionSwitchSending;
  SheetParts sheet{
      .title = Say("bot_sessions_switch_title", InSentence(SessionName(switching.label, switching.key)))};
  if (state == urnet::SidecarSessionSwitchRefused && switching.error_id == urnet::SidecarSessionErrorNotChecked) {
    AddNotChecked(sheet, switching, ask);
    return sheet;
  }
  // over the plan of a new session from that part, however it goes
  if (switching.from_last_checked && switching.last_checked) {
    sheet.items.push_back({.key = "from-last", .part = kit::Note{LastCheckedWords(switching)}});
  }
  if (state == urnet::SidecarSessionSwitchFinding || state == urnet::SidecarSessionSwitchPlanning) {
    sheet.items.push_back({.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}}});
    return sheet;
  }
  if (state == urnet::SidecarSessionSwitchRefused) {
    sheet.items.push_back(
        MessageItem("refused", RefusedWords(switching, Loc("bot_sessions_switch_failed"))));
    return sheet;
  }
  const hstring here = Loc("bot_run_this_device");
  if (state == urnet::SidecarSessionSwitchFailed) {
    AddSaid(sheet.items, "failed", RefusedWords(switching, Loc("bot_run_start_failed")),
            kit::Tone::Danger);
  }
  sheet.items.push_back(
      {.key = "where",
       .part = kit::Facts{{{Loc("bot_sessions_switch_from"), switching.here ? here : DeviceName(switching.device_name)},
                           {Loc("bot_sessions_switch_to"), here}}}});
  sheet.items.push_back({.key = "model",
                         .part = kit::Group{{{.key = "model",
                                              .title = Loc("bot_run_models_title"),
                                              .supporting = ModelName(switching.model_name, switching.model),
                                              .end = kit::End::Go(),
                                              .enabled = !sending,
                                              .press = std::move(model)}}}});
  std::vector<hstring> lines{Loc("bot_sessions_switch_line")};
  if (!switching.old_model_here) {
    lines.push_back(Say("bot_sessions_switch_model_elsewhere", InSentence(ModelName(switching.old_model_name, switching.old_model))));
  }
  if (switching.tainted) lines.push_back(Loc("bot_sessions_switch_tainted"));
  if (switching.private_) lines.push_back(Loc("bot_sessions_switch_private"));
  if (switching.limited_use) lines.push_back(Loc("bot_sessions_switch_limited"));
  if (switching.cut) lines.push_back(Loc("bot_sessions_switch_cut"));
  for (size_t i = 0; i < lines.size(); ++i) {
    sheet.items.push_back({.key = "line-" + std::to_string(i), .part = kit::Note{lines[i]}});
  }
  sheet.action = {.label = Loc("bot_sessions_switch_action"),
                  .run =
                      [ask, plan = switching.plan] {
                        ask([plan](const urnet::SidecarSessionsViewController& c) { c.confirmSwitch(plan); });
                      },
                  .enabled = switching.can_switch,
                  .busy = sending,
                  .agrees = true};
  // all that comes over, whatever model the person picks and however the switch goes
  sheet.asked = AskedBy(switching, {"state", "error_id", "plan", "can_switch", "model", "model_name"});
  return sheet;
}

}  // namespace

SwitchSlot::SwitchSlot(kit::FrameworkElement over, const ScreenContext& context, std::shared_ptr<ModelLink> models,
                       AsksSessions ask)
    : over_(std::move(over)),
      context_(context),
      models_(std::move(models)),
      ask_(std::move(ask)),
      sheet_([this](const std::string&) { return SwitchSheet(*switching_, ask_, [this] { PickModel(); }); },
             [this](const std::string&) {
               ask_([](const urnet::SidecarSessionsViewController& c) { c.dismissSwitch(); });
             }) {}

void SwitchSlot::Show(const std::optional<urnet::SidecarSessionSwitch>& switching) {
  switching_ = switching;
  Draw();
}

bool SwitchSlot::Return() {
  if (!std::exchange(picking_, false)) return false;
  Draw();
  return true;
}

void SwitchSlot::Draw() { sheet_.Show(over_, context_, switching_ && !picking_ ? "switch" : ""); }

void SwitchSlot::PickModel() {
  picking_ = true;
  Draw();
  const auto chosen = [this](const std::string& model) {
    ask_([model](const urnet::SidecarSessionsViewController& c) { c.chooseModel(model); });
  };
  context_.open({"T4", models_->Ask("", chosen, alive_)});
}

RunOpener::RunOpener(kit::FrameworkElement over, const ScreenContext& context, std::shared_ptr<RunLink> link,
                     Holds holds)
    : context_(context),
      link_(std::move(link)),
      holds_(std::move(holds)),
      slot_(std::move(over), context, link_->models(),
            [this](std::function<void(const urnet::SidecarSessionsViewController&)> act) {
              if (holder_) holder_->Act(std::move(act));
            }) {}

void RunOpener::Open(const std::string& runId, const std::string& label) {
  if (runId.empty()) return;
  if (!holder_) {
    holder_ = &holds_(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openSessionsViewController(api); },
        [this](const urnet::SidecarSessionsSnapshot* snapshot) { Draw(snapshot); });
  }
  holder_->Act([runId, label](const urnet::SidecarSessionsViewController& c) { c.openRun(runId, label); });
}

void RunOpener::Draw(const urnet::SidecarSessionsSnapshot* snapshot) {
  slot_.Show(snapshot ? snapshot->switching : std::nullopt);
  if (snapshot && snapshot->join) {
    // another device works on it: the session's page has a link of its own, and while the
    // controller holds one it opens no other run
    const urnet::SidecarSessionJoin& join = *snapshot->join;
    if (std::exchange(joined_, join.key) == join.key) return;
    holder_->Act([](const urnet::SidecarSessionsViewController& c) { c.leaveJoined(); });
    context_.open(RouteOf(RemoteSession{join.harness_id, {}, join.key, join.device_name, join.label}));
    return;
  }
  joined_.clear();
  if (!snapshot || snapshot->open_agent_id.empty()) return;
  holder_->Act([](const urnet::SidecarSessionsViewController& c) { c.openTaken(); });
  GoToSession(context_, *link_, snapshot->open_agent_id);
}

void GoToSession(const ScreenContext& context, RunLink& link, const std::string& agentId) {
  link.Select(agentId);
  context.follow(Section::Bot, {});
}

}  // namespace urnw::sidecar::bot
