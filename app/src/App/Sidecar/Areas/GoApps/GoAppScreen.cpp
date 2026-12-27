// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppScreen.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/GoApps/GoAppLogScreen.h"
#include "Sidecar/Areas/GoApps/GoAppPage.h"
#include "Sidecar/Areas/GoApps/GoAppRules.h"
#include "Sidecar/Areas/GoApps/GoAppSamples.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

namespace {

using Log = urnet::SidecarGoAppLogSnapshot;
using LogController = urnet::SidecarGoAppLogViewController;

kit::End OutcomeEnd(const std::string& id) {
  if (id == urnet::SidecarGoAppActRefused) return kit::End::Status(kit::Dot::Failed, Loc("go_app_refused"));
  if (id == urnet::SidecarGoAppActWaiting) return kit::End::Status(kit::Dot::Waiting, Loc("program_status_waiting"));
  if (id == urnet::SidecarGoAppActFailed) return kit::End::Status(kit::Dot::Failed, Loc("program_status_failed"));
  if (id == urnet::SidecarGoAppActUncertain) return kit::End::Status(kit::Dot::Waiting, Loc("go_app_uncertain"));
  return {};
}

class GoAppScreen final : public GoAppPage {
 public:
  explicit GoAppScreen(const ScreenContext& context) : GoAppPage(context, Loc("go_apps_title")) {}

  void OpenLog() {
    log_ = &Hold<LogController, Log>(
        [key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openGoAppLogViewController(api, key);
        },
        [this](const Log* log) { DrawLog(log); });
  }
  void ShowLogSample(const Log& log) { DrawLog(&log); }
  void ShowPublish(const std::string& questionKey) { OpenPublish(questionKey); }
  void ShowBudget() { OpenBudget(); }

  bool FocusRow(const Route& closed) override { return Screen::FocusRow({closed.screen, ""}); }

 protected:
  void AddParts(std::vector<kit::Item>& items, const Snapshot& now) override {
    FollowLog(now);
    AddAsks(items, now);
    AddRuns(items, now);
    AddAddresses(items, now);
    if (now.file && now.file->has_hole) items.push_back(HoleItem(now));
    AddLog(items, now);
    AddMay(items, now);
    AddSource(items, now);
    AddActs(items, now);
  }

  std::vector<kit::Action> MenuOf(const Snapshot& now) override {
    // the first build is the page's button, and what a build does and finds shows at Source
    if (!now.can_build || !now.file || now.primary_id == urnet::SidecarGoAppDoBuild) return {};
    return {BuildAgain()};
  }

  // Stop works at once, on every device that runs it.
  kit::Action ActOf(const Snapshot& now) override {
    if (now.primary_id == urnet::SidecarGoAppDoStop) {
      return {.label = Loc("bot_run_stop"),
              .run = [this] { Stop(""); },
              .danger = true,
              .enabled = now.can_stop,
              .busy = now.stopping,
              .plain = true};
    }
    if (now.primary_id == urnet::SidecarGoAppDoRun) return RunAction(now);
    if (now.primary_id == urnet::SidecarGoAppDoBuild) return BuildAction(now);
    return {};
  }

 private:
  // ---- what waits for the person, before anything that is only told ----

  void AddAsks(std::vector<kit::Item>& items, const Snapshot& now) {
    for (const auto& question : ValuesOf(now.questions)) AddQuestion(items, now, question);
    for (const auto& run : ValuesOf(now.runs)) {
      if (!run.idle) continue;
      items.push_back(
          {.key = "idle:" + run.device_id,
           .part = kit::Attention{
               .title = Loc("go_app_still_needed"),
               .text = run.this_device ? Loc("go_app_still_needed_body")
                                       : Say("go_app_still_needed_on", InSentence(run.device_name)),
               .actions = {{.label = Loc("go_app_keep_running"),
                            .run =
                                [this, id = run.device_id] { Act([id](const Controller& c) { c.keepRunning(id); }); },
                            .enabled = idle()},
                           {.label = Loc("bot_run_stop"),
                            .run = [this, id = run.device_id] { Stop(id); },
                            .danger = true,
                            .enabled = now.can_stop}}}});
    }
  }

  // Its name first, then the thing, then the answers: No first, as an approval has Deny.
  // More than one way to say yes are a row each.
  void AddQuestion(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarGoAppQuestion& question) {
    const bool publish = question.kind_id == urnet::SidecarGoAppAskPublish;
    const bool enabled = question.can_answer && idle();
    const std::string key = "question:" + question.key;
    const std::string area = question.area ? question.area->id : std::string();
    std::vector<hstring> text;
    if (!question.device_name.empty()) text.push_back(Say("go_app_asks_on", InSentence(question.device_name)));
    // what the thing is, where the question doesn't say it
    if (!publish && area != urnet::SidecarGoAppAreaEvs && area != urnet::SidecarGoAppAreaMail) {
      text.push_back(GoAppAreaWords(question.area));
    }
    if (!question.approval_id.empty()) {
      text.push_back(Loc("go_app_publish_left"));
    } else if (!question.can_answer) {
      text.push_back(Say("go_app_asks_offline", InSentence(question.device_name)));
    }
    kit::Attention card{.title = GoAppAskWords(now.name, question), .text = Paragraphs(text)};
    const auto answers = [this, key = question.key, digest = question.digest](const std::string& id) {
      return [this, key, digest, id] { Act([=](const Controller& c) { c.answer(key, digest, id); }); };
    };
    const kit::Action deny{.label = publish ? Loc("go_app_dont_publish") : Loc("go_app_dont_allow"),
                           .run = answers(urnet::SidecarGoAppAccessDeny),
                           .enabled = enabled};
    if (!question.approval_id.empty()) {
      card.actions = {{.label = Loc("bot_thr_review"), .run = [this] {
                         context().follow(Section::Account, {{"settings"}, {"pending_approvals"}});
                       }}};
      items.push_back({.key = key, .part = std::move(card)});
      return;
    }
    card.equal = true;
    if (publish) {
      // who may open it, and for how long, is chosen first
      card.actions = {deny,
                      {.label = Loc("bot_thr_review"),
                       .run = [this, id = question.key] { OpenPublish(id); },
                       .enabled = enabled}};
      items.push_back({.key = key, .part = std::move(card)});
      return;
    }
    const auto& ids = ValuesOf(question.access_ids);
    if (ids.size() <= 2) {
      card.actions = {deny};
      for (const std::string& id : ids) {
        if (id != urnet::SidecarGoAppAccessDeny) {
          card.actions.push_back({.label = GoAppAccessWords(id), .run = answers(id), .enabled = enabled});
        }
      }
      items.push_back({.key = key, .part = std::move(card)});
      return;
    }
    items.push_back({.key = key, .part = std::move(card)});
    const bool busy = Makes(urnet::SidecarGoAppDoAnswer) && now.making_key == question.key;
    kit::Group rows;
    for (const std::string& id : ids) {
      rows.rows.push_back({.key = key + ":" + id,
                           .title = GoAppAccessWords(id),
                           .whole = true,
                           .end = busy ? kit::End{} : kit::End::Go(),
                           .enabled = enabled,
                           .press = answers(id)});
    }
    items.push_back({.key = key + "-answers", .part = std::move(rows)});
  }

  // ---- where it runs and how that goes ----

  void AddRuns(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& runs = ValuesOf(now.runs);
    const bool several = 1 < std::ranges::count(runs, true, &urnet::SidecarGoAppRun::can_stop);
    kit::Group group;
    if (runs.empty()) group.rows.push_back({.key = "state", .title = GoAppStateWords(now.state_id)});
    for (const auto& run : runs) group.rows.push_back(RunRow(now, run, several));
    items.push_back({.key = "now", .part = std::move(group)});
    for (const auto& run : runs) {
      if (!run.slow) continue;
      items.push_back({.key = "slow:" + run.device_id,
                       .part = kit::Note{run.this_device || run.device_name.empty()
                                             ? Loc("go_app_slow_here")
                                             : Say("go_app_slow", InSentence(run.device_name))}});
    }
    AddCannotBuild(items, now);
    if (now.build && !now.build->phase_id.empty()) AddPhase(items, now);
    if (now.can_run_on) {
      items.push_back({.key = "run-on",
                       .part = kit::Group{{{.key = "run-on",
                                            .title = GoAppRunOnWords(now.runs_here),
                                            .end = kit::End::Go(),
                                            .press = [this] { OpenPlaces(true); }}}}});
    }
    if (!now.agent_name.empty()) {
      items.push_back({.key = "agent", .part = kit::Note{Say("go_app_built_by", InSentence(now.agent_name))}});
    }
    if (!now.goes_on_without) return;
    const std::wstring others = NamesInSentence(now.other_names);
    items.push_back({.key = "goes-on", .part = kit::Note{Say("go_app_goes_on", others)}});
    if (now.data_here) items.push_back({.key = "data-here", .part = kit::Note{Say("go_app_data_here", others)}});
  }

  // One device. Where more than one can be stopped, each has its own Stop. A change of
  // what it does there is read out, and its log never is.
  kit::Row RunRow(const Snapshot& now, const urnet::SidecarGoAppRun& run, bool several) {
    const hstring state = GoAppRunWords(run);
    const bool stops = several && run.can_stop;
    const bool away = run.seen_at_millis != 0;
    return {.key = "run:" + run.device_id,
            .title = GoAppDeviceName(run.device_name, run.this_device),
            .supporting = FactsLine({stops ? state : hstring{},
                                     run.place_id == urnet::SidecarGoAppPlaceEnclave ? Loc("programs_place_enclave") : hstring{},
                                     away ? GoAppSeenWords(run.seen_at_millis) : ClockText(run.since_millis),
                                     NameText(run.error_text)}),
            .end = stops ? kit::End::Act({.label = Loc("bot_run_stop"),
                                          .run = [this, id = run.device_id] { Stop(id); },
                                          .danger = true,
                                          .enabled = now.can_stop})
                         : kit::End::Status(GoAppDot(run.state_id, away), state),
            .says = state};
  }

  // Each address whole, with who may open it.
  void AddAddresses(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& addresses = ValuesOf(now.addresses);
    if (addresses.empty()) return;
    kit::Group group;
    for (const auto& address : addresses) {
      group.rows.push_back(
          {.key = "address:" + address.host,
           .title = PathText(address.host),
           .whole = true,
           .supporting = FactsLine({GoAppAudienceWords(address.audience_id), GoAppUntilWords(address.expires_at_millis)}),
           .end = kit::End::Menu(
               {{.label = Loc("crypto_invoice_copy_address"),
                 .run = [this, url = address.url] { Copy(winrt::to_hstring(url)); }},
                {.label = Loc("widget_open"), .run = [url = address.url] { OpenLink(url); }}})});
    }
    items.push_back({.key = "addresses", .part = std::move(group)});
    if (std::ranges::any_of(addresses, &urnet::SidecarGoAppAddress::strangers)) {
      items.push_back({.key = "strangers", .part = kit::Note{Loc("go_app_strangers")}});
    }
  }

  // ---- its last lines ----

  // the next controller of the log begins with this device
  void OnLeavingSidecar() override {
    GoAppPage::OnLeavingSidecar();
    logDevice_.clear();
  }
  // On which device its log is, the page's snapshot says; "" is this one.
  void FollowLog(const Snapshot& now) {
    if (!log_ || std::exchange(logDevice_, now.log_device_id) == now.log_device_id) return;
    log_->Act([id = now.log_device_id](const LogController& c) { c.setDevice(id); });
  }
  void DrawLog(const Log* log) {
    logShown_ = log ? std::optional(*log) : std::nullopt;
    if (logShown_) {
      // the window holds the lines
      logShown_->rows.reset();
      if (log->list) lines_.Apply(*log->list, log->rows);
    }
    Redraw();
  }

  void AddLog(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::SectionTitle title{.text = Loc("go_app_log")};
    if (logShown_ && logShown_->has_more) {
      title.action = kit::Action{.label = Loc("bot_agents_show_all"),
                                 .run = [this, id = now.log_device_id, name = now.log_device_name] {
                                   context().open({kGoAppLogRoute, ArgumentOf({route().argument, id, name})});
                                 }};
    }
    items.push_back({.key = "log-title", .part = std::move(title)});
    const auto blocks = LogBlocksOf(lines_.rows(), static_cast<size_t>(logShown_ ? logShown_->tail_count : 0),
                                    urnet::SidecarGoAppLogApp);
    if (blocks.empty()) {
      const auto read = logShown_ ? logShown_->read : std::optional<urnet::SidecarReadState>{};
      kit::Read none{.view = ViewOf(read, GoAppLogWords(read, now.log_device_name, "")), .inCard = true};
      if (log_) none.retry = [this] { log_->Act([](const LogController& c) { c.refresh(); }); };
      if (read && read->state == urnet::SidecarReadContent) {
        items.push_back({.key = "log-none", .part = kit::Note{Loc("go_app_log_empty")}});
      } else {
        items.push_back({.key = "log-none", .part = std::move(none)});
      }
      return;
    }
    if (const hstring age = GoAppLogAgeWords(logShown_->as_of_millis, now.log_device_name); !age.empty()) {
      items.push_back({.key = "log-age", .part = kit::Note{age}});
    }
    int number = 0;
    for (const LogBlock& block : blocks) {
      const std::string key = "log-" + std::to_string(++number);
      if (block.app) {
        items.push_back({.key = key + "-app", .part = kit::Note{NameText(block.text)}});
      } else {
        items.push_back(CodeItem(key, block.text));
      }
    }
  }

  // ---- what it may do ----

  void AddMay(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "may-title", .part = kit::SectionTitle{Loc("go_app_may")}});
    const auto& permissions = ValuesOf(now.permissions);
    if (permissions.empty()) items.push_back({.key = "may-nothing", .part = kit::Note{Loc("go_app_nothing_allowed")}});
    kit::Group group;
    for (const auto& permission : permissions) {
      const bool busy = Makes(urnet::SidecarGoAppDoWithdraw) && now.making_key == permission.key;
      group.rows.push_back({.key = "permission:" + permission.key,
                            .title = GoAppPermissionTitle(permission),
                            .titleLines = 2,
                            .supporting = GoAppPermissionFacts(permission),
                            .end = busy ? kit::End::Busy(Loc("attached_withdraw"))
                                        : kit::End::Act({.label = Loc("attached_withdraw"),
                                                         .run = [this, permission] { AskWithdraw(permission); },
                                                         .danger = true,
                                                         .enabled = idle()})});
    }
    if (!group.rows.empty()) items.push_back({.key = "permissions", .part = std::move(group)});
    if (!now.spends && now.day_budget_nano_usd == 0 && now.spent_today_nano_usd == 0) return;
    const auto money = [](int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Balance); };
    items.push_back(
        {.key = "budget",
         .part = kit::Group{
             {{.key = "budget",
               .title = Loc("overrun_daily"),
               .end = kit::End::Go(now.day_budget_nano_usd == 0 ? Loc("go_app_budget_none") : money(now.day_budget_nano_usd)),
               .press = [this] { OpenBudget(); }},
              {.key = "spent", .title = Loc("go_app_spent_today"), .end = kit::End::Value(money(now.spent_today_nano_usd))}}}});
  }

  void AskWithdraw(const urnet::SidecarGoAppPermission& permission) {
    const Snapshot* page = now();
    if (!page) return;
    const std::wstring name = InSentence(page->name);
    Ask({.title = Loc("go_app_withdraw_title"),
         .text = Paragraphs({FactsLine({GoAppPermissionTitle(permission), GoAppPermissionFacts(permission)}),
                             page->withdraw_stops ? Say("go_app_withdraw_stops", name) : Say("go_app_withdraw_body", name)}),
         .action = {.label = Loc("attached_withdraw"),
                    .run = [this, key = permission.key] { Act([key](const Controller& c) { c.withdraw(key); }); },
                    .danger = true}});
  }

  // ---- its source, and what it did ----

  // Always there, to see and to edit.
  void AddSource(std::vector<kit::Item>& items, const Snapshot& now) {
    const urnet::SidecarGoAppBuild build = now.build.value_or(urnet::SidecarGoAppBuild{});
    hstring line;
    if (!build.phase_id.empty() && !build.preparing) {
      // it says what it does now, above
    } else if (now.faults && now.faults->count != 0) {
      line = GoAppErrorsWords(now.faults->count);
    } else if (!ValuesOf(build.missing_modules).empty() || !build.error_text.empty()) {
      line = Loc("go_app_build_failed");
    } else if (now.file && now.file->source_moved) {
      line = Loc("go_app_source_moved");
    }
    items.push_back({.key = "source",
                     .part = kit::Group{{{.key = "T73",
                                          .title = Loc("go_app_source"),
                                          .supporting = line,
                                          .end = kit::End::Go(now.file ? SizeText(now.file->byte_count) : hstring{}),
                                          .press = [this] { context().open({"T73", route().argument}); }}}}});
  }

  void AddActs(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& acts = ValuesOf(now.acts);
    if (acts.empty()) return;
    items.push_back({.key = "did-title", .part = kit::SectionTitle{Loc("go_app_did")}});
    kit::Group group;
    for (const auto& act : acts) {
      group.rows.push_back({.key = "act:" + act.key,
                            .title = NameText(act.thing.empty() ? act.call : act.thing),
                            .supporting = FactsLine({act.thing.empty() ? hstring{} : NameText(act.call), ClockText(act.at_millis)}),
                            .end = OutcomeEnd(act.outcome_id)});
    }
    items.push_back({.key = "did", .part = std::move(group)});
  }

  ControllerHolder<LogController, Log>* log_ = nullptr;
  // without its lines
  std::optional<Log> logShown_;
  ListWindow<urnet::SidecarGoAppLogRow> lines_;
  // what the log's controller was told last
  std::string logDevice_;
};

}  // namespace

void AddGoApp(Areas& areas) {
  areas.AddScreen("T76", [](const ScreenContext& context) {
    auto screen = std::make_shared<GoAppScreen>(context);
    screen->OpenController();
    screen->OpenLog();
    return screen;
  });
  const auto add = [&areas](const char* name, urnet::SidecarGoAppSnapshot sample, Log log,
                            void (*then)(GoAppScreen& screen) = nullptr) {
    AddBotPreview(areas, name, {}, [=, sample = std::move(sample), log = std::move(log)](const ScreenContext& context) {
      auto screen = std::make_shared<GoAppScreen>(context);
      screen->ShowSample(sample);
      screen->ShowLogSample(log);
      if (then) then(*screen);
      return screen;
    });
  };
  add("goapps.app", SampleGoApp(), SampleGoAppLog(12));
  add("goapps.app-asks", SampleGoAppAsks(), SampleGoAppLog(12));
  add("goapps.app-new", SampleNewGoApp(), SampleGoAppLogState(urnet::SidecarReadEmpty));
  add("goapps.app-no-compiler", SampleGoAppNoCompiler(), SampleGoAppLogState(urnet::SidecarReadEmpty));
  add("goapps.app-elsewhere", SampleGoAppElsewhere(), SampleGoAppLogState(urnet::SidecarReadUnavailable));
  add("goapps.app-review", SampleGoAppReview(), SampleGoAppLog(3));
  add("goapps.app-places", SampleGoAppPlaces(), SampleGoAppLog(3));
  add("goapps.app-publish", SampleGoAppAsks(), SampleGoAppLog(3),
      [](GoAppScreen& screen) { screen.ShowPublish(kSamplePublishKey); });
  add("goapps.app-budget", SampleGoApp(), SampleGoAppLog(3), [](GoAppScreen& screen) { screen.ShowBudget(); });
  add("goapps.app-loading", SampleGoAppState(urnet::SidecarReadLoading), SampleGoAppLogState(urnet::SidecarReadLoading));
  add("goapps.app-failed", SampleGoAppState(urnet::SidecarReadFailed), SampleGoAppLogState(urnet::SidecarReadFailed));
}

}  // namespace urnw::sidecar::bot
