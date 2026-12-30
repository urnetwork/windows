// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/TemplateSamples.h"

#include <string>
#include <utility>

#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kDollar = 1'000'000'000;
constexpr char kDigest[] = "9b04c8e1f7a65d3320bb91c47e58a0f6d12c3b7a8894e0f5561dca2703be9f48";

urnet::SidecarProgramScheduleForm When(const char* every, int64_t hour) {
  urnet::SidecarProgramScheduleForm when;
  when.every = every;
  when.hour = hour;
  when.days = urnet::StringList{"mon"};
  when.hours = 4;
  when.hour_choices = urnet::Int64List{1, 2, 3, 4, 6, 8, 12, 24};
  when.zone = "Europe/Berlin";
  return when;
}

urnet::SidecarTemplate Template(const char* id, const char* name, const char* version, const char* summary) {
  urnet::SidecarTemplate one;
  one.key = id;
  one.name = name;
  one.version = version;
  one.summary = summary;
  one.languages = urnet::StringList{"Go", "Python", "TypeScript"};
  one.installs = urnet::StringList{"staticcheck", "ruff", "eslint"};
  one.when = When(urnet::SidecarScheduleWeekly, 6);
  one.sha256 = kDigest;
  return one;
}
urnet::SidecarTemplate Lint() {
  return Template("lint", "Find and fix lint", "1.4.0", "Runs the checks of each language and fixes what they find, a few at a time.");
}
urnet::SidecarTemplate Evals() {
  urnet::SidecarTemplate one =
      Template("evals", "Measure your rules", "1.1.0",
               "Runs the same tasks with and without a rule of the repository, and says which one helps.");
  one.can_draft = one.can_teach = true;
  return one;
}

urnet::SidecarTemplateFile File(const char* path, const char* action) {
  urnet::SidecarTemplateFile file;
  file.key = file.path = path;
  file.action = action;
  return file;
}

urnet::SidecarTemplateCheck Check(const char* tool, const char* version, const char* language, const char* command, bool holds) {
  urnet::SidecarTemplateCheck check;
  check.tool = tool;
  check.version = version;
  check.language = language;
  check.licence = "MIT";
  check.command = command;
  check.holds = holds;
  check.seconds = 300;
  check.sha256 = kDigest;
  return check;
}

urnet::SidecarDiffLine Line(const char* kind, const char* text, int64_t count = 0) {
  urnet::SidecarDiffLine line;
  line.kind = kind;
  line.text = text;
  line.count = count;
  return line;
}

urnet::SidecarTemplateEffect Effect(const char* verdict, int64_t gain, double low, double high) {
  urnet::SidecarTemplateEffect effect;
  effect.verdict = verdict;
  effect.gain_points = gain;
  effect.gain = static_cast<double>(gain) / 100;
  effect.low = low;
  effect.high = high;
  effect.up_to_points = 9;
  effect.wording_spread = 0.04;
  effect.margin = 0.05;
  effect.minimum_points = 8;
  return effect;
}
urnet::SidecarTemplateScore Score(const char* text, double pass, double passAll) {
  urnet::SidecarTemplateScore score;
  score.text = text;
  score.pass = pass;
  score.pass_all = passAll;
  score.has_per_pass = true;
  score.nano_usd_per_pass = 41'200'000;
  score.minutes_per_pass = 6.5;
  return score;
}
urnet::SidecarTemplateOpenings Openings(int64_t opened, int64_t known, int64_t notKnown, int64_t gain = 0) {
  urnet::SidecarTemplateOpenings openings;
  openings.opened_count = opened;
  openings.known_count = known;
  openings.not_known_count = notKnown;
  openings.rare = opened * 2 < known;
  openings.has_gain = gain != 0;
  openings.gain_points = gain;
  return openings;
}
urnet::SidecarTemplatePull Pull(const char* name, const char* ci) {
  urnet::SidecarTemplatePull pull;
  pull.name = name;
  pull.ci = ci;
  return pull;
}

}  // namespace

urnet::SidecarTemplatesSnapshot SampleTemplates() {
  urnet::SidecarTemplatesSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.templates = urnet::SidecarTemplateList{
      Lint(), Template("security", "Find security faults", "1.2.0", "Reads what changed for faults that others could use."),
      Template("dependencies", "Keep dependencies new", "1.0.3", "Updates one dependency at a time and runs the tests."),
      Template("tests", "Keep tests fast", "1.0.1", "Finds the slowest tests and makes them faster."), Evals(),
      Template("clean", "Remove what is unused", "0.9.0", "Finds code that nothing calls, and takes it out.")};
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateForm() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplates();
  urnet::SidecarTemplateForm form;
  form.template_ = Lint();
  form.change = urnet::SidecarTemplateInstall;
  form.when = When(urnet::SidecarScheduleWeekly, 6);
  snapshot.form = form;
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplatePlan() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplateForm();
  snapshot.form->repository = "github.com/acme/parser";
  snapshot.form->whole = true;
  snapshot.review = SampleReview();
  urnet::SidecarTemplatePlan plan;
  plan.template_ = Lint();
  plan.repository = "github.com/acme/parser";
  plan.base = "4be91c07d2";
  plan.languages = urnet::StringList{"Go", "Python"};
  plan.unsupported = urnet::StringList{"Zig"};
  plan.checks = urnet::SidecarTemplateCheckList{
      Check("staticcheck", "2026.1", "go", "staticcheck -f json -checks inherit ./...", true),
      Check("ruff", "0.14.2", "python", "ruff check --output-format json .", false)};
  plan.files = urnet::SidecarTemplateFileList{File(".ur/lint/checks.yml", urnet::SidecarTemplateFileNew),
                                              File(".github/workflows/lint-of-every-language-this-repository-has.yml",
                                                   urnet::SidecarTemplateFileNew),
                                              File("AGENTS.md", urnet::SidecarTemplateFileMerge),
                                              File("ruff.toml", urnet::SidecarTemplateFileKept),
                                              File(".ur/lint/baseline.json", urnet::SidecarTemplateFileBaseline)};
  plan.instructions = "Run the checks.\nFix at most ten findings, each in a commit of its own.\nNever turn a rule off.";
  plan.prefix = "ur/lint/";
  plan.when = snapshot.form->when;
  plan.runner_name = "agents";
  plan.model = "Qwen3.8 27B";
  plan.hosted = true;
  plan.agents = urnet::SidecarProgramReviewAgentList{SampleReviewAgent("fixer", urnet::SidecarReviewerAuto)};
  plan.run_budget_nano_usd = 2 * kDollar;
  plan.month_budget_nano_usd = 12 * kDollar;
  plan.sha256 = kDigest;
  snapshot.plan = plan;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateFile() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplatePlan();
  urnet::SidecarTemplateFileText text;
  text.file = File("AGENTS.md", urnet::SidecarTemplateFileMerge);
  text.added_count = 2;
  text.removed_count = 1;
  text.lines = urnet::SidecarDiffLineList{Line(urnet::SidecarDiffFold, "", 41),
                                          Line(urnet::SidecarDiffSame, "## Checks"),
                                          Line(urnet::SidecarDiffRemoved, "Run the linter before you commit."),
                                          Line(urnet::SidecarDiffAdded, "Run every check in .ur/lint/checks.yml before you commit."),
                                          Line(urnet::SidecarDiffAdded, "A new finding holds the branch back."),
                                          Line(urnet::SidecarDiffFold, "", 12)};
  snapshot.file = text;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleBlockedPlan() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplatePlan();
  snapshot.plan->blocked = urnet::SidecarTemplateNoRunner;
  snapshot.plan->runner_name.clear();
  snapshot.plan->create_nano_usd = 24 * kDollar;
  snapshot.review->can_act = false;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateReceipt() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplatePlan();
  urnet::SidecarTemplateReceipt receipt;
  receipt.program_id = "lint-parser";
  receipt.branch = "ur/lint/install";
  receipt.draft = true;
  receipt.finding_count = 318;
  snapshot.receipt = receipt;
  snapshot.review->stage = urnet::SidecarReviewStageDone;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateUpdate() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplatePlan();
  snapshot.templates.reset();
  snapshot.form->change = urnet::SidecarTemplateUpdate;
  snapshot.form->program_id = "lint-parser";
  snapshot.form->program_name = "Find and fix lint";
  snapshot.plan->previous = "1.3.2";
  snapshot.plan->changes = urnet::SidecarTemplateFileList{File("instructions.md", urnet::SidecarTemplateFileUpdate)};
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateDrafts() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplateUpdate();
  snapshot.form->template_ = Evals();
  snapshot.form->change = urnet::SidecarTemplateDrafts;
  snapshot.form->draft_model = "Kimi K3";
  snapshot.plan->template_ = Evals();
  snapshot.plan->previous.clear();
  snapshot.plan->changes.reset();
  snapshot.plan->draft_model = "Kimi K3";
  snapshot.plan->draft_label = "Private: runs where nobody else can read it";
  snapshot.plan->draft_nano_usd = 350'000'000;
  snapshot.review->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskDrafts, "", false)};
  snapshot.review->can_act = false;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTemplateNotYet() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplateForm();
  snapshot.install_state = urnet::SidecarInstallNotYet;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTeachForm() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplateForm();
  snapshot.form->template_ = Evals();
  snapshot.form->repository = "github.com/acme/parser";
  snapshot.form->teach = true;
  snapshot.form->library = "github.com/acme/widgetkit";
  snapshot.form->needs_draft_model = true;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTeachPlan() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTemplatePlan();
  snapshot.form = SampleTeachForm().form;
  snapshot.form->needs_draft_model = false;
  snapshot.form->draft_model = "Kimi K3";
  snapshot.form->whole = true;
  snapshot.plan->template_ = Evals();
  snapshot.plan->draft_model = "Kimi K3";
  snapshot.plan->draft_label = "Private: runs where nobody else can read it";
  snapshot.plan->draft_nano_usd = 350'000'000;
  urnet::SidecarTemplateTeachPlan teach;
  teach.library = "github.com/acme/widgetkit";
  teach.skill_paths = urnet::StringList{".agents/skills/widgetkit/SKILL.md", ".claude/skills/widgetkit/SKILL.md"};
  teach.mined_count = 22;
  teach.own_count = 2;
  teach.drafted_from_count = 6;
  teach.measured_on_count = 18;
  teach.needed_count = 9;
  teach.run_count = 126;
  teach.cost_nano_usd = 5'200'000'000;
  teach.asks_over_nano_usd = 2 * kDollar;
  teach.own_tasks_path = ".ur/evals/tasks";
  teach.unread_tasks = urnet::StringList{"resize.yaml", "notes.txt"};
  snapshot.plan->teach = teach;
  return snapshot;
}

urnet::SidecarTemplatesSnapshot SampleTeachTooFew() {
  urnet::SidecarTemplatesSnapshot snapshot = SampleTeachPlan();
  snapshot.plan->blocked = urnet::SidecarTemplateTeachTooFew;
  urnet::SidecarTemplateTeachPlan& teach = *snapshot.plan->teach;
  teach.mined_count = 5;
  teach.own_count = 1;
  teach.drafted_from_count = 1;
  teach.measured_on_count = 5;
  teach.run_count = 0;
  teach.cost_nano_usd = 0;
  teach.asks_over_nano_usd = 0;
  snapshot.review->can_act = false;
  return snapshot;
}

urnet::SidecarTemplateResultsSnapshot SampleTemplateChecks() {
  urnet::SidecarTemplateResultsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.program_id = "lint-parser";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.checks_version = 1;
  const auto finding = [](const char* id, const char* rule, const char* place, const char* message, const char* fix) {
    urnet::SidecarTemplateFinding made;
    made.key = id;
    made.rule = rule;
    made.place = place;
    made.message = message;
    made.fix = fix;
    made.can_mark = true;
    return made;
  };
  urnet::SidecarTemplateCheckRow paused;
  paused.key = "go-SA4006";
  paused.tool = "staticcheck";
  paused.language = "go";
  paused.state = urnet::SidecarTemplateCheckPaused;
  paused.reported_count = 50;
  paused.acted_on_count = 9;
  paused.not_useful_count = 31;
  paused.can_resume = true;
  urnet::SidecarTemplateCheckRow found;
  found.key = "python";
  found.tool = "ruff";
  found.language = "python";
  found.state = urnet::SidecarTemplateCheckFindings;
  found.has_counts = true;
  found.fixed_count = 14;
  found.left_count = 2;
  found.nano_usd_per_fix = 18'400'000;
  found.millis_per_fix = 42'300;
  found.holds = true;
  found.findings = urnet::SidecarTemplateFindingList{
      finding("f1", "B006", "tools/render.py:41", "Do not use mutable data structures for argument defaults",
              "Replace with None and make the list inside the function"),
      finding("f2", "S603", "tools/build/release_of_every_platform.py:212", "subprocess call: check for execution of untrusted input", "")};
  found.findings->at(1).not_useful = true;
  found.findings->at(1).can_mark = false;
  urnet::SidecarTemplateCheckRow passing;
  passing.key = "typescript";
  passing.tool = "eslint";
  passing.language = "typescript";
  passing.state = urnet::SidecarTemplateCheckPassing;
  passing.has_counts = true;
  passing.fixed_count = 6;
  urnet::SidecarTemplateChecks checks;
  checks.rows = urnet::SidecarTemplateCheckRowList{paused, found, passing};
  urnet::SidecarTemplateFastTests fast;
  fast.p90_millis = 74'200;
  fast.budget_millis = 60'000;
  urnet::SidecarTemplateSlowTest slow;
  slow.test = "TestParserReadsEveryGrammarOfTheRepository";
  slow.millis = 18'900;
  fast.slowest = urnet::SidecarTemplateSlowTestList{slow};
  checks.fast = fast;
  checks.open = Pull("#42", "passing");
  snapshot.checks = checks;
  return snapshot;
}

urnet::SidecarTemplateResultsSnapshot SampleNoChecks() {
  urnet::SidecarTemplateResultsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadEmpty);
  return snapshot;
}

urnet::SidecarTemplateResultsSnapshot SampleTemplateReport() {
  urnet::SidecarTemplateResultsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.program_id = "evals-parser";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarTemplateReport report;
  report.path = "AGENTS.md";
  report.always_read = true;
  report.sha256 = kDigest;
  report.effect = Effect(urnet::SidecarTemplateNoDifference, 3, -0.06, 0.09);
  report.scores = urnet::SidecarTemplateScoreList{
      Score("", 0.61, 0.38), Score("Run the tests of a package before you change it, and again after.", 0.64, 0.4),
      Score("Before and after each change, run that package's tests.", 0.62, 0.41)};
  report.model = "Qwen3.8 27B";
  report.cli = "ur 1.18.0";
  report.tasks = urnet::StringList{"fix-overflow", "add-flag", "rename-type", "split-file"};
  report.run_count = 5;
  report.total_run_count = 60;
  urnet::SidecarTemplateDraft draft;
  draft.kind_id = urnet::SidecarTemplateDraftRepository;
  draft.model = "Kimi K3";
  draft.effect = Effect(urnet::SidecarTemplateHelps, 14, 0.05, 0.22);
  draft.before = Score("", 0.61, 0.38);
  draft.after = Score("", 0.75, 0.52);
  draft.lines = urnet::SidecarDiffLineList{
      Line(urnet::SidecarDiffRemoved, "Run the tests of a package before you change it, and again after."),
      Line(urnet::SidecarDiffAdded, "Run go test on the package you change. If a test fails, fix the code and not the test.")};
  draft.drafted_from = urnet::StringList{"fix-overflow", "add-flag"};
  draft.measured_on = urnet::StringList{"rename-type", "split-file"};
  draft.pull = Pull("#57", "passing");
  report.drafts = urnet::SidecarTemplateDraftList{draft};
  snapshot.report = report;
  return snapshot;
}

urnet::SidecarTemplateResultsSnapshot SampleSkillReport() {
  urnet::SidecarTemplateResultsSnapshot snapshot = SampleTemplateReport();
  urnet::SidecarTemplateReport& report = *snapshot.report;
  report.path = ".agents/skills/widgets/SKILL.md";
  report.skill = "widgets";
  report.always_read = false;
  report.effect->verdict = urnet::SidecarTemplateRarelyOpened;
  report.scores->at(1).openings = Openings(5, 18, 2, 25);
  report.scores->at(2).openings = Openings(12, 20, 0, 10);
  report.scores->push_back(Score("---\nname: widgets\n---", 0.59, 0.36));
  report.scores->at(3).openings = Openings(9, 20, 1, 15);
  urnet::SidecarTemplateDraft& draft = report.drafts->at(0);
  draft.kind_id = urnet::SidecarTemplateDraftDescription;
  draft.before->openings = Openings(3, 10, 0);
  draft.after->openings = Openings(9, 10, 0);
  draft.lines = urnet::SidecarDiffLineList{
      Line(urnet::SidecarDiffRemoved, "description: About widgets."),
      Line(urnet::SidecarDiffAdded, "description: How to build, test and ship a widget. Read it before you change one."),
      Line(urnet::SidecarDiffFold, "", 38)};
  report.dropped_draft_count = 1;
  return snapshot;
}

urnet::SidecarTemplateResultsSnapshot SampleLibraryReport(const char* state) {
  urnet::SidecarTemplateResultsSnapshot snapshot = SampleTemplateReport();
  urnet::SidecarTemplateReport& report = *snapshot.report;
  report.path = ".agents/skills/widgetkit/SKILL.md";
  report.skill = "widgetkit";
  report.always_read = false;
  report.library = "github.com/acme/widgetkit";
  report.teach_state_id = state;
  report.drafted_from = urnet::StringList{"add-button", "fix-layout"};
  report.tasks = urnet::StringList{"fix-overflow", "add-flag", "rename-type", "split-file", "add-theme", "fix-focus"};
  report.drafts.reset();
  if (report.teach_state_id != urnet::SidecarTemplateTeachMeasured) {
    report.effect.reset();
    report.sha256.clear();
    report.scores = urnet::SidecarTemplateScoreList{Score("", 0.93, 0.88)};
    return snapshot;
  }
  report.effect = Effect(urnet::SidecarTemplateHelps, 21, 0.09, 0.33);
  report.effect->clearer_description = true;
  report.scores = urnet::SidecarTemplateScoreList{Score("", 0.47, 0.2), Score("---\nname: widgetkit\n---", 0.68, 0.5)};
  report.scores->at(1).openings = Openings(12, 30, 0, 38);
  report.skill_lines = urnet::SidecarDiffLineList{
      Line(urnet::SidecarDiffAdded, "---"), Line(urnet::SidecarDiffAdded, "name: widgetkit"),
      Line(urnet::SidecarDiffAdded, "description: Build a window with widgetkit. Read it before you add a control."),
      Line(urnet::SidecarDiffAdded, "---"), Line(urnet::SidecarDiffAdded, "Every control needs a name for a screen reader.")};
  report.addition = Pull("#9", "passing");
  return snapshot;
}

}  // namespace urnw::sidecar::bot
