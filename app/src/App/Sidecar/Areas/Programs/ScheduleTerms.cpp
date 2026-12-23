// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ScheduleTerms.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Terms = urnet::SidecarProgramScheduleTerms;

hstring ExactText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Exact); }

// Every name of a kind: one that isn't shown isn't allowed.
kit::Row NamesRow(std::string at, const hstring& title, const std::optional<urnet::StringList>& names) {
  const hstring all = NamesText(names);
  return {.key = std::move(at), .title = title, .supporting = all.empty() ? Loc("none") : all};
}

void AddWidens(std::vector<kit::Item>& items, const Terms& terms) {
  if (ValuesOf(terms.widens).empty()) return;
  items.push_back({.key = "widens-title", .part = kit::SectionTitle{Loc("programs_widens")}});
  kit::Group group;
  std::vector<std::string> said;
  for (const std::string& line : ValuesOf(terms.widens)) {
    if (std::find(said.begin(), said.end(), line) != said.end()) continue;
    said.push_back(line);
    group.rows.push_back({.key = "widens-" + std::to_string(said.size()), .title = NameText(line), .whole = true});
  }
  items.push_back({.key = "widens", .part = std::move(group)});
}

void AddTimes(std::vector<kit::Item>& items, const Terms& terms) {
  kit::Group group;
  if (terms.when) {
    group.rows.push_back(
        {.key = "when", .title = WhenWords(*terms.when), .whole = true, .supporting = winrt::to_hstring(terms.zone)});
  }
  group.rows.push_back(
      {.key = "runner", .title = Loc("bot_agent_runs_on"), .end = kit::End::Value(NameText(terms.runner_name))});
  group.rows.push_back(
      {.key = "catch-up", .title = Loc("programs_catch"), .end = kit::End::Value(LengthWords(terms.catch_up_minutes))});
  group.rows.push_back(
      {.key = "pause", .title = Loc("programs_pause"), .end = kit::End::Value(LengthWords(terms.pause_minutes))});
  items.push_back({.key = "when-title", .part = kit::SectionTitle{Loc("programs_when")}});
  items.push_back({.key = "when", .part = std::move(group)});
}

// To wait for a cheaper time is another review: its terms are others.
void AddCheapest(std::vector<kit::Item>& items, const Terms& terms, const urnet::SidecarReview& review,
                 const std::function<void(int64_t, bool)>& cheapest) {
  if (!terms.has_cheapest) return;
  const auto row = [&](const char* at, const hstring& title, bool on) {
    return kit::Row{.key = at,
                    .title = title,
                    .whole = true,
                    .end = kit::End::Choice(terms.cheapest == on),
                    .enabled = !review.reviewing && !review.acting,
                    .press = [cheapest, version = review.version, on] { cheapest(version, on); }};
  };
  items.push_back({.key = "price",
                   .part = kit::Group{{row("on-time", Loc("programs_on_time"), false),
                                       row("cheapest",
                                           Say("programs_cheapest_by", InSentence(DurationText(terms.cheapest_seconds)),
                                               SpentIn(terms.cheapest_saves_nano_usd)),
                                           true)}}});
}

void AddBudgets(std::vector<kit::Item>& items, const Terms& terms) {
  kit::Group group{
      {{.key = "run-budget", .title = Loc("programs_run_budget"), .end = kit::End::Value(ExactText(terms.run_budget_nano_usd))},
       {.key = "month-budget",
        .title = Loc("programs_month_budget"),
        .end = kit::End::Value(ExactText(terms.month_budget_nano_usd))}}};
  for (const auto& agent : ValuesOf(terms.agents)) {
    group.rows.push_back({.key = "budget:" + agent.name,
                          .title = NameText(agent.name),
                          .whole = true,
                          .supporting = FactsLine({NameText(agent.model), NameText(agent.label),
                                                   Say("templates_runner_reviewer", InSentence(ReviewerWords(agent))),
                                                   ReviewerPriceWords(agent)})});
  }
  items.push_back({.key = "budget-title", .part = kit::SectionTitle{Loc("programs_budget")}});
  items.push_back({.key = "budget", .part = std::move(group)});
}

void AddAllowed(std::vector<kit::Item>& items, const Terms& terms) {
  kit::Group group{{NamesRow("tools", Loc("programs_tools"), terms.tools),
                    NamesRow("recipients", Loc("programs_recipients"), terms.recipients),
                    NamesRow("domains", Loc("programs_domains"), terms.domains),
                    NamesRow("sites", Loc("programs_sites"), terms.sites)}};
  for (const auto* links : {&terms.calendars, &terms.connections}) {
    for (const auto& link : ValuesOf(*links)) {
      group.rows.push_back({.key = "link:" + link.link,
                            .title = NameText(link.label),
                            .whole = true,
                            .supporting = FactsLine({NameText(link.link), NameText(link.target), NamesText(link.methods)})});
    }
  }
  for (const auto& finish : ValuesOf(terms.finishes)) {
    group.rows.push_back({.key = "finish:" + finish.key,
                          .title = FactsLine({NameText(finish.repository), NameText(finish.branch)}),
                          .whole = true,
                          .supporting = FinishWords(finish)});
  }
  items.push_back({.key = "allowed-title", .part = kit::SectionTitle{Loc("programs_allowed")}});
  items.push_back({.key = "allowed", .part = std::move(group)});
}

void AddTemplate(std::vector<kit::Item>& items, const urnet::SidecarProgramReviewTemplate& made) {
  std::vector<hstring> files{NameText(made.repository), NameText(made.prefix)};
  for (const std::string& file : ValuesOf(made.files)) files.push_back(PathText(file));
  kit::Group group{{{.key = "template",
                     .title = FactsLine({NameText(made.id), NameText(made.release)}),
                     .whole = true,
                     .supporting = FactsLine(files)}}};
  if (!made.draft_model.empty()) {
    group.rows.push_back({.key = "drafts",
                          .title = Loc("templates_drafts"),
                          .supporting = FactsLine({NameText(made.draft_model), NameText(made.draft_label),
                                                   Loc("templates_draft_cost")}),
                          .end = kit::End::Value(ExactText(made.draft_nano_usd))});
  }
  items.push_back({.key = "template", .part = std::move(group)});
  items.push_back({.key = "template-note", .part = kit::Note{Loc("programs_template")}});
}

}  // namespace

hstring FinishWords(const urnet::SidecarProgramFinish& finish) {
  return FactsLine({finish.practice == urnet::SidecarFinishMerge ? Loc("programs_merge") : Loc("programs_pull_request"),
                    NameText(finish.target), NameText(finish.remote), NameText(finish.destination)});
}

void AddScheduleTerms(std::vector<kit::Item>& items, const Terms& terms, const urnet::SidecarReview& review,
                      const ReviewActs& acts, std::function<void(int64_t, bool)> cheapest) {
  AddReviewPending(items, review);
  if (terms.narrows) items.push_back({.key = "narrows", .part = kit::Note{Loc("programs_narrows")}});
  AddWidens(items, terms);
  AddReviewAsks(items, review, acts);
  AddTimes(items, terms);
  AddCheapest(items, terms, review, cheapest);
  AddBudgets(items, terms);
  AddAllowed(items, terms);
  if (terms.template_) AddTemplate(items, *terms.template_);
  items.push_back({.key = "notice", .part = kit::Note{Loc("programs_schedule_notice")}});
}

}  // namespace urnw::sidecar::bot
