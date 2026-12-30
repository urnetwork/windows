// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramScreen.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/MentorScreen.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/Programs/ArchiveParts.h"
#include "Sidecar/Areas/Programs/ProgramGraph.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Areas/Programs/ProgramSamples.h"
#include "Sidecar/Areas/Programs/ProgramSheets.h"
#include "Sidecar/Areas/Settings/MemoryRows.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
using winrt::Windows::Foundation::IInspectable;

namespace {

using Controller = urnet::SidecarProgramViewController;
using Snapshot = urnet::SidecarProgramSnapshot;
using Page = urnet::SidecarProgramPage;
using Run = urnet::SidecarProgramRun;

// from this width on the drawing stands on the page, and under it in a sheet
constexpr double kDrawnWidth = 600;
// the runs on the page itself, the newest
constexpr size_t kLastRuns = 3;

// the sheet of the drawing, which is the screen's own, beside the snapshot's
constexpr char kDrawingSheet[] = "drawing";
// the page of every run
constexpr char kRuns[] = "runs";

class ProgramScreen final : public ControllerScreen<Controller, Snapshot>, private Lives {
 public:
  ProgramScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)
      : ControllerScreen(context, Loc("bot_programs_title")),
        id_(context.route.argument),
        link_(link),
        opener_(root(), context, std::move(link),
                [this](auto open, auto draw) -> RunOpener::Holder& {
                  return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                                   std::move(draw));
                }),
        runs_(Loc("bot_runs"), Loc("programs_partial"), {.row = [this](const Run& run) { return RowOf(run); }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlderRuns(); }); },
               .loadNewer = [this] { Act([](const Controller& c) { c.loadNewerRuns(); }); },
               .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewestRun(at); }); }}),
        act_(page()),
        sheet_([this](const std::string& sheet) { return SheetOf(sheet); },
               [this](const std::string& sheet) { Left(sheet); }) {
    root().SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
      const bool wide = kDrawnWidth <= args.NewSize().Width;
      if (std::exchange(wide_, wide) != wide) Redraw();
    }));
  }

  void OpenController() {
    Open([id = id_](const urnet::Sidecar& sidecar,
                    const urnet::Api& api) { return sidecar.openProgramViewController(api, id); },
         [columns = columns_](const Controller& c) {
           if (const int64_t count = columns->load(); 0 < count) c.setGraphColumns(count);
         });
    memory_.SetHolder(&Hold<settings::MemoryRows::Controller, settings::MemoryRows::Snapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMemoryViewController(api); },
        [this](const settings::MemoryRows::Snapshot* snapshot) { memory_.Draw(snapshot); }));
  }

  void ShowMemory(const settings::MemoryRows::Snapshot& sample) { memory_.Draw(&sample); }

  bool FocusRow(const Route& closed) override {
    // back at the form that its way out was opened from
    if (away_) {
      away_ = false;
      DrawSheet();
      return true;
    }
    if (opener_.Return()) return true;
    if (closed.screen == "T8") {
      if (graph_ && graph_->Focus(closed.argument)) return true;
      return Screen::FocusRow({"agent:" + closed.argument, ""});
    }
    if (closed.screen == "T35") return Screen::FocusRow({"problem:" + LastOf(closed.argument), ""});
    return Screen::FocusRow({closed.screen, ""});
  }

  void ShowRuns() {
    allRuns_ = true;
    DrawRuns();
  }
  void ShowDrawing() {
    drawing_ = true;
    DrawSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_) {
      // the list holds the runs
      shown_->runs.reset();
      runs_.Show(snapshot->runs_list, snapshot->runs);
    }
    Redraw();
    OpenStarted();
  }

 private:
  static std::string LastOf(const std::string& argument) {
    const std::vector<std::string> ids = IdsOf(argument);
    return ids.empty() ? std::string() : ids.back();
  }
  const Page* PageNow() const { return shown_ && shown_->page ? &*shown_->page : nullptr; }
  urnet::SidecarProgramRow ProgramOf(const Page& page) const { return page.row.value_or(urnet::SidecarProgramRow{}); }
  bool Makes(const char* act) const { return shown_ && shown_->making == act; }

  void Redraw() {
    const Page* now = PageNow();
    const std::wstring failed{Loc("programs_failed")};
    std::vector<kit::Item> items{ReadItem(
        shown_ ? &*shown_ : nullptr,
        {.empty = failed, .failed = failed, .unavailable = {}, .notAllowed = std::wstring(Loc("models_not_allowed"))})};
    if (now) {
      SetTitle(NameText(ProgramOf(*now).name));
      // the form says why its run didn't start
      // one that was not kept is said on its own card
      if (!shown_->failed.empty() && shown_->failed != urnet::SidecarProgramActKeep &&
          (shown_->sheet != urnet::SidecarProgramSheetRun || away_)) items.push_back({.key = "failed", .part = kit::Note{Loc("connected_apps_unconfirmed")}});
      if (now->partial || shown_->status_failed) items.push_back({.key = "partial", .part = kit::Note{Loc("programs_partial")}});
      if (now->not_checked) AddNotChecked(items, *now->not_checked);
      items.push_back({.key = "now", .part = NowOf(*now)});
      if (!now->import_name.empty()) {
        items.push_back({.key = "import-apart", .part = kit::Note{Loc("programs_import_runs_apart")}});
      }
      AddAgents(items, *now);
      AddRuns(items);
      AddHow(items, *now);
      AddAmplifiers(items, *now);
      AddAbout(items, *now);
    }
    Show(std::move(items));
    page().SetMenu(now ? MenuOf(*now) : std::vector<kit::Action>{});
    act_.Show(now ? ActOf(*now) : kit::Action{});
    DrawRuns();
    DrawSheet();
  }

  // ---- the page's own acts ----

  std::vector<kit::Action> MenuOf(const Page& now) {
    const auto opens = [this](const char* screen) { return [this, screen] { context().open({screen, id_}); }; };
    std::vector<kit::Action> menu;
    if (now.is_owner) {
      const bool on = !ProgramOf(now).favorite;
      menu.push_back({.label = on ? Loc("add_to_favorites") : Loc("remove_from_favorites"),
                      .run = [this, on] { Act([on](const Controller& c) { c.setFavorite(on); }); },
                      .enabled = shown_->making.empty()});
    }
    if (now.can_export) menu.push_back({.label = Loc("programs_export"), .run = opens("T15")});
    if (now.can_share) menu.push_back({.label = Loc("share"), .run = opens("T16")});
    if (now.can_schedule) menu.push_back({.label = Loc("programs_schedule"), .run = opens("T18")});
    if (now.can_trust) {
      menu.push_back({.label = Loc("programs_trust"),
                      .run = [this] { Act([](const Controller& c) { c.reviewTrust(); }); }});
    }
    if (now.can_unschedule && now.times) {
      menu.push_back({.label = Loc("programs_unschedule"),
                      .run = [this, name = ProgramOf(now).name, times = now.times->key] { AskUnschedule(name, times); },
                      .danger = true});
    }
    return menu;
  }
  // More attempts cost more, and the change holds for the runs to come.
  void AskAttempts(const std::string& version, bool on) {
    Ask({.title = Loc("amp_parallel"),
         .text = Loc("amp_future_runs"),
         .action = {.label = Loc(on ? "compute_auto_renew_turn_on" : "turn_off"),
                    .run = [this, version, on] {
                      Act([=](const Controller& c) { c.setParallelAttempts(version, on); });
                    }}});
  }
  void AskUnschedule(const std::string& name, const std::string& times) {
    Ask({.title = Say("programs_unschedule_title", InSentence(name)),
         .text = Loc("programs_unschedule_body"),
         .action = {.label = Loc("programs_unschedule"),
                    .run = [this, times] { Act([times](const Controller& c) { c.unschedule(times); }); },
                    .danger = true}});
  }

  kit::Action ActOf(const Page& now) {
    if (now.can_stop) {
      return {.label = Loc("bot_run_stop"),
              .run =
                  [this, name = ProgramOf(now).name] {
                    Ask(StopQuestion(name, [this] { Act([](const Controller& c) { c.stopProgram(); }); }));
                  },
              .danger = true,
              .busy = Makes(urnet::SidecarProgramActStop),
              .plain = true};
    }
    if (now.can_run) {
      return {.label = Loc("programs_run_again"),
              .run =
                  [this] {
                    if (std::exchange(away_, false)) DrawSheet();
                    Act([](const Controller& c) { c.openRun(); });
                  },
              .busy = Makes(urnet::SidecarProgramActRun)};
    }
    // a skill's import is talked to, stopped and started again on its own page
    if (!now.import_name.empty()) {
      return {.label = Loc("programs_open_import"), .run = [this, name = now.import_name] { context().open({"T57", name}); }};
    }
    return {};
  }

  void OpenRunOf(const std::string& run) {
    if (const Page* now = PageNow()) opener_.Open(run, ProgramOf(*now).name);
  }
  void OpenPlan() {
    if (const Page* now = PageNow()) {
      context().open({"T25", ArgumentOf({std::string(kProgramRoute), id_, ProgramOf(*now).run_id})});
    }
  }
  // The run that was started here opens, once.
  void OpenStarted() {
    const std::string started = shown_ ? shown_->started_run_id : std::string();
    if (started.empty() || std::exchange(started_, started) == started) return;
    OpenRunOf(started);
  }

  // ---- a newest text that nobody checked ----

  static std::wstring RemovedDevice(const std::string& name) {
    return name.empty() ? InSentence(Loc("programs_removed_device")) : InSentence(name);
  }

  // The program is off until the person keeps a text: the one a removed device wrote,
  // which they then trust again, or the one before it.
  void AddNotChecked(std::vector<kit::Item>& items, const urnet::SidecarProgramNotChecked& off) {
    items.push_back({.key = "off-title", .part = kit::SectionTitle{Loc("programs_not_checked_title")}});
    items.push_back({.key = "off-body",
                     .part = kit::Note{Say("programs_not_checked_body", RemovedDevice(off.device_name))}});
    kit::Group group;
    for (const auto& text : ValuesOf(off.texts)) {
      std::vector<hstring> lines;
      if (!text.description.empty()) lines.push_back(NameText(text.description));
      lines.push_back(Say("programs_text_saved", InSentence(DateTimeText(text.saved_at_millis)),
                          RemovedDevice(text.device_name)));
      if (text.not_checked) lines.push_back(Loc("programs_text_not_checked"));
      kit::Row row{.key = "text:" + text.version,
                   .title = NameText(text.name),
                   .whole = true,
                   .supporting = RowLines(lines)};
      if (Makes(urnet::SidecarProgramActKeep) && shown_->making_key == text.version) {
        row.end = kit::End::Busy(Loc("programs_keep"));
      } else {
        row.end = kit::End::Act({.label = Loc("programs_keep"),
                                 .run = [this, text] { AskKeep(text); },
                                 .enabled = shown_->making.empty()});
      }
      group.rows.push_back(std::move(row));
    }
    if (group.rows.empty()) {
      items.push_back({.key = "off-elsewhere", .part = kit::Note{Loc("programs_not_checked_elsewhere")}});
    } else {
      items.push_back({.key = "off-texts", .part = std::move(group)});
    }
    if (shown_->failed == urnet::SidecarProgramActKeep) {
      AddSaid(items, "off-failed", Loc("programs_keep_failed"), kit::Tone::Caution);
    }
  }

  // The question says which plans of the person's own are chosen again with it.
  void AskKeep(const urnet::SidecarProgramText& text) {
    std::vector<hstring> lines{Loc("programs_keep_body")};
    for (const auto& plan : ValuesOf(text.plans)) {
      lines.push_back(Say("programs_keep_plan", InSentence(plan.agent), InSentence(plan.model)));
    }
    Ask({.title = Loc("programs_keep_title"),
         .text = RowLines(lines),
         .action = {.label = Loc("programs_keep"), .run = [this, version = text.version] {
                      Act([version](const Controller& c) { c.keepText(version); });
                    }}});
  }

  // ---- what it does now ----

  kit::Group NowOf(const Page& now) {
    const urnet::SidecarProgramRow program = ProgramOf(now);
    const urnet::SidecarWorkStatus status = program.status.value_or(urnet::SidecarWorkStatus{});
    kit::Row work{.key = "T25"};
    if (status.state != urnet::SidecarWorkRun) {
      work.title = ProgressWords(status);
    } else if (status.goal.empty()) {
      work.title = Loc("programs_plan");
    } else {
      work.title = NameText(status.goal);
      work.whole = true;
    }
    work.under = WorkUnder(
        status, NameText(program.name), [this] { OpenPlan(); }, [this, run = program.run_id] { OpenRunOf(run); }, true);
    return {{std::move(work), DeadlineOf(now)}};
  }
  // The program's own, which opens the run's while one goes on here: that has Extend,
  // Change and Stop now.
  kit::Row DeadlineOf(const Page& now) {
    hstring value = Loc("bot_deadline_none");
    if (0 < now.item_deadline_seconds) {
      value = Say("programs_deadline_item", InSentence(DurationText(now.item_deadline_seconds)));
    } else if (0 < now.deadline_seconds) {
      value = DurationText(now.deadline_seconds);
    }
    kit::Row row{.key = "deadline", .title = Loc("programs_deadline"), .end = kit::End::Value(value)};
    if (!now.here_run_id.empty()) {
      row.end = kit::End::Go(value);
      row.press = [this, run = now.here_run_id] { OpenRunOf(run); };
    }
    return row;
  }

  // ---- its agents ----

  void AddAgents(std::vector<kit::Item>& items, const Page& now) {
    const auto& agents = ValuesOf(now.nodes);
    // one agent alone is no drawing
    const bool draws = 1 < agents.size();
    const bool onPage = draws && wide_;
    if (!draws || onPage) drawing_ = false;
    if (!onPage) graph_.reset();
    // the sdk lays nothing out that nobody looks at
    if (!onPage && !drawing_) SetColumns(0);
    if (agents.empty()) return;
    kit::SectionTitle title{.text = Loc("bot_agents_title")};
    if (draws && !onPage) title.action = kit::Action{.label = Loc("programs_graph"), .run = [this] { ShowDrawing(); }};
    items.push_back({.key = "agents-title", .part = std::move(title)});
    if (onPage) {
      items.push_back(GraphItem(graph_, kit::Surface::Page));
      return;
    }
    kit::Group group;
    for (const auto& agent : agents) {
      std::vector<hstring> facts{AgentFacts(agent)};
      const std::vector<hstring> edges = EdgeWords(ValuesOf(now.edges), agent.name);
      facts.insert(facts.end(), edges.begin(), edges.end());
      group.rows.push_back({.key = "agent:" + agent.name,
                            .title = NameText(agent.name),
                            .supporting = FactsLine(facts),
                            .end = ActivityEnd(agent.activity),
                            .press = [this, name = agent.name] { OpenAgent(name); }});
    }
    items.push_back({.key = "agents", .part = std::move(group)});
  }
  void OpenAgent(const std::string& name) { context().open({"T8", name}); }
  void SetColumns(int64_t count) {
    if (columns_->exchange(count) != count) Act([count](const Controller& c) { c.setGraphColumns(count); });
  }
  // The drawing, which stands in one place at a time: `held` is made anew with its part.
  kit::Item GraphItem(std::shared_ptr<ProgramGraph>& held, kit::Surface surface) {
    return {.key = "graph",
            .part = kit::Custom{
                .make =
                    [this, &held, surface] {
                      held = std::make_shared<ProgramGraph>(
                          surface,
                          ProgramGraph::Acts{
                              .columns = [this](int64_t count) { SetColumns(count); },
                              .unfold = [this](const std::string& name) {
                                Act([name](const Controller& c) { c.openGraphFold(name); });
                              },
                              .open = [this](const std::string& name) { OpenAgent(name); }});
                      return held->root();
                    },
                .update =
                    [this, &held](const kit::FrameworkElement&) {
                      const Page* now = PageNow();
                      if (held && now) held->Show(shown_->graph, ValuesOf(now->nodes), ValuesOf(now->edges));
                    }}};
  }

  // ---- its runs ----

  void AddRuns(std::vector<kit::Item>& items) {
    if (shown_->run_count == 0) return;
    items.push_back({.key = "runs-title", .part = kit::SectionTitle{Loc("bot_runs")}});
    kit::Group group;
    const size_t here = std::min(kLastRuns, runs_.count());
    for (size_t i = 0; i < here; ++i) group.rows.push_back(RowOf(runs_.At(i)));
    if (static_cast<int64_t>(here) < shown_->run_count) {
      group.rows.push_back({.key = kRuns,
                            .title = Loc("bot_agents_show_all"),
                            .end = kit::End::Go(hstring{CountIn(shown_->run_count)}),
                            .press = [this] { ShowRuns(); }});
    }
    items.push_back({.key = "runs", .part = std::move(group)});
  }
  kit::Row RowOf(const Run& run) {
    const urnet::SidecarWorkStatus status = run.status.value_or(urnet::SidecarWorkStatus{});
    const auto amount = [](const hstring& words, int64_t nanoUsd) {
      return hstring{std::wstring{words} + L" " + SpentIn(nanoUsd)};
    };
    return {.key = "run:" + run.key,
            .title = FactsLine({NameText(run.entry), ClockText(run.started_at_millis)}),
            .supporting = FactsLine(
                {ProgressWords(status, true),
                 run.has_spend ? kit::MoneyText(run.spend_nano_usd, kit::MoneyForm::Balance) : hstring{},
                 run.has_refined ? amount(Loc("programs_refine_runs"), run.refined_nano_usd) : hstring{},
                 run.plain_nano_usd == 0 ? hstring{} : amount(Loc("programs_refine_previous_plain"), run.plain_nano_usd)}),
            .end = run.running ? ActivityEnd(status.activity) : kit::End::Go(),
            .press = [this, key = run.key] { OpenRunOf(key); }};
  }
  // Every run, on a page of its own beside this one or over it.
  void DrawRuns() {
    if (!allRuns_ || !PageNow()) {
      allRuns_ = false;
      CloseInner();
      return;
    }
    OpenInner(
        kRuns, Loc("bot_runs"),
        [this] {
          allRuns_ = false;
          CloseInner();
        },
        runs_.root());
  }

  // ---- what a run of it uses ----

  void AddHow(std::vector<kit::Item>& items, const Page& now) {
    kit::Group group;
    if (now.models) {
      group.rows.push_back({.key = "T4",
                            .title = Loc("bot_run_models_title"),
                            .end = kit::End::Go(NameText(now.models->worker)),
                            .press = [this, models = *now.models] { OpenModels(models); }});
    }
    if (now.reviewer) {
      group.rows.push_back({.key = "T69",
                            .title = Loc("programs_reviewer"),
                            .supporting = ReviewerPriceWords(*now.reviewer),
                            .end = kit::End::Go(ReviewerWords(*now.reviewer)),
                            .press = [this] {
                              context().open({"T69", ArgumentOf({std::string(kProgramRoute), id_})});
                            }});
    }
    if (now.can_refine) group.rows.push_back(RefineRow(now));
    if (now.times || now.can_schedule) group.rows.push_back(ScheduleRow(now));
    if (shown_->can_notify) {
      const hstring title = Loc("programs_notify_finish");
      group.rows.push_back(
          {.key = "notify",
           .title = title,
           .end = Makes(urnet::SidecarProgramActNotify)
                      ? kit::End::Busy(title)
                      : kit::End::Switch(shown_->notifies, [this](bool on) {
                          Act([on](const Controller& c) { c.setNotifies(on); });
                        })});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "how-title", .part = kit::SectionTitle{Loc("programs_how")}});
    items.push_back({.key = "how", .part = std::move(group)});
  }
  // What makes its runs better or keeps them going (T31). The mentor and the fallback are
  // picked with its models, and memory is every agent's.
  void AddAmplifiers(std::vector<kit::Item>& items, const Page& now) {
    kit::Group group;
    if (now.models) AddModelRows(group, *now.models);
    memory_.AddTo(group);
    if (group.rows.empty()) return;
    items.push_back({.key = "amplifiers-title", .part = kit::SectionTitle{Loc("amp_title")}});
    items.push_back({.key = "amplifiers", .part = std::move(group)});
    AddAlwaysOn(items);
  }
  void AddModelRows(kit::Group& group, const urnet::SidecarProgramModels& models) {
    const auto opens = [this, models] { OpenModels(models); };
    const auto named = [](const std::string& model) { return model.empty() ? Loc("none") : NameText(model); };
    group.rows.push_back({.key = "mentor",
                          .title = Loc("amp_mentor"),
                          .supporting = Loc("amp_mentor_line"),
                          .end = kit::End::Go(named(models.mentor)),
                          .press = opens});
    if (models.has_attempts) {
      const hstring title = Loc("amp_parallel");
      group.rows.push_back(
          {.key = "attempts",
           .title = title,
           .supporting = Loc("amp_parallel_line"),
           .end = Makes(urnet::SidecarProgramActAttempts)
                      ? kit::End::Busy(title)
                      : kit::End::Switch(models.parallel_attempts, [this, version = models.version](bool on) {
                          AskAttempts(version, on);
                        })});
    }
    group.rows.push_back({.key = "fallback",
                          .title = Loc("amp_fallback"),
                          .end = kit::End::Go(named(models.fallback)),
                          .press = opens});
  }
  // On asks for the model first, and either way its terms are read before anything is.
  kit::Row RefineRow(const Page& now) {
    return {.key = "refine",
            .title = Loc("programs_refine_runs"),
            .supporting = now.refine ? FactsLine({NameText(now.refine->model), NameText(now.refine->label)}) : hstring{},
            .end = kit::End::Switch(now.refine && now.refine->on, [this](bool on) {
              if (on) {
                PickRefineModel();
              } else {
                ReviewRefine(false, "");
              }
            })};
  }
  void PickRefineModel() {
    const std::string argument =
        link_->models()->Ask("", [this](const std::string& model) { ReviewRefine(true, model); }, weak_from_this());
    context().open({"T4", argument});
  }
  void ReviewRefine(bool on, const std::string& model) {
    refines_ = on;
    Act([on, model](const Controller& c) { c.reviewRefine(on, model); });
  }
  kit::Row ScheduleRow(const Page& now) {
    kit::Row row{.key = "T18", .title = Loc("programs_schedule"), .end = kit::End::Go()};
    if (now.times) {
      const int64_t saved = now.times->month_saving_nano_usd;
      // one that a removed device set up is off: there is no next run
      const hstring next = now.times->off_device_id.empty()
                               ? NextRunWords(now.times->paused, now.times->next_run_at_millis)
                               : Say("programs_schedule_off_removed", RemovedDevice(now.times->off_device_name));
      const hstring facts = FactsLine({next,
                                       saved == 0 ? hstring{} : Say("programs_local_month_saving", SpentIn(saved))});
      row.supporting = RowLines({facts, ScheduleOutcomeWords(*now.times)});
    } else {
      row.end = kit::End::Go(Loc("none"));
    }
    row.enabled = now.can_schedule;
    if (now.can_schedule) row.press = [this] { context().open({"T18", id_}); };
    return row;
  }

  // ---- where it came from ----

  void AddAbout(std::vector<kit::Item>& items, const Page& now) {
    const urnet::SidecarProgramRow program = ProgramOf(now);
    const hstring from = FromWords(program.kind, program.source);
    kit::Group group{{{.key = "from",
                       .title = from.empty() ? Loc("bot_programs_title") : from,
                       .whole = true,
                       .supporting = NameText(now.description)}}};
    if (shown_->checks) {
      const auto& checks = *shown_->checks;
      const auto& rows = ValuesOf(checks.rows);
      std::vector<hstring> pulls;
      for (const auto* pull : {&checks.open, &checks.changes}) {
        if (!*pull) continue;
        pulls.push_back(NameText((*pull)->name));
        pulls.push_back(PullWords((*pull)->ci));
      }
      group.rows.push_back({.key = "T52",
                            .title = Loc("templates_checks"),
                            .supporting = FactsLine(pulls),
                            // the one that needs a look comes first
                            .end = kit::End::Go(rows.empty() ? hstring{} : TemplateCheckWord(rows.front().state)),
                            .press = [this] { context().open({"T52", id_}); }});
      group.rows.push_back({.key = "T53",
                            .title = Loc("templates_evaluation"),
                            .end = kit::End::Go(),
                            .press = [this] { context().open({"T53", id_}); }});
    }
    if (!now.update_version.empty()) {
      group.rows.push_back({.key = "T51",
                            .title = Loc("update"),
                            .supporting = now.update_is_proposal ? Loc("templates_proposal") : hstring{},
                            .end = kit::End::Go(NameText(now.update_version)),
                            .press = [this] { context().open({"T51", ArgumentOf({"update", id_})}); }});
    }
    if (now.can_set_drafts) {
      group.rows.push_back({.key = "drafts",
                            .title = Loc("templates_drafts"),
                            .end = kit::End::Go(),
                            .press = [this] { context().open({"T51", ArgumentOf({"drafts", id_})}); }});
    }
    for (const auto& problem : ValuesOf(now.problems)) {
      group.rows.push_back(
          {.key = "problem:" + problem.key,
           .title = NameText(problem.title),
           .supporting = FactsLine({Loc("bot_run_untrusted_text"), NameText(problem.reason),
                                    Say("bot_sessions_group_count", std::wstring(Loc("bot_runs")), CountIn(problem.run_count))}),
           .end = kit::End::Go(),
           .press = [this, key = problem.key] { context().open({"T35", ArgumentOf({id_, key})}); }});
    }
    for (const auto& link : ValuesOf(now.links)) {
      group.rows.push_back(RowOf(link));
      if (LinkForOf(link.audience) != LinkFor::Unsaid || !link.off_device_id.empty()) {
        group.rows.push_back(AudienceRow(link, now.can_share));
      }
    }
    items.push_back({.key = "about-title", .part = kit::SectionTitle{Loc("programs_about")}});
    items.push_back({.key = "about", .part = std::move(group)});
  }
  // Where it is shared, which ends here.
  kit::Row RowOf(const urnet::SidecarProgramLink& shared) {
    const hstring revoke = Loc("programs_revoke");
    const bool ends = Makes(urnet::SidecarProgramActRevoke) && shown_->making_key == shared.key;
    const auto ask = [this, key = shared.key, host = shared.host] {
      Ask({.title = Loc("programs_revoke_title"),
           .text = Say("programs_revoke_body", InSentence(host)),
           .action = {.label = Loc("programs_revoke"),
                      .run = [this, key] { Act([key](const Controller& c) { c.revoke(key); }); },
                      .danger = true}});
    };
    return {.key = "link:" + shared.key,
            .title = NameText(shared.host),
            .whole = true,
            .supporting = FactsLine({shared.history ? Loc("epoch_history") : hstring{}, DateTimeText(shared.created_at_millis)}),
            .end = ends ? kit::End::Busy(revoke) : kit::End::Act({.label = revoke, .run = ask, .danger = true})};
  }

  // Whom a link was made for, and what the network's own setting makes of it now. One for
  // any account can be left to the network's members only, and never the other way.
  kit::Row AudienceRow(const urnet::SidecarProgramLink& shared, bool canShare) {
    const LinkFor who = LinkForOf(shared.audience);
    // one that a removed device changed is closed for that reason, and no other
    const hstring now = !shared.off_device_id.empty()
                            ? Say("programs_share_off_removed", RemovedDevice(shared.off_device_name))
                        : shared.audience_now == shared.audience ? hstring{}
                        : shared.audience_now.empty()            ? Loc("programs_share_closed")
                                                               : Loc("programs_share_held");
    kit::Row row{.key = "audience:" + shared.key,
                 .title = Loc("programs_audience"),
                 .whole = true,
                 .supporting = FactsLine({AudienceWords(who), now})};
    if (Makes(urnet::SidecarProgramActNarrow) && shown_->making_key == shared.key) {
      row.end = kit::End::Busy(Loc("programs_share_narrow"));
    } else if (who == LinkFor::AnyAccount && canShare) {
      row.end = kit::End::Act({.label = Loc("programs_share_narrow"), .run = [this, key = shared.key] {
                                 Ask({.title = Loc("programs_share_narrow_title"),
                                      .text = Loc("programs_share_narrow_body"),
                                      .action = {.label = Loc("programs_share_narrow"), .run = [this, key] {
                                                   Act([key](const Controller& c) { c.narrow(key); });
                                                 }}});
                               }});
    }
    return row;
  }

  // ---- the sheets ----

  void DrawSheet() {
    std::string wanted = shown_ && shown_->page ? shown_->sheet : std::string();
    if (wanted != urnet::SidecarProgramSheetRun) picksDue_ = away_ = readsTiers_ = false;
    readsTiers_ = readsTiers_ && shown_->refusal && shown_->refusal->needs_tiers;
    if (away_ || readsTiers_) wanted.clear();
    if (wanted.empty() && drawing_) wanted = kDrawingSheet;
    if (readsTiers_) sheet_.Show(root(), context(), {});
    // who can read what a run sends, in the form's place until it was accepted or put off
    const bool explains = tiers_.Show(
        root(), context(), readsTiers_,
        [this] {
          readsTiers_ = false;
          DrawSheet();
        },
        [this] { DrawSheet(); });
    if (!explains) sheet_.Show(root(), context(), wanted);
  }
  // Where the refusal's button leads. The form steps back for it with all that was typed,
  // and comes with Back, or with Run again.
  void TakeWayOut() {
    if (!shown_ || !shown_->refusal || !shown_->page) return;
    const urnet::SidecarProgramRunRefusal refusal = *shown_->refusal;
    const std::string& way = refusal.way_id;
    if (refusal.needs_tiers) {
      readsTiers_ = true;
      DrawSheet();
      return;
    }
    std::function<void()> opens;
    if (way == urnet::SidecarProgramRunWayModel && shown_->page->models) {
      opens = [this, models = *shown_->page->models] { OpenModels(models); };
    } else if (way == urnet::SidecarProgramRunWayModels) {
      opens = [this] { context().open({"T49", ""}); };
    } else if (way == urnet::SidecarProgramRunWayDisclosure) {
      opens = [this, id = refusal.disclosure_id] { context().open({"disclosures", id}); };
    } else if (way == urnet::SidecarProgramRunWayEnclave) {
      opens = [this] { context().plans->OpenEnclave(false); };
    } else if (way == urnet::SidecarProgramRunWayImport && !shown_->page->import_name.empty()) {
      opens = [this, name = shown_->page->import_name] { context().open({"T57", name}); };
    }
    if (!opens) return;
    away_ = true;
    Redraw();
    opens();
  }
  void OpenModels(const urnet::SidecarProgramModels& models) {
    context().open({"T4", ModelLink::ForProgram(models.task, id_, models.version, models.pick)});
  }
  void Left(const std::string& sheet) {
    if (sheet == kDrawingSheet) {
      drawing_ = false;
      sheetGraph_.reset();
      SetColumns(0);
      DrawSheet();
    } else {
      Act([](const Controller& c) { c.closeSheet(); });
    }
  }
  SheetParts SheetOf(const std::string& sheet) {
    if (sheet == kDrawingSheet) {
      SheetParts parts{.title = Loc("bot_agents_title")};
      parts.items.push_back(GraphItem(sheetGraph_, kit::Surface::Sheet));
      return parts;
    }
    if (sheet == urnet::SidecarProgramSheetRun) {
      return RunFormSheet(*shown_, picksDue_, FormActs());
    }
    if (sheet == urnet::SidecarProgramSheetTrust) {
      return TrustSheet(*shown_, {.review = [this] { Act([](const Controller& c) { c.reviewTrust(); }); },
                                  .act = [this](int64_t version) { Confirm(version); }});
    }
    if (shown_->refine) refines_ = shown_->refine->on;
    // another look is at the same change
    const auto again = [this, terms = shown_->refine] {
      if (terms) ReviewRefine(terms->on, terms->model);
    };
    return RefineSheet(*shown_, refines_, {.review = again, .act = [this](int64_t version) { Confirm(version); }});
  }
  void Confirm(int64_t version) {
    Act([version](const Controller& c) { c.confirm(version); });
  }
  RunFormActs FormActs() {
    return {.input =
                [this](const std::string& name, const std::string& value) {
                  Act([name, value](const Controller& c) { c.setInput(name, value); });
                },
            .pickDue =
                [this](bool picks) {
                  picksDue_ = picks;
                  if (!picks) Act([](const Controller& c) { c.setDueAtMillis(0); });
                  DrawSheet();
                },
            .due = [this](int64_t at) { Act([at](const Controller& c) { c.setDueAtMillis(at); }); },
            .place = [this](const std::string& key) { Act([key](const Controller& c) { c.pickPlace(key); }); },
            .start = [this] { Act([](const Controller& c) { c.startRun(); }); },
            .way = [this] { TakeWayOut(); }};
  }

  const std::string id_;
  const std::shared_ptr<RunLink> link_;
  // without its runs
  std::optional<Snapshot> shown_;
  bool wide_ = false;
  bool allRuns_ = false;
  bool drawing_ = false;
  bool picksDue_ = false;
  // the form stepped back for the page or the sheet that is the way out of a refusal
  bool away_ = false;
  // it asked to read who can see what the run sends
  bool readsTiers_ = false;
  bool refines_ = false;
  // the next controller is told them as it opens: the drawing asks for them once
  const std::shared_ptr<std::atomic<int64_t>> columns_ = std::make_shared<std::atomic<int64_t>>(0);
  std::string started_;
  std::shared_ptr<ProgramGraph> graph_;
  std::shared_ptr<ProgramGraph> sheetGraph_;
  RunOpener opener_;
  RowList<Run> runs_;
  PageAct act_;
  settings::MemoryRows memory_{[this] { context().open({"memory", ""}); }, [this] { Redraw(); }};
  TiersOverAct tiers_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddProgram(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T14", [link](const ScreenContext& context) {
    auto screen = std::make_shared<ProgramScreen>(context, link);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, std::function<void(ProgramScreen&)> open = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), open = std::move(open)](const ScreenContext& context) {
      auto screen = std::make_shared<ProgramScreen>(context, std::make_shared<RunLink>());
      screen->ShowSample(sample);
      if (open) open(*screen);
      return screen;
    });
  };
  add("programs.program", SampleProgram(),
      [](ProgramScreen& screen) { screen.ShowMemory(settings::SampleMemory()); });
  add("programs.program-idle", SampleIdleProgram());
  auto off = SampleIdleProgram();
  off.page->can_run = false;
  urnet::SidecarProgramNotChecked unread;
  unread.device_id = "d3";
  unread.device_name = "Workstation";
  urnet::SidecarProgramText newest;
  newest.version = "8";
  newest.device_id = "d3";
  newest.device_name = "Workstation";
  newest.saved_at_millis = 1'797'000'000'000;
  newest.not_checked = true;
  newest.name = "Port the parser";
  newest.description = "Moves the parser to the new grammar.";
  urnet::SidecarProgramTextPlan plan;
  plan.agent = "coder";
  plan.model = "Qwen3.8 27B";
  newest.plans = urnet::SidecarProgramTextPlanList{plan};
  urnet::SidecarProgramText older = newest;
  older.version = "7";
  older.device_name = "";
  older.not_checked = false;
  older.plans.reset();
  unread.texts = urnet::SidecarProgramTextList{newest, older};
  off.page->not_checked = unread;
  add("programs.program-not-checked", off);
  off.page->not_checked->texts.reset();
  add("programs.program-not-checked-elsewhere", std::move(off));
  add("programs.program-runs", SampleProgram(), [](ProgramScreen& screen) { screen.ShowRuns(); });
  add("programs.program-drawing", SampleProgram(), [](ProgramScreen& screen) { screen.ShowDrawing(); });
  add("programs.program-run", SampleRunForm());
  add("programs.program-run-place", SampleRunInEnclave());
  add("programs.program-run-tiers", SampleRunNeedsTiers());
  add("programs.program-import", SampleImportedProgram());
  add("programs.program-trust", SampleTrust());
  add("programs.program-refine", SampleRefine());
  add("programs.program-loading", SampleProgramState(urnet::SidecarReadLoading));
  add("programs.program-failed", SampleProgramState(urnet::SidecarReadFailed));
}

}  // namespace urnw::sidecar::bot
