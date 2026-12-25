// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/PlansScreen.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/ProviderKeys.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarPersonalPlansViewController;
using Snapshot = urnet::SidecarPersonalPlansSnapshot;
using Plan = urnet::SidecarPersonalPlanRow;
using Machine = urnet::SidecarPlanMachineRow;
using Step = urnet::SidecarPersonalPlanStep;

constexpr char kGoogle[] = "google";
constexpr char kKey[] = "key";
// the list row whose page is open beside it
constexpr char kGoogleRow[] = "plan-google";
constexpr int64_t kSearchFrom = 12;
// how Antigravity is put on a computer is Google's to say
constexpr char kInstallPage[] = "https://antigravity.google/docs/install/";

std::wstring TimeIn(int64_t atMillis) { return InSentence(DateTimeText(atMillis)); }

// Where a plan stands, "" for one with no login and one in use.
hstring PlanStateWords(const Plan& plan) {
  if (plan.state == urnet::SidecarPersonalPlanLimited) {
    return plan.reset_millis <= 0 ? Loc("plans_limit_reached") : Say("plans_limit_resets", TimeIn(plan.reset_millis));
  }
  if (plan.state == urnet::SidecarPersonalPlanRejected) return Loc("plans_rejected");
  if (plan.state == urnet::SidecarPersonalPlanOff) return Loc("plans_off");
  if (plan.state == urnet::SidecarPersonalPlanWaiting) return Loc("plans_waiting_for_copy");
  return {};
}

// What keeps a machine from working, "" for nothing.
hstring MachineStateWords(const std::string& state) {
  if (state == urnet::SidecarPlanMachineSignedIn) return {};
  if (state == urnet::SidecarPlanMachineNotFound) return Loc("google_plan_missing");
  if (state == urnet::SidecarPlanMachineTooOld) return Loc("google_plan_old");
  if (state == urnet::SidecarPlanMachineSignedOut) return Loc("google_plan_signed_out");
  if (state == urnet::SidecarPlanMachineRestarted) return Loc("google_plan_restart");
  if (state == urnet::SidecarPlanMachineStopped) return Loc("plans_error_stopped");
  return Loc("sidecar_state_unavailable");
}

// What runs there, who is signed in, and what keeps it from working.
hstring MachineFacts(const Machine& machine) {
  return FactsLine({machine.version.empty() ? hstring{} : Say("google_plan_version", InSentence(machine.version)),
                    machine.account.empty() ? hstring{} : Say("google_plan_identity", InSentence(machine.account)),
                    NameText(machine.plan), MachineStateWords(machine.state),
                    machine.workspace ? Loc("google_plan_workspace") : hstring{},
                    machine.credits ? Loc("google_plan_credits") : hstring{}});
}

hstring MachineActWords(const std::string& act) {
  if (act == urnet::SidecarPlanMachineSetup) return Loc("google_plan_setup");
  if (act == urnet::SidecarPlanMachineSignIn) return Loc("sign_in");
  if (act == urnet::SidecarPlanMachineSandboxOn) return Say("google_plan_sandbox", std::wstring(Loc("on")));
  if (act == urnet::SidecarPlanMachineSandboxOff) return Say("google_plan_sandbox", std::wstring(Loc("off")));
  return Loc("plans_disconnect");
}

// Why an act wasn't done, or can't be.
hstring PlanErrorWords(const std::string& errorId, const std::string& name, const std::string& company) {
  if (errorId == urnet::SidecarPersonalPlanErrorReplaced) return Loc("sign_in_replaced");
  if (errorId == urnet::SidecarPersonalPlanErrorNotReleased) return Loc("sidecar_state_unavailable");
  if (errorId == urnet::SidecarPersonalPlanErrorNoReturn) return Loc("plans_connect_computer");
  if (errorId == urnet::SidecarPersonalPlanErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarPersonalPlanErrorChanged) return Loc("agent_prefs_moved");
  if (errorId == urnet::SidecarPersonalPlanErrorExpired) return Loc("plans_error_expired");
  if (errorId == urnet::SidecarPersonalPlanErrorDenied) return Say("plans_error_denied", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorClosed) return Say("plans_error_closed", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorOff) return Loc("plans_off");
  if (errorId == urnet::SidecarPersonalPlanErrorNotEnded) return Say("plans_error_not_ended", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorNoCopy) return Loc("plans_error_no_copy");
  if (errorId == urnet::SidecarPersonalPlanErrorCode) return Loc("plans_error_code");
  if (errorId == urnet::SidecarPersonalPlanErrorTooOld) return Loc("google_plan_old");
  if (errorId == urnet::SidecarPersonalPlanErrorRestarted) return Loc("google_plan_restart");
  if (errorId == urnet::SidecarPersonalPlanErrorStopped) return Loc("plans_error_stopped");
  return Say("plans_refused", InSentence(name));
}

class PlansScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PlansScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("account_plans")),
        toGoogle_(context.route.argument == kGoogle),
        keys_({.act =
                   [this](std::function<void(const ProviderKeys::Controller&)> act) {
                     if (keysHolder_) keysHolder_->Act(std::move(act));
                   },
               .changed = [this] { DrawKeys(); },
               .openExits =
                   [this](const std::string& key) {
                     // of this one alone, not of every company
                     this->context().open({"T24", ArgumentOf({key, "", kKey})});
                   }}),
        keySheet_([this](const std::string&) { return keys_.DrawSheet(); },
                  [this](const std::string&) { keys_.LeftSheet(); }),
        step_([this](const std::string&) { return StepSheet(*shown_->step); },
              [this](const std::string&) {
                Forget();
                Act([](const Controller& c) { c.cancel(); });
              }) {
    LoadLook();
    const std::vector<std::string> ids = IdsOf(context.route.argument);
    if (!ids.empty() && ids[0] == kKey) toKey_ = ids.size() < 2 ? std::string() : ids[1];
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openPersonalPlansViewController(api);
    });
    keysHolder_ = &Hold<ProviderKeys::Controller, ProviderKeys::Snapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openProviderKeysViewController(api);
        },
        [this](const ProviderKeys::Snapshot* snapshot) { TakeKeys(snapshot); });
  }

  void ShowKeysSample(const Snapshot& plans, const ProviderKeys::Snapshot& keys) {
    ShowSample(plans);
    TakeKeys(&keys);
  }

  void HideSecret() override { keys_.HideKey(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // the machines open once the plans are read, and only once: Back leads to the plans
    if (shown_ && !ValuesOf(shown_->plans).empty() && std::exchange(toGoogle_, false) && !shown_->machines_open) {
      Act([](const Controller& c) { c.connect(urnet::SidecarPersonalPlanGoogle); });
    }
    Show(PlanItems());
    DrawInner();
    DrawStep();
  }

  // The list marks the row that the open page is about, whichever page it is.
  void Mark(const std::string& rowKey) override {
    ControllerScreen::Mark(rowKey == keysPage_ && !rowKey.empty() ? keysRow_ : rowKey);
  }

 private:
  static ReadWords Words(const hstring& empty = Loc("plans_failed")) {
    return {.empty = std::wstring(empty), .failed = std::wstring(Loc("plans_failed"))};
  }
  // One act at a time on the page.
  bool IsFree() const { return !shown_->step; }

  // ---- the plans ----

  std::vector<kit::Item> PlanItems() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words())};
    items.push_back(ReadItem(&*shown_, Words()));
    if (!HasContent(*shown_)) {
      // the keys have a read of their own
      if (shown_->read && shown_->read->state == urnet::SidecarReadFailed) keys_.AddTo(items);
      return items;
    }
    for (const Plan& plan : ValuesOf(shown_->plans)) AddPlan(items, plan);
    keys_.AddTo(items);
    return items;
  }

  // ---- the person's own provider keys (ProviderKeys.h) ----

  void TakeKeys(const ProviderKeys::Snapshot* snapshot) {
    keys_.Take(snapshot);
    DrawKeys();
    if (!toKey_ || !snapshot || !snapshot->read || snapshot->read->state != urnet::SidecarReadContent) return;
    // opened for one key, or to add one: only once, so Back leads to the list
    const std::string key = *std::exchange(toKey_, std::nullopt);
    if (key.empty()) {
      FocusItem(keys_.RowOf({}));
    } else if (keysHolder_) {
      keysHolder_->Act([key](const ProviderKeys::Controller& c) { c.openKey(key); });
    }
  }

  void DrawKeys() {
    Show(PlanItems());
    DrawInner();
    keySheet_.Show(root(), context(), keys_.Sheet());
    ShowsSecret(keys_.HasKeyField());
  }

  // One page stands over the plans: a key's or its step before Google's machines.
  void DrawInner() {
    std::optional<ProviderKeys::Page> page = keys_.Open();
    if (!page) {
      if (!std::exchange(keysPage_, {}).empty()) CloseInner();
      asked_.reset();
      DrawMachines();
      return;
    }
    if (keysPage_ != page->id) {
      keysPage_ = page->id;
      asked_ = page->asked.empty() ? nullptr
                                   : settings::AskedPage::Make([this](std::vector<kit::Action> foot) {
                                       inner().SetFoot(std::move(foot));
                                     });
    }
    keysRow_ = page->row;
    OpenInner(page->id, page->title, std::move(page->back), asked_ ? asked_->root() : kit::FrameworkElement{nullptr});
    inner().SetMenu(std::move(page->menu));
    if (asked_) {
      asked_->Show(std::move(page->items), {.request = page->asked}, std::move(page->foot));
    } else {
      ShowInner(std::move(page->items));
      inner().SetFoot(std::move(page->foot));
    }
  }

  // Whose it is and how it stands, then the one thing to do about it.
  void AddPlan(std::vector<kit::Item>& items, const Plan& plan) {
    const std::string id = "plan-" + plan.key;
    kit::Group group;
    group.rows.push_back({.key = id,
                          .title = NameText(plan.name),
                          .pill = TierPill(plan.tier_id),
                          .supporting = FactsLine({NameText(plan.account), PlanStateWords(plan)}),
                          .end = PlanEnd(plan)});
    for (const Machine& machine : ValuesOf(plan.machines)) AddMachine(group.rows, machine, true);
    if (plan.state == urnet::SidecarPersonalPlanLimited || plan.wait_at_limit) {
      group.rows.push_back({.key = id + "-wait",
                            .title = Loc("plans_wait_limit"),
                            .whole = true,
                            .end = kit::End::Switch(plan.wait_at_limit,
                                                    [this, key = plan.key](bool on) {
                                                      Act([key, on](const Controller& c) { c.setLimitWait(key, on); });
                                                    }),
                            .enabled = IsFree()});
    }
    for (const auto& app : ValuesOf(plan.apps)) {
      const std::wstring device =
          app.device_name.empty() ? std::wstring(Loc("bot_sessions_another_device")) : InSentence(app.device_name);
      group.rows.push_back(
          {.key = id + "-app-" + app.key,
           .title = Say("plans_gateway_row", InSentence(app.name), device),
           .whole = true,
           .supporting = Loc("plans_gateway_title"),
           // another computer's switch is turned there
           .end = app.here ? kit::End::Switch(app.allowed,
                                              [this, key = plan.key, harness = app.harness](bool on) {
                                                Act([key, harness, on](const Controller& c) {
                                                  c.setAllowed(key, harness, on);
                                                });
                                              })
                           : kit::End::Value(Loc(app.allowed ? "on" : "off")),
           .enabled = IsFree()});
    }
    items.push_back({.key = id + "-card", .part = std::move(group)});
    if ((plan.can_connect || plan.can_replace) && !plan.connect_error.empty()) {
      items.push_back({.key = id + "-cant",
                       .part = kit::Note{PlanErrorWords(plan.connect_error, plan.name, plan.company)}});
    }
    if (plan.apps_warn) {
      items.push_back({.key = id + "-warns",
                       .part = kit::Note{Paragraphs({Say("plans_gateway_warning", InSentence(plan.company)),
                                                     Loc("plans_gateway_recorded")})}});
    }
    if (!shown_->error_id.empty() && shown_->error_plan == plan.key && shown_->error_machine.empty()) {
      items.push_back(ErrorItem(id + "-failed", plan.name, plan.company));
    }
  }

  kit::End PlanEnd(const Plan& plan) {
    if (shown_->step && shown_->step->plan == plan.key && shown_->step->kind == urnet::SidecarPersonalPlanStepSending) {
      return kit::End::Busy(Loc("loading"));
    }
    if (plan.can_connect) {
      const bool isWaiting = plan.state == urnet::SidecarPersonalPlanWaiting;
      return kit::End::Act({.label = Loc(isWaiting ? "plans_sign_in_here" : "plans_connect"),
                            .run = [this, key = plan.key] { Act([key](const Controller& c) { c.connect(key); }); },
                            .enabled = IsFree() && plan.connect_error.empty()});
    }
    std::vector<kit::Action> acts;
    if (plan.can_replace) {
      acts.push_back({.label = Loc("plans_replace"),
                      .run = [this, key = plan.key] { Act([key](const Controller& c) { c.replace(key); }); },
                      .enabled = IsFree() && plan.connect_error.empty()});
    }
    if (plan.can_disconnect) {
      acts.push_back({.label = Loc("plans_disconnect"),
                      .run = [this, key = plan.key] { Act([key](const Controller& c) { c.disconnect(key); }); },
                      .danger = true,
                      .enabled = IsFree()});
    }
    return acts.empty() ? kit::End{} : kit::End::Menu(std::move(acts));
  }

  kit::Item ErrorItem(std::string key, const std::string& name, const std::string& company) {
    return NoticeItem(std::move(key), PlanErrorWords(shown_->error_id, name, company), kit::Tone::Danger,
                      [this] { Act([](const Controller& c) { c.clearError(); }); });
  }

  // ---- the machines of Google AI (T61) ----

  void AddMachine(std::vector<kit::Row>& rows, const Machine& machine, bool isOfPlan) {
    std::vector<std::string> acts;
    if (machine.can_sign_in) acts.push_back(urnet::SidecarPlanMachineSignIn);
    if (machine.can_set_up) acts.push_back(urnet::SidecarPlanMachineSetup);
    if (machine.can_set_sandbox && !isOfPlan) {
      acts.push_back(machine.sandbox ? urnet::SidecarPlanMachineSandboxOff : urnet::SidecarPlanMachineSandboxOn);
    }
    if (machine.can_disconnect) acts.push_back(urnet::SidecarPlanMachineDisconnect);
    std::vector<kit::Action> actions;
    for (const std::string& act : acts) {
      actions.push_back({.label = MachineActWords(act),
                         .run =
                             [this, key = machine.key, act] {
                               Act([key, act](const Controller& c) { c.askMachine(key, act); });
                             },
                         .danger = act == urnet::SidecarPlanMachineDisconnect,
                         .enabled = IsFree()});
    }
    const std::string id = (isOfPlan ? "plan-machine-" : "machine-") + machine.key;
    kit::Row row{.key = id, .title = NameText(machine.name), .whole = true, .supporting = MachineFacts(machine)};
    if (actions.size() == 1) row.end = kit::End::Act(std::move(actions.front()));
    if (1 < actions.size()) row.end = kit::End::Menu(std::move(actions));
    rows.push_back(std::move(row));
    int number = 0;
    for (const auto& limit : ValuesOf(machine.limits)) {
      rows.push_back({.key = id + "-limit-" + std::to_string(++number),
                      .title = FactsLine({NameText(limit.group), NameText(limit.window)}),
                      .whole = true,
                      .supporting = Say("google_plan_remaining", InSentence(ShareText(limit.left_basis_points / 100)),
                                        TimeIn(limit.reset_millis))});
    }
    if (isOfPlan || ValuesOf(machine.models).empty()) return;
    std::vector<hstring> names;
    for (const auto& name : *machine.models) names.push_back(NameText(name));
    rows.push_back({.key = id + "-models", .title = hstring{NamesIn(names)}, .whole = true});
  }

  void DrawMachines() {
    if (!shown_ || !shown_->machines_open) {
      CloseInner();
      search_.clear();
      return;
    }
    OpenInner(kGoogleRow, Loc("google_plan_title"), [this] { Act([](const Controller& c) { c.closeMachines(); }); });
    ShowInner(MachineItems());
  }

  std::vector<kit::Item> MachineItems() {
    const Snapshot& now = *shown_;
    std::vector<kit::Item> items;
    const auto& plans = ValuesOf(now.plans);
    const auto google = std::ranges::find(plans, std::string(urnet::SidecarPersonalPlanGoogle), &Plan::key);
    const bool isHere = google != plans.end() && (now.error_plan == google->key || !now.error_machine.empty());
    if (!now.error_id.empty() && isHere) {
      items.push_back(ErrorItem("machines-failed", google->name, google->company));
    }
    items.push_back(PartReadItem("machines-read", now.machines_read, Words(Loc("google_plan_no_machine"))));
    if (now.machines_read && now.machines_read->state == urnet::SidecarReadContent) {
      items.push_back({.key = "where", .part = kit::SectionTitle{Loc("google_plan_where")}});
      if (kSearchFrom < now.machine_count || !search_.empty()) {
        items.push_back({.key = "search",
                         .part = kit::Search{.name = Loc("burner_search_title"),
                                             .query = winrt::to_hstring(search_),
                                             .changed = [this](std::string words) {
                                               search_ = words;
                                               Act([words](const Controller& c) { c.setMachineQuery(words); });
                                             }}});
      }
      kit::Group group;
      bool misses = false;
      for (const Machine& machine : ValuesOf(now.machines)) {
        AddMachine(group.rows, machine, false);
        misses = misses || (!machine.enclave && (machine.state == urnet::SidecarPlanMachineNotFound ||
                                                 machine.state == urnet::SidecarPlanMachineTooOld));
      }
      items.push_back({.key = "machines", .part = std::move(group)});
      if (now.more_machines) {
        items.push_back({.key = "more-machines",
                         .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"), .run = [this] {
                                                             Act([](const Controller& c) { c.loadMoreMachines(); });
                                                           }}}}});
      }
      if (misses) {
        items.push_back({.key = "install",
                         .part = kit::Group{{{.key = "install-page",
                                              .title = Loc("learn_more"),
                                              .end = kit::End::Go(),
                                              .press = [] { OpenLink(kInstallPage); }}}}});
      }
    }
    items.push_back({.key = "footer", .part = kit::Note{Loc("google_plan_footer")}});
    return items;
  }

  // ---- a step: what is asked or shown on the way of an act ----

  void DrawStep() {
    std::string sheet;
    // while it only waits, the plan's row shows that
    if (shown_ && shown_->step && shown_->step->kind != urnet::SidecarPersonalPlanStepSending) {
      const Step& step = *shown_->step;
      sheet = step.kind + "-" + step.act + "-" + step.plan + step.machine_name;
      if (address_ != step.address) Forget();
      address_ = step.address;
    } else {
      Forget();
    }
    step_.Show(root(), context(), sheet);
  }

  // A code signs in to the person's account: it is kept no longer than the step.
  void Forget() {
    code_.clear();
    address_.clear();
    ++codeFill_;
  }

  SheetParts StepSheet(const Step& step) {
    const std::wstring company = InSentence(step.company);
    const std::wstring plan = InSentence(step.plan_name);
    SheetParts sheet{.title = NameText(step.machine_name.empty() ? step.plan_name : step.machine_name)};
    if (step.changed) sheet.items.push_back(MessageItem("changed", Loc("agent_prefs_moved")));
    const auto say = [&sheet](std::string key, const hstring& text) {
      sheet.items.push_back({.key = std::move(key), .part = kit::Words{text}});
    };
    // what a company or its programs will see is agreed to once it was in view
    const auto agrees = [&] {
      sheet.action.agrees = true;
      sheet.asked = step.kind + "\n" + step.act + "\n" + step.plan + "\n" + step.text;
      for (const auto* lines : {&step.exposed_lines, &step.private_lines}) {
        for (const std::string& line : ValuesOf(*lines)) sheet.asked += "\n" + line;
      }
    };
    const auto goesOn = [&](const hstring& label, bool isDanger = false) {
      sheet.action = {.label = label,
                      .run = [this, revision = step.revision] {
                        Act([revision](const Controller& c) { c.proceed(revision); });
                      },
                      .danger = isDanger};
    };
    if (step.kind == urnet::SidecarPersonalPlanStepConfirm) {
      if (step.act == urnet::SidecarPersonalPlanReplace) {
        sheet.title = Say("plans_replace_title", plan);
        say("asks", Say("plans_replace_body", company));
        goesOn(Loc("plans_replace"));
      } else if (step.act == urnet::SidecarPersonalPlanDisconnect) {
        sheet.title = Say("plans_disconnect_title", plan);
        say("asks", Say("plans_disconnect_body", company));
        goesOn(Loc("plans_disconnect"), true);
      } else if (step.act == urnet::SidecarPersonalPlanAllow) {
        sheet.title = NameText(step.plan_name);
        say("asks", step.text.empty() ? Say("plans_gateway_warning", company) : NameText(step.text));
        goesOn(Loc("continue_txt"));
        agrees();
      } else {
        const bool isSetup = step.act == urnet::SidecarPlanMachineSetup;
        say("asks", step.text.empty() ? Loc(isSetup ? "google_plan_setup_warning" : "google_plan_footer")
                                      : NameText(step.text));
        goesOn(MachineActWords(step.act), step.act == urnet::SidecarPlanMachineDisconnect);
      }
    } else if (step.kind == urnet::SidecarPersonalPlanStepNotice) {
      sheet.title = NameText(step.plan_name);
      say("asks", step.text.empty() ? Loc("plans_grok_notice") : NameText(step.text));
      goesOn(Loc("continue_txt"));
      agrees();
    } else if (step.kind == urnet::SidecarPersonalPlanStepAccount) {
      sheet.title = Say("plans_replace_title", plan);
      say("asks", Say("plans_disconnect_body", company));
      say("from", Say("plans_change_from", InSentence(step.account)));
      say("to", Say("plans_change_to", InSentence(step.new_account)));
      goesOn(Loc("plans_replace"), true);
    } else if (step.kind == urnet::SidecarPersonalPlanStepDisclosure) {
      AddDisclosure(sheet.items, step);
      goesOn(Say("plans_continue_to", company));
      agrees();
    } else if (step.kind == urnet::SidecarPersonalPlanStepBrowser) {
      say("asks", Say("plans_signing_in_browser", company));
      if (step.sign_in_page_id != urnet::SidecarSignInPageNone) {
        sheet.items.push_back(
            {.key = "again", .part = kit::Actions{.actions = {OpenSignInPageAgain([this] {
                               Act([](const Controller& c) { c.openPageAgain(); });
                             })}}});
      }
    } else if (step.kind == urnet::SidecarPersonalPlanStepCode) {
      AddCode(sheet.items, step);
    } else {
      AddRelay(sheet, step);
    }
    return sheet;
  }

  // What the plan's company would see, whole, in the core's own words.
  static void AddDisclosure(std::vector<kit::Item>& items, const Step& step) {
    items.push_back({.key = "summary", .part = kit::Words{NameText(step.text)}});
    const auto lines = [&items](const char* key, const hstring& title, const std::optional<urnet::StringList>& list) {
      if (ValuesOf(list).empty()) return;
      items.push_back({.key = std::string(key) + "-title", .part = kit::SectionTitle{title}});
      int number = 0;
      for (const auto& line : *list) {
        items.push_back({.key = std::string(key) + "-" + std::to_string(++number), .part = kit::Words{NameText(line)}});
      }
    };
    lines("exposed", Loc("support_exposed"), step.exposed_lines);
    lines("kept", Loc("support_private"), step.private_lines);
  }

  // A code to type at the company's address, in any browser.
  void AddCode(std::vector<kit::Item>& items, const Step& step) {
    items.push_back({.key = "asks", .part = kit::Words{Say("plans_device_code", InSentence(PathText(step.address)))}});
    const hstring code = LeftToRight(std::wstring{winrt::to_hstring(step.code)});
    items.push_back({.key = "code", .part = kit::Words{code, kit::WordsUse::Figure}});
    if (0 < step.expire_millis) {
      items.push_back(
          {.key = "ends", .part = kit::Note{FactsLine({Loc("expires"), DateTimeText(step.expire_millis)})}});
    }
    items.push_back({.key = "acts",
                     .part = kit::Actions{.actions = {OpensAction(step.address), CopiesAction(step.code)}}});
  }

  // The sign-in of another machine: its address opens here, and the code that Google shows
  // goes back to it.
  void AddRelay(SheetParts& sheet, const Step& step) {
    sheet.items.push_back({.key = "asks", .part = kit::Words{Loc("google_plan_open_signin")}});
    sheet.items.push_back({.key = "address", .part = kit::Words{winrt::to_hstring(step.address), kit::WordsUse::Code}});
    sheet.items.push_back({.key = "acts",
                           .part = kit::Actions{.actions = {OpensAction(step.address), CopiesAction(step.address)}}});
    const auto send = [this] {
      if (code_.find_first_not_of(" \t\r\n") == std::string::npos) return;
      Act([code = code_](const Controller& c) { c.sendCode(code); });
      code_.clear();
      ++codeFill_;
      DrawStep();
    };
    sheet.items.push_back({.key = "answer",
                           .part = kit::Field{.label = Loc("google_plan_paste"),
                                              .fill = codeFill_,
                                              .secret = true,
                                              .edited =
                                                  [this](std::string text) {
                                                    const bool had = !code_.empty();
                                                    code_ = std::move(text);
                                                    // the button waits for a code
                                                    if (had == code_.empty()) DrawStep();
                                                  },
                                              .entered = send}});
    sheet.action = {.label = Loc("done"), .run = send, .enabled = !code_.empty()};
  }

  static kit::Action OpensAction(const std::string& address) {
    return {.label = Loc("google_plan_open"), .run = [address] { OpenLink(address); }};
  }
  kit::Action CopiesAction(const std::string& text) {
    return {.label = Loc("copy"), .run = [this, text] { Copy(winrt::to_hstring(text), true); }};
  }

  std::optional<Snapshot> shown_;
  bool toGoogle_ = false;
  // the key to open once they are read, "" to add one
  std::optional<std::string> toKey_;
  ControllerHolder<ProviderKeys::Controller, ProviderKeys::Snapshot>* keysHolder_ = nullptr;
  // the page of theirs that is open, the row it is about, and what it asks
  std::string keysPage_;
  std::string keysRow_;
  std::shared_ptr<settings::AskedPage> asked_;
  std::string search_;
  // what the person pastes, for the sign-in at address_
  std::string code_;
  std::string address_;
  int64_t codeFill_ = 0;
  ProviderKeys keys_;
  // last, so they close while what they draw still stands
  OneSheet keySheet_;
  OneSheet step_;
};

// ---- previews ------------------------------------------------------------------

Plan SamplePlan(const char* id, const char* name, const char* company, const char* state) {
  Plan plan;
  plan.key = id;
  plan.name = name;
  plan.company = company;
  plan.state = state;
  return plan;
}

Machine SampleMachine(const char* id, const char* name, const char* state) {
  Machine machine;
  machine.key = id;
  machine.name = name;
  machine.state = state;
  machine.version = "1.4";
  return machine;
}

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  Plan chat = SamplePlan(urnet::SidecarPersonalPlanChatGpt, "ChatGPT", "OpenAI", urnet::SidecarPersonalPlanLimited);
  chat.account = "dana@example.com";
  chat.reset_millis = 1'766'020'000'000;
  chat.can_replace = chat.can_disconnect = chat.apps_warn = true;
  urnet::SidecarPersonalPlanAppRow here;
  here.key = "here";
  here.harness = "example-code";
  here.name = "Example Code";
  here.device_name = "office-pc";
  here.here = here.allowed = true;
  urnet::SidecarPersonalPlanAppRow there = here;
  there.key = "there";
  there.device_name.clear();
  there.here = there.allowed = false;
  chat.apps = {here, there};
  Plan grok = SamplePlan(urnet::SidecarPersonalPlanGrok, "Grok", "xAI", urnet::SidecarPersonalPlanNotConnected);
  grok.can_connect = true;
  Plan google = SamplePlan(urnet::SidecarPersonalPlanGoogle, "Google AI", "Google", urnet::SidecarPersonalPlanActive);
  google.can_connect = true;
  Machine office = SampleMachine("office", "office-pc", urnet::SidecarPlanMachineSignedIn);
  office.account = "dana@example.com";
  office.plan = "Pro";
  urnet::SidecarPlanLimitRow limit;
  limit.group = "Large models";
  limit.window = "5 h";
  limit.left_basis_points = 6'240;
  limit.reset_millis = 1'766'020'000'000;
  office.limits = {limit};
  office.can_disconnect = office.can_set_sandbox = office.sandbox = true;
  office.models = {"Example Large", "Example Fast"};
  google.machines = {office};
  now.plans = {chat, grok, google};
  return now;
}

Snapshot SampleMachines() {
  Snapshot now = Sample();
  now.machines_open = true;
  now.machines_read = SampleRead(urnet::SidecarReadContent);
  Machine missing = SampleMachine("laptop", "Dana's laptop", urnet::SidecarPlanMachineNotFound);
  missing.version.clear();
  Machine cloud = SampleMachine("cloud", "nightly-checks", urnet::SidecarPlanMachineRestarted);
  cloud.enclave = cloud.can_sign_in = true;
  now.machines = {now.plans->back().machines->front(), missing, cloud};
  now.machine_count = 3;
  return now;
}

Snapshot SampleStep(const char* kind, const char* act) {
  Snapshot now = Sample();
  now.step.emplace();
  now.step->revision = "r1";
  now.step->kind = kind;
  now.step->act = act;
  now.step->plan = urnet::SidecarPersonalPlanGrok;
  now.step->plan_name = "Grok";
  now.step->company = "xAI";
  return now;
}

}  // namespace

void AddPlans(Areas& areas) {
  areas.AddScreen("A6", [](const ScreenContext& context) {
    auto screen = std::make_shared<PlansScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<PlansScreen>(std::move(sample)),
                            .at = {{"A6", ""}}});
  };
  for (KeySample& sample : KeySamples()) {
    areas.AddPreview(sample.name, {.section = Section::Account,
                                   .detail = [keys = std::move(sample.snapshot)](const ScreenContext& context) {
                                     auto screen = std::make_shared<PlansScreen>(context);
                                     screen->ShowKeysSample(Sample(), keys);
                                     return screen;
                                   },
                                   .at = {{"A6", ""}}});
  }
  add("own-plans", Sample());
  add("own-plans-machines", SampleMachines());
  Snapshot disclosure = SampleStep(urnet::SidecarPersonalPlanStepDisclosure, urnet::SidecarPersonalPlanConnect);
  disclosure.step->text = "xAI's models work for your agents under your own plan.";
  disclosure.step->exposed_lines = {"xAI reads what your agents send and answer.", "xAI sees when your agents work."};
  disclosure.step->private_lines = {"Your files stay on your devices until an agent sends them."};
  add("own-plans-disclosure", std::move(disclosure));
  Snapshot code = SampleStep(urnet::SidecarPersonalPlanStepCode, urnet::SidecarPersonalPlanConnect);
  code.step->address = "https://accounts.example.com/device";
  code.step->code = "KQWM-7RTX";
  code.step->expire_millis = 1'766'000'900'000;
  add("own-plans-code", std::move(code));
  Snapshot relay = SampleMachines();
  relay.step = SampleStep(urnet::SidecarPersonalPlanStepRelay, urnet::SidecarPlanMachineSignIn).step;
  relay.step->machine_name = "nightly-checks";
  relay.step->address = "https://accounts.example.com/o/oauth2/auth?client_id=example&response_type=code&scope=openid";
  add("own-plans-relay", std::move(relay));
  Snapshot disconnect = SampleStep(urnet::SidecarPersonalPlanStepConfirm, urnet::SidecarPersonalPlanDisconnect);
  disconnect.step->plan = urnet::SidecarPersonalPlanChatGpt;
  disconnect.step->plan_name = "ChatGPT";
  disconnect.step->company = "OpenAI";
  add("own-plans-disconnect", std::move(disconnect));
}

}  // namespace urnw::sidecar::bot
