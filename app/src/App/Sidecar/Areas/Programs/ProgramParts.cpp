// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramParts.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;

void LoadProgramsLook() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  // its styles stand on the kit's
  kit::Load();
  xaml::ResourceDictionary look;
  look.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Sidecar/Areas/Programs/Programs.xaml"));
  xaml::Application::Current().Resources().MergedDictionaries().Append(look);
}

hstring ListedText(const std::vector<hstring>& names) {
  std::wstring line;
  for (const hstring& name : names) {
    if (name.empty()) continue;
    if (!line.empty()) line += L", ";
    line += InSentence(name);
  }
  return hstring{line};
}

hstring PlaceText(const urnet::SidecarProgramPlace& place) {
  if (!place.name.empty()) return NameText(place.name);
  if (place.kind == urnet::SidecarProgramPlaceThisDevice) return Loc("manage_devices_this_device");
  if (place.kind == urnet::SidecarProgramPlaceEnclave) return Loc("programs_place_enclave");
  return Loc("programs_place_device");
}

hstring FromWords(const std::string& kind, const std::string& source) {
  hstring from;
  if (kind == urnet::SidecarProgramKindPrompt) from = Loc("programs_prompt");
  if (kind == urnet::SidecarProgramKindImport) from = Loc("programs_imported");
  if (kind == urnet::SidecarProgramKindDerived) from = Loc("programs_derived");
  return FactsLine({from, NameText(source)});
}

hstring AgentsWords(const urnet::SidecarProgramRow& program) {
  std::vector<hstring> places;
  for (const auto& place : ValuesOf(program.places)) {
    const hstring name = PlaceText(place);
    if (std::find(places.begin(), places.end(), name) == places.end()) places.push_back(name);
  }
  return FactsLine({SayCount("programs_row_agents", program.agents_total, CountIn(program.agents_running),
                             CountIn(program.agents_total)),
                    ListedText(places)});
}

hstring NextRunWords(bool paused, int64_t nextRunAtMillis) {
  if (paused) return Loc("programs_row_schedule_paused");
  if (nextRunAtMillis == 0) return {};
  return Say("programs_row_next_run", InSentence(ClockText(nextRunAtMillis)));
}

hstring ScheduleOutcomeWords(const urnet::SidecarProgramTimes& times) {
  if (times.paused) {
    const std::string& why = times.paused_for;
    if (why == urnet::SidecarSchedulePausedApproval) return Loc("programs_schedule_paused_approval");
    if (why == urnet::SidecarSchedulePausedModel) return Loc("programs_schedule_paused_model");
    if (why == urnet::SidecarSchedulePausedBudget) return Loc("programs_schedule_paused_budget");
    if (why == urnet::SidecarSchedulePausedBalance) return Loc("programs_schedule_paused_balance");
    if (why == urnet::SidecarSchedulePausedProgram) return Loc("programs_schedule_paused_program");
    return {};
  }
  if (!times.failed.empty()) {
    const std::string& why = times.failed;
    const std::wstring due = InSentence(ClockText(times.failed_at_millis));
    if (why == urnet::SidecarScheduleFailedProvider) return Say("programs_schedule_failed_provider", due);
    if (why == urnet::SidecarScheduleFailedPlanLimit) return Say("programs_schedule_failed_plan_limit", due);
    if (why == urnet::SidecarScheduleFailedSpendLimit) return Say("programs_schedule_failed_spend_limit", due);
    if (why == urnet::SidecarScheduleFailedUnanswered) return Say("programs_schedule_failed_unanswered", due);
    return Say("programs_schedule_failed_unfinished", due);
  }
  if (times.interrupted) return Loc("programs_schedule_interrupted");
  const std::wstring due = InSentence(ClockText(times.skipped_at_millis));
  if (times.skipped == urnet::SidecarScheduleSkippedLate) return Say("programs_schedule_skipped_late", due);
  if (times.skipped == urnet::SidecarScheduleSkippedBusy) return Say("programs_schedule_skipped_busy", due);
  if (times.skipped == urnet::SidecarScheduleSkippedLimit) return Say("programs_schedule_skipped_limit", due);
  return {};
}

std::wstring SpentIn(int64_t nanoUsd) {
  return InSentence(kit::MoneyText(nanoUsd, kit::MoneyForm::Balance));
}

hstring ProgramGroupTitle(const std::string& groupId) {
  if (groupId == urnet::SidecarProgramSectionRunning) return Loc("programs_section_running");
  if (groupId == urnet::SidecarProgramSectionScheduled) return Loc("programs_section_scheduled");
  if (groupId == urnet::SidecarProgramSectionFavorites) return Loc("programs_section_favorites");
  if (groupId == urnet::SidecarProgramSectionRecent) return Loc("programs_section_recent");
  if (groupId == urnet::SidecarProgramNeedsYou) return Loc("programs_group_needs_you");
  if (groupId == urnet::SidecarProgramActive) return Loc("program_status_working");
  if (groupId == urnet::SidecarProgramIdle) return Loc("program_status_idle");
  if (groupId == urnet::SidecarProgramOffline) return Loc("program_status_offline");
  if (groupId == urnet::SidecarProgramNotRunning) return Loc("programs_group_not_running");
  if (groupId == urnet::SidecarProgramUnknown) return Loc("program_status_unavailable");
  return Loc("programs_section_other");
}

hstring PlanStateWords(const std::string& state) {
  return state == urnet::SidecarWorkStepUnknown ? Loc("plan_other") : StepWords(state);
}

kit::End PlanStateEnd(const std::string& state) {
  const hstring word = PlanStateWords(state);
  if (state == urnet::SidecarWorkStepDoing) return kit::End::Status(kit::Dot::Working, word);
  if (state == urnet::SidecarWorkStepBlocked) return kit::End::Status(kit::Dot::Waiting, word);
  if (state == urnet::SidecarWorkStepDone) return kit::End::Status(kit::Dot::Good, word);
  if (state == urnet::SidecarWorkStepFailed) return kit::End::Status(kit::Dot::Failed, word);
  return kit::End::Value(word);
}

hstring ReviewerWords(const urnet::SidecarProgramReviewAgent& terms) {
  if (terms.reviewer == urnet::SidecarReviewerNone) return Loc("off");
  const hstring model = NameText(terms.reviewer_model);
  return terms.reviewer == urnet::SidecarReviewerAuto ? FactsLine({Loc("dev_ip_family_auto"), model}) : model;
}

hstring ReviewerPriceWords(const urnet::SidecarProgramReviewAgent& terms) {
  return FactsLine({terms.hold_nano_usd == 0 ? hstring{}
                                             : Say("programs_review_hold",
                                                   InSentence(kit::MoneyText(terms.hold_nano_usd, kit::MoneyForm::Exact))),
                    terms.same_family ? Loc("programs_review_same_family") : hstring{}});
}

hstring TemplateCheckWord(const std::string& state) {
  if (state == urnet::SidecarTemplateCheckPaused) return Loc("burner_paused");
  if (state == urnet::SidecarTemplateCheckFindings) return Loc("templates_findings");
  if (state == urnet::SidecarTemplateCheckPassing) return Loc("templates_passing");
  if (state == urnet::SidecarTemplateCheckUnavailable) return Loc("templates_unavailable");
  return {};
}

hstring PullWords(const std::string& ci) { return ci == "passing" ? Loc("templates_passing") : NameText(ci); }

kit::Question StopQuestion(const std::string& name, std::function<void()> stop) {
  return {.title = Say("programs_stop_title", InSentence(name)),
          .text = Loc("programs_stop_local"),
          .action = {.label = Loc("bot_run_stop"), .run = std::move(stop), .danger = true}};
}

}  // namespace urnw::sidecar::bot
