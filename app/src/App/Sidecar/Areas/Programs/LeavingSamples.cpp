// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/LeavingSamples.h"

#include <string>
#include <utility>

#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kDollar = 1'000'000'000;
constexpr char kDigest[] = "3f1c0b7e52a94d86b0c5e7193aa2f64d8e0b9c7715d3426fa8be60914c27d5f3";

urnet::SidecarProgramRunner Runner(const char* name, const char* unfit) {
  urnet::SidecarProgramRunner runner;
  runner.key = name;
  runner.name = name;
  runner.unfit = unfit;
  return runner;
}

urnet::SidecarProgramFinish Finish() {
  urnet::SidecarProgramFinish finish;
  finish.key = "f1";
  finish.repository = "acme/parser";
  finish.branch = "weekly/dependency-updates";
  finish.target = "main";
  finish.remote = "origin";
  finish.practice = urnet::SidecarFinishPullRequest;
  return finish;
}

urnet::SidecarProgramScheduleForm Form() {
  urnet::SidecarProgramScheduleForm form;
  form.every = urnet::SidecarScheduleWeekly;
  form.hour = 21;
  form.minute = 30;
  form.days = urnet::StringList{"mon", "thu"};
  form.hours = 4;
  form.hour_choices = urnet::Int64List{1, 2, 3, 4, 6, 8, 12, 24};
  form.has_due = true;
  form.due_hour = 7;
  form.due_minutes = 60;
  form.due_choices = urnet::Int64List{15, 30, 60, 120, 240};
  form.zone = "Europe/Berlin";
  form.runner = "nas";
  form.runners = urnet::SidecarProgramRunnerList{Runner("nas", urnet::SidecarRunnerFits),
                                                 Runner("studio", urnet::SidecarRunnerThisDevice),
                                                 Runner("old-laptop", urnet::SidecarRunnerNotLive)};
  form.catch_up_minutes = 360;
  form.pause_minutes = 1440;
  form.catch_up_choices = urnet::Int64List{0, 60, 360, 720, 1440, 4320};
  form.pause_choices = urnet::Int64List{60, 360, 1440, 4320, 10080};
  form.tools = urnet::StringList{"shell", "edit", "fetch", "mail_send"};
  form.recipients = urnet::StringList{"dana@example.com", "build-reports@example.org"};
  form.sites = urnet::StringList{"pkg.example.com"};
  form.allows_finish = true;
  form.finishes = urnet::SidecarProgramFinishList{Finish()};
  form.run_budget = "2.50";
  form.month_budget = "20";
  return form;
}

urnet::SidecarProgramScheduleTerms Terms() {
  const urnet::SidecarProgramScheduleForm form = Form();
  urnet::SidecarProgramScheduleTerms terms;
  terms.widens = urnet::StringList{"May send mail to build-reports@example.org",
                                   "May update the pull request of weekly/dependency-updates in acme/parser"};
  terms.agents = urnet::SidecarProgramReviewAgentList{SampleReviewAgent("lead", urnet::SidecarReviewerAuto),
                                                      SampleReviewAgent("coder", urnet::SidecarReviewerNone)};
  terms.when = form;
  terms.zone = form.zone;
  terms.runner_name = "nas";
  terms.catch_up_minutes = form.catch_up_minutes;
  terms.pause_minutes = form.pause_minutes;
  terms.tools = form.tools;
  terms.recipients = form.recipients;
  terms.sites = form.sites;
  terms.finishes = form.finishes;
  terms.run_budget_nano_usd = 2 * kDollar + kDollar / 2;
  terms.month_budget_nano_usd = 20 * kDollar;
  terms.has_cheapest = true;
  terms.cheapest_seconds = 2 * 3600;
  terms.cheapest_saves_nano_usd = 400'000'000;
  return terms;
}

urnet::SidecarProgramCount Count(const char* id, int64_t count) {
  urnet::SidecarProgramCount made;
  made.id = id;
  made.count = count;
  return made;
}

urnet::SidecarProgramContents Contents() {
  urnet::SidecarProgramContents contents;
  contents.name = "Weekly dependency update";
  contents.description = "Updates each dependency that has a newer minor version, one at a time, and runs the tests.";
  urnet::SidecarProgramFileAgent lead;
  lead.name = "lead";
  lead.model = "Qwen3.8 27B";
  urnet::SidecarProgramFileAgent coder = lead;
  coder.name = "coder";
  contents.agents = urnet::SidecarProgramFileAgentList{lead, coder};
  contents.counts = urnet::SidecarProgramCountList{Count("agents", 2), Count("edges", 1), Count("inputs", 1)};
  contents.removed_count = 3;
  contents.removed = urnet::SidecarProgramCountList{Count("private key", 1), Count("access token", 2)};
  contents.byte_count = 47'213;
  return contents;
}

urnet::SidecarDiffLine Line(const char* kind, const char* text, int64_t count = 0) {
  urnet::SidecarDiffLine line;
  line.kind = kind;
  line.text = text;
  line.count = count;
  return line;
}

urnet::SidecarProposalAgent Proposed(const char* name, const char* role) {
  urnet::SidecarProposalAgent agent;
  agent.name = name;
  agent.role = role;
  agent.model = "Qwen3.8 27B";
  agent.profile = "coder";
  return agent;
}

urnet::SidecarProgramArchiveSnapshot Archive(const char* act) {
  urnet::SidecarProgramArchiveSnapshot snapshot;
  snapshot.version = 1;
  snapshot.act = act;
  snapshot.program_id = "dependencies";
  snapshot.review = SampleReview();
  snapshot.contents = Contents();
  return snapshot;
}

urnet::SidecarProgramImportAgent Imported(const char* name, const char* role) {
  urnet::SidecarProgramImportAgent agent;
  agent.name = name;
  agent.role = role;
  agent.model = "Qwen3.8 27B";
  agent.profile = "coder";
  agent.tools = urnet::StringList{"shell", "edit", "search"};
  agent.profile_tools = true;
  urnet::SidecarProgramBudget budget;
  budget.run_nano_usd = kDollar / 2;
  budget.month_nano_usd = 4 * kDollar;
  agent.budget = budget;
  return agent;
}

}  // namespace

urnet::SidecarReview SampleReview() {
  urnet::SidecarReview review;
  review.version = 1;
  review.stage = urnet::SidecarReviewStageReview;
  review.can_act = true;
  return review;
}

urnet::SidecarReviewAsk SampleAsk(const char* kind, const char* agent, bool accepted) {
  urnet::SidecarReviewAsk ask;
  ask.key = std::string(kind) + agent;
  ask.kind = kind;
  if (*agent) ask.agents = urnet::StringList{agent};
  ask.disclosure = SampleDisclosure();
  ask.accepted = accepted;
  return ask;
}

urnet::SidecarProgramReviewAgent SampleReviewAgent(const char* name, const char* reviewer) {
  urnet::SidecarProgramReviewAgent agent;
  agent.name = name;
  agent.model = "Qwen3.8 27B";
  agent.label = "Private: runs where nobody else can read it";
  agent.reviewer = reviewer;
  if (agent.reviewer != urnet::SidecarReviewerNone) {
    agent.reviewer_model = "Kimi K3";
    agent.hold_nano_usd = 84'000'000;
  }
  return agent;
}

urnet::SidecarProgramScheduleSnapshot SampleSchedule() {
  urnet::SidecarProgramScheduleSnapshot snapshot;
  snapshot.version = 1;
  snapshot.program_id = "dependencies";
  snapshot.program_name = "Weekly dependency update";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.form = Form();
  urnet::SidecarReview review;
  review.stage = urnet::SidecarReviewStageForm;
  review.can_review = true;
  snapshot.review = review;
  return snapshot;
}

urnet::SidecarProgramScheduleSnapshot SampleNewSchedule() {
  urnet::SidecarProgramScheduleSnapshot snapshot = SampleSchedule();
  urnet::SidecarProgramScheduleForm& form = *snapshot.form;
  form.every = urnet::SidecarScheduleOnce;
  form.hour = 9;
  form.minute = 0;
  form.has_due = false;
  form.runner.clear();
  form.tools.reset();
  form.recipients.reset();
  form.sites.reset();
  form.allows_finish = false;
  form.finishes.reset();
  form.run_budget = "5";
  form.month_budget = "2";
  form.problems = urnet::StringList{urnet::SidecarScheduleNeedsDate, urnet::SidecarScheduleNeedsRunner,
                                    urnet::SidecarScheduleMonthUnderRun};
  snapshot.review->can_review = false;
  return snapshot;
}

urnet::SidecarProgramScheduleSnapshot SampleScheduleReview() {
  urnet::SidecarProgramScheduleSnapshot snapshot = SampleSchedule();
  snapshot.review = SampleReview();
  snapshot.review->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskModel, "coder", false)};
  snapshot.review->can_act = false;
  snapshot.terms = Terms();
  return snapshot;
}

urnet::SidecarProgramScheduleSnapshot SampleSchedulePending() {
  urnet::SidecarProgramScheduleSnapshot snapshot = SampleSchedule();
  snapshot.review = SampleReview();
  snapshot.review->stage = urnet::SidecarReviewStagePending;
  snapshot.terms = Terms();
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleExport() {
  urnet::SidecarProgramArchiveSnapshot snapshot = Archive(urnet::SidecarProgramExport);
  snapshot.history = true;
  snapshot.contents->history = true;
  // each kind a history holds
  for (const auto& kind :
       {Count("sessions", 4), Count("messages", 212), Count("untrusted", 9), Count("files", 6), Count("omitted", 2),
        Count("private runs", 1), Count("outside mail", 3), Count("calendar events", 5), Count("fetched pages", 14),
        Count("file reads", 88), Count("web searches", 7), Count("connected services", 2)}) {
    snapshot.contents->counts->push_back(kind);
  }
  urnet::SidecarProgramBinary file;
  file.key = kDigest;
  file.type = "image/png";
  file.byte_count = 182'044;
  snapshot.contents->binary = urnet::SidecarProgramBinaryList{file};
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleGoal() {
  urnet::SidecarProgramArchiveSnapshot snapshot = Archive(urnet::SidecarProgramExport);
  snapshot.for_goal = true;
  snapshot.goal = "Update only the dependencies that have a known security fault";
  snapshot.contents.reset();
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  snapshot.editor = snapshot.review;
  snapshot.editor->can_review = true;
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleEditor() {
  urnet::SidecarProgramArchiveSnapshot snapshot = SampleGoal();
  snapshot.editor = SampleReview();
  snapshot.editor->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskEditor, "", true)};
  urnet::SidecarProgramEditorTerms terms;
  terms.goal = snapshot.goal;
  terms.model = "Qwen3.8 27B";
  snapshot.editor_terms = terms;
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleProposal() {
  urnet::SidecarProgramArchiveSnapshot snapshot = SampleEditor();
  urnet::SidecarProgramProposal proposal;
  proposal.version = 1;
  proposal.name = "Security updates";
  proposal.description = "Updates the dependencies that have a known fault, and nothing else.";
  proposal.goal = snapshot.goal;
  proposal.model = "Qwen3.8 27B";
  proposal.untrusted = true;
  urnet::SidecarProposalAgent lead = Proposed("lead", "Plans the work and hands it out");
  lead.diff = urnet::SidecarDiffLineList{
      Line(urnet::SidecarDiffSame, "Look at go.mod."),
      Line(urnet::SidecarDiffRemoved, "For each dependency that has a newer minor version:"),
      Line(urnet::SidecarDiffAdded, "For each dependency that has a known security fault:"),
      Line(urnet::SidecarDiffFold, "", 6),
      Line(urnet::SidecarDiffSame, "Never change a major version.")};
  lead.needs_plan = true;
  lead.hidden_count = 2;
  urnet::SidecarProposalAgent tests = Proposed("tests", "Runs the tests");
  tests.instructions = "Run go test ./... and report the last lines whatever they say.";
  urnet::SidecarProposalAgent notes = Proposed("notes", "Writes the release notes");
  notes.left_out = true;
  proposal.agents = urnet::SidecarProposalAgentList{lead, tests, notes};
  urnet::SidecarProgramEdge edge;
  edge.from = "lead";
  edge.to = "tests";
  edge.launches = true;
  proposal.edges = urnet::SidecarProgramEdgeList{edge};
  snapshot.proposal = proposal;
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleShare(const char* audience) {
  urnet::SidecarProgramArchiveSnapshot snapshot = Archive(urnet::SidecarProgramShare);
  urnet::SidecarProgramContents& contents = *snapshot.contents;
  contents.audience = audience;
  if (LinkForOf(audience) != LinkFor::Unsaid) {
    snapshot.audience = audience;
    contents.audiences = snapshot.audiences = urnet::StringList{urnet::SidecarShareTeam, urnet::SidecarShareAnyone};
  }
  contents.link = "https://programs-example.example.com/7Qm3vK2pX9";
  contents.warning = urnet::SidecarShareNoneAlwaysOn;
  urnet::SidecarProgramServer server;
  server.key = "nas";
  server.name = "nas";
  contents.servers = urnet::SidecarProgramServerList{server};
  // as the core writes them
  contents.lines = urnet::StringList{
      "Shares the whole program",
      audience == std::string_view{urnet::SidecarShareTeam}
          ? "Anyone with the link sees the description; the team's members, signed in, see the graph and the file"
          : "Anyone with the link sees the description; anyone signed in with a URnetwork account sees the graph and the "
            "file"};
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleSmallerShare() {
  urnet::SidecarProgramArchiveSnapshot snapshot = SampleShare(urnet::SidecarShareAnyone);
  snapshot.for_goal = true;
  snapshot.goal = "Update only the dependencies that have a known security fault";
  snapshot.contents->name = "Security updates";
  snapshot.contents->description = "Updates the dependencies that have a known fault, and nothing else.";
  snapshot.contents->goal = snapshot.goal;
  snapshot.contents->lines->front() = "Shares the part of the program for the goal: " + snapshot.goal;
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleDescribedShare() {
  urnet::SidecarProgramArchiveSnapshot snapshot = SampleShare(urnet::SidecarShareAnyone);
  snapshot.takes_description = true;
  snapshot.description = "Keeps the photos of every phone in the house in one place, and names what it could not read.";
  snapshot.description_over_count = 12;
  return snapshot;
}

urnet::SidecarProgramArchiveSnapshot SampleSentShare(const char* stage) {
  urnet::SidecarProgramArchiveSnapshot snapshot = SampleShare(urnet::SidecarShareAnyone);
  snapshot.review->stage = stage;
  snapshot.review->can_act = false;
  return snapshot;
}

urnet::SidecarProgramImportSnapshot SampleImport() {
  urnet::SidecarProgramImportSnapshot snapshot;
  snapshot.version = 1;
  snapshot.review = SampleReview();
  snapshot.review->can_act = false;
  urnet::SidecarProgramImport file;
  file.name = "Review every open pull request";
  file.description = "Reads each open pull request and leaves one comment with what it found.";
  file.template_origin = "pull-request-review";
  file.sha256 = kDigest;
  file.has_schedule = true;
  file.trigger = "daily 07:00";
  file.has_history = true;
  file.history_byte_count = 1'204'000;
  urnet::SidecarProgramImportAgent lead = Imported("lead", "Hands out the pull requests");
  lead.budget_lowered = true;
  lead.file_budget = lead.budget;
  lead.file_budget->run_nano_usd = 5 * kDollar;
  urnet::SidecarProgramImportAgent reviewer = Imported("reviewer", "Reads one pull request");
  reviewer.model = "a-model-of-theirs";
  reviewer.needs_model = true;
  reviewer.check = urnet::SidecarImportModelRefused;
  reviewer.dropped_tools = urnet::StringList{"mail_send"};
  file.agents = urnet::SidecarProgramImportAgentList{lead, reviewer};
  file.models = urnet::StringList{"Qwen3.8 27B", "Kimi K3", "DeepSeek V4 Flash"};
  snapshot.import = file;
  return snapshot;
}

urnet::SidecarProgramImportSnapshot SampleUnreadImport() {
  urnet::SidecarProgramImportSnapshot snapshot;
  snapshot.version = 1;
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  snapshot.review->problem = urnet::SidecarReviewProblemRefused;
  return snapshot;
}

}  // namespace urnw::sidecar::bot
