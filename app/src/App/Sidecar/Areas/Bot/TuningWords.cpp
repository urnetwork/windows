// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/TuningWords.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

// ids that the sdk of the first tuning has no names for
constexpr std::string_view kPauseKeyLimit = "key_limit";
constexpr std::string_view kPauseLost = "lost";
constexpr std::string_view kPauseTurn = "turn";
constexpr std::string_view kStaleOther = "other";

// An amount as the sdk rounded it, inside a sentence.
std::wstring AmountIn(int64_t nanoUsd) { return InSentence(kit::MoneyText(nanoUsd, kit::MoneyForm::Balance)); }

}  // namespace

hstring TuningGroupWords(const urnet::SidecarTuningGroup& group) {
  if (group.group_id == urnet::SidecarTuningGroupActive) return Loc("tuning_group_active");
  if (group.group_id == urnet::SidecarTuningGroupYours) return Loc("tuning_group_yours");
  if (group.group_id == urnet::SidecarTuningGroupPlan) {
    return group.plan_name.empty() ? Loc("picker_group_plans") : NameText(group.plan_name);
  }
  if (group.group_id == urnet::SidecarTuningGroupKey) return Loc("tuning_group_key");
  if (group.group_id == urnet::SidecarTuningGroupComputer) return Loc("picker_group_device");
  if (group.group_id == urnet::SidecarTuningGroupCannot) return Loc("tuning_group_cannot");
  return Loc("tuning_group_balance");
}

hstring TuningPauseWords(const std::string& pauseId, int64_t untilMillis, const std::string& device) {
  if (pauseId == urnet::SidecarTuningPauseStopped) return Loc("tuning_pause_stopped");
  if (pauseId == urnet::SidecarTuningPauseAway) return Loc("tuning_pause_away");
  if (pauseId == urnet::SidecarTuningPauseRestarted) return Loc("tuning_pause_restarted");
  if (pauseId == urnet::SidecarTuningPauseLimit) return Loc("tuning_pause_limit");
  if (pauseId == urnet::SidecarTuningPausePlanLimit) {
    return 0 < untilMillis ? Say("tuning_pause_plan_until", InSentence(ClockText(untilMillis))) : Loc("tuning_pause_plan");
  }
  if (pauseId == urnet::SidecarTuningPauseBalance) return Loc("tuning_pause_balance");
  if (pauseId == kPauseKeyLimit) return Loc("tuning_pause_key_limit");
  if (pauseId == urnet::SidecarTuningPauseRefused) return Loc("tuning_pause_refused");
  if (pauseId == urnet::SidecarTuningPauseOutage) return Loc("tuning_pause_outage");
  if (pauseId == kPauseLost) return Loc("tuning_pause_lost");
  if (pauseId == kPauseTurn) return Loc("tuning_pause_turn");
  if (pauseId == urnet::SidecarTuningPauseComputer) {
    return device.empty() ? Loc("tuning_pause_computer") : Say("tuning_pause_device", InSentence(device));
  }
  return Loc("burner_paused");
}

hstring TuningWhyNotWords(const std::string& whyNotId, const std::string& whyNot, const std::string& pays) {
  if (whyNotId == urnet::SidecarTuningWhyNotProgram) return Loc("tuning_why_program");
  if (whyNotId == urnet::SidecarTuningWhyNotTools) return Loc("tuning_why_tools");
  if (whyNotId == urnet::SidecarTuningWhyNotPrice) {
    return pays == urnet::SidecarTuningPaysKey ? Loc("tuning_why_price_key") : Loc("tuning_why_price");
  }
  if (whyNotId == urnet::SidecarTuningWhyNotGone) return Loc("picker_group_gone");
  return whyNot.empty() ? Loc("sidecar_state_unavailable") : NameText(whyNot);
}

hstring TuningStaleWords(const std::string& staleId, const std::string& name) {
  if (staleId == urnet::SidecarTuningStaleDevice) return Say("tuning_stale_device", InSentence(name));
  if (staleId == kStaleOther) return Loc("tuning_stale_other");
  return Loc("tuning_stale");
}

hstring TuningPaysWords(const std::string& pays, const std::string& planName, const std::string& device) {
  if (pays == urnet::SidecarTuningPaysPlan) return Say("tuning_pays_plan", InSentence(planName));
  if (pays == urnet::SidecarTuningPaysKey) return Loc("tuning_pays_key");
  if (pays == urnet::SidecarTuningPaysBalance) return Loc("tuning_pays_balance");
  if (pays == urnet::SidecarTuningPaysComputer) {
    return device.empty() ? Loc("tuning_pays_computer") : Say("tuning_pays_device", InSentence(device));
  }
  return {};
}

hstring TuningUnreachableWords(const std::string& errorId, const std::string& device) {
  const std::wstring name = InSentence(DeviceName(device));
  if (errorId == urnet::SidecarTuningOldDevice) return Say("tuning_old_device", name);
  if (errorId == urnet::SidecarThreadLinkNotAnswering) return Say("sidecar_thread_link_not_answering", name);
  if (errorId == urnet::SidecarThreadLinkStopped) return Say("sidecar_thread_link_stopped", name);
  if (errorId == urnet::SidecarThreadLinkStoppedCredit) return Say("sidecar_thread_link_stopped_credit", name);
  if (errorId == urnet::SidecarThreadLinkDenied) return Say("sidecar_thread_link_denied", name);
  return DeniedWords(errorId);
}

hstring TuningSettingWords(const std::string& name) {
  if (name == "effort") return Loc("models_effort");
  if (name == "parse_gates") return Loc("tuning_set_parse_gates");
  if (name == "fresh_retries") return Loc("tuning_set_fresh_retries");
  if (name == "guards") return Loc("tuning_set_guards");
  if (name == "batch_reminders") return Loc("tuning_set_batch_reminders");
  if (name == "teacher_pack") return Loc("tuning_set_teacher_pack");
  if (name == "tuned_prompt") return Loc("tuning_set_tuned_prompt");
  return NameText(name);
}

hstring TuningRunsWords(int64_t runs, int64_t likelyAll) {
  return Say("tuning_runs", CountIn(runs), CountIn(likelyAll));
}

hstring TuningProgressWords(const urnet::SidecarTuningProgress& progress, bool running) {
  return FactsLine(
      {TuningRunsWords(progress.runs, progress.runs + progress.likely_runs),
       progress.charged ? Say("tuning_used", AmountIn(progress.used), AmountIn(progress.limit))
                        : Say("tuning_used", CountIn(progress.used), CountIn(progress.limit)),
       running && 0 < progress.likely_seconds
           ? Say("program_status_time_left", InSentence(DurationText(progress.likely_seconds)))
           : hstring{}});
}

hstring TuningCostWords(int64_t likelyNanoUsd, int64_t mostNanoUsd) {
  return Say("tuning_about_most", AmountIn(likelyNanoUsd), AmountIn(mostNanoUsd));
}

hstring TuningFailedWords(const urnet::SidecarModelTuningSnapshot& now) {
  // what was asked may have arrived all the same
  if (now.failed_reason == urnet::SidecarTuningUnreachable) {
    return Say("tuning_failed_unreachable", InSentence(DeviceName(now.device_name)));
  }
  if (now.failed_reason == urnet::SidecarTuningBusy && !now.busy_name.empty()) {
    return Say("tuning_busy", InSentence(now.busy_name));
  }
  if (now.failed_reason == urnet::SidecarTuningOffline) return Loc("bot_thr_offline");
  if (now.failed_reason == urnet::SidecarTuningChanged) return Loc("tuning_failed_changed");
  if (now.failed_reason == urnet::SidecarTuningLimitInvalid) {
    return TuningLimitWords(now.start ? now.start->charged : now.progress && now.progress->charged);
  }
  return FactsLine({Loc("tuning_failed"), NameText(now.failed_detail)});
}

hstring TuningLimitWords(bool charged) {
  return charged ? Loc("tuning_failed_limit_money") : Loc("tuning_failed_limit_runs");
}

hstring TuningDay(const std::string& day) {
  int year = 0;
  int month = 0;
  int date = 0;
  SYSTEMTIME time{};
  if (sscanf_s(day.c_str(), "%4d-%2d-%2d", &year, &month, &date) == 3) {
    time.wYear = static_cast<WORD>(year);
    time.wMonth = static_cast<WORD>(month);
    time.wDay = static_cast<WORD>(date);
    wchar_t text[128] = {};
    if (::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &time, nullptr, text, 128, nullptr)) {
      return kit::OwnDigits(winrt::to_string(text));
    }
  }
  return NameText(day);
}

hstring TuningChange(int64_t percent) {
  const hstring share = ShareText(std::llabs(percent));
  if (percent == 0) return share;
  return Signed(percent < 0 ? L'\x2212' : L'+', share);
}

}  // namespace urnw::sidecar::bot
