// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/TierParts.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.NumberFormatting.h>

#include <charconv>
#include <cmath>
#include <string_view>

#include "ConnectionRegionSheet.h"
#include "ReleaseNotes.h"
#include "Sidecar/Core/SearchEngineWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

// A number that need not be whole, with at most `digits` behind its point.
std::wstring NumberIn(double number, int digits) {
  namespace numbers = winrt::Windows::Globalization::NumberFormatting;
  numbers::DecimalFormatter formatter;
  numbers::IncrementNumberRounder rounder;
  rounder.Increment(digits == 0 ? 1 : digits == 1 ? 0.1 : 0.01);
  formatter.NumberRounder(rounder);
  formatter.IntegerDigits(1);
  formatter.FractionDigits(0);
  formatter.IsGrouped(true);
  return std::wstring{kit::OwnDigits(winrt::to_string(formatter.FormatDouble(number)))};
}

}  // namespace

std::wstring NamesIn(const std::vector<hstring>& names) {
  // facts are divided by an Arabic comma where a dot could be read as a nought (FactsDivider)
  const std::string divider{kit::FactsDivider(kit::LanguageZero())};
  const std::wstring comma = divider == " \xC2\xB7 " ? L", " : std::wstring{winrt::to_hstring(divider)};
  std::wstring line;
  for (const hstring& name : names) {
    if (!line.empty()) line += comma;
    line += InSentence(name);
  }
  return line;
}

const std::vector<std::string>& ModelTasks() {
  static const std::vector<std::string> tasks{
      urnet::SidecarModelTaskChat,  urnet::SidecarModelTaskQuickFix, urnet::SidecarModelTaskHardBug,
      urnet::SidecarModelTaskBuild, urnet::SidecarModelTaskFiles,    urnet::SidecarModelTaskOps,
      urnet::SidecarModelTaskResearch};
  return tasks;
}

hstring TaskWords(const std::string& task) {
  if (task == urnet::SidecarModelTaskQuickFix) return Loc("picker_quick_fix");
  if (task == urnet::SidecarModelTaskHardBug) return Loc("picker_hard_bug");
  if (task == urnet::SidecarModelTaskBuild) return Loc("picker_build");
  if (task == urnet::SidecarModelTaskFiles) return Loc("picker_files");
  if (task == urnet::SidecarModelTaskOps) return Loc("picker_ops");
  if (task == urnet::SidecarModelTaskResearch) return Loc("picker_research");
  return Loc("picker_chat");
}

hstring TaskExample(const std::string& task) {
  if (task == urnet::SidecarModelTaskQuickFix) return Loc("picker_quick_fix_example");
  if (task == urnet::SidecarModelTaskHardBug) return Loc("picker_hard_bug_example");
  if (task == urnet::SidecarModelTaskBuild) return Loc("picker_build_example");
  if (task == urnet::SidecarModelTaskFiles) return Loc("picker_files_example");
  if (task == urnet::SidecarModelTaskOps) return Loc("picker_ops_example");
  if (task == urnet::SidecarModelTaskResearch) return Loc("picker_research_example");
  return Loc("picker_chat_example");
}

hstring ModelGroupWords(const std::string& group) {
  if (group == urnet::SidecarModelGroupEnterprise) return Loc("model_tier_enterprise");
  if (group == urnet::SidecarModelGroupLight) return Loc("model_tier_light");
  if (group == urnet::SidecarModelGroupNotPrivate) return Loc("model_tier_not_private");
  // the groups of a daemon older than the tiers
  if (group == urnet::SidecarModelGroupDevice) return Loc("picker_group_device");
  if (group == urnet::SidecarModelGroupTee) return Loc("picker_group_tee");
  if (group == urnet::SidecarModelGroupPlans) return Loc("picker_group_plans");
  if (group == urnet::SidecarModelGroupProviders) return Loc("picker_group_providers");
  if (group == urnet::SidecarModelGroupKeys) return Loc("provider_keys_title");
  if (group == urnet::SidecarModelGroupSessions) return Loc("models_harnesses");
  return Loc("picker_group_gone");
}

hstring FullNamesWords(const std::optional<urnet::StringList>& names) {
  std::wstring all;
  for (const std::string& name : ValuesOf(names)) {
    if (!all.empty()) all += L"\n";
    all += NameText(name);
  }
  return hstring{all};
}

hstring ModelWhyWords(const std::string& whyId) {
  if (whyId == urnet::SidecarModelWhyBest) return Loc("picker_why_best");
  if (whyId == urnet::SidecarModelWhyPrivateDevice) return Loc("picker_why_device");
  if (whyId == urnet::SidecarModelWhyPrivateTee) return Loc("picker_group_tee");
  if (whyId == urnet::SidecarModelWhyPlans) return Loc("picker_why_plans");
  return {};
}

hstring ModelErrorWords(const std::string& act, const std::string& errorId) {
  if (errorId == urnet::SidecarModelErrorChanged) return Loc("models_changed");
  if (errorId == urnet::SidecarModelErrorRefused) return Loc("models_not_allowed");
  if (act == urnet::SidecarModelActDownload) return Loc("models_pull_failed");
  if (act == urnet::SidecarModelActRemove) return Loc("models_remove_failed");
  return Loc("models_change_failed");
}

hstring ModelSessionWords(const urnet::SidecarModelSession& session) {
  if (session.state == urnet::SidecarModelSessionIdle) return Loc("bot_agent_status_idle");
  if (session.state == urnet::SidecarModelSessionBusy) return Loc("attached_busy");
  if (session.state == urnet::SidecarModelSessionClosed) return Loc("bot_agent_status_offline");
  if (session.state == urnet::SidecarModelSessionTeamTierOff) return Loc("model_tiers_model_off_team");
  // a rule of the team beside its tiers
  if (session.state == urnet::SidecarModelSessionTeamTeeOnly) return Loc("models_team_tee_floor");
  if (session.state == urnet::SidecarModelSessionTierOff) return Loc("model_tiers_model_off");
  if (session.state == urnet::SidecarModelSessionTeamNotAllowed) {
    return Say("models_team_unsupported_harness", InSentence(session.harness));
  }
  if (session.state == urnet::SidecarModelSessionNotAllowed) return Loc("models_not_allowed");
  return Loc("sidecar_state_unavailable");
}

hstring ModelTagWords(const std::optional<urnet::SidecarModelTag>& tag) {
  if (!tag || tag->state.empty() || tag->state == urnet::SidecarModelTagNone) return Loc("picker_no_tag");
  if (tag->state == urnet::SidecarModelTagProjected) return FactsLine({NameText(tag->text), Loc("picker_projected")});
  return NameText(tag->text);
}

hstring ModelPriceWords(const urnet::SidecarModelRow& row) {
  if (row.local && row.free) return Loc("picker_free");
  if (0 <= row.input_nano_usd_per_million && 0 <= row.output_nano_usd_per_million) {
    return Say("models_price", PriceIn(row.input_nano_usd_per_million), PriceIn(row.output_nano_usd_per_million));
  }
  return NameText(row.price);
}

hstring ModelSellersWords(const urnet::SidecarModelSellers& sellers) {
  return SayCount("models_seller_prices", sellers.count, PriceIn(sellers.from_input_nano_usd_per_million),
                  PriceIn(sellers.from_output_nano_usd_per_million), sellers.count);
}

std::optional<int64_t> NanoUsdOf(const std::string& usd) {
  double value = 0;
  const auto read = std::from_chars(usd.data(), usd.data() + usd.size(), value);
  if (read.ec != std::errc{} || read.ptr != usd.data() + usd.size()) return std::nullopt;
  return std::llround(value * 1e9);
}

hstring ModelMemberWords(const urnet::SidecarModelMember& member) {
  hstring strength;
  if (member.harness == "strong") strength = Loc("picker_strong");
  if (member.harness == "weak") strength = Loc("picker_weak");
  return FactsLine({NameText(member.provider_name),
                    NameText(member.label), member.label_signed ? hstring{} : Loc("models_unsigned"), strength,
                    strength.empty()          ? hstring{}
                    : member.harness_measured ? ModelDayText(member.harness_measured_on)
                                              : Loc("bot_harness_unmeasured"),
                    NameText(member.disclosure)});
}

hstring ModelFiguresWords(const urnet::SidecarModelFigures& figures) {
  return Say("picker_parts", PriceIn(figures.nano_usd_per_task),
             InSentence(ShareText(static_cast<int64_t>(figures.success * 100 + 0.5))),
             NumberIn(figures.minutes_per_task, 2));
}

hstring ModelDayText(const std::string& day) {
  const auto parsed = releasenotes::ParseDay(day);
  if (!parsed) return NameText(day);
  SYSTEMTIME noon{};
  noon.wYear = static_cast<WORD>(parsed->year);
  noon.wMonth = static_cast<WORD>(parsed->month);
  noon.wDay = static_cast<WORD>(parsed->day);
  noon.wHour = 12;
  SYSTEMTIME utc{};
  FILETIME file{};
  if (!TzSpecificLocalTimeToSystemTime(nullptr, &noon, &utc) || !SystemTimeToFileTime(&utc, &file)) {
    return NameText(day);
  }
  const auto at = winrt::clock::to_sys(winrt::clock::from_FILETIME(file));
  return DayText(std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count());
}

hstring ShareOfBasisPoints(int64_t basisPoints) {
  return Say("bot_run_context_percent", NumberIn(static_cast<double>(basisPoints) / 100, 2));
}

hstring ModelFileWords(const urnet::SidecarModelLocal& file) {
  return FactsLine(
      {file.byte_count <= 0 ? hstring{} : SizeText(file.byte_count),
       file.min_memory_byte_count <= 0 ? hstring{}
                                       : Say("picker_memory", SizeInSentence(file.min_memory_byte_count)),
       file.tokens_per_second <= 0 ? hstring{}
                                   : SayCount("models_speed", file.tokens_per_second, file.tokens_per_second,
                                              InSentence(file.rate_device))});
}

hstring ModelFileErrorWords(const std::string& errorId) {
  if (errorId == "download_corrupt") return Loc("models_pull_corrupt");
  if (errorId == "download_unavailable") return Loc("models_pull_unavailable");
  if (errorId == "download_absent") return Loc("models_pull_absent");
  if (errorId == "download_no_space") return Loc("models_pull_no_space_device");
  if (errorId == "model_refused") return Loc("models_pull_refused_device");
  return Loc("models_pull_failed");
}

hstring LocalNoneWords(const std::string& noneId) {
  if (noneId.empty()) return {};
  if (noneId == urnet::SidecarModelLocalNoneEngineMissing) return Loc("models_local_none_missing");
  if (noneId == urnet::SidecarModelLocalNoneSystem) return Loc("models_local_none_system");
  if (noneId == urnet::SidecarModelLocalNoneUnread) return Loc("models_local_none_unread");
  return Loc("models_local_none");
}

hstring NoModelWords(const std::string& whyId) {
  if (whyId == urnet::SidecarNoModelNoneYet) return Loc("model_none_yet");
  if (whyId == urnet::SidecarNoModelNetworkRules) return Loc("model_none_network_rules");
  if (whyId == urnet::SidecarNoModelOwnSettings) return Loc("model_none_own_settings");
  return Loc("model_none_unread");
}

std::optional<kit::Row> NoModelWayRow(const urnet::SidecarNoModelWay& way) {
  kit::Row row{.key = "way-" + way.way_id, .whole = true};
  if (way.way_id == urnet::SidecarNoModelWayDownload) {
    row.key += "-" + way.model;
    row.title = Loc("model_none_download");
  } else if (way.way_id == urnet::SidecarNoModelWayPlans) {
    row.title = Loc("model_none_plans");
  } else if (way.way_id == urnet::SidecarNoModelWayComputer) {
    row.title = Loc("model_none_computer");
  } else {
    return std::nullopt;
  }
  row.supporting = FactsLine({way.model_name.empty() ? hstring{} : NameText(way.model_name),
                              way.byte_count <= 0 ? hstring{} : SizeText(way.byte_count)});
  return row;
}

hstring WayWords(const std::string& kind, const std::string& target) {
  if (kind == urnet::SidecarModelExitDevice) return Loc("models_exits_device");
  if (kind == urnet::SidecarModelExitAuto) {
    return target.empty() ? Loc("models_exits_auto") : Say("models_exits_auto_country", InSentence(PlaceName(target)));
  }
  if (kind == urnet::SidecarModelExitNamed) return Say("models_exits_exit", InSentence(target));
  if (kind == urnet::SidecarModelExitEnclave) return Say("models_exits_enclave", InSentence(target));
  return Loc("models_exits_unknown");
}

hstring WaySeesWords(const std::string& kind) {
  if (kind == urnet::SidecarModelExitDevice) return Loc("models_exits_sees_device");
  if (kind == urnet::SidecarModelExitEnclave) return Loc("models_exits_sees_enclave");
  if (kind == urnet::SidecarModelExitAuto || kind == urnet::SidecarModelExitNamed) return Loc("models_exits_sees_exit");
  return {};
}

hstring WayRefusalWords(const urnet::SidecarModelExitRow& way) {
  if (way.away) return Say("models_exits_away", InSentence(WayWords(way.kind, way.target)));
  if (way.can_choose || way.chosen) return {};
  if (way.refused_by == "page") return Loc("models_exits_refused_page");
  if (way.refused_by == "egress_mode") return Loc("models_exits_refused_egress_mode");
  if (way.refused_by == "policy" || way.refusal.empty()) return Loc("models_exits_refused_policy");
  // the core's own words for it are for a log
  return {};
}

hstring SearchEngineName(const urnet::SidecarModelSearchEngineRow& engine) {
  if (engine.id == urnet::SidecarModelSearchEngineAuto) return Loc("models_search_engine_auto");
  return NameText(engine.name.empty() ? engine.id : engine.name);
}

hstring SearchEngineNote(const std::vector<urnet::SidecarModelSearchEngineRow>& engines, size_t at) {
  const urnet::SidecarModelSearchEngineRow& engine = engines[at];
  const hstring name = SearchEngineName(engine);
  if (const char* off = SearchEngineOffKey(engine.state_id)) {
    if (engine.state_id != urnet::SidecarModelSearchEngineTierOff) return Say(off, InSentence(name));
    const hstring tier = TierPill(engine.tier_id).text;
    return tier.empty() ? Say("models_search_engine_not_offered", InSentence(name)) : Say(off, InSentence(tier));
  }
  if (engine.id != urnet::SidecarModelSearchEngineAuto) {
    const std::optional<int64_t> nanoUsd = NanoUsdOf(engine.usd_per_search);
    const hstring price = nanoUsd && 0 < *nanoUsd
                              ? Say("models_search_engine_price",
                                    InSentence(kit::MoneyText(*nanoUsd, kit::MoneyForm::Exact)))
                              : hstring{};
    return RowLines({price, Say("models_search_engine_one_note", InSentence(name))});
  }
  // the order of the choices is the order they are asked in
  std::vector<hstring> asked;
  for (const auto& each : engines) {
    if (each.id != urnet::SidecarModelSearchEngineAuto && each.state_id.empty()) asked.push_back(SearchEngineName(each));
  }
  if (asked.empty()) return {};
  if (asked.size() == 1) return Say("models_search_engine_one_note", InSentence(asked[0]));
  return Say("models_search_engine_auto_note", InSentence(asked[0]), InSentence(asked[1]));
}

hstring SearchPassedWords(const urnet::SidecarThreadSearchPassed& passed, const std::string& next) {
  return Say(SearchPassedKey(passed.reason_id), InSentence(NameText(passed.provider_name)),
             InSentence(NameText(next)));
}

hstring ResidencyRuleWords(const std::string& rule) {
  if (rule == urnet::SidecarModelResidencyCustodian) return Loc("models_residency_custodian");
  if (rule == urnet::SidecarModelResidencyAllow) return Loc("hotspot_proxy_allow");
  if (rule == urnet::SidecarModelResidencyDeny) return Loc("bot_run_deny");
  return Loc("models_residency_anywhere");
}

hstring PlaceName(const std::string& place) {
  if (place == urnet::SidecarModelPlaceEurope) return NameText(place);
  const std::wstring name = RegionDisplayName(place);
  return name.empty() ? NameText(place) : hstring{name};
}

hstring ResidencyWords(const urnet::SidecarModelResidency& residency) {
  std::vector<hstring> places;
  for (const auto& place : ValuesOf(residency.places)) places.push_back(PlaceName(place));
  return FactsLine({ResidencyRuleWords(residency.rule), hstring{NamesIn(places)}});
}

}  // namespace urnw::sidecar::bot
