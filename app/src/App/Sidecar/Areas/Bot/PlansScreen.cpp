// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/PlansScreen.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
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
using Step = urnet::SidecarPersonalPlanStep;

constexpr char kKey[] = "key";

std::wstring TimeIn(int64_t atMillis) { return InSentence(DateTimeText(atMillis)); }

// Where a plan stands and since when, "" for one that nobody signed in to and one in use.
hstring PlanStateWords(const Plan& plan) {
  const std::wstring company = InSentence(plan.company);
  if (plan.state == urnet::SidecarPersonalPlanLimited) {
    if (0 < plan.reset_millis) return Say("plans_limit_resets", TimeIn(plan.reset_millis));
    return RowLines({Say("plans_limit_unknown", company),
                     0 < plan.retry_millis ? Say("plans_retry_at", company, TimeIn(plan.retry_millis)) : hstring{}});
  }
  if (plan.state == urnet::SidecarPersonalPlanRejected) return Loc("plans_rejected");
  if (plan.state == urnet::SidecarPersonalPlanNotEligible) return Say("plans_not_eligible", company);
  if (plan.state == urnet::SidecarPersonalPlanRefused) return Say("plans_company_refused", company);
  if (plan.state == urnet::SidecarPersonalPlanOff) return Loc("plans_off");
  // xAI's own word on it, before the person signs in
  if (plan.state == urnet::SidecarPersonalPlanNotConnected && plan.key == urnet::SidecarPersonalPlanGrok) {
    return Loc("plans_grok_notice");
  }
  return {};
}

// Why an act wasn't done, or can't be.
hstring PlanErrorWords(const std::string& errorId, const std::string& name, const std::string& company) {
  if (errorId == urnet::SidecarPersonalPlanErrorReplaced) return Loc("sign_in_replaced");
  if (errorId == urnet::SidecarPersonalPlanErrorOtherDevice) return Loc("plans_connect_computer");
  if (errorId == urnet::SidecarPersonalPlanErrorNoReturn) return Loc("plans_error_no_return");
  if (errorId == urnet::SidecarPersonalPlanErrorCompanyRefused) {
    return Say("plans_company_refused", InSentence(company));
  }
  if (errorId == urnet::SidecarPersonalPlanErrorNotEligible) return Say("plans_not_eligible", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorNoPermission) return Loc("plans_error_no_permission");
  if (errorId == urnet::SidecarPersonalPlanErrorLimited) return Loc("plans_error_limited");
  if (errorId == urnet::SidecarPersonalPlanErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarPersonalPlanErrorChanged) return Loc("agent_prefs_moved");
  if (errorId == urnet::SidecarPersonalPlanErrorExpired) return Loc("plans_error_expired");
  if (errorId == urnet::SidecarPersonalPlanErrorDenied) return Say("plans_error_denied", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorClosed) return Say("plans_error_closed", InSentence(company));
  if (errorId == urnet::SidecarPersonalPlanErrorOff) return Loc("plans_off");
  if (errorId == urnet::SidecarPersonalPlanErrorNotEnded) return Say("plans_error_not_ended", InSentence(company));
  return Say("plans_refused", InSentence(name));
}

class PlansScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PlansScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("account_plans")),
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
              [this](const std::string&) { Act([](const Controller& c) { c.cancel(); }); }) {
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
    items.push_back({.key = "this-device", .part = kit::Note{Loc("plans_this_device")}});
    items.push_back({.key = "free", .part = kit::Note{Loc("plans_free")}});
    for (const Plan& plan : ValuesOf(shown_->plans)) AddPlan(items, plan);
    if (ValuesOf(shown_->plans).empty()) items.push_back(MessageItem("none", Loc("plans_none")));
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

  // The page of a key stands over the plans.
  void DrawInner() {
    std::optional<ProviderKeys::Page> page = keys_.Open();
    if (!page) {
      if (!std::exchange(keysPage_, {}).empty()) CloseInner();
      asked_.reset();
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

  // Whose it is and how it stands, what to do about it, then what a connected one may do.
  void AddPlan(std::vector<kit::Item>& items, const Plan& plan) {
    const std::string id = "plan-" + plan.key;
    std::vector<kit::Action> acts = PlanActs(plan);
    // One in use needs nothing: what can be done about it waits in its menu. Else it is asked for.
    const bool inRow = plan.state == urnet::SidecarPersonalPlanActive || plan.state == urnet::SidecarPersonalPlanOff;
    kit::Group group;
    kit::Row row{.key = id,
                 .title = NameText(plan.name),
                 .pill = TierPill(plan.tier_id),
                 .supporting = RowLines({NameText(plan.account), PlanStateWords(plan)})};
    if (shown_->step && shown_->step->plan == plan.key && shown_->step->kind == urnet::SidecarPersonalPlanStepSending) {
      row.end = kit::End::Busy(Loc("loading"));
    } else if (inRow && !acts.empty()) {
      row.end = kit::End::Menu(std::exchange(acts, {}));
    }
    group.rows.push_back(std::move(row));
    if (plan.can_set_background) {
      group.rows.push_back({.key = id + "-background",
                            .title = Loc("plans_background"),
                            .whole = true,
                            .end = kit::End::Switch(plan.background,
                                                    [this, key = plan.key](bool on) {
                                                      Act([key, on](const Controller& c) { c.setBackground(key, on); });
                                                    }),
                            .enabled = IsFree()});
    }
    if (plan.can_set_limit_wait) {
      group.rows.push_back({.key = id + "-wait",
                            .title = Loc("plans_wait_limit"),
                            .whole = true,
                            .end = kit::End::Switch(plan.wait_at_limit,
                                                    [this, key = plan.key](bool on) {
                                                      Act([key, on](const Controller& c) { c.setLimitWait(key, on); });
                                                    }),
                            .enabled = IsFree()});
    }
    items.push_back({.key = id + "-card", .part = std::move(group)});
    if (!acts.empty()) items.push_back({.key = id + "-acts", .part = kit::Actions{.actions = std::move(acts)}});
    if (const hstring cant = CantConnect(plan); !cant.empty()) {
      items.push_back({.key = id + "-cant", .part = kit::Note{cant}});
    }
    if (!shown_->error_id.empty() && shown_->error_plan == plan.key) {
      items.push_back(ErrorItem(id + "-failed", plan.name, plan.company));
    }
    AddApps(items, plan, id);
  }

  // Why nothing here signs in to it. Once: its state may say the same.
  static hstring CantConnect(const Plan& plan) {
    if (plan.connect_error.empty() || plan.can_connect || plan.can_sign_in_again) return {};
    const hstring words = PlanErrorWords(plan.connect_error, plan.name, plan.company);
    return words == PlanStateWords(plan) ? hstring{} : words;
  }

  // The programs of this computer that may work on it, by the person's leave alone.
  void AddApps(std::vector<kit::Item>& items, const Plan& plan, const std::string& id) {
    kit::Group apps;
    for (const auto& app : ValuesOf(plan.apps)) {
      apps.rows.push_back({.key = id + "-app-" + app.key,
                           .title = NameText(app.name),
                           .whole = true,
                           .end = kit::End::Switch(app.allowed,
                                                   [this, key = plan.key, harness = app.harness](bool on) {
                                                     Act([key, harness, on](const Controller& c) {
                                                       c.setAllowed(key, harness, on);
                                                     });
                                                   }),
                           .enabled = IsFree()});
    }
    if (!apps.rows.empty()) {
      items.push_back({.key = id + "-apps-title", .part = kit::SectionTitle{Loc("plans_gateway_title")}});
      items.push_back({.key = id + "-apps", .part = std::move(apps)});
    }
    if (plan.apps_warn) {
      items.push_back({.key = id + "-warns",
                       .part = kit::Note{Paragraphs({Say("plans_gateway_warning", InSentence(plan.company)),
                                                     Loc("plans_gateway_recorded")})}});
    }
  }

  // The row says what can be done; the first is the one that helps most.
  std::vector<kit::Action> PlanActs(const Plan& plan) {
    std::vector<kit::Action> acts;
    const auto add = [&](const hstring& label, void (Controller::*act)(const std::string&) const, bool danger = false) {
      acts.push_back({.label = label,
                      .run = [this, key = plan.key, act] { Act([key, act](const Controller& c) { (c.*act)(key); }); },
                      .danger = danger,
                      .enabled = IsFree()});
    };
    if (!plan.usage_url.empty()) {
      acts.push_back({.label = Loc("plans_manage_usage"), .run = [url = plan.usage_url] { OpenLink(url); }});
    }
    if (plan.can_connect) {
      add(plan.known_account.empty() ? Loc("plans_connect") : Say("plans_continue_as", InSentence(plan.known_account)),
          &Controller::connect);
    }
    if (plan.can_sign_in_again) add(Loc("plans_sign_in_again"), &Controller::connect);
    if (plan.can_try_again) add(Loc("plans_try_again"), &Controller::tryAgain);
    if (plan.can_use_another) add(Loc("plans_use_another"), &Controller::connectAnother);
    if (plan.can_disconnect) add(Loc("plans_disconnect"), &Controller::disconnect, true);
    return acts;
  }

  kit::Item ErrorItem(std::string key, const std::string& name, const std::string& company) {
    return NoticeItem(std::move(key), PlanErrorWords(shown_->error_id, name, company), kit::Tone::Danger,
                      [this] { Act([](const Controller& c) { c.clearError(); }); });
  }

  // ---- a step: what is asked or shown on the way of an act ----

  void DrawStep() {
    std::string sheet;
    // while it only waits, the plan's row shows that
    if (shown_ && shown_->step && shown_->step->kind != urnet::SidecarPersonalPlanStepSending) {
      const Step& step = *shown_->step;
      sheet = step.kind + "-" + step.act + "-" + step.plan;
    }
    step_.Show(root(), context(), sheet);
  }

  SheetParts StepSheet(const Step& step) {
    const std::wstring company = InSentence(step.company);
    const std::wstring plan = InSentence(step.plan_name);
    SheetParts sheet{.title = NameText(step.plan_name)};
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
      if (step.act == urnet::SidecarPersonalPlanBackground) {
        sheet.title = Say("plans_background_title", plan);
        say("asks", Say("plans_background_body", plan));
        goesOn(Loc("plans_background_allow"));
        agrees();
      } else {
        sheet.title = Say("plans_disconnect_title", plan);
        say("asks", Say("plans_disconnect_body", company));
        goesOn(Loc("plans_disconnect"), true);
      }
    } else if (step.kind == urnet::SidecarPersonalPlanStepNotice) {
      // the core's words, whole: a company's own, or what an app's use of the plan can cost
      say("asks", NameText(step.text));
      goesOn(step.act == urnet::SidecarPersonalPlanAllow ? Loc("hotspot_proxy_allow") : Say("plans_continue_to", company));
      agrees();
    } else if (step.kind == urnet::SidecarPersonalPlanStepAccount) {
      say("from", Say("plans_change_from", InSentence(step.account)));
      say("to", Say("plans_change_to", InSentence(step.new_account)));
      goesOn(Loc("plans_use_another"));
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
    } else if (step.kind == urnet::SidecarPersonalPlanStepConnected) {
      say("done", Say("plans_connected", plan));
      sheet.leave = Loc("plans_connected_done");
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

  static kit::Action OpensAction(const std::string& address) {
    return {.label = Loc("migration_bar_open"), .run = [address] { OpenLink(address); }};
  }
  kit::Action CopiesAction(const std::string& text) {
    return {.label = Loc("copy"), .run = [this, text] { Copy(winrt::to_hstring(text), true); }};
  }

  std::optional<Snapshot> shown_;
  // the key to open once they are read, "" to add one
  std::optional<std::string> toKey_;
  ControllerHolder<ProviderKeys::Controller, ProviderKeys::Snapshot>* keysHolder_ = nullptr;
  // the page of theirs that is open, the row it is about, and what it asks
  std::string keysPage_;
  std::string keysRow_;
  std::shared_ptr<settings::AskedPage> asked_;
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

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  Plan chat = SamplePlan(urnet::SidecarPersonalPlanChatGpt, "ChatGPT", "OpenAI", urnet::SidecarPersonalPlanLimited);
  chat.account = "dana@example.com";
  chat.reset_millis = 1'766'020'000'000;
  chat.usage_url = "https://example.com/usage";
  chat.can_try_again = chat.can_use_another = chat.can_disconnect = true;
  chat.can_set_limit_wait = chat.can_set_background = chat.background = chat.apps_warn = true;
  urnet::SidecarPersonalPlanAppRow app;
  app.key = "1";
  app.harness = "example-code";
  app.name = "Example Code";
  app.allowed = true;
  chat.apps = {app};
  Plan grok = SamplePlan(urnet::SidecarPersonalPlanGrok, "Grok", "xAI", urnet::SidecarPersonalPlanNotConnected);
  grok.can_connect = true;
  now.plans = {chat, grok};
  return now;
}

Snapshot SampleStates() {
  Snapshot now = Sample();
  Plan& chat = now.plans->front();
  chat.state = urnet::SidecarPersonalPlanActive;
  chat.usage_url.clear();
  chat.can_try_again = false;
  Plan& grok = now.plans->back();
  grok.state = urnet::SidecarPersonalPlanNotEligible;
  grok.account = "dana@example.com";
  grok.can_connect = false;
  grok.can_try_again = grok.can_use_another = grok.can_disconnect = true;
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
  add("own-plans-in-use", SampleStates());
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
  Snapshot background = SampleStep(urnet::SidecarPersonalPlanStepConfirm, urnet::SidecarPersonalPlanBackground);
  add("own-plans-background", std::move(background));
  add("own-plans-connected", SampleStep(urnet::SidecarPersonalPlanStepConnected, urnet::SidecarPersonalPlanConnect));
  Snapshot disconnect = SampleStep(urnet::SidecarPersonalPlanStepConfirm, urnet::SidecarPersonalPlanDisconnect);
  disconnect.step->plan = urnet::SidecarPersonalPlanChatGpt;
  disconnect.step->plan_name = "ChatGPT";
  disconnect.step->company = "OpenAI";
  add("own-plans-disconnect", std::move(disconnect));
}

}  // namespace urnw::sidecar::bot
