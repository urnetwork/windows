// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/WorkWords.h"

#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/RunCountWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

hstring OutcomeWord(const std::string& outcome) {
  if (outcome == urnet::SidecarWorkOutcomeDone) return Loc("program_status_completed");
  if (outcome == urnet::SidecarWorkOutcomeStopped) return Loc("program_status_stopped");
  if (outcome == urnet::SidecarWorkOutcomeFailed) return Loc("program_status_failed");
  if (outcome == urnet::SidecarWorkOutcomeEnded) return Loc("program_status_ended");
  return {};
}

hstring CountsWords(const std::optional<urnet::SidecarWorkCounts>& counts, bool page) {
  std::vector<hstring> facts;
  if (counts) {
    for (const RunCount& part : RunCountsOf(*counts, page)) facts.push_back(CountOf(part.key, part.count));
  }
  return FactsLine(facts);
}

bool HasNoPlan(const urnet::SidecarWorkStatus& status) {
  return status.state == urnet::SidecarWorkRun && status.kind == urnet::SidecarWorkKindNoGoal;
}

bool ShowsOverRun(const urnet::SidecarWorkStatus& status) {
  if (!HasNoPlan(status)) return status.state == urnet::SidecarWorkRun;
  return status.activity == urnet::SidecarWorkActivityWorking || status.activity == urnet::SidecarWorkActivityWaiting ||
         (status.counts && !RunCountsOf(*status.counts).empty());
}

hstring ProgressWords(const urnet::SidecarWorkStatus& status, bool page) {
  if (status.state == urnet::SidecarWorkLoading) return Loc("program_status_loading");
  if (status.state == urnet::SidecarWorkNoRuns) return Loc("program_status_no_runs");
  if (status.state != urnet::SidecarWorkRun) return Loc("program_status_unavailable");
  const hstring outcome = OutcomeWord(status.outcome);
  if (status.kind == urnet::SidecarWorkKindSteps || status.kind == urnet::SidecarWorkKindCount) {
    hstring count = Say("program_status_progress_count", CountIn(status.finished), CountIn(status.total));
    if (!status.unit.empty()) {
      count = Say("program_status_count_with_unit", std::wstring(count), InSentence(status.unit));
    }
    if (status.outcome == urnet::SidecarWorkOutcomeDone) {
      count = outcome;
    } else if (!outcome.empty()) {
      count = Say("program_status_outcome_at_count", std::wstring(outcome), std::wstring(count));
    }
    return FactsLine(
        {count, 0 < status.failed ? Say("program_status_failed_count", CountIn(status.failed)) : hstring{},
         CountOf("bot_work_added", status.added),
         outcome.empty() && 0 < status.time_left_seconds
             ? Say("program_status_time_left", InSentence(DurationText(status.time_left_seconds)))
             : hstring{}});
  }
  if (status.kind == urnet::SidecarWorkKindNoGoal) {
    // how it ended comes first, and no agent of it runs any more
    return FactsLine({outcome, CountsWords(status.counts, page),
                      status.has_agents_running && outcome.empty()
                          ? CountOf("program_status_agents_running", status.agents_running)
                          : hstring{}});
  }
  if (!outcome.empty()) return outcome;
  if (status.kind != urnet::SidecarWorkKindOpenEnded) return Loc("program_status_progress_unavailable");
  const hstring words = FactsLine(
      {status.has_open ? Say("program_status_open_steps", CountIn(status.open)) : hstring{},
       status.has_done_24h ? Say("program_status_recent_steps", CountIn(status.done_24h), CountIn(24)) : hstring{}});
  return words.empty() ? Loc("program_status_no_end") : words;
}

hstring ActivityWord(const std::string& activity) {
  if (activity == urnet::SidecarWorkActivityWorking) return Loc("program_status_working");
  if (activity == urnet::SidecarWorkActivityWaiting) return Loc("program_status_waiting");
  if (activity == urnet::SidecarWorkActivityIdle) return Loc("program_status_idle");
  if (activity == urnet::SidecarWorkActivityOffline) return Loc("program_status_offline");
  return {};
}

hstring ActivityWords(const urnet::SidecarWorkStatus& status) {
  const hstring word = ActivityWord(status.activity);
  if (word.empty()) return {};
  hstring since;
  if (const hstring last = AgoText(status.last_active_at_millis); !last.empty()) {
    if (status.activity == urnet::SidecarWorkActivityIdle) since = Say("program_status_active_time", InSentence(last));
    if (status.activity == urnet::SidecarWorkActivityOffline) since = Say("bot_work_seen_ago", InSentence(last));
  }
  return FactsLine({word, NameText(status.activity_text), since, CountOf("program_status_extra_runs", status.extra_runs)});
}

hstring WorkLine(const urnet::SidecarWorkStatus& status, const hstring& progress, const hstring& activity) {
  return HasNoPlan(status) ? FactsLine({activity, progress}) : FactsLine({progress, activity});
}

kit::End ActivityEnd(const std::string& activity) {
  const hstring word = ActivityWord(activity);
  if (word.empty()) return kit::End::Go();
  const kit::Dot dot = activity == urnet::SidecarWorkActivityWorking   ? kit::Dot::Working
                       : activity == urnet::SidecarWorkActivityWaiting ? kit::Dot::Waiting
                       : activity == urnet::SidecarWorkActivityOffline ? kit::Dot::Offline
                                                                       : kit::Dot::Idle;
  return kit::End::Status(dot, word);
}

std::optional<kit::Progress> ProgressOf(const urnet::SidecarWorkStatus& status) {
  if (status.bar == urnet::SidecarWorkBarFilled) {
    return kit::MakeProgress(kit::ProgressForm::Filled, {{status.fraction, status.failed_fraction}});
  }
  if (status.bar == urnet::SidecarWorkBarSegments) {
    std::vector<kit::Part> parts;
    for (const auto& segment : ValuesOf(status.segments)) {
      parts.push_back({segment.fraction, segment.state == urnet::SidecarWorkStepFailed ? segment.fraction : 0});
    }
    return kit::MakeProgress(kit::ProgressForm::Segments, std::move(parts));
  }
  if (status.bar == urnet::SidecarWorkBarStriped) return kit::MakeProgress(kit::ProgressForm::Indefinite, {});
  return std::nullopt;
}

std::optional<kit::Under> WorkUnder(const urnet::SidecarWorkStatus& status, const hstring& name,
                                    std::function<void()> openPlan, std::function<void()> openRun, bool whole) {
  if (status.state != urnet::SidecarWorkRun) return std::nullopt;
  // how it ended says no more of what works on it
  const hstring activity = status.outcome.empty() ? ActivityWords(status) : hstring{};
  const bool works = status.activity == urnet::SidecarWorkActivityWorking;
  const hstring progress = ProgressWords(status, whole);
  kit::Under under{.progress = ProgressOf(status), .press = std::move(openPlan)};
  // only the bar has the busy dot
  const bool dotted = under.progress && works;
  under.words = dotted ? progress : WorkLine(status, progress, activity);
  if (dotted) under.activity = activity;
  std::vector<hstring> spoken{WorkLine(status, progress, activity)};
  if (whole) {
    // what it did stands beside a plan too
    if (!HasNoPlan(status)) under.notes.push_back(CountsWords(status.counts, true));
    for (const auto& wait : ValuesOf(status.waits)) {
      under.notes.push_back(WaitedSinceWords(wait.cause, wait.started_at_millis));
    }
    under.notes.push_back(CountOf("programs_devices_offline", status.devices_offline));
    spoken.insert(spoken.end(), under.notes.begin(), under.notes.end());
  }
  spoken.push_back(name);
  spoken.push_back(Loc("bot_work_open_plan"));
  under.spoken = FactsLine(spoken);
  if (0 < status.needs_you) {
    under.chip = Say("program_status_needs_you", CountIn(status.needs_you));
    under.chipSpoken = FactsLine({under.chip, name});
    under.chipPress = std::move(openRun);
  }
  return under;
}

}  // namespace urnw::sidecar::bot
