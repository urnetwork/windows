// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramSamples.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kCents = 10'000'000;

// `minutes` ago, or ahead where that is less than none.
int64_t Ago(int64_t minutes) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - minutes * 60'000;
}

// ---- how far the work is ----

urnet::SidecarWorkStatus Works(const std::string& goal, int64_t finished, int64_t total, const std::string& unit = {}) {
  urnet::SidecarWorkStatus status;
  status.state = urnet::SidecarWorkRun;
  status.goal = goal;
  status.kind = unit.empty() ? urnet::SidecarWorkKindSteps : urnet::SidecarWorkKindCount;
  status.finished = finished;
  status.total = total;
  status.unit = unit;
  status.bar = urnet::SidecarWorkBarFilled;
  status.fraction = static_cast<double>(finished) / static_cast<double>(std::max<int64_t>(total, 1));
  status.activity = urnet::SidecarWorkActivityWorking;
  return status;
}
urnet::SidecarWorkStatus Ended(const char* outcome, int64_t finished, int64_t total) {
  urnet::SidecarWorkStatus status = Works("", finished, total);
  status.outcome = outcome;
  status.activity.clear();
  return status;
}
urnet::SidecarWorkStatus NoRuns() {
  urnet::SidecarWorkStatus status;
  status.state = urnet::SidecarWorkNoRuns;
  return status;
}

urnet::SidecarProgramPlace Here() {
  urnet::SidecarProgramPlace place;
  place.kind = urnet::SidecarProgramPlaceThisDevice;
  return place;
}
urnet::SidecarProgramPlace On(const std::string& name) {
  urnet::SidecarProgramPlace place;
  place.kind = urnet::SidecarProgramPlaceDevice;
  place.name = name;
  return place;
}

// ---- the list ----

urnet::SidecarProgramRow ProgramOf(const std::string& id, const std::string& name, const char* group, const char* kind,
                                   urnet::SidecarWorkStatus status) {
  urnet::SidecarProgramRow row;
  row.key = id;
  row.version = 1;
  row.name = name;
  row.group = group;
  row.kind = kind;
  row.agents_total = 3;
  row.can_schedule = true;
  if (status.state == urnet::SidecarWorkRun) row.run_id = "run-" + id;
  row.status = std::move(status);
  return row;
}

std::vector<urnet::SidecarProgramRow> FewPrograms() {
  std::vector<urnet::SidecarProgramRow> rows;
  urnet::SidecarWorkStatus port = Works("Port the parser to the new grammar", 12, 20);
  port.failed = 1;
  port.failed_fraction = 0.05;
  port.time_left_seconds = 600;
  port.activity_text = "running go test ./parser";
  port.running_count = 3;
  port.needs_you = 2;
  urnet::SidecarProgramRow first =
      ProgramOf("parser", "Port the parser", urnet::SidecarProgramSectionRunning, urnet::SidecarProgramKindPrompt, port);
  first.agents_running = 3;
  first.agents_total = 4;
  first.places = {Here(), On("Dana's laptop")};
  first.has_spend_today = true;
  first.spend_today_nano_usd = 120 * kCents;
  first.can_stop = true;
  rows.push_back(first);

  urnet::SidecarWorkStatus mail = Works("", 0, 0);
  mail.kind = urnet::SidecarWorkKindOpenEnded;
  mail.bar = urnet::SidecarWorkBarStriped;
  mail.has_open = mail.has_done_24h = true;
  mail.open = 5;
  mail.done_24h = 14;
  mail.activity = urnet::SidecarWorkActivityWaiting;
  mail.activity_text = "an approval";
  urnet::SidecarProgramRow second = ProgramOf("mail", "Answer the support mail", urnet::SidecarProgramSectionRunning,
                                              urnet::SidecarProgramKindImport, mail);
  second.source = "support-desk.agentx";
  second.agents_running = 1;
  second.agents_total = 2;
  second.places = {On("nas")};
  second.favorite = true;
  second.can_stop = true;
  second.problem_count = 2;
  rows.push_back(second);

  urnet::SidecarProgramRow third = ProgramOf("deps", "Dependency updates", urnet::SidecarProgramSectionScheduled,
                                             urnet::SidecarProgramKindTemplate, Ended(urnet::SidecarWorkOutcomeDone, 6, 6));
  third.next_run_at_millis = Ago(-600);
  rows.push_back(third);

  urnet::SidecarProgramRow fourth = ProgramOf("notes", "Release notes", urnet::SidecarProgramSectionFavorites,
                                              urnet::SidecarProgramKindDerived, NoRuns());
  fourth.favorite = true;
  rows.push_back(fourth);

  urnet::SidecarProgramRow fifth =
      ProgramOf("audit", "Read every open pull request and say which one waits the longest for a review", urnet::SidecarProgramSectionRecent,
                urnet::SidecarProgramKindPrompt, Ended(urnet::SidecarWorkOutcomeStopped, 9, 20));
  fifth.failed = urnet::SidecarProgramActFavorite;
  rows.push_back(fifth);
  return rows;
}

urnet::SidecarProgramGroup GroupOf(const char* id, int64_t count, bool urgent = false) {
  urnet::SidecarProgramGroup group;
  group.id = id;
  group.count = count;
  group.urgent = urgent;
  return group;
}

// ---- one program ----

urnet::SidecarProgramNode NodeOf(const std::string& name, const std::string& role, const std::string& model,
                                 const char* activity) {
  urnet::SidecarProgramNode node;
  node.name = name;
  node.role = role;
  node.model = model;
  node.activity = activity;
  node.running = !node.activity.empty();
  node.place = Here();
  return node;
}

urnet::SidecarProgramGraphLine LineOf(bool launches, std::vector<std::pair<double, double>> corners) {
  urnet::SidecarProgramGraphLine line;
  line.launches = launches;
  urnet::SidecarProgramGraphPointList points;
  for (const auto& [x, y] : corners) {
    urnet::SidecarProgramGraphPoint point;
    point.x = x;
    point.y = y;
    points.push_back(point);
  }
  line.points = std::move(points);
  return line;
}

urnet::SidecarProgramGraph DrawingOf(const std::vector<urnet::SidecarProgramNode>& nodes) {
  urnet::SidecarProgramGraph graph;
  graph.version = 1;
  graph.width = 3;
  graph.height = 2.7;
  graph.box_width = 0.88;
  graph.box_height = 0.7;
  urnet::SidecarProgramGraphBoxList boxes;
  const auto add = [&boxes](const std::string& name, double x, double y) {
    urnet::SidecarProgramGraphBox box;
    box.name = name;
    box.x = x;
    box.y = y;
    boxes.push_back(box);
  };
  add(nodes[0].name, 1.06, 0);
  add(nodes[1].name, 0, 1);
  add(nodes[2].name, 1.06, 1);
  add(nodes[3].name, 2.12, 1);
  add("others", 1.06, 2);
  boxes.back().folded_count = 6;
  boxes.back().folded_running_count = 2;
  graph.boxes = std::move(boxes);
  graph.lines = urnet::SidecarProgramGraphLineList{LineOf(true, {{1.5, 0.7}, {1.5, 0.85}, {0.44, 0.85}, {0.44, 1}}),
                                                   LineOf(true, {{1.5, 0.7}, {1.5, 1}}),
                                                   LineOf(false, {{1.5, 0.7}, {1.5, 0.85}, {2.56, 0.85}, {2.56, 1}}),
                                                   LineOf(true, {{1.5, 1.7}, {1.5, 2}})};
  return graph;
}

urnet::SidecarProgramRun RunOf(const std::string& id, int64_t minutesAgo, urnet::SidecarWorkStatus status, bool running) {
  urnet::SidecarProgramRun run;
  run.key = id;
  run.version = 1;
  run.entry = "lead";
  run.started_at_millis = Ago(minutesAgo);
  run.running = running;
  run.agent_count = 4;
  run.status = std::move(status);
  run.has_spend = true;
  run.spend_nano_usd = 45 * kCents;
  return run;
}

// The review of what a sheet shows, once it is there.
urnet::SidecarReview Reviewed() {
  urnet::SidecarReview review;
  review.version = 1;
  review.stage = urnet::SidecarReviewStageReview;
  review.can_review = review.can_act = true;
  return review;
}

// ---- a plan ----

urnet::SidecarPlanStep StepOf(int64_t number, const char* group, const char* state, const std::string& title) {
  urnet::SidecarPlanStep step;
  step.key = "s" + std::to_string(number);
  step.version = 1;
  step.number = number;
  step.group = group;
  step.state = state;
  step.title = title;
  return step;
}

urnet::SidecarPlanGoal GoalOf(const std::string& goal, int64_t done, int64_t minutesAgo) {
  urnet::SidecarPlanGoal earlier;
  earlier.key = "g" + std::to_string(minutesAgo);
  earlier.goal = goal;
  earlier.closed_at_millis = Ago(minutesAgo);
  urnet::SidecarPlanCounts counts;
  counts.done = done;
  counts.skipped = 1;
  earlier.counts = counts;
  return earlier;
}

}  // namespace

urnet::SidecarProgramsSnapshot SamplePrograms(SampleCount count) {
  urnet::SidecarProgramsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  std::vector<urnet::SidecarProgramRow> rows = FewPrograms();
  if (count == SampleCount::Few) {
    snapshot.size = urnet::SidecarSizeSmall;
    snapshot.groups = urnet::SidecarProgramGroupList{
        GroupOf(urnet::SidecarProgramSectionRunning, 2), GroupOf(urnet::SidecarProgramSectionScheduled, 1),
        GroupOf(urnet::SidecarProgramSectionFavorites, 1), GroupOf(urnet::SidecarProgramSectionRecent, 1)};
  } else {
    // by what each does now, and what waits for the person first
    rows[0].group = urnet::SidecarProgramNeedsYou;
    rows[1].group = urnet::SidecarProgramActive;
    for (size_t i = 2; i < rows.size(); ++i) rows[i].group = urnet::SidecarProgramNotRunning;
    const int64_t more = count == SampleCount::Some ? 21 : 70;
    for (int64_t i = 0; i < more; ++i) {
      urnet::SidecarProgramRow row = rows[2 + static_cast<size_t>(i % 3)];
      row.key += "-" + std::to_string(i);
      row.name += " " + std::to_string(i + 2);
      rows.push_back(std::move(row));
    }
    snapshot.can_search = true;
    snapshot.size = count == SampleCount::Some ? urnet::SidecarSizeMedium : urnet::SidecarSizeLarge;
    snapshot.groups = urnet::SidecarProgramGroupList{GroupOf(urnet::SidecarProgramNeedsYou, 1, true),
                                                     GroupOf(urnet::SidecarProgramActive, 1),
                                                     GroupOf(urnet::SidecarProgramNotRunning, more + 3)};
  }
  snapshot.count = snapshot.found = static_cast<int64_t>(rows.size());
  if (count == SampleCount::Many) snapshot.count = snapshot.found = 1'204;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarProgramRowList(std::move(rows)));
  urnet::SidecarProgramExternal external;
  external.name = "scout";
  external.harness = "codex";
  external.model = "Qwen3.8 27B";
  external.running = true;
  external.place = On("nas");
  snapshot.external = urnet::SidecarProgramExternalList{external};
  return snapshot;
}

urnet::SidecarProgramsSnapshot SampleProgramsState(const char* state) {
  urnet::SidecarProgramsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(state, "none", std::string_view(state) == urnet::SidecarReadFailed);
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleProgram() {
  urnet::SidecarProgramSnapshot snapshot;
  snapshot.version = 1;
  snapshot.program_id = "parser";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarProgramPage page;
  page.row = FewPrograms().front();
  page.row->status->waits = urnet::SidecarWorkWaitList{};
  urnet::SidecarWorkWait wait;
  wait.key = "w1";
  wait.cause = "approval";
  wait.started_at_millis = Ago(4);
  page.row->status->waits->push_back(wait);
  page.row->status->devices_offline = 1;
  page.description = "Moves the parser to the new grammar, one rule at a time, and proves each with the old tests.";
  page.is_owner = true;
  page.trusted = true;
  page.nodes = urnet::SidecarProgramNodeList{
      NodeOf("lead", "Plans the work and hands it out", "Qwen3.8 27B", urnet::SidecarWorkActivityWaiting),
      NodeOf("coder", "Writes the code", "Qwen3.8 27B", urnet::SidecarWorkActivityWorking),
      NodeOf("tester", "Runs the tests", "Gemma 4 12B", urnet::SidecarWorkActivityWorking),
      NodeOf("reader-of-the-old-grammar", "Answers questions about the old grammar", "Gemma 4 12B", "")};
  const auto edge = [](const char* from, const char* to, bool launches) {
    urnet::SidecarProgramEdge made;
    made.from = from;
    made.to = to;
    made.launches = launches;
    return made;
  };
  page.edges = urnet::SidecarProgramEdgeList{edge("lead", "coder", true), edge("lead", "tester", true),
                                             edge("lead", "reader-of-the-old-grammar", false)};
  snapshot.graph = DrawingOf(*page.nodes);
  page.here_run_id = "run-parser";
  urnet::SidecarProgramModels models;
  models.version = "3";
  models.worker = "Qwen3.8 27B";
  page.models = models;
  urnet::SidecarProgramReviewAgent reviewer;
  reviewer.name = "coder";
  reviewer.reviewer = urnet::SidecarReviewerAuto;
  reviewer.reviewer_model = "Gemma 4 27B";
  reviewer.hold_nano_usd = 3 * kCents;
  page.reviewer = reviewer;
  urnet::SidecarProgramTimes times;
  times.key = "t1";
  times.next_run_at_millis = Ago(-600);
  times.month_saving_nano_usd = 340 * kCents;
  page.times = times;
  urnet::SidecarProgramRefine refine;
  refine.model = "Qwen3.8 27B";
  page.refine = refine;
  page.deadline_seconds = 7'200;
  page.can_stop = page.can_run = page.can_export = page.can_share = true;
  page.can_schedule = page.can_unschedule = page.can_trust = page.can_refine = page.can_run_by = true;
  urnet::SidecarProgramLink link;
  link.key = "l1";
  link.host = "programs.example/share";
  link.history = true;
  link.created_at_millis = Ago(3'000);
  link.audience = urnet::SidecarShareAnyone;
  link.audience_now = urnet::SidecarShareTeam;
  page.links = urnet::SidecarProgramLinkList{link};
  snapshot.page = page;
  snapshot.can_notify = snapshot.notifies = true;

  std::vector<urnet::SidecarProgramRun> runs{RunOf("r0", 38, *page.row->status, true)};
  runs.push_back(RunOf("r1", 1'500, Ended(urnet::SidecarWorkOutcomeDone, 20, 20), false));
  runs.back().has_refined = true;
  runs.back().refined_nano_usd = 6 * kCents;
  runs.back().plain_nano_usd = 71 * kCents;
  for (int i = 2; i < 24; ++i) {
    runs.push_back(RunOf("r" + std::to_string(i), 1'440 * i,
                         Ended(i % 4 == 2 ? urnet::SidecarWorkOutcomeFailed : urnet::SidecarWorkOutcomeDone, 20 - i % 4, 20), false));
  }
  snapshot.run_count = static_cast<int64_t>(runs.size());
  SampleRows(snapshot.runs_list, snapshot.runs, urnet::SidecarProgramRunList(std::move(runs)));
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleIdleProgram() {
  urnet::SidecarProgramSnapshot snapshot = SampleProgram();
  urnet::SidecarProgramPage& page = *snapshot.page;
  page.row = FewPrograms()[2];
  page.row->source = "dependency-updates 1.4";
  page.description = "Updates one dependency at a time, and opens a pull request where the tests pass.";
  page.nodes->resize(1);
  page.nodes->front().activity.clear();
  page.here_run_id.clear();
  page.deadline_seconds = 0;
  page.item_deadline_seconds = 900;
  page.can_stop = false;
  page.update_version = "1.5";
  page.update_is_proposal = true;
  page.can_set_drafts = true;
  page.times->next_run_at_millis = 0;
  page.times->paused = true;
  page.times->paused_for = urnet::SidecarSchedulePausedApproval;
  page.partial = true;
  urnet::SidecarProgramProblem problem;
  problem.key = "p1";
  problem.title = "The lock file is written twice";
  problem.reason = "go mod tidy changed go.sum after the build";
  problem.run_count = 3;
  page.problems = urnet::SidecarProgramProblemList{problem};
  snapshot.graph.reset();
  urnet::SidecarTemplateChecks checks;
  urnet::SidecarTemplateCheckRow row;
  row.key = "lint";
  row.state = urnet::SidecarTemplateCheckFindings;
  checks.rows = urnet::SidecarTemplateCheckRowList{row};
  urnet::SidecarTemplatePull pull;
  pull.name = "#214";
  pull.ci = "passing";
  checks.open = pull;
  snapshot.checks = checks;
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleRunForm() {
  urnet::SidecarProgramSnapshot snapshot = SampleIdleProgram();
  snapshot.page->trusted = false;
  snapshot.sheet = urnet::SidecarProgramSheetRun;
  urnet::SidecarProgramRunForm form;
  const auto input = [](const char* name, const char* prompt, const char* kind, const char* value, bool fits) {
    urnet::SidecarProgramInput made;
    made.name = name;
    made.prompt = prompt;
    made.kind = kind;
    made.value = value;
    made.fits = fits;
    return made;
  };
  form.inputs = urnet::SidecarProgramInputList{
      input("scope", "What should be looked at, and what must stay as it is?", urnet::SidecarProgramInputText,
            "Only the packages under cmd.", true),
      input("since", "Changes since", urnet::SidecarProgramInputDate, "last week", false)};
  form.untrusted = true;
  form.due_at_millis = Ago(-240);
  form.due_fits = form.can_run_by = true;
  snapshot.form = form;
  snapshot.failed = urnet::SidecarProgramActRun;
  urnet::SidecarProgramRunRefusal refusal;
  refusal.reason_id = urnet::SidecarProgramRunRefusedInput;
  refusal.way_id = urnet::SidecarProgramRunWayInputs;
  refusal.input = "since";
  snapshot.refusal = refusal;
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleRunInEnclave() {
  urnet::SidecarProgramSnapshot snapshot = SampleRunForm();
  const auto place = [](const char* id, const char* name) {
    urnet::SidecarProgramRunPlace made;
    made.key = id;
    made.name = name;
    made.this_ = made.key.empty();
    return made;
  };
  snapshot.form->places = urnet::SidecarProgramRunPlaceList{place("", ""), place("one", "Nightly builds"), place("two", "Papers")};
  snapshot.form->place_key = "one";
  // the program's own deadline holds there
  snapshot.form->can_run_by = false;
  snapshot.refusal->reason_id = urnet::SidecarProgramRunRefusedPlace;
  snapshot.refusal->way_id = urnet::SidecarProgramRunWayPlace;
  snapshot.refusal->input.clear();
  snapshot.refusal->place = "Nightly builds";
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleRunNeedsTiers() {
  urnet::SidecarProgramSnapshot snapshot = SampleRunForm();
  urnet::SidecarProgramRunRefusal refusal;
  refusal.reason_id = urnet::SidecarProgramRunRefusedDisclosure;
  refusal.way_id = urnet::SidecarProgramRunWayDisclosure;
  refusal.needs_tiers = true;
  snapshot.refusal = refusal;
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleImportedProgram() {
  urnet::SidecarProgramSnapshot snapshot = SampleIdleProgram();
  urnet::SidecarProgramPage& page = *snapshot.page;
  page.import_name = "browser-agent";
  page.can_run = page.can_stop = page.can_trust = page.can_schedule = page.can_run_by = false;
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleTrust() {
  urnet::SidecarProgramSnapshot snapshot = SampleIdleProgram();
  snapshot.sheet = urnet::SidecarProgramSheetTrust;
  snapshot.review = Reviewed();
  const auto agent = [](const char* name, const char* role, const char* told, int64_t hidden) {
    urnet::SidecarProgramTrustAgent made;
    made.name = name;
    made.role = role;
    made.model = "Qwen3.8 27B";
    made.instructions = told;
    made.hidden_count = hidden;
    return made;
  };
  snapshot.trust = urnet::SidecarProgramTrustAgentList{
      agent("lead", "Plans the work and hands it out",
            "Look at go.mod.\nFor each dependency that has a newer minor version:\n  1. start one coder\n  2. wait for its "
            "tests\nNever change a major version.",
            0),
      agent("coder", "Writes the code",
            "Update the one dependency you were given. Run go test ./... and report the last lines whatever they say.", 3)};
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleRefine() {
  urnet::SidecarProgramSnapshot snapshot = SampleIdleProgram();
  snapshot.sheet = urnet::SidecarProgramSheetRefine;
  snapshot.review = Reviewed();
  urnet::SidecarProgramRefine refine;
  refine.on = true;
  refine.model = "Qwen3.8 27B";
  refine.label = "Private: runs where nobody else can read it";
  refine.terms = urnet::SidecarRefineTermsEstimate;
  snapshot.refine = refine;
  return snapshot;
}

urnet::SidecarProgramSnapshot SampleProgramState(const char* state) {
  urnet::SidecarProgramSnapshot snapshot;
  snapshot.version = 1;
  snapshot.program_id = "parser";
  snapshot.read = SampleRead(state, "none", std::string_view(state) == urnet::SidecarReadFailed);
  return snapshot;
}

urnet::SidecarPlanSnapshot SamplePlan() {
  urnet::SidecarPlanSnapshot snapshot;
  snapshot.version = 1;
  snapshot.run = "run-parser";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.size = urnet::SidecarSizeSmall;
  snapshot.has_plan = true;
  snapshot.status = SampleProgram().page->row->status;
  urnet::SidecarPlanHold hold;
  hold.key = "h1";
  hold.tool = "ship";
  hold.on = "the tests of grammar.go";
  snapshot.holds = urnet::SidecarPlanHoldList{hold};

  urnet::SidecarPlanStep doing = StepOf(2, urnet::SidecarPlanAll, urnet::SidecarWorkStepDoing, "Port every rule");
  doing.has_count = doing.has_items = true;
  doing.finished = 112;
  doing.total = 400;
  doing.unit = "rules";
  doing.critical = true;
  doing.estimate_minutes = 25;
  urnet::SidecarPlanCounts counts;
  counts.done = 111;
  counts.failed = 1;
  counts.doing = 3;
  counts.blocked = 2;
  counts.todo = 283;
  doing.items = counts;
  urnet::SidecarPlanStep blocked = StepOf(3, urnet::SidecarPlanAll, urnet::SidecarWorkStepBlocked,
                                          "Compare the two parsers on every file of the corpus, and list the first ten that differ");
  blocked.blocked_by = "an answer about tabs";
  blocked.after = urnet::IntList{1, 2};
  urnet::SidecarPlanStep failed = StepOf(4, urnet::SidecarPlanAll, urnet::SidecarWorkStepFailed, "Time both");
  failed.note = "the benchmark needs more memory than this device has";
  urnet::SidecarPlanStep todo = StepOf(5, urnet::SidecarPlanAll, urnet::SidecarWorkStepTodo, "");
  todo.skeleton = true;
  snapshot.steps = urnet::SidecarPlanStepList{
      StepOf(1, urnet::SidecarPlanAll, urnet::SidecarWorkStepDone, "Read the old grammar"), doing, blocked, failed, todo,
      StepOf(6, urnet::SidecarPlanAll, urnet::SidecarWorkStepSkipped, "Keep the old error texts")};
  snapshot.has_earlier = true;
  snapshot.earlier_goals = urnet::SidecarPlanGoalList{GoalOf("Write a test for every rule of the old grammar", 18, 2'000)};
  return snapshot;
}

urnet::SidecarPlanSnapshot SampleLongPlan() {
  urnet::SidecarPlanSnapshot snapshot = SamplePlan();
  snapshot.size = urnet::SidecarSizeMedium;
  snapshot.omitted_count = 12;
  snapshot.truncated = true;
  urnet::SidecarPlanStepList steps;
  const auto add = [&steps](int count, const char* group, const char* state, const std::string& title) {
    for (int i = 0; i < count; ++i) {
      const auto number = static_cast<int64_t>(steps.size()) + 1;
      steps.push_back(StepOf(number, group, state, title + " " + std::to_string(number)));
    }
  };
  add(3, urnet::SidecarPlanNow, urnet::SidecarWorkStepDoing, "Port the rules of chapter");
  add(4, urnet::SidecarPlanNext, urnet::SidecarWorkStepTodo, "Port the rules of chapter");
  add(1, urnet::SidecarPlanFailed, urnet::SidecarWorkStepFailed, "Time chapter");
  add(20, urnet::SidecarPlanTodo, urnet::SidecarWorkStepTodo, "Port the rules of chapter");
  add(32, urnet::SidecarPlanDone, urnet::SidecarWorkStepDone, "Read chapter");
  snapshot.steps = std::move(steps);
  return snapshot;
}

urnet::SidecarPlanSnapshot SamplePlanItems() {
  urnet::SidecarPlanSnapshot snapshot = SamplePlan();
  urnet::SidecarPlanItems items;
  items.step_key = "s2";
  items.read = SampleRead(urnet::SidecarReadContent);
  items.cell = 1;
  const auto cell = [](const char* state, int64_t count) {
    urnet::SidecarPlanCell made;
    made.state = state;
    made.count = count;
    return made;
  };
  items.cells = urnet::SidecarPlanCellList{
      cell(urnet::SidecarWorkStepDone, 60),    cell(urnet::SidecarWorkStepFailed, 60), cell(urnet::SidecarWorkStepBlocked, 60),
      cell(urnet::SidecarWorkStepDoing, 60),   cell(urnet::SidecarWorkStepTodo, 60),   cell(urnet::SidecarWorkStepSkipped, 60),
      cell(urnet::SidecarWorkStepUnknown, 40)};
  std::vector<urnet::SidecarPlanItem> rows;
  const char* states[] = {urnet::SidecarWorkStepDone, urnet::SidecarWorkStepDone, urnet::SidecarWorkStepFailed,
                          urnet::SidecarWorkStepBlocked, urnet::SidecarWorkStepDoing, urnet::SidecarWorkStepTodo};
  for (int i = 0; i < 60; ++i) {
    urnet::SidecarPlanItem item;
    item.key = "i" + std::to_string(i);
    item.version = 1;
    item.state = states[i % 6];
    item.name = "grammar/rules/expression_" + std::to_string(61 + i) + ".y";
    if (i % 6 == 2) item.note = "two tests differ in the text of an error, and nobody has said yet which of them is right";
    rows.push_back(std::move(item));
  }
  SampleRows(items.list, items.rows, urnet::SidecarPlanItemList(std::move(rows)));
  snapshot.items = std::move(items);
  return snapshot;
}

urnet::SidecarPlanSnapshot SampleItemsElsewhere() {
  urnet::SidecarPlanSnapshot snapshot = SamplePlan();
  urnet::SidecarPlanItems items;
  items.step_key = "s2";
  items.read = SampleRead(urnet::SidecarReadUnavailable);
  items.cell = -1;
  items.elsewhere = true;
  snapshot.items = std::move(items);
  return snapshot;
}

urnet::SidecarPlanSnapshot SamplePlanWithoutGoal() {
  urnet::SidecarPlanSnapshot snapshot;
  snapshot.version = 1;
  snapshot.run = "run-parser";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarWorkStatus status;
  status.state = urnet::SidecarWorkRun;
  status.kind = urnet::SidecarWorkKindNoGoal;
  status.has_agents_running = true;
  status.agents_running = 1;
  status.bar = urnet::SidecarWorkBarStriped;
  status.counts = urnet::SidecarWorkCounts{};
  status.counts->has_files = true;
  status.counts->files_read = 12;
  status.counts->files_written = 3;
  status.counts->tool_calls = 41;
  status.counts->approvals_given = 2;
  status.activity = urnet::SidecarWorkActivityOffline;
  status.last_active_at_millis = Ago(9);
  snapshot.status = status;
  snapshot.end_unknown = true;
  return snapshot;
}

urnet::SidecarPlanSnapshot SamplePlanState(const char* state) {
  urnet::SidecarPlanSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(state);
  return snapshot;
}

}  // namespace urnw::sidecar::bot
