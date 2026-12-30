// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/PlanScreen.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/Programs/PlanCells.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Areas/Programs/ProgramSamples.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarPlanViewController;
using Snapshot = urnet::SidecarPlanSnapshot;
using Step = urnet::SidecarPlanStep;
using PlanItem = urnet::SidecarPlanItem;

hstring GroupTitle(const std::string& group) {
  if (group == urnet::SidecarPlanAll) return Loc("programs_plan_steps");
  if (group == urnet::SidecarPlanNow) return Loc("programs_plan_now");
  if (group == urnet::SidecarPlanNext) return Loc("programs_plan_next");
  if (group == urnet::SidecarPlanTodo) return Loc("bot_work_step_todo");
  if (group == urnet::SidecarPlanFailed) return Loc("bot_work_step_failed");
  if (group == urnet::SidecarPlanDone) return Loc("bot_work_step_done");
  if (group == urnet::SidecarPlanSkipped) return Loc("bot_work_step_skipped");
  return Loc("plan_other");
}
// Those stand open however many steps there are.
bool IsUrgent(const std::string& group) {
  return group == urnet::SidecarPlanAll || group == urnet::SidecarPlanNow || group == urnet::SidecarPlanNext ||
         group == urnet::SidecarPlanFailed;
}

// The states that have some, the ones that need a look first.
std::vector<std::pair<const char*, int64_t>> CountsOf(const urnet::SidecarPlanCounts& counts) {
  std::vector<std::pair<const char*, int64_t>> some{{urnet::SidecarWorkStepFailed, counts.failed},
                                                    {urnet::SidecarWorkStepBlocked, counts.blocked},
                                                    {urnet::SidecarWorkStepDoing, counts.doing},
                                                    {urnet::SidecarWorkStepTodo, counts.todo},
                                                    {urnet::SidecarWorkStepDone, counts.done},
                                                    {urnet::SidecarWorkStepSkipped, counts.skipped}};
  std::erase_if(some, [](const auto& count) { return count.second <= 0; });
  return some;
}

// "112 of 400 files"
hstring CountWords(const Step& step) {
  if (!step.has_count) return {};
  const hstring count = Say("program_status_progress_count", CountIn(step.finished), CountIn(step.total));
  return step.unit.empty() ? count
                           : Say("program_status_count_with_unit", std::wstring(count), InSentence(step.unit));
}

class PlanScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  PlanScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)
      : ControllerScreen(context, Loc("programs_plan")),
        plan_(PlanRouteOf(IdsOf(context.route.argument))),
        link_(link),
        opener_(root(), context, std::move(link),
                [this](auto open, auto draw) -> RunOpener::Holder& {
                  return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                                   std::move(draw));
                }),
        steer_(page()) {}

  void OpenController() {
    Open([plan = plan_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return plan.agentId.empty() ? sidecar.openProgramPlanViewController(api, plan.programId, plan.runId)
                                  : sidecar.openRunPlanViewController(api, plan.agentId, plan.runId);
    });
  }

  bool FocusRow(const Route& closed) override { return opener_.Return() || ControllerScreen::FocusRow(closed); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // another of the person's devices runs it, or it is over
    const std::string why = shown_ && shown_->read ? shown_->read->error_id : std::string();
    const std::wstring unavailable{why == urnet::SidecarPlanRunNotHere ? Loc("bot_work_not_here")
                                   : why == urnet::SidecarPlanNotKnown ? Loc("bot_work_not_known")
                                                                       : Loc("bot_work_unavailable")};
    std::vector<kit::Item> items{ReadItem(
        snapshot,
        {.empty = unavailable, .failed = unavailable, .unavailable = unavailable, .notAllowed = std::wstring(Loc("models_not_allowed"))})};
    const bool has = shown_ && HasContent(*shown_) && shown_->status;
    if (has) {
      AddNow(items, *shown_->status);
      // a run that has said nothing is not a plan of no steps
      if (!shown_->has_plan) items.push_back({.key = "no-goal", .part = kit::Note{Loc("bot_work_no_goal_reported")}});
      AddSteps(items);
      if (0 < shown_->omitted_count) items.push_back({.key = "omitted", .part = kit::Note{Loc("programs_plan_omitted")}});
      AddEarlier(items);
    }
    Show(std::move(items));
    const bool steers = has && !plan_.agentId.empty() && shown_->status->outcome.empty();
    steer_.Show(steers ? kit::Action{.label = Loc("plan_steer"), .run = [this] { GoToRun(); }, .plain = true} : kit::Action{});
    DrawItems(snapshot);
  }

 private:
  // The run is where its agent is written to, and where what waits for the person stands.
  void GoToRun() {
    if (plan_.agentId.empty()) {
      opener_.Open(plan_.runId, "");
    } else {
      GoToSession(context(), *link_, plan_.agentId);
    }
  }

  // ---- how far it is ----

  void AddNow(std::vector<kit::Item>& items, const urnet::SidecarWorkStatus& status) {
    if (!status.goal.empty()) {
      items.push_back({.key = "goal", .part = kit::Words{NameText(status.goal)}});
      items.push_back({.key = "reported", .part = kit::Note{Loc("bot_work_reported")}});
    }
    const hstring activity = status.outcome.empty() ? ActivityWords(status) : hstring{};
    const std::optional<kit::Progress> progress = ProgressOf(status);
    const bool dotted = progress && status.activity == urnet::SidecarWorkActivityWorking;
    const hstring words = dotted ? ProgressWords(status, true) : WorkLine(status, ProgressWords(status, true), activity);
    if (progress) {
      items.push_back({.key = "bar", .part = kit::ProgressLines{*progress, words, dotted ? activity : hstring{}}});
    } else {
      items.push_back({.key = "words", .part = kit::Note{words}});
    }
    // what it did stands beside a plan too
    if (const hstring counts = HasNoPlan(status) ? hstring{} : CountsWords(status.counts, true); !counts.empty()) {
      items.push_back({.key = "counts", .part = kit::Note{counts}});
    }
    if (shown_->end_unknown) items.push_back({.key = "end", .part = kit::Note{Loc("bot_work_final_unknown")}});
    for (const auto& wait : ValuesOf(status.waits)) {
      if (const hstring text = WaitedSinceWords(wait.cause, wait.started_at_millis); !text.empty()) {
        items.push_back({.key = "wait-" + wait.key, .part = kit::Note{text}});
      }
    }
    for (const auto& hold : ValuesOf(shown_->holds)) {
      items.push_back({.key = "hold-" + hold.key,
                       .part = kit::Note{FactsLine({hold.parked ? Loc("bot_wait_parked") : Loc("bot_wait_job"),
                                                    NameText(hold.tool), NameText(hold.on)})}});
    }
    if (0 < status.needs_you) {
      items.push_back({.key = "needs-you",
                       .part = kit::Group{{{.key = "T1",
                                            .title = Say("program_status_needs_you", CountIn(status.needs_you)),
                                            .end = kit::End::Go(),
                                            .press = [this] { GoToRun(); }}}}});
    }
  }

  // ---- its steps ----

  // The groups the sdk made; with a deadline, what belongs to the first pass and what is
  // for later.
  void AddSteps(std::vector<kit::Item>& items) {
    std::vector<const Step*> steps;
    for (const Step& step : ValuesOf(shown_->steps)) steps.push_back(&step);
    if (steps.empty()) return;
    const bool splits = std::any_of(steps.begin(), steps.end(), [](const Step* step) { return step->later; });
    if (splits) {
      std::stable_sort(steps.begin(), steps.end(), [](const Step* a, const Step* b) {
        return std::pair(a->later, a->number) < std::pair(b->later, b->number);
      });
    }
    kit::Sections sections{.totalCount = static_cast<int64_t>(steps.size())};
    for (const Step* step : steps) {
      const std::string group = !splits ? step->group : step->later ? "later" : "first";
      if (sections.groups.empty() || sections.groups.back().key != group) {
        kit::SectionRows rows{.key = group, .title = GroupTitle(group), .urgent = IsUrgent(group)};
        if (splits) {
          rows.title = step->later ? Loc("bot_deadline_later") : Loc("bot_deadline_first");
          rows.urgent = !step->later;
        }
        sections.groups.push_back(std::move(rows));
      }
      sections.groups.back().rows.push_back(RowOf(*step));
    }
    items.push_back({.key = "steps", .part = std::move(sections)});
  }

  kit::Row RowOf(const Step& step) {
    std::wstring after;
    for (const auto number : ValuesOf(step.after)) {
      if (!after.empty()) after += L", ";
      after += CountIn(number);
    }
    const auto named = [](const hstring& words, const wchar_t* between, const std::wstring& what) {
      return what.empty() ? hstring{} : hstring{std::wstring{words} + between + what};
    };
    kit::Row row{.key = step.key,
                 .title = Say("programs_plan_step", CountIn(step.number),
                              step.title.empty() ? std::wstring(L"\x2026") : InSentence(step.title)),
                 .whole = true,
                 .supporting = FactsLine(
                     {CountWords(step),
                      named(Loc("bot_work_step_blocked"), L": ", step.blocked_by.empty() ? std::wstring() : InSentence(step.blocked_by)),
                      named(Loc("plan_after"), L" ", after), step.critical ? Loc("plan_critical_path") : hstring{},
                      step.skeleton ? Loc("programs_plan_skeleton") : hstring{},
                      step.estimate_minutes == 0 ? hstring{} : DurationText(step.estimate_minutes * 60), NameText(step.note)}),
                 .end = PlanStateEnd(step.state)};
    if (step.has_items) {
      row.end = kit::End::Go(PlanStateWords(step.state));
      row.press = [this, key = step.key] { Act([key](const Controller& c) { c.openStep(key); }); };
    }
    return row;
  }

  // Read when the person asks for them: there may be many, and none is about this one.
  void AddEarlier(std::vector<kit::Item>& items) {
    const auto& goals = ValuesOf(shown_->earlier_goals);
    const bool failed = shown_->earlier_read == urnet::SidecarListFailed;
    if (goals.empty() && !shown_->has_earlier && !failed) return;
    kit::Group group;
    for (const auto& goal : goals) {
      std::vector<hstring> facts;
      for (const auto& [state, count] : CountsOf(goal.counts.value_or(urnet::SidecarPlanCounts{}))) {
        facts.push_back(Say("bot_sessions_group_count", std::wstring(PlanStateWords(state)), CountIn(count)));
      }
      facts.push_back(DateTimeText(goal.closed_at_millis));
      group.rows.push_back({.key = "goal-" + goal.key,
                            .title = NameText(goal.goal),
                            .whole = true,
                            .supporting = FactsLine(facts)});
    }
    if (shown_->has_earlier || failed) {
      const hstring title = goals.empty() ? Loc("plan_earlier_goals") : Loc("bot_run_show_more");
      kit::Row more{.key = "earlier",
                    .title = title,
                    .supporting = failed ? Loc("something_went_wrong") : hstring{},
                    .end = kit::End::Go(),
                    .press = [this] { Act([](const Controller& c) { c.loadEarlier(); }); }};
      if (shown_->earlier_read == urnet::SidecarListLoading) {
        more.end = kit::End::Busy(title);
        more.press = nullptr;
      }
      group.rows.push_back(std::move(more));
    }
    if (!goals.empty()) items.push_back({.key = "earlier-title", .part = kit::SectionTitle{Loc("plan_earlier_goals")}});
    items.push_back({.key = "earlier-goals", .part = std::move(group)});
  }

  // ---- the items of a step (T27) ----

  // What is of one step alone: the next one starts anew.
  struct StepItems {
    std::string stepKey;
    std::unique_ptr<RowList<PlanItem>> list;
    std::shared_ptr<PlanCells> cells;
  };

  void DrawItems(const Snapshot* snapshot) {
    if (!snapshot || !snapshot->items) {
      CloseInner();
      open_.reset();
      return;
    }
    const urnet::SidecarPlanItems& items = *snapshot->items;
    if (!open_ || open_->stepKey != items.step_key) {
      // the page of the last one lets go of its list first
      const auto last = std::exchange(open_, MakeItems(items.step_key));
    }
    const Step* step = nullptr;
    for (const Step& each : ValuesOf(shown_->steps)) {
      if (each.key == items.step_key) step = &each;
    }
    OpenInner(items.step_key, step && !step->title.empty() ? NameText(step->title) : Loc("programs_plan"),
              [this] { Act([](const Controller& c) { c.closeStep(); }); }, open_->list->root());
    open_->list->ShowHead(HeadOf(items, step ? step->items.value_or(urnet::SidecarPlanCounts{}) : urnet::SidecarPlanCounts{}));
    open_->list->Show(items.list, items.rows);
  }

  std::unique_ptr<StepItems> MakeItems(const std::string& stepKey) {
    auto open = std::make_unique<StepItems>();
    open->stepKey = stepKey;
    open->list = std::make_unique<RowList<PlanItem>>(
        Loc("programs_plan"), Loc("load_failed"),
        RowList<PlanItem>::Draws{.row =
                                     [](const PlanItem& item) {
                                       return kit::Row{.key = item.key,
                                                       .title = NameText(item.name),
                                                       .whole = true,
                                                       .supporting = NameText(item.note),
                                                       .end = PlanStateEnd(item.state)};
                                     }},
        RowList<PlanItem>::Asks{
            .loadOlder = [this] { Act([](const Controller& c) { c.loadNextItems(); }); },
            .loadNewer = [this] { Act([](const Controller& c) { c.loadPreviousItems(); }); },
            .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setItemsAtStart(at); }); }});
    return open;
  }

  std::vector<kit::Item> HeadOf(const urnet::SidecarPlanItems& items, const urnet::SidecarPlanCounts& stepCounts) {
    std::vector<kit::Item> head;
    const bool loading = !items.read || items.read->state == urnet::SidecarReadLoading;
    if (!items.elsewhere && (loading || !ValuesOf(items.cells).empty())) {
      head.push_back({.key = "cells", .part = CellsOf(items)});
    }
    const auto counts = CountsOf(stepCounts);
    if (1 < counts.size()) {
      kit::Filters filters;
      for (const auto& [state, count] : counts) {
        filters.filters.push_back({state, FactsLine({PlanStateWords(state), hstring{CountIn(count)}}), items.state == state});
      }
      filters.toggled = [this](const std::string& state, bool on) {
        Act([state = on ? state : std::string()](const Controller& c) { c.setItemsState(state); });
      };
      head.push_back({.key = "states", .part = std::move(filters)});
    }
    if (items.elsewhere) {
      head.push_back({.key = "elsewhere", .part = kit::Note{Loc("programs_plan_elsewhere")}});
      return head;
    }
    head.push_back({.key = "search",
                    .part = kit::Search{.name = Loc("programs_plan_search"),
                                        .query = winrt::to_hstring(items.search),
                                        .changed = [this](std::string query) {
                                          Act([query](const Controller& c) { c.setItemsSearch(query); });
                                        }}});
    const std::wstring failed{Loc("load_failed")};
    head.push_back({.key = "items-read",
                    .part = kit::Read{.view = ViewOf(items.read, {.empty = std::wstring(items.search.empty()
                                                                                            ? Loc("programs_plan_no_items")
                                                                                            : Say("search_none_found",
                                                                                                  InSentence(items.search))),
                                                                  .failed = failed}),
                                      .skeletonRowCount = 6,
                                      .retry = [this] { Act([](const Controller& c) { c.refreshItems(); }); }}});
    return head;
  }
  kit::Custom CellsOf(const urnet::SidecarPlanItems& items) {
    StepItems* open = open_.get();
    return {.make =
                [this, open] {
                  open->cells = std::make_shared<PlanCells>(
                      [this](int64_t count) { Act([count](const Controller& c) { c.setItemsCellCount(count); }); },
                      [this](int64_t cell) { Act([cell](const Controller& c) { c.setItemsCell(cell); }); });
                  return open->cells->root();
                },
            .update =
                [open, cells = ValuesOf(items.cells), chosen = items.cell](const kit::FrameworkElement&) {
                  open->cells->Show(cells, chosen);
                }};
  }

  const PlanRoute plan_;
  const std::shared_ptr<RunLink> link_;
  std::optional<Snapshot> shown_;
  std::unique_ptr<StepItems> open_;
  RunOpener opener_;
  PageAct steer_;
};

}  // namespace

void AddPlan(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T25", [link](const ScreenContext& context) {
    auto screen = std::make_shared<PlanScreen>(context, link);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample)](const ScreenContext& context) {
      auto screen = std::make_shared<PlanScreen>(context, std::make_shared<RunLink>());
      screen->ShowSample(sample);
      return screen;
    });
  };
  add("programs.plan", SamplePlan());
  add("programs.plan-long", SampleLongPlan());
  add("programs.plan-items", SamplePlanItems());
  add("programs.plan-elsewhere", SampleItemsElsewhere());
  add("programs.plan-none", SamplePlanWithoutGoal());
  Snapshot state = SamplePlanState(urnet::SidecarReadUnavailable);
  add("programs.plan-unavailable", state);
  state.read->error_id = urnet::SidecarPlanRunNotHere;
  add("programs.plan-not-here", state);
}

}  // namespace urnw::sidecar::bot
