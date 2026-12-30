// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunSamples.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AttachedParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ModelSamples.h"
#include "Sidecar/Areas/Bot/RunScreen.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Row = urnet::SidecarThreadRow;
using RowText = std::pair<Row, std::string>;

constexpr const char* kAgent = "agent-fix-login";
constexpr const char* kRun = "run-6c5d2f43";
constexpr int64_t kMinute = 60'000;

int64_t InMinutes(int64_t minutes) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() + minutes * kMinute;
}

template <class Snapshot>
std::shared_ptr<const Snapshot> Said(Snapshot snapshot) {
  return std::make_shared<const Snapshot>(std::move(snapshot));
}

// ---- the thread ----

Row RowOf(int number, const char* kind) {
  Row row;
  row.key = "row-" + std::to_string(number);
  row.version = 1;
  row.kind = kind;
  row.time_millis = InMinutes(-60);
  row.run_id = kRun;
  return row;
}

RowText Prompt(int number, std::string text) {
  Row row = RowOf(number, urnet::SidecarThreadUser);
  row.person = true;
  return {row, std::move(text)};
}
// A teammate's task, to the letter; "" where the network has no address for them.
RowText Guest(int number, std::string name, std::string text) {
  Row row = RowOf(number, urnet::SidecarThreadUser);
  row.is_guest = true;
  row.guest_name = std::move(name);
  return {row, std::move(text)};
}
RowText Answer(int number, std::string text, bool writing = false) {
  Row row = RowOf(number, urnet::SidecarThreadAnswer);
  row.writing = writing;
  return {row, std::move(text)};
}
RowText Thinking(int number, std::string text) { return {RowOf(number, urnet::SidecarThreadThinking), std::move(text)}; }

RowText Tool(int number, std::string name, std::string summary, const char* state, std::string output) {
  Row row = RowOf(number, urnet::SidecarThreadTool);
  row.tool = urnet::SidecarThreadToolView{};
  row.tool->name = std::move(name);
  row.tool->summary = std::move(summary);
  row.tool->state = state;
  row.tool->duration_millis = state == std::string_view(urnet::SidecarThreadToolRunning) ? -1 : 4200;
  return {row, std::move(output)};
}

RowText Edit(int number) {
  RowText edit = Tool(number, "edit", "server/session/refresh.go", urnet::SidecarThreadToolDone, "");
  urnet::SidecarThreadDiff diff;
  diff.lines = {{false, false, "\tnow := clock.Now()"},
                {false, true, "-\tif token.ExpiresAt.Before(now) {"},
                {true, false, "+\tif token.ExpiresAt.Add(clockLeeway).Before(now) {"},
                {false, false, "\t\treturn nil, errExpired"}};
  diff.added_count = diff.removed_count = 1;
  diff.omitted_line_count = 12;
  edit.first.tool->diff = diff;
  edit.first.tool->duration_millis = 300;
  return edit;
}

RowText Search(int number) {
  RowText search = Tool(number, "web_search", "refresh token clock skew leeway", urnet::SidecarThreadToolDone, "");
  urnet::SidecarThreadSearch found;
  found.results = {{"The OAuth 2.0 Authorization Framework: Bearer Token Usage", "https://www.rfc-editor.org/rfc/rfc6750",
                    "rfc-editor.org", "", "A client and a server whose clocks differ see a token end at another moment."},
                   {"JSON Web Token (JWT)", "https://www.rfc-editor.org/rfc/rfc7519", "rfc-editor.org", "",
                    "Implementers may provide for some small leeway, usually no more than a few minutes."}};
  found.nano_usd = 5'000'000;
  found.disclosure_id = "search:web";
  found.provider_name = "Example Search";
  found.tier_id = urnet::SidecarModelTierNotPrivate;
  found.passed_over = urnet::SidecarThreadSearchPassedList{
      {"first", "First Example Search", urnet::SidecarThreadSearchPassedRateLimited}};
  search.first.tool->search = found;
  return search;
}

RowText Status(int number, int64_t nanoUsd) {
  Row row = RowOf(number, urnet::SidecarThreadStatus);
  row.status = urnet::SidecarThreadStatusView{};
  row.status->model = "Qwen3 Coder 480B";
  row.status->label = "A1";
  row.status->tier_id = urnet::SidecarModelTierEnterprise;
  row.status->provider_name = "Example Cloud";
  row.status->nano_usd = nanoUsd;
  row.status->run_nano_usd = 41'200'000;
  return {row, ""};
}

RowText Line(int number, const char* what, std::string text = {}, int64_t first = 0, int64_t second = 0) {
  Row row = RowOf(number, urnet::SidecarThreadLine);
  row.line = urnet::SidecarThreadLineView{};
  row.line->what = what;
  row.line->text = std::move(text);
  row.line->first = first;
  row.line->second = second;
  return {row, ""};
}

RowText Plan(int number) {
  Row row = RowOf(number, urnet::SidecarThreadPlan);
  urnet::SidecarThreadPlanView plan;
  plan.goal = "Sign-in keeps working when a device's clock is wrong";
  plan.steps = urnet::SidecarThreadPlanStepList{};
  const auto step = [&plan](std::string title, const char* state) {
    urnet::SidecarThreadPlanStep made;
    made.id = std::to_string(plan.steps->size());
    made.title = std::move(title);
    made.state = state;
    plan.steps->push_back(made);
  };
  step("Reproduce it with a clock 4 minutes behind", urnet::SidecarWorkStepDone);
  step("Give the session token's check some leeway", urnet::SidecarWorkStepDoing);
  step("Say on the sign-in page that the device's clock is wrong, with a way to its settings",
       urnet::SidecarWorkStepTodo);
  plan.total_step_count = 5;
  plan.done_count = 1;
  plan.added_count = 1;
  row.plan = plan;
  return {row, ""};
}

RowText Review(int number) {
  Row row = RowOf(number, urnet::SidecarThreadReview);
  urnet::SidecarThreadReviewView review;
  review.model = "GPT-5.4";
  review.nano_usd = 12'000'000;
  review.passed = true;
  review.severity = "minor";
  review.reasons = {{"Is every change covered by a test?", "The leeway's upper bound has no test.",
                     "server/session/refresh_test.go has cases for 0 and 4 minutes, and none past the limit."}};
  row.review = review;
  return {row, ""};
}

RowText Result(int number) {
  Row row = RowOf(number, urnet::SidecarThreadResult);
  urnet::SidecarThreadResultView result;
  result.check = "passed";
  result.check_detail = "go test ./session, 48 tests";
  urnet::SidecarThreadOpen open;
  open.id = "work-1";
  open.title = "Branch fix-login isn't merged";
  open.why = "Two commits";
  open.can_preview = true;
  result.left_open = {open};
  urnet::SidecarThreadMemory memory;
  memory.id = "m1";
  memory.text = "The session tests need a fake clock: refresh_test.go has one.";
  result.remembered = {memory};
  row.result = result;
  return {row, ""};
}

RowText Decided(int number, const char* state) {
  Row row = RowOf(number, urnet::SidecarThreadApproval);
  row.approval = urnet::SidecarThreadApprovalView{};
  row.approval->approval_id = "decided-" + std::to_string(number);
  row.approval->text = "git push origin fix-login";
  row.approval->state = state;
  return {row, ""};
}

RowText Gone(int number) {
  Row row = RowOf(number, urnet::SidecarThreadGone);
  row.gone = urnet::SidecarThreadGoneExpired;
  return {row, ""};
}

std::shared_ptr<const urnet::SidecarThreadSnapshot> Thread(std::vector<RowText> parts, bool running = false,
                                                           std::vector<Row> waiting = {}) {
  urnet::SidecarThreadSnapshot thread;
  thread.version = 1;
  thread.agent_id = kAgent;
  thread.run_id = kRun;
  thread.read = SampleRead(urnet::SidecarReadContent);
  thread.follow = urnet::SidecarThreadLive;
  thread.running = running;
  thread.at_newest = true;
  urnet::SidecarThreadRowList rows;
  urnet::SidecarTextEditList texts;
  for (auto& [row, text] : parts) {
    if (!text.empty()) {
      urnet::SidecarTextEdit edit;
      edit.key = row.key;
      edit.text = std::move(text);
      texts.push_back(std::move(edit));
    }
    rows.push_back(std::move(row));
  }
  SampleRows(thread.list, thread.rows, std::move(rows));
  thread.texts = std::move(texts);
  if (!waiting.empty()) thread.waiting = std::move(waiting);
  return Said(std::move(thread));
}

std::vector<RowText> Talk() {
  return {Prompt(1, "People have to sign in again each morning, on laptops alone. Find out why and fix it."),
          Thinking(2, "The laptops sleep at night. A clock that falls behind while it sleeps would make a fresh token look old."),
          Tool(3, "bash", "go test ./session -run Refresh", urnet::SidecarThreadToolFailed,
               "--- FAIL: TestRefreshBehind (0.00s)\n    refresh_test.go:41: token refused 4m0s before it ends\nFAIL"),
          Search(4),
          Answer(5,
                 "The session token's refresh is refused when the device's clock is behind.\n\nThe check compares the "
                 "token's end with the device's own time, and a laptop that slept is a few minutes late. I'll allow for "
                 "that, up to 5 minutes, and leave the token's life as it is."),
          Edit(6),
          Status(7, 3'100'000)};
}

// ---- the run around it ----

urnet::SidecarBotRunSnapshot Run() {
  urnet::SidecarBotRunSnapshot run;
  run.version = 1;
  run.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarBotRunSession session;
  session.agent_id = kAgent;
  session.run_id = kRun;
  session.name = "fix-login";
  session.state = urnet::SidecarBotSessionOpen;
  session.strength_id = "strong";
  session.context_tokens = 182'310;
  session.context_window = 200'000;
  session.context_percent = 91;
  session.context_near_full = true;
  run.session = session;
  urnet::SidecarBotRunModel model;
  model.name = "Qwen3 Coder 480B";
  model.short_name = "Qwen3 Coder 480B";
  model.seen = urnet::SidecarBotModelSeenTee;
  model.tier_id = urnet::SidecarModelTierEnterprise;
  run.model = model;
  run.has_agent_count = true;
  run.agent_count = 3;
  run.has_balance = true;
  run.balance_nano_usd = 12'400'000'000;
  return run;
}

urnet::SidecarBotRunSnapshot Working() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.session->running = run.can_queue = run.can_stop = true;
  run.model->stop_charged = true;
  return run;
}

std::shared_ptr<const urnet::SidecarLeftOpenSnapshot> LeftOpen(bool amber) {
  urnet::SidecarLeftOpenSnapshot open;
  open.version = 1;
  open.read = SampleRead(urnet::SidecarReadContent);
  open.open_count = 5;
  open.question_count = 2;
  open.work_count = 3;
  open.amber = amber;
  return Said(std::move(open));
}

std::shared_ptr<const urnet::SidecarPlanSnapshot> WorkOf(const std::string& waitsFor = {}) {
  urnet::SidecarWorkStatus status;
  status.state = urnet::SidecarWorkRun;
  status.goal = "Sign-in keeps working when a device's clock is wrong";
  status.kind = urnet::SidecarWorkKindSteps;
  status.finished = 1;
  status.total = 5;
  status.added = 1;
  status.time_left_seconds = 600;
  status.bar = urnet::SidecarWorkBarSegments;
  status.segments = {{urnet::SidecarWorkStepDone, 1}, {urnet::SidecarWorkStepDoing, 0.4}, {urnet::SidecarWorkStepTodo, 0},
                     {urnet::SidecarWorkStepTodo, 0}, {urnet::SidecarWorkStepTodo, 0}};
  status.activity = urnet::SidecarWorkActivityWorking;
  status.activity_text = "Running go test";
  if (!waitsFor.empty()) {
    status.activity = urnet::SidecarWorkActivityWaiting;
    status.activity_text.clear();
    status.time_left_seconds = 0;
    status.waits = {{"wait-1", waitsFor, "", InMinutes(-4)}};
  }
  urnet::SidecarPlanSnapshot plan;
  plan.version = 1;
  plan.agent = kAgent;
  plan.run = kRun;
  plan.status = status;
  return Said(std::move(plan));
}

// A run that reports no plan: what it did so far.
std::shared_ptr<const urnet::SidecarPlanSnapshot> WorkWithoutPlan() {
  urnet::SidecarPlanSnapshot plan = *WorkOf();
  urnet::SidecarWorkStatus status;
  status.state = urnet::SidecarWorkRun;
  status.kind = urnet::SidecarWorkKindNoGoal;
  status.bar = urnet::SidecarWorkBarStriped;
  status.activity = urnet::SidecarWorkActivityWorking;
  status.activity_text = "Running go test";
  status.counts = urnet::SidecarWorkCounts{};
  status.counts->has_files = true;
  status.counts->files_read = 12;
  status.counts->files_written = 3;
  status.counts->files_open = 1;
  status.counts->tool_calls = 41;
  status.counts->approvals_waiting = 1;
  plan.status = status;
  return Said(std::move(plan));
}

urnet::SidecarRunIntent Understood() {
  urnet::SidecarRunIntent intent;
  intent.goal = "Laptops stay signed in overnight, and the token lives no longer than it does now.";
  intent.ask = "Find out why people have to sign in again each morning, and fix it.";
  intent.asks = {{"Find out why people have to sign in again each morning, on laptops alone.", ""},
                 {"Fix it.", ""}};
  intent.done = "A test with a clock 4 minutes behind passes, and one with a token that ended an hour ago still fails.";
  intent.first_pass = {"A failing test that shows it", "The check allows up to 5 minutes"};
  intent.first_pass_minutes = 20;
  intent.later = {{"Say on the sign-in page that the device's clock is wrong", "It helps only where the clock is hours off", "do"}};
  intent.also = {{"The same check in the desktop app", "It has a copy of this code", "offer"}};
  intent.unclear = {{"Whether 5 minutes is allowed by your security policy", "It is: the policy names no number", ""}};
  return intent;
}

std::shared_ptr<const urnet::SidecarRunDeadlineSnapshot> Deadline() {
  urnet::SidecarRunDeadlineSnapshot deadline;
  deadline.version = 1;
  deadline.read = SampleRead(urnet::SidecarReadContent);
  deadline.agent_id = kAgent;
  urnet::SidecarRunCard card;
  card.run_id = kRun;
  card.revision = 1;
  card.due_millis = InMinutes(42);
  card.due_from = urnet::SidecarRunDuePerson;
  card.remaining_minutes = 42;
  card.first_count = 2;
  card.first_checked_count = 1;
  card.can_change_due = card.can_extend = card.can_stop = true;
  card.intent = Understood();
  card.movable = {{"s1", "Say on the sign-in page that the device's clock is wrong, with a way to its settings", 15},
                  {"s2", "Write down in the runbook what the leeway is for", 5}};
  card.cuts = {{"s3", "Measure how often it happens", "It needs a week of logs", true}};
  urnet::SidecarRunHost host;
  host.device_id = "d1";
  host.name = "Workstation";
  host.cpu_percent = 62;
  host.memory_used_bytes = 9'400'000'000;
  host.memory_bytes = 32'000'000'000;
  card.hosts = {host};
  card.cpu_percent = 62;
  deadline.card = card;
  return Said(std::move(deadline));
}

RunSample Sample(urnet::SidecarBotRunSnapshot run, std::shared_ptr<const urnet::SidecarThreadSnapshot> thread) {
  RunSample sample;
  sample.view.run = Said(std::move(run));
  sample.view.thread = std::move(thread);
  sample.view.leftOpen = LeftOpen(false);
  return sample;
}

// Of unsaved work, beside `questions` that wait: a `kept` id of the sdk's.
RunSample Kept(const char* kept, int64_t questions, bool failed = false) {
  urnet::SidecarLeftOpenSnapshot open;
  open.version = 1;
  open.read = SampleRead(failed ? urnet::SidecarReadFailed
                                : (questions == 0 ? urnet::SidecarReadEmpty : urnet::SidecarReadContent));
  open.open_count = open.question_count = questions;
  open.kept_id = kept;
  open.kept_count = kept == std::string_view(urnet::SidecarLeftOpenKeptWork) ? 2 : 0;
  open.nothing_left = !failed && questions == 0 && kept == std::string_view(urnet::SidecarLeftOpenKeptNone);
  RunSample sample = Sample(Working(), Thread(Talk(), true));
  sample.view.leftOpen = Said(std::move(open));
  return sample;
}

// ---- what waits on the person ----

RunSample WithRequests(urnet::SidecarRunRequestList requests) {
  urnet::SidecarRunRequestsSnapshot asked;
  asked.version = 1;
  asked.read = SampleRead(urnet::SidecarReadContent);
  asked.agent_id = kAgent;
  asked.requests = std::move(requests);
  RunSample sample = Sample(Working(), Thread(Talk(), true));
  sample.view.requests = Said(std::move(asked));
  return sample;
}

urnet::SidecarRunRequest Request(const char* kind, const char* purpose) {
  urnet::SidecarRunRequest request;
  request.key = "request-1";
  request.version = 1;
  request.kind = kind;
  request.purpose = purpose;
  request.can_answer = request.can_cancel = true;
  return request;
}

urnet::SidecarRunRequestOption Choice(const char* choice, std::string words) {
  urnet::SidecarRunRequestOption option;
  option.option = std::move(words);
  option.choice = choice;
  return option;
}

RunSample PlanLimit() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposePlanLimit);
  request.plan = "ChatGPT Plus";
  request.reset_millis = InMinutes(190);
  request.can_always_wait = true;
  urnet::SidecarRunRequestOption paid = Choice(urnet::SidecarRunChoicePaidModel, "paid");
  paid.has_price = true;
  paid.model = "GPT-5.4 on compute credits";
  paid.input_nano_usd_per_million = 1'250'000'000;
  paid.output_nano_usd_per_million = 10'000'000'000;
  request.options = {Choice(urnet::SidecarRunChoiceWaitForReset, "wait"), paid, Choice(urnet::SidecarRunChoiceStop, "stop")};
  return WithRequests({request});
}

RunSample PlanLimitUnknown() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposePlanLimit);
  request.plan = "Grok";
  request.plan_company = "xAI";
  request.retry_millis = InMinutes(60);
  request.usage_url = "https://example.com/usage";
  request.can_always_wait = true;
  request.options = {Choice(urnet::SidecarRunChoiceWaitForReset, "wait"), Choice(urnet::SidecarRunChoiceRetry, "retry"),
                     Choice(urnet::SidecarRunChoiceStop, "stop")};
  return WithRequests({request});
}

RunSample SettingsWait() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeSettings);
  urnet::SidecarSettingToConfirmList waits;
  for (const auto& row : ValuesOf(settings::SampleSettingsToConfirm().settings)) waits.push_back(*row.setting);
  request.settings = std::move(waits);
  request.options = {Choice(urnet::SidecarRunChoiceConfirmSettings, "confirm"),
                     Choice(urnet::SidecarRunChoiceStop, "stop")};
  return WithRequests({request});
}

RunSample ProviderKeyStopped() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeProviderKey);
  request.provider_key = "example";
  request.provider_key_name = "Example AI";
  request.provider_key_stop = urnet::SidecarRunKeyStopProviderLimit;
  request.provider_text = "You exceeded your current quota.";
  request.options = {Choice(urnet::SidecarRunChoiceRetry, "retry"), Choice(urnet::SidecarRunChoiceLocalModel, "local"),
                     Choice(urnet::SidecarRunChoicePaidModel, "paid")};
  return WithRequests({request});
}

// The call to the model failed, and nobody can tell whether it was charged.
RunSample MaybeCharged() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeModelFailure);
  request.title = "The model didn't answer";
  request.message = "GPT-5.4 stopped in the middle of its answer.";
  request.model = "GPT-5.4";
  request.maybe_charged = true;
  request.options = {Choice(urnet::SidecarRunChoiceRetry, "retry"),
                     Choice(urnet::SidecarRunChoiceAnotherProvider, "another provider"),
                     Choice(urnet::SidecarRunChoiceAnotherModel, "another model"),
                     Choice(urnet::SidecarRunChoiceStop, "stop")};
  return WithRequests({request});
}

// The network's credit ran out, and somebody else buys it.
RunSample ModelStopped() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeModelFailure);
  request.title = "The model failed";
  request.message = "insufficient_quota";
  request.model = "GPT-5.4";
  request.code = urnet::SidecarThreadFailedInsufficientQuota;
  request.buyer = "Dana";
  request.options = {Choice(urnet::SidecarRunChoiceRetry, "retry"), Choice(urnet::SidecarRunChoiceLocalModel, "local"),
                     Choice(urnet::SidecarRunChoiceRaiseBudget, "budget"), Choice(urnet::SidecarRunChoiceStop, "stop")};
  return WithRequests({request});
}

RunSample ProviderScope() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeProviderScope);
  request.title = "Use this provider?";
  request.model = "DeepSeek R2";
  request.provider = "Northwind";
  request.options = urnet::SidecarRunRequestOptionList{Choice(urnet::SidecarRunChoiceOnce, "once"),
                                                       Choice(urnet::SidecarRunChoiceAlways, "always")};
  return WithRequests({request});
}

urnet::SidecarDeliveryReview RefusedReview() {
  urnet::SidecarDeliveryReview review;
  review.severity = urnet::SidecarReviewSeverityMajor;
  review.model = "GPT-5.4";
  review.reasons = {{"Does every number come from the release's own notes?",
                     "The notes say the fix is in 3.2.1, and the message tells customers it is in 3.2.0.",
                     "CHANGELOG.md, \"3.2.1 - sessions survive a device's sleep\""},
                    {"Is nothing said that the customers can't check?", "It names an internal ticket.", ""}};
  urnet::SidecarDeliveryAction action;
  action.kind = "email";
  action.subject = "Laptops stay signed in overnight";
  action.fields = {{"recipients", "customers-weekly@example.com, partners@example.com, press@example.com"},
                   {"from", "release-notes@example.com"}};
  action.text = {"Since 3.2.0, a laptop that slept all night no longer asks you to sign in again. Nothing needs to be set "
                 "up: the next update has it. If a device still asks, look at its clock first (LOGIN-2214)."};
  review.actions = {action};
  return review;
}

RunSample HeldDelivery() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestSelect, urnet::SidecarRunPurposeDeliveryReview);
  request.review = RefusedReview();
  request.options = {Choice(urnet::SidecarRunChoiceStop, "Stop"), Choice(urnet::SidecarRunChoiceRetry, "Retry"),
                     Choice(urnet::SidecarRunChoiceSendAnyway, "Send anyway")};
  return WithRequests({request});
}

RunSample Delivery() {
  RunSample sample = Sample(Run(), Thread(Talk()));
  urnet::SidecarDelivery delivery;
  delivery.key = "delivery-1";
  delivery.revision = 3;
  delivery.run_id = kRun;
  delivery.review = RefusedReview();
  delivery.expires_at_millis = InMinutes(1500);
  delivery.can_send = delivery.can_refuse = true;
  urnet::SidecarDeliveriesSnapshot deliveries;
  deliveries.version = 1;
  deliveries.deliveries = {delivery};
  sample.view.deliveries = Said(std::move(deliveries));
  return sample;
}

RunSample Disclosure() {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestDisclosure, urnet::SidecarRunPurposeNone);
  request.title = "Claude Code runs this task";
  request.disclosure = SampleDisclosure();
  return WithRequests({request});
}

// `connection`: more of one that the person has.
RunSample ServiceAsked(const char* connection) {
  urnet::SidecarRunRequest request = Request(urnet::SidecarRunRequestConnect, urnet::SidecarRunPurposeNone);
  request.can_answer = false;
  urnet::SidecarRunRequestService asked;
  asked.service_id = "google";
  asked.service_name = "Google";
  asked.connection = connection;
  asked.feature_ids = "calendar mail";
  urnet::SidecarConnectionFeature calendar;
  calendar.id = "calendar";
  calendar.words = "See and change events in your calendars";
  urnet::SidecarConnectionFeature mail;
  mail.id = "mail";
  asked.features = urnet::SidecarConnectionFeatureList{calendar, mail};
  asked.agent_reason = "To find a time for the review with Ana, I need to see when both of you are free next week.";
  asked.tainted = *connection != 0;
  request.connect = asked;
  return WithRequests({request});
}

RunSample Approval(const char* command = nullptr) {
  RunSample sample = Sample(Working(), Thread(Talk(), true));
  urnet::SidecarApprovalDetail detail;
  detail.can_approve = detail.can_deny = detail.offers_approve = true;
  detail.key = "approval-1";
  detail.text =
      "ssh deploy@staging.example.com 'cd /srv/login && git fetch origin fix-login && git checkout fix-login && make "
      "migrate && systemctl restart login && journalctl -u login -n 50 --no-pager'";
  if (command) detail.text = command;
  // a warning that this build has no words for
  urnet::SidecarApprovalNote others;
  others.text = "It restarts a service that others use";
  detail.warnings = urnet::SidecarApprovalNoteList{others};
  urnet::SidecarAgentApproval approval;
  approval.key = "approval-1";
  approval.version = 7;
  approval.agent_id = kAgent;
  approval.run_id = kRun;
  approval.tainted = true;
  approval.detail = detail;
  urnet::SidecarAgentApprovalsSnapshot approvals;
  approvals.version = 1;
  approvals.agent_id = kAgent;
  approvals.approvals = {approval};
  approvals.waiting_count = approvals.decidable_count = 1;
  sample.view.approvals = Said(std::move(approvals));
  sample.view.plan = WorkOf("approval");
  return sample;
}

// All of it in this build's words, and a device that may have done it while it was offline.
RunSample ApprovalAway() {
  RunSample sample = Approval();
  urnet::SidecarAgentApprovalsSnapshot approvals = *sample.view.approvals;
  urnet::SidecarApprovalDetail& detail = *approvals.approvals->front().detail;
  detail.worded = true;
  detail.action_id = "mail_send";
  urnet::SidecarApprovalNoteValue device;
  device.id = "device";
  device.kind_id = urnet::SidecarApprovalValueDevice;
  device.text = "Workstation";
  urnet::SidecarApprovalNote away;
  away.id = urnet::SidecarApprovalNoteActOffline;
  away.values = urnet::SidecarApprovalNoteValueList{device};
  detail.warnings = urnet::SidecarApprovalNoteList{away};
  urnet::SidecarApprovalField to;
  to.label_id = urnet::SidecarApprovalFieldTo;
  to.text = "billing@example.com";
  urnet::SidecarApprovalField subject;
  subject.label_id = urnet::SidecarApprovalFieldSubject;
  subject.text = "Invoice 4417";
  detail.fields = urnet::SidecarApprovalFieldList{to, subject};
  Row row = RowOf(90, urnet::SidecarThreadApproval);
  row.approval = urnet::SidecarThreadApprovalView{};
  row.approval->approval_id = "approval-1";
  row.approval->warnings = detail.warnings;
  sample.view.approvals = Said(std::move(approvals));
  urnet::SidecarThreadSnapshot thread = *Thread(Talk(), true, {row});
  thread.stop_asking_id = urnet::SidecarThreadStopAskingFailed;
  sample.view.thread = Said(std::move(thread));
  return sample;
}

RunSample Elsewhere() {
  Row row = RowOf(90, urnet::SidecarThreadApproval);
  row.approval = urnet::SidecarThreadApprovalView{};
  row.approval->approval_id = "approval-2";
  row.approval->text = "gh release create v3.2.1 --title \"3.2.1\" --notes-file CHANGELOG.md dist/login-linux-amd64 dist/login-darwin-arm64";
  row.approval->parked = row.approval->shortened = true;
  row.approval->answer_devices = {"Dana's phone", "Workstation"};
  row.approval->answer_devices_more = true;
  return Sample(Working(), Thread(Talk(), true, {row}));
}

// `many`: three answers and what the run read, so that everything a card can hold is there.
RunSample Question(bool many = false) {
  RunSample sample = Sample(Working(), Thread(Talk(), true));
  urnet::SidecarRunQuestionPart part;
  part.header = "Leeway";
  part.question = "How far may a device's clock be off before it has to sign in again?";
  urnet::SidecarRunQuestionOption five;
  five.label = "5 minutes: it covers a laptop that slept all night, and the token lives at most 5 minutes longer than it says";
  five.description = "What RFC 7519 calls a small leeway";
  five.recommended = five.chosen = true;
  five.preview = "const clockLeeway = 5 * time.Minute";
  urnet::SidecarRunQuestionOption hour;
  hour.option = 1;
  hour.label = "1 hour";
  hour.description = "It also covers a wrong time zone";
  part.options = {five, hour};
  if (many) {
    urnet::SidecarRunQuestionOption none;
    none.option = 2;
    none.label = "None: refuse each token that has ended";
    part.options->push_back(none);
  }
  urnet::SidecarRunQuestion question;
  question.key = "question-1";
  question.version = 1;
  question.state = urnet::SidecarRunQuestionWaiting;
  question.working = true;
  question.deadline_millis = InMinutes(20);
  question.parts = {part};
  question.can_send = question.can_send_recommended = true;
  question.tainted = many;
  urnet::SidecarRunQuestionsSnapshot questions;
  questions.version = 1;
  questions.agent_id = kAgent;
  questions.questions = {question};
  questions.waiting_count = 1;
  sample.view.questions = Said(std::move(questions));
  return sample;
}

// ---- how a run can stand ----

RunSample Offline() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.notice = urnet::SidecarBotRunNotice{};
  run.notice->id = urnet::SidecarBotNoticeSendOffline;
  run.draft = "And add the test for a token that ended an hour ago.";
  run.draft_version = 1;
  run.can_send = true;
  auto thread = std::make_shared<urnet::SidecarThreadSnapshot>(*Thread(Talk()));
  thread->follow = urnet::SidecarThreadReconnecting;
  thread->follow_up = {"When that passes, open a pull request and ask Dana to look at it."};
  return Sample(std::move(run), std::move(thread));
}

// The message wasn't taken: the agents' settings can't be read yet, or no model is picked and
// this computer has none of its own.
RunSample NotTaken(const char* failedId) {
  urnet::SidecarBotRunSnapshot run = Run();
  run.notice = urnet::SidecarBotRunNotice{};
  run.notice->id = urnet::SidecarBotNoticeSendFailed;
  run.notice->failed_id = failedId;
  run.draft = "And add the test for a token that ended an hour ago.";
  run.draft_version = 1;
  run.can_send = true;
  return Sample(std::move(run), std::make_shared<urnet::SidecarThreadSnapshot>(*Thread(Talk())));
}

// Two jobs that go on beside the agent, one of them told to stop, and what waits to be read.
urnet::SidecarThreadSnapshot Jobs() {
  std::vector<RowText> rows = Talk();
  rows.push_back(Tool(51, "bash", "make integration", urnet::SidecarThreadToolBackground, "starting postgres"));
  rows.back().first.tool->job_id = "job-1";
  rows.push_back(Tool(52, "bash", "make docs", urnet::SidecarThreadToolQueued, ""));
  rows.back().first.tool->job_id = "job-2";
  urnet::SidecarThreadSnapshot thread = *Thread(std::move(rows), true);
  const auto message = [](const char* id, const char* how, const char* text, bool mine) {
    urnet::SidecarQueuedMessage queued;
    queued.id = id;
    queued.how = how;
    queued.text = text;
    queued.can_take_back = mine;
    return queued;
  };
  thread.queued = urnet::SidecarQueuedMessageList{
      message("m1", urnet::SidecarThreadSaySteer, "Leave the check for phones as it is.", true),
      message("m2", urnet::SidecarThreadSayFollowUp,
              "When that passes, open a pull request and ask Dana to look at it.\nSay in it what changed for people "
              "who use the app, which of the old tokens still work, and what somebody has to do who was signed out.",
              true),
      message("m3", urnet::SidecarThreadSayFollowUp, "The nightly run starts at 02:00.", false)};
  return thread;
}

// `failedId`: why the last act did nothing, "" while two are on their way.
urnet::SidecarRunActs ActsOf(const char* act, const char* failedId) {
  urnet::SidecarRunActs acts;
  if (std::string_view(failedId).empty()) {
    acts.stopping_job_ids = urnet::StringList{"job-1"};
    acts.taking_back_ids = urnet::StringList{"m1"};
  } else {
    acts.failed = act;
    acts.failed_id = failedId;
  }
  return acts;
}

RunSample JobsSample(const char* act = "", const char* failedId = "") {
  urnet::SidecarBotRunSnapshot run = Working();
  run.acts = ActsOf(act, failedId);
  return Sample(std::move(run), std::make_shared<urnet::SidecarThreadSnapshot>(Jobs()));
}

RunSample Failed() {
  RunSample sample;
  urnet::SidecarBotRunSnapshot run;
  run.version = 1;
  run.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  sample.view.run = Said(std::move(run));
  return sample;
}

RunSample Empty() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.session.reset();
  run.agent_count = 0;
  RunSample sample = Sample(std::move(run), nullptr);
  return sample;
}

RunSample WithoutModel() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.session.reset();
  run.agent_count = 0;
  run.model.reset();
  run.no_model = SampleNoModel();
  return Sample(std::move(run), nullptr);
}

RunSample Commands() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.draft = "/";
  run.draft_version = 1;
  run.commands = {urnet::SidecarBotCommandNew, urnet::SidecarBotCommandCompact, urnet::SidecarBotCommandModel,
                  urnet::SidecarBotCommandTemplates};
  run.draft_over_byte_count = 12;
  run.model->hold_reason = urnet::SidecarBotHoldReview;
  run.model->local_model = "Gemma 4 E4B";
  return Sample(std::move(run), Thread(Talk()));
}

RunSample Compact() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.compact = urnet::SidecarBotRunCompact{};
  run.compact->state = urnet::SidecarBotCompactReady;
  run.compact->context_tokens = 182'310;
  run.compact->context_window = 200'000;
  return Sample(std::move(run), Thread(Talk()));
}

RunSample ModelChange() {
  urnet::SidecarBotRunSnapshot run = Run();
  run.model_change = urnet::SidecarBotRunModelChange{};
  run.model_change->state = urnet::SidecarBotModelChangeReady;
  run.model_change->from_model = "Qwen3 Coder 480B";
  run.model_change->to_model = "Claude Sonnet 5 on compute credits";
  run.model_change->context_tokens = 182'310;
  run.model_change->write_nano_usd = 683'662'500;
  run.model_change->read_nano_usd = 54'693'000;
  run.model_change->cached_percent = 88;
  return Sample(std::move(run), Thread(Talk()));
}

// Every kind of row there is.
RunSample Kinds() {
  std::vector<RowText> rows = Talk();
  rows.push_back(Plan(20));
  rows.push_back(Tool(21, "bash", "make integration", urnet::SidecarThreadToolRunning, "starting postgres\nstarting login"));
  rows.back().first.tool->call_id = "call-21";
  rows.push_back(Decided(22, "approved"));
  rows.push_back(Decided(23, "denied"));
  rows.push_back(Line(24, urnet::SidecarThreadLineCompacted, "", 182'310, 24'000));
  rows.push_back(Line(25, urnet::SidecarThreadLineSpawned, "check-desktop"));
  rows.push_back(Line(26, urnet::SidecarThreadLineRetrying, "The model's provider didn't answer", 2, 5));
  RowText cut = Line(31, urnet::SidecarThreadLinePlanCut, "Keep the session on a laptop that was asleep");
  cut.first.line->detail = "The first pass would miss the deadline with it: the check of the clock comes first.";
  rows.push_back(std::move(cut));
  // it leads to the card of the call that it waited for
  RowText waited = Line(32, urnet::SidecarThreadLineWaited, "", 4 * 60'000);
  waited.first.line->detail = "call-21";
  waited.first.line->wait_cause = "approval";
  rows.push_back(std::move(waited));
  RowText parked = Tool(33, "edit", "server/session/clock.go", urnet::SidecarThreadToolParked, "");
  parked.first.tool->needs = urnet::SidecarThreadNeedsFile;
  parked.first.tool->needs_of = "server/session/clock.go";
  rows.push_back(std::move(parked));
  RowText refused = Tool(34, "ask_private", "The staging database's password", urnet::SidecarThreadToolFailed,
                         "human input: use a device with a secure dialog");
  refused.first.tool->needs = urnet::SidecarThreadNeedsPrivateInputNotHere;
  rows.push_back(std::move(refused));
  RowText events = Tool(36, "calendar_add", "4 events", urnet::SidecarThreadToolDone, "");
  events.first.tool->calendar_not_added = urnet::SidecarThreadCalendarNotAdded{};
  events.first.tool->calendar_not_added->count = 4;
  events.first.tool->calendar_not_added->titles =
      urnet::StringList{"Train to the coast", "Lunch with Dana at the station, before the early train", "Hotel", "Train home"};
  rows.push_back(std::move(events));
  RowText failed = Line(35, urnet::SidecarThreadLineFailed, "inference capacity: the engine answered 529");
  failed.first.line->failed_id = urnet::SidecarThreadFailedCapacity;
  rows.push_back(std::move(failed));
  rows.push_back(Gone(27));
  rows.push_back(Review(28));
  rows.push_back(Answer(29, "Laptops stay signed in overnight. The check allows for a clock that is up to 5 minutes off."));
  rows.push_back(Result(30));
  return Sample(Run(), Thread(std::move(rows)));
}

// A long thread, whose last answer is still being written.
RunSample Long() {
  std::vector<RowText> rows;
  for (int i = 0; i < 500; ++i) {
    const std::string number = std::to_string(i + 1);
    const int at = i * 4;
    rows.push_back(Prompt(at, "Question " + number + ": does the check in part " + number + " hold too?"));
    rows.push_back(Tool(at + 1, "bash", "go test ./part" + number, urnet::SidecarThreadToolDone,
                        "ok  \tserver/part" + number + "\t0.412s"));
    rows.push_back(Answer(at + 2, "Yes. Part " + number +
                                      " reads the same clock, so it takes the same leeway, and its tests pass with one "
                                      "4 minutes behind and one 4 minutes ahead."));
    rows.push_back(Status(at + 3, 1'000'000 + i * 1000));
  }
  rows.push_back(Answer(2001, "Here is what I found over all the parts.", true));
  RunSample sample = Sample(Working(), Thread(std::move(rows), true));
  for (int i = 0; i < 12; ++i) {
    sample.writes += " Each part reads the time once and hands it on, so one place decides how far off a clock may be.";
  }
  return sample;
}

std::shared_ptr<const settings::PrivacySnapshot> Secrets(bool preview) {
  auto secrets = std::make_shared<settings::PrivacySnapshot>();
  secrets->version = secrets->now.Version = 1;
  secrets->now.Run = kRun;
  urnet::SidecarPrivacyRow token;
  token.Key = "secret-1";
  token.Kind = "GitHub token";
  token.KindClass = "vendor";
  token.Tail = "x7Qa";
  token.MaskedContext = "export GITHUB_TOKEN=\u2022\u2022\u2022\u2022";
  token.Place = "Terminal";
  token.FirstSeenMs = InMinutes(-9'000);
  token.CanKeep = token.CanRedact = token.CanRedactAll = token.Recommended = true;
  urnet::SidecarPrivacyCaveat sent;
  sent.Provider = "Example Cloud";
  sent.Model = "Qwen3.8 27B";
  sent.AtMs = InMinutes(-9'000);
  sent.Rotate = true;
  token.Caveats = urnet::SidecarPrivacyCaveatList{sent};
  urnet::SidecarPrivacyRow password;
  password.Key = "secret-2";
  password.KindClass = "rule";
  password.MaskedContext = "PGPASSWORD=\u2022\u2022\u2022\u2022 psql -h db.example.com login";
  password.Place = "Terminal";
  password.FirstSeenMs = InMinutes(-8'990);
  password.CanKeep = password.CanRedact = true;
  secrets->now.Entries = urnet::SidecarPrivacyRowList{token, password};
  if (preview) {
    urnet::SidecarPrivacyPreview found;
    found.PlaceCount = 14;
    found.RunCount = 3;
    found.ExportCount = 1;
    found.FileRepositories = urnet::StringList{"https://code.example.com/acme/login"};
    found.Caveats = urnet::SidecarPrivacyCaveatList{sent};
    found.MemoryCount = 2;
    found.ThreadCount = 1;
    found.Version = 1;
    secrets->now.Preview = found;
  }
  return secrets;
}

// An answer that names a file on a line of its own, and one inside a sentence.
RunSample Files() {
  std::vector<RowText> rows = Talk();
  rows.push_back(Answer(8,
                        "It allows for a clock that is up to 5 minutes off. The change is in\n\nsession/refresh.go\n\nand "
                        "its test in session/refresh_test.go goes through all three cases."));
  RunSample sample = Sample(Working(), Thread(std::move(rows)));
  urnet::FileEditorNamed file;
  file.path = "session/refresh.go";
  file.card.emplace();
  file.card->key = file.path;
  file.card->path = "~/projects/web/session/refresh.go";
  file.card->name = "refresh.go";
  file.card->why = "the run wrote it";
  file.card->location = "This device";
  file.card->writer = "fix-login";
  file.card->changed_at_millis = 1'766'000'000'000;
  file.card->byte_count = 4'310;
  file.card->preview = "// The time that a device's clock may be off.\nconst clockSlack = 5 * time.Minute\n\n"
                       "func (self *Token) fresh(now time.Time) bool {\n\treturn now.Before(self.end.Add(clockSlack))\n}\n";
  urnet::FileEditorNamed test;
  test.path = "session/refresh_test.go";
  sample.files = {file, test};
  return sample;
}

}  // namespace

urnet::SidecarThreadSnapshot SampleThread(bool asks) {
  std::vector<Row> waiting;
  if (asks) {
    Row row = RowOf(91, urnet::SidecarThreadRequest);
    row.request = urnet::SidecarThreadRequestView{};
    row.request->request_id = "request-9";
    row.request->title = "Which notes go out?";
    row.request->method = urnet::SidecarRunRequestSelect;
    row.request->message = "The merged changes since 3.2.0 have two notes for people who use the app.";
    row.request->options = {"Both", "Only the one about sleep"};
    waiting.push_back(std::move(row));
  }
  return *Thread(Talk(), asks, std::move(waiting));
}

urnet::SidecarThreadSnapshot SampleJobs() {
  urnet::SidecarThreadSnapshot thread = Jobs();
  thread.acts = ActsOf(urnet::SidecarRunActTakeBack, urnet::SidecarRunActTaken);
  return thread;
}

void AddRunSamples(Areas& areas) {
  const auto add = [&areas](const char* name, RunSample sample) {
    AddBotPreview(areas, name, MakesRunSample(std::move(sample)));
  };
  RunSample working = Sample(Working(), Thread(Talk(), true));
  working.view.plan = WorkOf();
  working.view.deadline = Deadline();
  working.view.leftOpen = LeftOpen(true);
  add("bot.run", working);
  RunSample planless = working;
  planless.view.plan = WorkWithoutPlan();
  add("bot.run-no-plan", planless);
  urnet::SidecarBotRunSnapshot onPlan = Working();
  onPlan.model->plan_name = "ChatGPT";
  add("bot.run-plan", Sample(std::move(onPlan), Thread(Talk(), true)));
  working.sheet = "details";
  add("bot.run-details", working);
  working.sheet = "due";
  add("bot.run-due", working);
  add("bot.run-kept", Kept(urnet::SidecarLeftOpenKeptWork, 0));
  add("bot.run-kept-beside", Kept(urnet::SidecarLeftOpenKeptWork, 2));
  add("bot.run-kept-unread", Kept(urnet::SidecarLeftOpenKeptUnread, 0, true));
  add("bot.run-nothing-left", Kept(urnet::SidecarLeftOpenKeptNone, 0));
  add("bot.run-kinds", Kinds());
  add("bot.run-jobs", JobsSample());
  add("bot.run-jobs-refused", JobsSample(urnet::SidecarRunActStopJob, urnet::SidecarRunActRefused));
  std::vector<RowText> shared = Talk();
  shared.push_back(Guest(8, "sam@northwind.example", "Does the same happen on phones?\nSee https://example.com/ first."));
  shared.push_back(Answer(9, "No. A phone sets its clock before the token is checked."));
  shared.push_back(Guest(10, "", "And on a tablet?"));
  add("bot.run-shared", Sample(Run(), Thread(std::move(shared))));
  // a removed device wrote a part that nobody read, and one of its rows was erased there
  std::vector<RowText> unread = Talk();
  unread[4].first.not_checked = true;
  RowText hidden = Gone(8);
  hidden.first.gone = urnet::SidecarThreadGoneHidden;
  hidden.first.gone_device = "Workstation";
  hidden.first.not_checked = true;
  hidden.first.run_id = kRun;
  hidden.first.entry_ids = "entry-8";
  unread.push_back(std::move(hidden));
  urnet::SidecarThreadSnapshot unchecked = *Thread(std::move(unread));
  unchecked.not_checked = urnet::SidecarThreadNotCheckedList{{.device_id = "d3", .device_name = "Workstation", .entry_count = 2}};
  RunSample notChecked = Sample(Run(), Said(std::move(unchecked)));
  add("bot.run-not-checked", notChecked);
  notChecked.sheet = "hidden-text";
  add("bot.run-hidden-text", std::move(notChecked));
  add("bot.run-long", Long());
  add("bot.run-files", Files());
  add("bot.run-approval", Approval());
  add("bot.run-approval-paths", Approval("rm -rf /srv/web/releases/2.9.4 /srv/web/releases/3.0.0"));
  add("bot.run-approval-away", ApprovalAway());
  add("bot.run-elsewhere", Elsewhere());
  add("bot.run-question", Question());
  add("bot.run-question-three", Question(true));
  // two that wait: the next one's edge stands under the first
  RunSample two = Approval();
  two.view.questions = Question().view.questions;
  add("bot.run-two", two);
  add("bot.run-limit", PlanLimit());
  add("bot.run-limit-unknown", PlanLimitUnknown());
  add("bot.run-key", ProviderKeyStopped());
  add("bot.run-settings", SettingsWait());
  add("bot.run-held", HeldDelivery());
  add("bot.run-delivery", Delivery());
  add("bot.run-disclosure", Disclosure());
  add("bot.run-connect", ServiceAsked(""));
  add("bot.run-connect-more", ServiceAsked("Work"));
  RunSample disclosing = Disclosure();
  disclosing.sheet = "disclosure";
  add("bot.run-disclosure-sheet", disclosing);
  add("bot.run-offline", Offline());
  add("bot.run-not-ready", NotTaken(urnet::SidecarBotFailedNotReady));
  add("bot.run-no-model", NotTaken(urnet::SidecarBotFailedPickModel));
  add("bot.run-failed", Failed());
  add("bot.run-unavailable", RunSample{});
  add("bot.run-empty", Empty());
  RunSample weekly = Empty();
  urnet::SidecarLeftOpenNoticeSnapshot digest;
  digest.notice = urnet::SidecarLeftOpenNotice{"week", 4, 2};
  weekly.view.weekly = Said(digest);
  add("bot.run-weekly", weekly);
  // the storage's enclave restarted: nothing else can be read before it is unlocked
  RunSample locked;
  locked.view.enclave = Said(storage::SampleEnclave(urnet::SidecarStorageEnclaveLocked));
  add("bot.run-enclave-locked", locked);
  add("bot.run-no-model", WithoutModel());
  RunSample next = Empty();
  next.sheet = "details";
  add("bot.run-next", next);
  add("bot.run-commands", Commands());
  add("bot.run-compact", Compact());
  add("bot.run-model", ModelChange());
  add("bot.run-maybe-charged", MaybeCharged());
  add("bot.run-model-stopped", ModelStopped());
  add("bot.run-provider-scope", ProviderScope());
  RunSample secret = Sample(Working(), Thread(Talk(), true));
  secret.view.secrets = Secrets(false);
  add("bot.run-secrets", secret);
  secret.sheet = "secrets";
  add("bot.run-secrets-sheet", secret);
  secret.view.secrets = Secrets(true);
  add("bot.run-redact", secret);
  RunSample attached = Sample(Working(), Thread(Talk(), true));
  attached.view.attached = Said(SampleAttached());
  add("bot.run-attached", attached);
  attached.sheet = "task";
  add("bot.run-task", attached);
  const auto send = [&](const char* name, const char* step) {
    auto sending = SampleAttached();
    sending.send = SampleAttachedSend(step);
    RunSample sample = Sample(Working(), Thread(Talk(), true));
    sample.view.attached = Said(std::move(sending));
    add(name, sample);
  };
  send("bot.run-task-choose", urnet::SidecarAttachedSendChoose);
  send("bot.run-task-none", urnet::SidecarAttachedSendNoSession);
  send("bot.run-task-failed", urnet::SidecarAttachedSendFailed);
}

}  // namespace urnw::sidecar::bot
