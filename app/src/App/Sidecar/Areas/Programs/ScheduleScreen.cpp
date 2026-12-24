// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ScheduleScreen.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ScheduleTerms.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarProgramScheduleViewController;
using Snapshot = urnet::SidecarProgramScheduleSnapshot;
using Form = urnet::SidecarProgramScheduleForm;

// the sheets, which are the screen's own
constexpr char kHours[] = "hours";
constexpr char kDue[] = "due";
constexpr char kCatchUp[] = "catch-up";
constexpr char kPause[] = "pause";
constexpr char kFinish[] = "finish";
// of a kind of what a run may reach
constexpr char kReach[] = "reach-";

// Of a kind, how many a row names before its number stands for them.
constexpr size_t kNamedCount = 3;

// Why a device can't run a schedule. "" where it can.
hstring UnfitWords(const std::string& unfit) {
  if (unfit == urnet::SidecarRunnerThisDevice) return Loc("programs_runner_this");
  if (unfit == urnet::SidecarRunnerNotLive) return Loc("bot_agent_status_offline");
  if (unfit == urnet::SidecarRunnerReadOnly) return Loc("calendar_links_read_only");
  if (unfit == urnet::SidecarRunnerTemporary) return Loc("programs_runner_temporary");
  return {};
}

struct Reach {
  const char* kind;
  hstring title;
  const std::optional<urnet::StringList>& names;
};
std::vector<Reach> ReachOf(const Form& form) {
  return {{urnet::SidecarScheduleReachTool, Loc("programs_tools"), form.tools},
          {urnet::SidecarScheduleReachRecipient, Loc("programs_recipients"), form.recipients},
          {urnet::SidecarScheduleReachDomain, Loc("programs_domains"), form.domains},
          {urnet::SidecarScheduleReachSite, Loc("programs_sites"), form.sites}};
}

class ScheduleScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit ScheduleScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("programs_schedule")),
        sheet_([this](const std::string& sheet) { return SheetOf(sheet); }, [this](const std::string&) { OpenSheet({}); }) {
    SetBody(body_.root());
  }

  void OpenController() {
    Open(
        [id = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openProgramScheduleViewController(api, id);
        },
        [](const Controller& c) { c.setDefaultZone(LocalZone().name); });
  }
  void OpenSheet(const std::string& sheet) {
    open_ = sheet;
    typed_.clear();
    asked_.clear();
    branch_ = {};
    branch_.remote = "origin";
    branch_.practice = urnet::SidecarFinishPullRequest;
    DrawSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::wstring failed{Loc("programs_failed")};
    std::vector<kit::Item> items{ReadItem(
        snapshot, {.empty = failed, .failed = failed, .unavailable = {}, .notAllowed = std::wstring(Loc("models_not_allowed"))})};
    if (!FormNow()) {
      body_.Show(std::move(items), {});
      page().SetFoot({});
      CloseInner();
      OpenSheet({});
      return;
    }
    AddForm(items, *shown_->form);
    const bool reviewed = shown_->terms.has_value();
    body_.Show(std::move(items), reviewed || !shown_->review ? hstring{} : ReviewProblemWords(shown_->review->problem));
    ShowFoot(page(), !reviewed);
    if (reviewed) {
      ShowTerms();
    } else {
      CloseInner();
    }
    DrawSheet();
    // the program's page has it now
    if (shown_->review && shown_->review->stage == urnet::SidecarReviewStageDone && !std::exchange(done_, true)) {
      context().back();
    }
  }

 private:
  const Form* FormNow() const { return shown_ && shown_->form ? &*shown_->form : nullptr; }
  // Nothing was sent, so the form can still change. A change gives up its review.
  bool CanEdit() const {
    const auto& review = shown_->review;
    return !review || (!review->acting && review->stage != urnet::SidecarReviewStagePending &&
                       review->stage != urnet::SidecarReviewStageDone);
  }

  // ---- the form ----

  void AddForm(std::vector<kit::Item>& items, const Form& form) {
    const bool open = CanEdit();
    // what isn't entered again would be allowed no longer
    if (form.reach_unread) items.push_back({.key = "unread", .part = kit::Note{Loc("programs_reach_unread")}});
    AddTimes(items, form, open);
    AddRunners(items, form, open);
    AddAllowed(items, form, open);
    AddBudget(items, form, open);
    items.push_back({.key = "notice", .part = kit::Note{Loc("programs_schedule_notice")}});
    std::vector<hstring> needs;
    for (const std::string& problem : ValuesOf(form.problems)) needs.push_back(NeedWords(problem));
    if (const hstring list = ListedText(needs); !list.empty()) {
      items.push_back({.key = "needs", .part = kit::Note{Say("programs_still_needs", std::wstring{list})}});
    }
  }

  void AddTimes(std::vector<kit::Item>& items, const Form& form, bool open) {
    items.push_back({.key = "when-title", .part = kit::SectionTitle{Loc("programs_when")}});
    items.push_back({.key = "every",
                     .part = kit::Choice{.name = Loc("programs_when"),
                                         .options = {{urnet::SidecarScheduleDaily, Loc("programs_daily")},
                                                     {urnet::SidecarScheduleWeekly, Loc("programs_weekly")},
                                                     {urnet::SidecarScheduleHourly, Loc("programs_hourly")},
                                                     {urnet::SidecarScheduleOnce, Loc("programs_once")}},
                                         .chosenKey = form.every,
                                         .chosen = [this](const std::string& every) {
                                           Act([every](const Controller& c) { c.setEvery(every); });
                                         }}});
    AddWhen(items, form, open,
            {.time = [this](int64_t hour, int64_t minute) { Act([=](const Controller& c) { c.setTime(hour, minute); }); },
             .day = [this](const std::string& day, bool on) { Act([=](const Controller& c) { c.setDay(day, on); }); },
             .pickHours = [this] { OpenSheet(kHours); },
             .date = [this](const std::string& date) { Act([date](const Controller& c) { c.setDate(date); }); }});
    kit::Group rows;
    if (!form.every.empty()) {
      rows.rows.push_back({.key = "has-due",
                           .title = Loc("programs_due"),
                           .end = kit::End::Switch(form.has_due,
                                                   [this](bool on) { Act([on](const Controller& c) { c.setHasDue(on); }); }),
                           .enabled = open});
    }
    if (form.has_due && form.every == urnet::SidecarScheduleHourly) {
      rows.rows.push_back(OpensRow(kDue, Loc("programs_due_within"), MinutesText(form.due_minutes), open));
    } else if (form.has_due && !form.every.empty()) {
      items.push_back({.key = "due-switch", .part = std::move(rows)});
      rows = {};
      items.push_back(TimeOfDayItem("due-time", Loc("programs_due_by"), form.due_hour, form.due_minute, open,
                                    [this](int64_t hour, int64_t minute) {
                                      Act([=](const Controller& c) { c.setDueTime(hour, minute); });
                                    }));
    }
    rows.rows.push_back(
        {.key = "zone", .title = Loc("settings_calendar_zone"), .end = kit::End::Value(winrt::to_hstring(form.zone))});
    rows.rows.push_back(OpensRow(kCatchUp, Loc("programs_catch"), LengthWords(form.catch_up_minutes), open));
    rows.rows.push_back(OpensRow(kPause, Loc("programs_pause"), LengthWords(form.pause_minutes), open));
    items.push_back({.key = "times", .part = std::move(rows)});
  }
  kit::Row OpensRow(const char* sheet, const hstring& title, const hstring& value, bool open) {
    return {.key = sheet, .title = title, .end = kit::End::Go(value), .enabled = open, .press = [this, sheet] { OpenSheet(sheet); }};
  }

  void AddRunners(std::vector<kit::Item>& items, const Form& form, bool open) {
    kit::Group group;
    for (const auto& runner : ValuesOf(form.runners)) {
      group.rows.push_back({.key = "runner:" + runner.key,
                            .title = NameText(runner.name),
                            .whole = true,
                            .supporting = UnfitWords(runner.unfit),
                            .end = kit::End::Choice(runner.key == form.runner),
                            .enabled = open && runner.unfit == urnet::SidecarRunnerFits,
                            .press = [this, key = runner.key] { Act([key](const Controller& c) { c.setRunner(key); }); }});
    }
    if (group.rows.empty()) group.rows.push_back({.key = "no-runner", .title = Loc("programs_no_runner"), .whole = true});
    items.push_back({.key = "runners-title", .part = kit::SectionTitle{Loc("bot_agent_runs_on")}});
    items.push_back({.key = "runners", .part = std::move(group)});
  }

  void AddAllowed(std::vector<kit::Item>& items, const Form& form, bool open) {
    kit::Group group;
    for (const Reach& reach : ReachOf(form)) {
      const auto& names = ValuesOf(reach.names);
      const urnet::StringList first(names.begin(), names.begin() + static_cast<ptrdiff_t>(std::min(kNamedCount, names.size())));
      const std::string sheet = std::string(kReach) + reach.kind;
      group.rows.push_back({.key = sheet,
                            .title = reach.title,
                            .supporting = NamesText(first),
                            .end = kit::End::Go(names.empty() ? Loc("none") : hstring{CountIn(static_cast<int64_t>(names.size()))}),
                            .enabled = open,
                            .press = [this, sheet] { OpenSheet(sheet); }});
    }
    group.rows.push_back({.key = "allows-finish",
                          .title = Loc("programs_allow_finish"),
                          .whole = true,
                          .end = kit::End::Switch(form.allows_finish,
                                                  [this](bool on) { Act([on](const Controller& c) { c.setAllowsFinish(on); }); }),
                          .enabled = open});
    for (const auto& finish : ValuesOf(form.finishes)) {
      group.rows.push_back(
          {.key = "finish:" + finish.key,
           .title = NameText(finish.branch),
           .whole = true,
           .supporting = FactsLine({NameText(finish.repository), FinishWords(finish)}),
           .end = kit::End::Act({.label = Loc("remove"),
                                 .run = [this, key = finish.key] { Act([key](const Controller& c) { c.removeFinish(key); }); },
                                 .danger = true,
                                 .enabled = open})});
    }
    if (form.allows_finish) group.rows.push_back(OpensRow(kFinish, Loc("programs_add_branch"), {}, open));
    items.push_back({.key = "allowed-title", .part = kit::SectionTitle{Loc("programs_allowed")}});
    items.push_back({.key = "allowed", .part = std::move(group)});
  }

  void AddBudget(std::vector<kit::Item>& items, const Form& form, bool open) {
    const auto& problems = ValuesOf(form.problems);
    const bool under = std::find(problems.begin(), problems.end(), urnet::SidecarScheduleMonthUnderRun) != problems.end();
    items.push_back({.key = "budget-title", .part = kit::SectionTitle{Loc("programs_budget")}});
    items.push_back({.key = "run-budget",
                     .part = kit::Field{.label = Loc("programs_run_budget"),
                                        .text = winrt::to_hstring(form.run_budget),
                                        .enabled = open,
                                        .edited = [this](std::string usd) {
                                          Act([usd](const Controller& c) { c.setRunBudget(usd); });
                                        }}});
    items.push_back({.key = "month-budget",
                     .part = kit::Field{.label = Loc("programs_month_budget"),
                                        .text = winrt::to_hstring(form.month_budget),
                                        .enabled = open,
                                        .line = under ? Loc("programs_month_under_run") : hstring{},
                                        .tone = kit::Tone::Danger,
                                        .edited = [this](std::string usd) {
                                          Act([usd](const Controller& c) { c.setMonthBudget(usd); });
                                        }}});
  }

  // ---- what it allows ----

  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.act(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.accept(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  void ShowTerms() {
    const urnet::SidecarReview review = shown_->review.value_or(urnet::SidecarReview{});
    // the form stands, and it is not lost by Back
    OpenInner("review", Loc("bot_thr_review"), [this] { Act([](const Controller& c) { c.back(); }); }, terms_.root());
    std::vector<kit::Item> items;
    AddScheduleTerms(items, *shown_->terms, review, Acts(), [this](int64_t version, bool on) {
      Act([=](const Controller& c) { c.setCheapest(version, on); });
    });
    terms_.Show(std::move(items), ReviewProblemWords(review.problem));
    ShowFoot(inner(), true);
  }
  void ShowFoot(kit::Page& on, bool shows) {
    kit::Action act = shows ? ReviewButton(shown_->review, Loc("programs_schedule"), Acts()) : kit::Action{};
    on.SetFoot(act.label.empty() ? std::vector<kit::Action>{} : std::vector<kit::Action>{std::move(act)});
  }

  // ---- the sheets ----

  void DrawSheet() {
    const Form* form = FormNow();
    if (form && open_ == kFinish && branchCount_ < ValuesOf(form->finishes).size()) open_.clear();
    branchCount_ = form ? ValuesOf(form->finishes).size() : 0;
    sheet_.Show(root(), context(), form ? open_ : std::string());
  }
  SheetParts SheetOf(const std::string& sheet) {
    const Form& form = *FormNow();
    if (sheet == kFinish) return FinishSheet();
    for (const Reach& reach : ReachOf(form)) {
      if (sheet == std::string(kReach) + reach.kind) return ReachSheet(reach);
    }
    const auto pick = [this](const hstring& title, const std::optional<urnet::Int64List>& choices, int64_t chosen,
                             const std::function<hstring(int64_t)>& words, void (Controller::*set)(int64_t) const) {
      SheetParts parts{.title = title};
      parts.items.push_back(PickItem("choices", ValuesOf(choices), chosen, words, [this, set](int64_t picked) {
        Act([set, picked](const Controller& c) { (c.*set)(picked); });
        OpenSheet({});
      }));
      return parts;
    };
    if (sheet == kHours) {
      return pick(Loc("programs_hourly"), form.hour_choices, form.hours, HoursWords, &Controller::setHours);
    }
    if (sheet == kDue) {
      return pick(Loc("programs_due_within"), form.due_choices, form.due_minutes, MinutesText, &Controller::setDueMinutes);
    }
    if (sheet == kCatchUp) {
      return pick(Loc("programs_catch"), form.catch_up_choices, form.catch_up_minutes, LengthWords,
                  &Controller::setCatchUpMinutes);
    }
    return pick(Loc("programs_pause"), form.pause_choices, form.pause_minutes, LengthWords, &Controller::setPauseMinutes);
  }

  // The names of one kind, each added and taken away at once.
  SheetParts ReachSheet(const Reach& reach) {
    const auto& names = ValuesOf(reach.names);
    // one that was taken shows below, so its field is free for the next
    if (!asked_.empty() && std::find(names.begin(), names.end(), asked_) != names.end()) {
      asked_.clear();
      typed_.clear();
      ++fill_;
    }
    const std::string kind = reach.kind;
    const bool bad = shown_->bad_entry == kind;
    const auto add = [this, kind] {
      const size_t from = typed_.find_first_not_of(" \t");
      if (from == std::string::npos) return;
      asked_ = typed_.substr(from, typed_.find_last_not_of(" \t") - from + 1);
      Act([kind, name = asked_](const Controller& c) { c.addReach(kind, name); });
    };
    SheetParts parts{.title = reach.title};
    parts.items.push_back({.key = "name",
                           .part = kit::Field{.label = reach.title,
                                              .text = winrt::to_hstring(typed_),
                                              .fill = fill_,
                                              .line = bad ? Loc("programs_bad_name") : hstring{},
                                              .tone = kit::Tone::Danger,
                                              .edited =
                                                  [this](std::string text) {
                                                    const bool was = typed_.empty();
                                                    typed_ = std::move(text);
                                                    // the button waits for a name
                                                    if (was != typed_.empty()) DrawSheet();
                                                  },
                                              .entered = add}});
    parts.items.push_back(
        {.key = "add",
         .part = kit::Actions{{{.label = Loc("add"), .run = add, .enabled = !typed_.empty(), .plain = true}}}});
    kit::Group group;
    for (const std::string& name : names) {
      group.rows.push_back({.key = "name:" + name,
                            .title = NameText(name),
                            .whole = true,
                            .end = kit::End::Act({.label = Loc("remove"),
                                                  .run =
                                                      [this, kind, name] {
                                                        Act([=](const Controller& c) { c.removeReach(kind, name); });
                                                      },
                                                  .danger = true})});
    }
    if (!group.rows.empty()) parts.items.push_back({.key = "names", .part = std::move(group)});
    return parts;
  }

  // One branch a run may finish, and how it goes out.
  SheetParts FinishSheet() {
    SheetParts parts{.title = Loc("programs_add_branch")};
    parts.items.push_back({.key = "practice",
                           .part = kit::Choice{.name = Loc("programs_add_branch"),
                                               .options = {{urnet::SidecarFinishPullRequest, Loc("programs_pull_request")},
                                                           {urnet::SidecarFinishMerge, Loc("programs_merge")}},
                                               .chosenKey = branch_.practice,
                                               .chosen = [this](const std::string& practice) {
                                                 branch_.practice = practice;
                                                 DrawSheet();
                                               }}});
    const auto entry = [&](const char* at, const hstring& label, std::string urnet::SidecarProgramFinish::* part) {
      parts.items.push_back({.key = at,
                             .part = kit::Field{.label = label,
                                                .text = winrt::to_hstring(branch_.*part),
                                                .edited = [this, part](std::string text) { branch_.*part = std::move(text); }}});
    };
    entry("repository", Loc("programs_repository"), &urnet::SidecarProgramFinish::repository);
    entry("branch", Loc("programs_branch"), &urnet::SidecarProgramFinish::branch);
    entry("target", Loc("programs_target"), &urnet::SidecarProgramFinish::target);
    entry("remote", Loc("programs_remote"), &urnet::SidecarProgramFinish::remote);
    entry("destination", Loc("bridge_destination"), &urnet::SidecarProgramFinish::destination);
    AddSaid(parts.items, "bad",
            shown_->bad_entry == urnet::SidecarScheduleNeedsFinish ? Loc("programs_bad_branch") : hstring{}, kit::Tone::Danger);
    parts.action = {.label = Loc("add"), .run = [this] {
                      Act([branch = branch_](const Controller& c) {
                        c.addFinish(branch.repository, branch.branch, branch.target, branch.remote, branch.destination,
                                    branch.practice);
                      });
                    }};
    return parts;
  }

  std::optional<Snapshot> shown_;
  bool done_ = false;
  // the sheet that is open, "" for none
  std::string open_;
  // the name that is typed there, and the one that was asked for
  std::string typed_;
  std::string asked_;
  int64_t fill_ = 0;
  urnet::SidecarProgramFinish branch_;
  size_t branchCount_ = 0;
  ReviewBody body_;
  ReviewBody terms_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddSchedule(Areas& areas) {
  areas.AddScreen("T18", [](const ScreenContext& context) {
    auto screen = std::make_shared<ScheduleScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const std::string& sheet = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), sheet](const ScreenContext& context) {
      auto screen = std::make_shared<ScheduleScreen>(context);
      screen->ShowSample(sample);
      if (!sheet.empty()) screen->OpenSheet(sheet);
      return screen;
    });
  };
  add("programs.schedule", SampleSchedule());
  add("programs.schedule-new", SampleNewSchedule());
  add("programs.schedule-names", SampleSchedule(), std::string(kReach) + urnet::SidecarScheduleReachRecipient);
  add("programs.schedule-branch", SampleSchedule(), kFinish);
  add("programs.schedule-review", SampleScheduleReview());
  add("programs.schedule-pending", SampleSchedulePending());
}

}  // namespace urnw::sidecar::bot
