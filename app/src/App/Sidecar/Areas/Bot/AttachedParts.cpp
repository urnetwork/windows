// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AttachedParts.h"

#include <algorithm>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarAttachedRunsViewController;
using Run = urnet::SidecarAttachedRun;
using Send = urnet::SidecarAttachedSend;

// T1's lines before it says how many more there are
constexpr size_t kFew = 3;

kit::Dot DotOf(const Run& run) {
  if (run.state == urnet::SidecarAttachedFailed) return kit::Dot::Failed;
  if (run.state == urnet::SidecarAttachedWaiting || run.away) return kit::Dot::Caution;
  if (run.state == urnet::SidecarAttachedWorking) return kit::Dot::Working;
  return kit::Dot::Idle;
}

kit::Action Decide(const Run& run, const AsksAttached& ask, bool allow) {
  return {.label = allow ? Loc("hotspot_proxy_allow") : Loc("bot_run_deny"),
          // the prompt that was drawn goes with it: an answer never goes to a newer one
          .run =
              [ask, key = run.key, prompt = run.prompt->id, allow] {
                ask([key, prompt, allow](const Controller& c) { c.answer(key, prompt, allow); });
              },
          .enabled = run.prompt->can_answer,
          .busy = run.sending == (allow ? urnet::SidecarAttachedActAllow : urnet::SidecarAttachedActDeny),
          .agrees = allow};
}

// ---- the sheet ----

hstring SendTitle(const Send* send) {
  const hstring title = Loc("attached_title");
  if (!send) return title;
  if (send->step == urnet::SidecarAttachedSendDisclosure && send->session) return NameText(send->session->harness);
  // more than are listed: the search finds the others
  if (send->has_more) {
    return Say("bot_sessions_group_count", std::wstring(title), CountIn(send->session_count));
  }
  return title;
}

void AddSessions(std::vector<kit::Item>& items, const Send& send, const AsksAttached& ask) {
  if (send.can_search) {
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("bot_sessions_search_action"),
                                         .query = winrt::to_hstring(send.query),
                                         .changed = [ask](std::string words) {
                                           ask([words](const Controller& c) { c.searchSessions(words); });
                                         }}});
  }
  kit::Group sessions;
  for (const auto& session : ValuesOf(send.sessions)) {
    sessions.rows.push_back(
        {.key = "session-" + session.key,
         .title = FactsLine({NameText(session.device),
                             NameText(session.project.empty() ? session.session : session.project)}),
         .whole = true,
         // what the run may do there is always said
         .supporting = FactsLine({NameText(session.harness), NameText(session.model), NameText(session.effort),
                                  NameText(session.permission)}),
         .end = session.busy ? kit::End::Status(kit::Dot::Working, Loc("attached_busy"))
                             : kit::End::Status(kit::Dot::Idle, Loc("bot_agent_status_idle")),
         // the version goes with it, so what is chosen is what the person saw
         .press = [ask, version = send.version, key = session.key] {
           ask([version, key](const Controller& c) { c.chooseSession(version, key); });
         }});
  }
  if (sessions.rows.empty()) {
    items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
  } else {
    items.push_back({.key = "sessions", .part = std::move(sessions)});
  }
}

void AddTerms(std::vector<kit::Item>& items, const Send& send, const AsksAttached& ask) {
  if (send.disclosure) {
    AddDisclosure(items, *send.disclosure);
    return;
  }
  kit::Read read{.skeletonRowCount = 4};
  if (send.disclosure_read && send.disclosure_read->state == urnet::SidecarReadFailed) {
    read.view.body = ReadBody::Message;
    read.view.message = std::wstring(Loc("something_went_wrong"));
    read.action = {.label = Loc("retry"), .run = [ask] { ask([](const Controller& c) { c.retryDisclosure(); }); }};
  } else {
    read.view.body = ReadBody::Loading;
  }
  items.push_back({.key = "terms", .part = std::move(read)});
}

}  // namespace

hstring AttachedFailureWords(const std::string& reason) {
  if (reason == urnet::SidecarAttachedFailedUnsure) return Loc("attached_failed");
  if (reason == urnet::SidecarAttachedFailedOffline) return Loc("bot_thr_offline");
  if (reason == urnet::SidecarAttachedFailedChanged) return Loc("bot_thr_changed");
  return Loc("bot_thr_refused");
}

hstring AttachedStateWords(const Run& run) {
  const std::string& state = run.state;
  if (state == urnet::SidecarAttachedQueued) return Loc("attached_queued");
  if (state == urnet::SidecarAttachedWorking) return Loc("bot_agent_status_working");
  if (state == urnet::SidecarAttachedWaiting) return Loc("bot_agent_status_waiting");
  if (state == urnet::SidecarAttachedFinished) return Loc("bot_work_step_done");
  if (state == urnet::SidecarAttachedFailed) return Loc("bot_run_tool_failed");
  if (state == urnet::SidecarAttachedStopped) return Loc("bot_run_stopped");
  return Loc("bot_agent_status_unknown");
}

kit::Row AttachedRow(const Run& run, std::function<void()> press) {
  return {.key = run.key,
          .title = NameText(run.task.empty() ? run.session : run.task),
          .supporting = FactsLine({NameText(run.device), NameText(run.harness),
                                   run.state == urnet::SidecarAttachedWorking ? NameText(run.tool) : hstring{}}),
          .end = kit::End::Status(DotOf(run), AttachedStateWords(run)),
          .press = std::move(press)};
}

bool AsksHere(const Run& run) { return run.prompt && run.prompt->state == urnet::SidecarAttachedPromptAnswer; }

hstring PromptTitle(const Run& run) {
  return FactsLine({NameText(run.harness), NameText(run.prompt->device), NameText(run.session)});
}

std::vector<kit::Action> PromptActions(const Run& run, const AsksAttached& ask) {
  return {Decide(run, ask, false), Decide(run, ask, true)};
}

hstring PromptFailure(const Run& run) {
  const bool answered =
      run.failed_act == urnet::SidecarAttachedActAllow || run.failed_act == urnet::SidecarAttachedActDeny;
  return answered && !run.failed_reason.empty() ? AttachedFailureWords(run.failed_reason) : hstring{};
}

WaitingCard PromptCard(const Run& run, const AsksAttached& ask) {
  // a newer prompt is another card, with nothing of the last one's
  const std::string key = "prompt-" + run.key + "-" + run.prompt->id;
  WaitingCard card{.key = key, .title = PromptTitle(run)};
  card.items.push_back({.key = key + "-text", .part = kit::Words{NameText(run.prompt->text), kit::WordsUse::Code}});
  AddSaid(card.items, key + "-failed", PromptFailure(run), kit::Tone::Danger);
  card.items.push_back({.key = key + "-acts", .part = kit::Actions{.actions = PromptActions(run, ask), .equal = true}});
  return card;
}

void AddAttached(std::vector<kit::Item>& items, const urnet::SidecarAttachedRunsSnapshot& snapshot, bool few,
                 const std::function<void(const std::string& key)>& open) {
  const auto& all = ValuesOf(snapshot.open);
  std::vector<const Run*> others;
  for (const Run& run : all) {
    if (!AsksHere(run)) others.push_back(&run);
  }
  if (others.empty()) return;
  const size_t shown = few ? std::min(kFew, others.size()) : 0;
  kit::Group group;
  for (size_t at = others.size() - shown; at < others.size(); ++at) {
    group.rows.push_back(AttachedRow(*others[at], [open, key = others[at]->key] { open(key); }));
  }
  if (shown < others.size()) {
    group.rows.push_back({.key = "all",
                          .title = few ? Loc("bot_agents_show_all") : Loc("attached_title"),
                          .end = kit::End::Go(hstring{CountIn(static_cast<int64_t>(all.size()))}),
                          .press = [open] { open({}); }});
  }
  items.push_back({.key = "attached", .part = std::move(group)});
}

SheetParts AttachedSendSheet(const Send* send, const AttachedTask& task, const AsksAttached& ask) {
  SheetParts sheet{.title = SendTitle(send)};
  std::vector<kit::Item>& items = sheet.items;
  const std::string step = send ? send->step : std::string();
  if (send && !send->failed_reason.empty()) {
    AddSaid(items, "failed", AttachedFailureWords(send->failed_reason), kit::Tone::Danger);
  }
  if (step == urnet::SidecarAttachedSendChoose) {
    AddSessions(items, *send, ask);
  } else if (step == urnet::SidecarAttachedSendDisclosure) {
    AddTerms(items, *send, ask);
    sheet.action = {.label = Loc("bot_run_understand"),
                    .run =
                        [ask, version = send->version] {
                          ask([version](const Controller& c) { c.understand(version); });
                        },
                    .enabled = send->disclosure.has_value(),
                    .agrees = true};
    if (send->disclosure) sheet.asked = DisclosureKey(*send->disclosure);
  } else if (step == urnet::SidecarAttachedSendNoSession) {
    items.push_back(MessageItem("no-session", Loc("attached_no_session")));
    // the harnesses that would offer the model
    kit::Group harnesses;
    for (const std::string& harness : ValuesOf(send->harnesses)) {
      harnesses.rows.push_back({.key = "harness-" + harness, .title = NameText(harness)});
    }
    if (!harnesses.rows.empty()) items.push_back({.key = "harnesses", .part = std::move(harnesses)});
  } else if (step == urnet::SidecarAttachedSendFailed) {
    items.push_back({.key = "task", .part = kit::Words{NameText(send->task)}});
    sheet.action = {.label = Loc("try_again"),
                    .run = [ask, version = send->version] {
                      ask([version](const Controller& c) { c.resend(version); });
                    },
                    .enabled = send->can_resend};
  } else {
    // the task, before it goes and while it is on its way
    const bool sending = !step.empty();
    items.push_back({.key = "write",
                     .part = kit::Field{.label = Loc("bot_run_ask"),
                                        .text = winrt::to_hstring(sending ? send->task : task.text),
                                        .lines = 4,
                                        .enabled = !sending,
                                        .edited = task.edited}});
    sheet.action = {.label = Loc("send"),
                    .run = task.send,
                    .enabled = task.text.find_first_not_of(" \t\r\n") != std::string::npos,
                    .busy = sending};
  }
  return sheet;
}

// ---- previews ------------------------------------------------------------------

namespace {

Run SampleRun(const char* row, const char* state, std::string task) {
  Run run;
  run.key = row;
  run.version = 1;
  run.device = "Dana's laptop";
  run.session = "Fix the login";
  run.project = "acme/login";
  run.harness = "Claude Code";
  run.model = "Opus 5.5";
  run.effort = "high";
  run.task = std::move(task);
  run.sent_millis = 1'766'000'000'000;
  run.state = state;
  run.steer = state == std::string_view(urnet::SidecarAttachedWorking) ? urnet::SidecarAttachedSteerNow : "";
  run.can_stop = state != std::string_view(urnet::SidecarAttachedFinished);
  return run;
}

}  // namespace

urnet::SidecarAttachedRunsSnapshot SampleAttached() {
  Run asks = SampleRun("r1", urnet::SidecarAttachedWaiting, "Run the migration on the staging copy and tell me what changed");
  urnet::SidecarAttachedPrompt prompt;
  prompt.id = "p1";
  prompt.device = asks.device;
  prompt.state = urnet::SidecarAttachedPromptAnswer;
  prompt.can_answer = true;
  prompt.text =
      "Bash command\n\npsql -h staging.example.com -d login -f migrations/0042_sessions.sql --single-transaction "
      "--set ON_ERROR_STOP=on\n\nThis command writes to a database. Do you want to proceed?";
  asks.prompt = prompt;
  Run works = SampleRun("r2", urnet::SidecarAttachedWorking, "Add a test for a refresh token that expires during the clock leeway");
  works.tool = "go test";
  works.last_words = "The refresh path has no test with a skewed clock. I'm adding one now.";
  Run queued = SampleRun("r3", urnet::SidecarAttachedQueued, "Write the release notes for 4.2");
  queued.harness = "Codex";
  queued.model = "GPT-5.5";
  queued.position = 2;
  queued.after_turn = true;
  queued.switch_to = urnet::SidecarAttachedNewSession;
  Run away = SampleRun("r4", urnet::SidecarAttachedQueued, "Look for slow queries in the login service");
  away.device = "Workstation";
  away.away = true;
  Run done = SampleRun("r5", urnet::SidecarAttachedFinished, "Which handlers still read the old session cookie?");
  done.result =
      "Two handlers still read it: server/session/legacy.go and server/admin/impersonate.go. Both can move to the "
      "refresh token without a change for the person.";
  Run failed = SampleRun("r6", urnet::SidecarAttachedFailed, "Update the changelog");
  failed.reason_text = "The session reached its usage limit.";
  urnet::SidecarAttachedRunsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.open = urnet::SidecarAttachedRunList{asks, away, queued, works};
  snapshot.run_count = 6;
  snapshot.needs_you_count = 1;
  snapshot.working_count = 1;
  snapshot.queued_count = 2;
  snapshot.ended_count = 2;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarAttachedRunList{works, asks, queued, away, done, failed});
  return snapshot;
}

urnet::SidecarAttachedSend SampleAttachedSend(const char* step) {
  Send send;
  send.version = 1;
  send.step = step;
  send.task = "Run the migration on the staging copy and tell me what changed";
  const auto session = [](const char* row, const char* device, const char* project, const char* permission, bool busy) {
    urnet::SidecarAttachedSession one;
    one.key = row;
    one.version = 1;
    one.device = device;
    one.project = project;
    one.session = "Fix the login";
    one.harness = "Claude Code";
    one.model = "Opus 5.5";
    one.effort = "high";
    one.permission = permission;
    one.busy = busy;
    return one;
  };
  send.sessions = {session("s1", "Dana's laptop", "acme/login", "Asks before it edits a file or runs a command", true),
                   session("s2", "Workstation", "", "Bypasses every permission: it runs any command without asking", false)};
  send.session_count = 2;
  if (step == std::string_view(urnet::SidecarAttachedSendDisclosure)) {
    send.session = send.sessions->front();
    send.disclosure = SampleDisclosure();
  }
  if (step == std::string_view(urnet::SidecarAttachedSendNoSession)) send.harnesses = urnet::StringList{"Claude Code", "Codex"};
  if (step == std::string_view(urnet::SidecarAttachedSendFailed)) {
    send.failed_reason = urnet::SidecarAttachedFailedUnsure;
    send.can_resend = true;
  }
  return send;
}

}  // namespace urnw::sidecar::bot
