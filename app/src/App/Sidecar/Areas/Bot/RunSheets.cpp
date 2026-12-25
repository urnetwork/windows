// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunSheets.h"

#include <utility>

#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/TimeItem.h"

namespace urnw::sidecar::bot {

namespace {

using RunController = urnet::SidecarBotRunViewController;
using DeadlineController = urnet::SidecarRunDeadlineViewController;

void AddTitled(std::vector<kit::Item>& items, const std::string& key, const hstring& title, kit::Group group) {
  if (group.rows.empty()) return;
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = key, .part = std::move(group)});
}

// What the run goes by, each whole with its why under it.
struct Said {
  std::string text;
  std::string why;
};
kit::Group SaidRows(const std::string& key, const std::vector<Said>& parts) {
  kit::Group group;
  for (const Said& part : parts) {
    if (part.text.empty()) continue;
    group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                          .title = NameText(part.text),
                          .whole = true,
                          .supporting = NameText(part.why)});
  }
  return group;
}

void AddUnderstood(std::vector<kit::Item>& items, const urnet::SidecarRunIntent& intent) {
  items.push_back({.key = "understood-title", .part = kit::SectionTitle{Loc("plan_understood")}});
  if (!intent.goal.empty()) items.push_back({.key = "goal", .part = kit::Words{NameText(intent.goal)}});
  std::vector<Said> asks;
  for (const auto& ask : ValuesOf(intent.asks)) asks.push_back({ask.text, ask.answered});
  if (asks.empty()) asks.push_back({intent.ask, {}});
  AddTitled(items, "asks", Loc("plan_request"), SaidRows("ask", asks));
  AddTitled(items, "done", Loc("plan_done_when"), SaidRows("done", {{intent.done, {}}}));
  std::vector<Said> first;
  for (const std::string& part : ValuesOf(intent.first_pass)) first.push_back({part, {}});
  AddTitled(items, "first", Loc("bot_deadline_first"), SaidRows("first", first));
  if (0 < intent.first_pass_minutes) {
    items.push_back({.key = "first-takes",
                     .part = kit::Note{Say("bot_deadline_estimate", InSentence(MinutesText(intent.first_pass_minutes)))}});
  }
  const auto further = [](const auto& list) {
    std::vector<Said> parts;
    for (const auto& part : ValuesOf(list)) parts.push_back({part.text, part.why});
    return parts;
  };
  AddTitled(items, "later", Loc("bot_deadline_later"), SaidRows("later", further(intent.later)));
  AddTitled(items, "offers", Loc("plan_offer"), SaidRows("offer", further(intent.also)));
  std::vector<Said> unclear;
  for (const auto& part : ValuesOf(intent.unclear)) unclear.push_back({part.text, part.takes});
  AddTitled(items, "assumed", Loc("plan_assumption"), SaidRows("assumed", unclear));
}

void AddWork(std::vector<kit::Item>& items, const urnet::SidecarRunCard& card, bool idle, const RunCardActs& acts) {
  const std::string run = card.run_id;
  const int64_t revision = card.revision;
  const auto act = [&acts](std::function<void(const DeadlineController&)> run) {
    return [deadline = acts.deadline, run = std::move(run)] { deadline(run); };
  };

  kit::Group passes;
  for (const auto& pass : ValuesOf(card.results)) {
    passes.rows.push_back({.key = "pass-" + std::to_string(passes.rows.size()),
                           .title = ResultWords(pass.kind),
                           .supporting = FactsLine({NameText(pass.checks), NameText(pass.detail), NameText(pass.review)}),
                           .end = kit::End::Value(ClockText(pass.at_millis))});
  }
  items.push_back({.key = "passes", .part = std::move(passes)});

  // the plan's later steps in their order, which the person sets by moving one up
  kit::Group steps;
  std::string before;
  for (const auto& step : ValuesOf(card.movable)) {
    kit::Row row{.key = "step-" + step.step_id,
                 .title = NameText(step.title),
                 .whole = true,
                 .supporting = 0 < step.minutes ? MinutesText(step.minutes) : hstring{}};
    if (!before.empty()) {
      row.end = kit::End::Act({.label = Loc("bot_deadline_move_up"),
                               .run = act([run, revision, id = step.step_id, before](const DeadlineController& c) {
                                 c.moveStep(run, revision, id, before);
                               }),
                               .enabled = idle});
    }
    before = step.step_id;
    steps.rows.push_back(std::move(row));
  }
  AddTitled(items, "steps", Loc("programs_plan_steps"), std::move(steps));

  kit::Group cuts;
  for (const auto& cut : ValuesOf(card.cuts)) {
    kit::Row row{.key = "cut-" + cut.step_id,
                 .title = NameText(cut.title),
                 .whole = true,
                 .supporting = NameText(cut.why)};
    if (cut.can_move_back) {
      row.end = kit::End::Act({.label = Loc("bot_deadline_move_back"),
                               .run = act([run, revision, id = cut.step_id](const DeadlineController& c) {
                                 c.moveBack(run, revision, id);
                               }),
                               .enabled = idle});
    }
    cuts.rows.push_back(std::move(row));
  }
  AddTitled(items, "cuts", Loc("bot_deadline_later"), std::move(cuts));

  kit::Group hosts;
  const auto sizeLine = [](int64_t used, int64_t all, const char* key) {
    return 0 < all ? Say(key, SizeInSentence(used), SizeInSentence(all)) : hstring{};
  };
  for (const auto& host : ValuesOf(card.hosts)) {
    hosts.rows.push_back({.key = "host-" + host.device_id,
                          .title = NameText(host.name.empty() ? host.device_id : host.name),
                          .supporting = FactsLine({Say("bot_deadline_processor", CountIn(host.cpu_percent)),
                                                   sizeLine(host.memory_used_bytes, host.memory_bytes, "bot_deadline_memory"),
                                                   sizeLine(host.disk_used_bytes, host.disk_bytes, "bot_deadline_storage")})});
  }
  const auto count = static_cast<int64_t>(hosts.rows.size());
  if (0 <= card.cpu_percent) {
    AddTitled(items, "hosts", Say("bot_deadline_cpu", CountIn(card.cpu_percent), CountIn(count)), std::move(hosts));
  } else {
    items.push_back({.key = "hosts", .part = std::move(hosts)});
  }
}

}  // namespace

SheetParts CompactSheet(const urnet::SidecarBotRunCompact& compact, const std::shared_ptr<std::string>& focus,
                        const AsksRun& run) {
  const bool busy = compact.state == urnet::SidecarBotCompactCompacting;
  SheetParts sheet{.title = Loc("bot_run_compact_title")};
  hstring state;
  if (compact.state == urnet::SidecarBotCompactEmpty) {
    state = Loc("bot_run_compact_nothing");
  } else if (compact.state == urnet::SidecarBotCompactBusy) {
    state = Loc("bot_work_working");
  } else if (0 < compact.context_window) {
    state = Say("bot_run_compact_context", CountIn(compact.context_tokens), CountIn(compact.context_window));
  }
  if (!state.empty()) sheet.items.push_back({.key = "context", .part = kit::Note{state}});
  sheet.items.push_back({.key = "focus",
                         .part = kit::Field{.label = Loc("bot_run_compact_focus"),
                                            .text = winrt::to_hstring(compact.focus),
                                            .lines = 3,
                                            .enabled = !busy,
                                            .line = Loc("bot_run_compact_kept"),
                                            .edited = [focus](std::string text) { *focus = std::move(text); }}});
  if (compact.offline) sheet.items.push_back({.key = "offline", .part = kit::Note{Loc("sidecar_state_offline")}});
  if (compact.failed) {
    const bool isShort = compact.failed_id == urnet::SidecarBotFailedNothingToCompact;
    AddSaid(sheet.items, "failed",
            isShort ? NotTakenCause(compact.failed_id)
                    : WithCause(Loc("bot_run_compact_failed"), compact.failed_id),
            isShort ? kit::Tone::Neutral : kit::Tone::Danger);
  }
  sheet.action = {.label = Loc("bot_run_compact"),
                  .run = [run, focus] { run([text = *focus](const RunController& c) { c.compact(text); }); },
                  .enabled = compact.state == urnet::SidecarBotCompactReady && !compact.offline,
                  .busy = busy};
  return sheet;
}

SheetParts ModelChangeSheet(const urnet::SidecarBotRunModelChange& change, const AsksRun& run) {
  SheetParts sheet{.title = Loc("bot_run_models_title")};
  sheet.items.push_back({.key = "models",
                         .part = kit::Group{{{.key = "model",
                                              .title = ModelName(change.to_model_name, change.to_model),
                                              .whole = true,
                                              .supporting = ModelName(change.from_model_name, change.from_model)}}}});
  if (change.state == urnet::SidecarBotModelChangeReading) {
    sheet.items.push_back({.key = "reading",
                           .part = kit::Read{.view = {.body = ReadBody::Loading}, .skeletonRowCount = 1}});
  } else if (change.state == urnet::SidecarBotModelChangeFailed) {
    AddSaid(sheet.items, "failed",
            WithCause(FactsLine({Loc("bot_run_model_failed"),
                                 change.offline ? Loc("bot_agent_status_offline") : hstring{}}),
                      change.failed_id),
            kit::Tone::Danger);
  } else {
    // each digit of what is charged: the person agrees to it here
    const auto exact = [](int64_t nanoUsd) {
      return InSentence(kit::MoneyText(nanoUsd, kit::MoneyForm::Exact));
    };
    sheet.items.push_back({.key = "cost",
                           .part = kit::Words{Say("compute_tier_switch", CountIn(change.context_tokens),
                                                  exact(change.write_nano_usd), exact(change.read_nano_usd),
                                                  InSentence(ShareText(change.cached_percent)))}});
  }
  sheet.action = {.label = Loc("continue_txt"),
                  .run = [run, version = change.version] {
                    run([version](const RunController& c) { c.confirmModel(version); });
                  },
                  .enabled = change.state == urnet::SidecarBotModelChangeReady,
                  .busy = change.state == urnet::SidecarBotModelChangeChanging};
  return sheet;
}

SheetParts DisclosureSheet(const urnet::SidecarRunRequest& request, const RunCardActs& acts) {
  using Controller = urnet::SidecarRunRequestsViewController;
  SheetParts sheet;
  if (!request.disclosure) {
    const bool reads = request.disclosure_read && request.disclosure_read->state == urnet::SidecarReadLoading;
    sheet.title = Loc("bot_run_request_title");
    kit::Read read;
    if (reads) {
      read.view.body = ReadBody::Loading;
    } else {
      read.view.body = ReadBody::Message;
      read.view.message = std::wstring(Loc("bot_run_notice_unread"));
      read.action = {.label = Loc("retry"),
                     .run = [requests = acts.requests] { requests([](const Controller& c) { c.retry(); }); }};
    }
    sheet.items.push_back({.key = "read", .part = std::move(read)});
  } else {
    const urnet::SidecarDisclosureText& text = *request.disclosure;
    // what it is about; its first sentence stands in the text
    sheet.title = text.label_text.empty() ? Loc("bot_run_request_title") : NameText(text.label_text);
    urnet::SidecarDisclosureText rest = text;
    rest.label_text.clear();
    AddDisclosure(sheet.items, rest);
    sheet.action = {.label = Loc("bot_run_understand"),
                    .run =
                        [requests = acts.requests, key = request.key, version = text.text_version,
                         revision = text.text_revision, locale = text.locale] {
                          requests([key, version, revision, locale](const Controller& c) {
                            c.acknowledge(key, version, revision, locale);
                          });
                        },
                    .enabled = request.can_answer,
                    .busy = request.sending,
                    .agrees = true};
    sheet.asked = DisclosureKey(text);
  }
  if (!request.failed_reason.empty()) {
    AddSaid(sheet.items, "failed", NotTakenWords(request.failed_reason), kit::Tone::Danger);
  }
  return sheet;
}

SheetParts RequestSheet(const std::string& text) {
  SheetParts sheet{.title = Loc("delivery_request")};
  sheet.items.push_back({.key = "request", .part = kit::Words{NameText(text), kit::WordsUse::Code}});
  return sheet;
}

SheetParts DueSheet(const urnet::SidecarRunCard& card, int64_t dueMillis, std::function<void(int64_t dueMillis)> picked,
                    std::function<void()> save) {
  const hstring title = Say("bot_deadline_datetime", InSentence(LocalZone().name));
  // what it changes; the field says the rest
  SheetParts sheet{.title = 0 < card.due_millis ? Say("bot_deadline_due", InSentence(ClockText(card.due_millis)))
                                                : Loc("bot_deadline_none")};
  sheet.items.push_back({.key = "due", .part = kit::Note{DeadlineTitle(card)}});
  sheet.items.push_back(TimeItem("time", title, dueMillis, TimeRange::Future, std::move(picked)));
  sheet.action = {.label = Loc("save"), .run = std::move(save), .enabled = 0 < dueMillis};
  return sheet;
}

SheetParts OutputSheet(const urnet::SidecarThreadOutput& output, std::function<void(int64_t offset)> part) {
  SheetParts sheet{.title = Loc("bot_run_output")};
  if (output.state == urnet::SidecarReadLoading) {
    sheet.items.push_back(
        {.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}, .skeletonRowCount = 4}});
  } else if (output.state == urnet::SidecarReadContent) {
    sheet.items.push_back({.key = "output", .part = kit::Words{NameText(output.text), kit::WordsUse::Code}});
  } else {
    sheet.items.push_back(MessageItem("gone", GoneWords(output.gone)));
  }
  const int64_t next = output.next_offset;
  if (0 < output.offset || next < output.byte_count) {
    sheet.items.push_back(
        {.key = "parts",
         .part = kit::Actions{
             {{.label = Loc("next"), .run = [part, next] { part(next); }, .enabled = next < output.byte_count},
              {.label = Loc("bot_run_output_start"), .run = [part] { part(0); }, .enabled = 0 < output.offset}}}});
  }
  return sheet;
}

SheetParts DetailsSheet(const urnet::SidecarBotRunSession& session, const urnet::SidecarRunDeadlineSnapshot* deadline,
                        const RunCardActs& acts) {
  SheetParts sheet{.title = SessionName(session.name, session.run_id)};
  const hstring strength = session.strength_id == "strong" ? Loc("bot_harness_strong")
                           : session.strength_id == "weak" ? Loc("bot_harness_weak")
                                                           : hstring{};
  if (!strength.empty()) {
    sheet.items.push_back({.key = "strength",
                           .part = kit::Group{{{.key = "strength",
                                                .title = strength,
                                                .supporting = Loc("bot_harness_strength_explanation")}}}});
  }
  if (session.tainted) sheet.items.push_back({.key = "outside", .part = kit::Note{Loc("private_outside")}});
  if (!deadline || !deadline->card) return sheet;
  const urnet::SidecarRunCard& card = *deadline->card;
  sheet.items.push_back({.key = "due", .part = kit::Group{{{.key = "due", .title = DueWords(card), .whole = true}}}});
  if (card.intent) AddUnderstood(sheet.items, *card.intent);
  AddWork(sheet.items, card, deadline->act.empty(), acts);
  if (!deadline->failed_act.empty()) {
    AddSaid(sheet.items, "failed", NotTakenWords(deadline->failed_reason), kit::Tone::Danger);
  }
  return sheet;
}

SheetParts NextSessionSheet(const urnet::SidecarBotRunNext& next, const AsksRun& run, NextSessionWays ways) {
  SheetParts sheet{.title = Loc("bot_run_new_session")};
  kit::Row fallback{.key = "fallback",
                    .title = Loc("amp_fallback"),
                    .supporting = next.fallback.empty() ? Loc("none") : NameText(next.fallback),
                    .end = kit::End::Go(),
                    .press = std::move(ways.fallback)};
  if (!next.fallback.empty()) {
    fallback.end = kit::End::Act(
        {.label = Loc("none"), .run = [run] { run([](const RunController& c) { c.setFallback({}); }); }});
  }
  sheet.items.push_back(
      {.key = "next",
       .part = kit::Group{{{.key = "parallel",
                            .title = Loc("amp_parallel"),
                            .supporting = Loc("amp_parallel_line"),
                            .end = kit::End::Switch(!next.single_attempt,
                                                    [run](bool on) {
                                                      run([on](const RunController& c) { c.setSingleAttempt(!on); });
                                                    })},
                           std::move(fallback),
                           {.key = "amplifiers",
                            .title = Loc("amp_title"),
                            .end = kit::End::Go(),
                            .press = std::move(ways.amplifiers)}}}});
  return sheet;
}

}  // namespace urnw::sidecar::bot
