// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/SkillParts.h"

#include <algorithm>
#include <utility>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr char kClaude[] = "claude";
// the whole source, as the core writes a folder
constexpr char kWholeSource[] = ".";

kit::End PhaseEnd(const std::string& phase) {
  const hstring words = PhaseWords(phase);
  if (phase == urnet::SidecarSkillPhaseRunning) return kit::End::Status(kit::Dot::Working, words);
  if (phase == urnet::SidecarSkillPhaseReady) return kit::End::Status(kit::Dot::Good, words);
  if (phase == urnet::SidecarSkillPhaseFailed) return kit::End::Status(kit::Dot::Failed, words);
  if (phase == urnet::SidecarSkillPhaseStopped) return kit::End::Status(kit::Dot::Idle, words);
  if (phase == urnet::SidecarSkillPhaseUnknown || phase == urnet::SidecarSkillPhaseUnavailable) return kit::End::Go(words);
  return kit::End::Status(kit::Dot::Waiting, words);
}

// Which sites it may use while it runs. "" where they are listed beside it.
hstring EgressWords(const std::string& egress) {
  if (egress == "hosts") return {};
  if (egress == "none") return Loc("none");
  if (egress == "default") return Loc("models_default");
  return NameText(egress);
}

}  // namespace

hstring PerHourText(int64_t nanoUsd) { return Say("skills_an_hour", PriceIn(nanoUsd)); }

hstring PhaseWords(const std::string& phase) {
  if (phase == urnet::SidecarSkillPhaseApproval) return Loc("bot_run_approval_title");
  if (phase == urnet::SidecarSkillPhaseFetch) return Loc("skills_phase_fetch");
  if (phase == urnet::SidecarSkillPhaseSetup || phase == urnet::SidecarSkillPhaseInstall) return Loc("skills_phase_setup");
  if (phase == urnet::SidecarSkillPhaseSnapshot) return Loc("skills_phase_snapshot");
  if (phase == urnet::SidecarSkillPhaseReady) return Loc("bot_harnesses_ready");
  if (phase == urnet::SidecarSkillPhaseRunning) return Loc("programs_section_running");
  if (phase == urnet::SidecarSkillPhaseWaking) return Loc("skills_phase_waking");
  if (phase == urnet::SidecarSkillPhaseStopping) return Loc("skills_phase_stopping");
  if (phase == urnet::SidecarSkillPhaseStopped) return Loc("program_status_stopped");
  if (phase == urnet::SidecarSkillPhaseFailed) return Loc("program_status_failed");
  return Loc("templates_unavailable");
}

kit::Row ImportRow(const urnet::SidecarSkillImport& import, std::function<void()> press) {
  const hstring spent{std::wstring{Loc("skills_spent")} + L" " +
                      InSentence(kit::MoneyText(import.spent_nano_usd, kit::MoneyForm::Balance))};
  return {.key = import.name,
          .title = NameText(import.name),
          .supporting = FactsLine({import.warning ? Loc("skills_withdrawn") : hstring{},
                                   import.has_update ? Loc("skills_update_available") : hstring{}, spent}),
          .end = import.warning ? kit::End::Chip(PhaseWords(import.phase), kit::Tone::Danger) : PhaseEnd(import.phase),
          .press = std::move(press)};
}

hstring SkillFieldWords(const std::string& key) {
  if (key == urnet::SidecarSkillFieldName) return Loc("name_label");
  if (key == urnet::SidecarSkillFieldHarness) return Loc("skills_harness");
  if (key == urnet::SidecarSkillFieldModel) return Loc("bot_run_models_title");
  if (key == urnet::SidecarSkillFieldSize) return Loc("skills_size");
  if (key == urnet::SidecarSkillFieldSetupHosts) return Loc("skills_setup");
  if (key == urnet::SidecarSkillFieldEgress) return Loc("skills_egress");
  if (key == urnet::SidecarSkillFieldRuntimeHosts) return Loc("skills_runtime");
  if (key == urnet::SidecarSkillFieldEnv) return Loc("skills_variables");
  if (key == urnet::SidecarSkillFieldRepository) return Loc("programs_repository");
  if (key == urnet::SidecarSkillFieldIdleStop) return Loc("skills_idle");
  if (key == urnet::SidecarSkillFieldSetupMinutes) return Loc("skills_setup_minutes");
  if (key == urnet::SidecarSkillFieldBudget) return Loc("skills_limit");
  if (key == urnet::SidecarSkillChangePrice) return Loc("skills_hour");
  if (key == urnet::SidecarSkillChangeCommit) return Loc("skills_commit");
  return NameText(key);
}

hstring ItemKindWords(const std::string& kind) {
  if (kind == "skill") return Loc("skills_kind_skills");
  if (kind == "plugin") return Loc("skills_kind_plugins");
  if (kind == "setup") return Loc("skills_kind_setup");
  if (kind == "hooks") return Loc("skills_kind_hooks");
  if (kind == "server") return Loc("skills_kind_servers");
  if (kind == "commands") return Loc("skills_commands");
  if (kind == "file") return Loc("templates_new_files");
  return NameText(kind);
}

std::string AskedOf(const std::optional<urnet::SidecarSkillPreview>& preview) {
  if (!preview || !preview->values) return {};
  const urnet::SidecarSkillValues& values = *preview->values;
  return values.source + "\n" + values.ref + "\n" + values.commit;
}

kit::Row SourceRow(const urnet::SidecarSkillValues& values) {
  return {.key = "source",
          .title = PathText(values.source),
          .code = true,
          .whole = true,
          .supporting = FactsLine({NameText(values.ref), winrt::to_hstring(values.commit),
                                   values.is_featured ? Loc("skills_featured") : hstring{}})};
}

void AddSkillFacts(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                   const std::optional<urnet::SidecarSkillFactList>& facts) {
  kit::Group group;
  for (const auto& fact : ValuesOf(facts)) {
    group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                          .title = NameText(fact.name),
                          .whole = true,
                          .supporting = NameText(fact.text)});
  }
  if (group.rows.empty()) return;
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = key, .part = std::move(group)});
}

void AddLicences(std::vector<kit::Item>& items, const std::optional<urnet::SidecarSkillLicenceList>& licences) {
  kit::Group group;
  for (const auto& licence : ValuesOf(licences)) {
    group.rows.push_back(
        {.key = "licence:" + licence.folder,
         .title = NameText(licence.licence),
         .whole = true,
         .supporting = FactsLine({licence.folder == kWholeSource ? hstring{} : PathText(licence.folder),
                                  licence.before.empty() ? hstring{} : Say("skills_before", InSentence(licence.before)),
                                  NameText(licence.attribution), NameText(licence.notice)})});
  }
  if (group.rows.empty()) return;
  items.push_back({.key = "licences-title", .part = kit::SectionTitle{Loc("skills_licence")}});
  items.push_back({.key = "licences", .part = std::move(group)});
}

kit::Row SitesRow(const urnet::SidecarSkillValues& values) {
  return {.key = "sites",
          .title = Loc("skills_runtime"),
          .supporting = NamesText(values.runtime_hosts),
          .end = kit::End::Value(EgressWords(values.egress))};
}

kit::Group ValuesOfPreview(const urnet::SidecarSkillPreview& preview) {
  const urnet::SidecarSkillValues values = preview.values.value_or(urnet::SidecarSkillValues{});
  kit::Group group{{{.key = "model",
                     .title = Loc("bot_run_models_title"),
                     .supporting = FactsLine({NameText(values.harness),
                                              values.harness == kClaude ? Loc("skills_claude") : hstring{}}),
                     .end = kit::End::Value(NameText(values.model))},
                    {.key = "size", .title = Loc("skills_size"), .end = kit::End::Value(NameText(values.size))},
                    SitesRow(values)}};
  std::vector<hstring> variables;
  for (const auto& variable : ValuesOf(values.env)) {
    variables.push_back(LeftToRight(std::wstring{NameText(variable.name)} + L"=" + std::wstring{NameText(variable.text)}));
  }
  if (!variables.empty()) {
    group.rows.push_back({.key = "variables", .title = Loc("skills_variables"), .supporting = FactsLine(variables)});
  }
  if (!values.repository.empty()) {
    group.rows.push_back({.key = "repository", .title = Loc("programs_repository"), .supporting = PathText(values.repository)});
  }
  group.rows.push_back(
      {.key = "idle", .title = Loc("skills_idle"), .end = kit::End::Value(MinutesText(values.idle_stop_minutes))});
  if (0 < values.setup_minutes) {
    group.rows.push_back({.key = "setup-minutes",
                          .title = Loc("skills_setup_minutes"),
                          .whole = true,
                          .end = kit::End::Value(CountText(values.setup_minutes))});
  }
  return group;
}

void AddOffer(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview) {
  const urnet::SidecarSkillOffer offer = preview.offer.value_or(urnet::SidecarSkillOffer{});
  const int64_t limit = preview.values ? preview.values->budget_month_nano_usd : 0;
  const hstring cached = offer.cached_input_nano_usd_per_million == 0
                             ? hstring{}
                             : hstring{std::wstring{Loc("skills_cached")} + L" " + PriceIn(offer.cached_input_nano_usd_per_million)};
  items.push_back({.key = "offer-title", .part = kit::SectionTitle{Loc("programs_budget")}});
  items.push_back(
      {.key = "offer",
       .part = kit::Group{
           {{.key = "machine",
             .title = PerHourText(offer.price_per_hour_nano_usd),
             .whole = true,
             .supporting = FactsLine({Loc("skills_hour"), NameText(offer.provider), NameText(offer.label)})},
            {.key = "tokens",
             .title = NameText(offer.model),
             .whole = true,
             .supporting = FactsLine({Say("skills_model_price", PriceIn(offer.input_nano_usd_per_million),
                                          PriceIn(offer.output_nano_usd_per_million)),
                                      cached})},
            {.key = "limit",
             .title = Loc("skills_limit"),
             .end = kit::End::Value(kit::MoneyText(limit, kit::MoneyForm::Exact))}}}});
}

void AddSetup(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview) {
  AddSkillFacts(items, "setup", Loc("skills_setup"), preview.setup_sites);
  std::vector<std::string> said;
  for (const std::string& notice : ValuesOf(preview.notices)) {
    if (std::find(said.begin(), said.end(), notice) != said.end()) continue;
    said.push_back(notice);
    items.push_back({.key = "notice-" + std::to_string(said.size()), .part = kit::Words{NameText(notice)}});
  }
}

void AddReach(std::vector<kit::Item>& items, const std::optional<urnet::SidecarDisclosureText>& reach) {
  if (!reach) return;
  items.push_back({.key = "reach-title", .part = kit::SectionTitle{Loc("skills_reach")}});
  std::vector<kit::Item> text;
  AddDisclosure(text, *reach);
  for (kit::Item& item : text) {
    item.key = "reach-" + item.key;
    items.push_back(std::move(item));
  }
}

}  // namespace urnw::sidecar::bot
