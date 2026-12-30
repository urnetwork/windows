// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/BotWords.h"

#include <algorithm>
#include <chrono>
#include <string_view>

#include "Localization.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "StatsFormat.h"
#include "Strings.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kMinute = 60;
constexpr int64_t kHour = 60 * kMinute;
constexpr int64_t kDay = 24 * kHour;
// as much of a run's id as tells two apart
constexpr size_t kRunIdLength = 8;

// ICU writes a number with its unit in every language ("4 min", "4 dk."). Windows has
// it as icu.dll from version 1903 on, with its functions under their plain names; it is
// looked up by name, since the app also starts on a Windows without it.
class UnitWriter {
 public:
  UnitWriter() {
    library_ = ::LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library_) return;
    open_ = Find<Open>("unumf_openForSkeletonAndLocale");
    openResult_ = Find<OpenResult>("unumf_openResult");
    formatInt_ = Find<FormatInt>("unumf_formatInt");
    toString_ = Find<ToString>("unumf_resultToString");
    closeResult_ = Find<Close>("unumf_closeResult");
    close_ = Find<Close>("unumf_close");
  }

  // "" where ICU can't say it. `unit` is one of ICU's, as in "minute".
  std::wstring Write(int64_t count, std::wstring_view unit) const {
    if (!open_ || !openResult_ || !formatInt_ || !toString_ || !closeResult_ || !close_) return {};
    // with the digits every other number of the app has
    const std::wstring skeleton = L"measure-unit/duration-" + std::wstring(unit) + L" unit-width-short latin";
    int error = 0;
    void* formatter =
        open_(skeleton.c_str(), static_cast<int32_t>(skeleton.size()), PrimaryLanguage().c_str(), &error);
    void* result = openResult_(&error);
    std::wstring text(64, L'\0');
    int32_t length = 0;
    if (error <= 0) formatInt_(formatter, count, result, &error);
    if (error <= 0) length = toString_(result, text.data(), static_cast<int32_t>(text.size()), &error);
    if (result) closeResult_(result);
    if (formatter) close_(formatter);
    if (0 < error || length <= 0 || static_cast<int32_t>(text.size()) < length) return {};
    text.resize(static_cast<size_t>(length));
    return text;
  }

 private:
  // ICU's own types: its UChar is wchar_t on Windows, and an error a positive UErrorCode
  using Open = void* (*)(const wchar_t* skeleton, int32_t length, const char* locale, int* error);
  using OpenResult = void* (*)(int* error);
  using FormatInt = void (*)(const void* formatter, int64_t value, void* result, int* error);
  using ToString = int32_t (*)(const void* result, wchar_t* buffer, int32_t capacity, int* error);
  using Close = void (*)(void* handle);

  template <class Function>
  Function Find(const char* name) const {
    return reinterpret_cast<Function>(reinterpret_cast<void*>(::GetProcAddress(library_, name)));
  }

  // the system's own, so it stays loaded
  HMODULE library_ = nullptr;
  Open open_ = nullptr;
  OpenResult openResult_ = nullptr;
  FormatInt formatInt_ = nullptr;
  ToString toString_ = nullptr;
  Close closeResult_ = nullptr;
  Close close_ = nullptr;
};

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// The person's own time format, without its seconds.
std::wstring TimeOfDay(int64_t atMillis) {
  const std::chrono::sys_time<std::chrono::milliseconds> at{std::chrono::milliseconds{atMillis}};
  const FILETIME file = winrt::clock::to_FILETIME(winrt::clock::from_sys(at));
  SYSTEMTIME utc{};
  SYSTEMTIME local{};
  wchar_t text[64] = {};
  if (!::FileTimeToSystemTime(&file, &utc) || !::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local) ||
      !::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, text, 64)) {
    return {};
  }
  return std::wstring{kit::OwnDigits(winrt::to_string(text))};
}

hstring Joined(const std::vector<hstring>& parts, std::wstring_view between) {
  std::wstring all;
  for (const hstring& part : parts) {
    if (part.empty()) continue;
    if (!all.empty()) all += between;
    all += part;
  }
  return hstring{all};
}

}  // namespace

std::wstring CountIn(int64_t count) { return std::wstring{kit::CountText(count)}; }

hstring SessionsText(const std::string& status, int64_t count) {
  if (0 < count) return SayCount("bot_harnesses_sessions", count, CountIn(count));
  const bool answers = status == urnet::SidecarHarnessReady || status == urnet::SidecarHarnessWorking;
  return answers ? Loc("bot_harnesses_no_sessions") : hstring{};
}

hstring LeftToRight(const std::wstring& text) { return hstring{LeftToRightText(text)}; }

hstring PathText(const std::string& path) { return LeftToRight(std::wstring{NameText(path)}); }

hstring Signed(wchar_t sign, const hstring& written) { return hstring{SignedText(sign, written, kit::LanguageZero())}; }

hstring ShareText(int64_t percent) { return Say("bot_run_context_percent", CountIn(percent)); }

hstring PriceText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Price); }
std::wstring PriceIn(int64_t nanoUsd) { return InSentence(PriceText(nanoUsd)); }

hstring DurationText(int64_t seconds) {
  static const UnitWriter writer;
  struct Unit {
    int64_t seconds;
    const wchar_t* name;
    // the international sign, for a Windows without ICU
    const wchar_t* sign;
  };
  constexpr Unit kUnits[] = {
      {kDay, L"day", L"d"}, {kHour, L"hour", L"h"}, {kMinute, L"minute", L"min"}, {1, L"second", L"s"}};
  for (const Unit& unit : kUnits) {
    if (unit.seconds != 1 && (seconds == 0 || seconds % unit.seconds != 0)) continue;
    const std::wstring written = writer.Write(seconds / unit.seconds, unit.name);
    return hstring{written.empty() ? CountIn(seconds / unit.seconds) + L"\x00A0" + unit.sign : written};
  }
  return {};
}

hstring WaitText(int64_t millis) {
  const int64_t seconds = millis / 1000;
  return DurationText(seconds < kMinute ? seconds : seconds / kMinute * kMinute);
}

hstring WaitedWords(const std::string& cause, int64_t millis) {
  // a sentence for each: what is waited for can't be put into one in every language
  const char* key = cause == "person"     ? "bot_waited_person"
                    : cause == "approval" ? "bot_waited_approval"
                    : cause == "job"      ? "bot_waited_job"
                    : cause == "agent"    ? "bot_waited_agent"
                    : cause == "provider" ? "bot_waited_provider"
                    : cause == "store"    ? "bot_waited_store"
                    : cause == "session"  ? "bot_waited_session"
                    : cause == "device"   ? "bot_waited_device"
                    : cause == "key"      ? "bot_waited_key"
                    : cause == "host"     ? "bot_waited_host"
                                          : "bot_waited_other";
  return Say(key, InSentence(WaitText(millis)));
}

hstring WaitedSinceWords(const std::string& cause, int64_t startedAtMillis) {
  return startedAtMillis <= 0 ? hstring{} : WaitedWords(cause, std::max<int64_t>(NowMillis() - startedAtMillis, 0));
}

hstring MinutesText(int64_t minutes) { return DurationText(minutes * kMinute); }

hstring HourText(int64_t atMillis) { return atMillis <= 0 ? hstring{} : hstring{TimeOfDay(atMillis)}; }

hstring ClockText(int64_t atMillis) {
  if (atMillis <= 0) return {};
  const std::wstring time = TimeOfDay(atMillis);
  if (FormatLocalDate(atMillis) == FormatLocalDate(NowMillis())) return hstring{time};
  return DayText(atMillis) + L" " + time;
}

int64_t DayStartMillis(int daysAgo) {
  SYSTEMTIME day{};
  GetLocalTime(&day);
  day.wHour = day.wMinute = day.wSecond = day.wMilliseconds = 0;
  // counted on the calendar: a day in which the clock changed isn't 24 hours
  FILETIME file{};
  SystemTimeToFileTime(&day, &file);
  ULARGE_INTEGER ticks{};
  ticks.LowPart = file.dwLowDateTime;
  ticks.HighPart = file.dwHighDateTime;
  constexpr uint64_t kTicksPerDay = 24ULL * 60 * 60 * 10'000'000;
  ticks.QuadPart -= static_cast<uint64_t>(daysAgo) * kTicksPerDay;
  file = {ticks.LowPart, ticks.HighPart};
  FileTimeToSystemTime(&file, &day);
  SYSTEMTIME utc{};
  TzSpecificLocalTimeToSystemTime(nullptr, &day, &utc);
  SystemTimeToFileTime(&utc, &file);
  const auto at = winrt::clock::to_sys(winrt::clock::from_FILETIME(file));
  return std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count();
}

hstring TookText(int64_t millis) {
  const int64_t tenths = millis / 100;
  std::wstring seconds = CountIn(tenths / 10);
  if (tenths % 10 != 0) {
    wchar_t point[8] = L".";
    ::GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, point, 8);
    seconds += point + CountIn(tenths % 10);
  }
  return Say("bot_run_duration", seconds);
}

hstring Paragraphs(const std::vector<hstring>& parts) { return Joined(parts, L"\n\n"); }

hstring RowLines(const std::vector<hstring>& parts) { return Joined(parts, L"\n"); }

// ---- the session ----

hstring SessionName(const std::string& label, const std::string& key) {
  return label.empty() ? Say("bot_sessions_run_id", InSentence(key.substr(0, kRunIdLength))) : NameText(label);
}

hstring DeviceName(const std::string& name) {
  return name.empty() ? Loc("bot_sessions_another_device") : NameText(name);
}

hstring DeniedWords(const std::string& deniedBy) {
  if (deniedBy.empty()) return {};
  if (deniedBy == urnet::SidecarHarnessDeniedByFeature) return Loc("bot_harnesses_denied_feature");
  if (deniedBy == urnet::SidecarHarnessDeniedByPolicy) return Loc("bot_harnesses_denied_policy");
  if (deniedBy == urnet::SidecarErrorUnsupported) return Loc("ur_older_than_app");
  // this computer has no unlock to ask the person for
  if (urnet::sidecarUnlockKindOf(deniedBy) == urnet::SidecarUnlockKindCannotAsk) return Loc("unlock_unsupported");
  return {};
}

hstring ModelName(const std::string& name, const std::string& model) { return NameText(name.empty() ? model : name); }

hstring SessionErrorWords(const std::string& errorId, const hstring& other) {
  if (errorId == urnet::SidecarSessionErrorNoHarness) return Loc("bot_sessions_no_harness");
  if (errorId == urnet::SidecarSessionErrorLive) return Loc("bot_sessions_switch_live");
  if (errorId == urnet::SidecarSessionErrorLiveUnknown) return Loc("bot_sessions_switch_live_unknown");
  if (errorId == urnet::SidecarSessionErrorNotHeld) return Loc("bot_sessions_switch_not_held");
  if (errorId == urnet::SidecarSessionErrorContext) return Loc("bot_sessions_switch_context");
  if (errorId == urnet::SidecarSessionErrorNotFound) return Loc("bot_sessions_switch_not_found");
  if (errorId == urnet::SidecarSessionErrorHeld) return Loc("bot_sessions_switch_held");
  return other;
}

hstring ModelSeenWords(const std::string& seen) {
  if (seen == urnet::SidecarBotModelSeenDevice) return Loc("bot_run_badge_local");
  if (seen == urnet::SidecarBotModelSeenTee) return Loc("bot_run_badge_tee");
  if (seen == urnet::SidecarBotModelSeenTrusted) return Loc("bot_run_badge_provider");
  if (seen == urnet::SidecarBotModelSeenProvider) return Loc("bot_run_badge_none");
  return {};
}

hstring NotTakenCause(const std::string& failedId) {
  // the agents' settings are in the person's own storage
  if (failedId == urnet::SidecarBotFailedNotReady || failedId == urnet::SidecarBotFailedNoVault) {
    return Loc("storage_being_set_up");
  }
  if (failedId == urnet::SidecarBotFailedNothingToCompact) return Loc("bot_run_compact_nothing");
  if (failedId == urnet::SidecarBotFailedPickModel) return Loc("bot_run_pick_model");
  return {};
}

hstring WithCause(const hstring& failed, const std::string& failedId) {
  const hstring cause = NotTakenCause(failedId);
  return cause.empty() ? failed : failed + L"\n" + cause;
}

hstring NoticeWords(const urnet::SidecarBotRunNotice& notice) {
  const std::string& id = notice.id;
  if (id == urnet::SidecarBotNoticeUnknownCommand) return Say("bot_run_unknown_command", InSentence(notice.text));
  if (id == urnet::SidecarBotNoticeUnknownModel) return Say("bot_run_unknown_model", InSentence(notice.text));
  if (id == urnet::SidecarBotNoticeNextModel) return Say("bot_run_next_model", InSentence(notice.text));
  if (id == urnet::SidecarBotNoticeNoSession) return Loc("bot_run_no_session");
  if (id == urnet::SidecarBotNoticeSendOffline) {
    return FactsLine({Loc("bot_run_send_failed"), Loc("bot_agent_status_offline")});
  }
  if (id == urnet::SidecarBotNoticeSendUnsure) return Loc("bot_agents_send_unsure");
  if (id == urnet::SidecarBotNoticeStopFailed) return Loc("something_went_wrong");
  // its text is the core's own, for a log
  return WithCause(Loc("bot_run_send_failed"), notice.failed_id);
}

bool IsFailedNotice(const std::string& id) {
  return id == urnet::SidecarBotNoticeSendFailed || id == urnet::SidecarBotNoticeSendOffline ||
         id == urnet::SidecarBotNoticeSendUnsure || id == urnet::SidecarBotNoticeStopFailed;
}

hstring HoldWords(const std::string& reason) {
  if (reason == urnet::SidecarBotHoldReview) return Loc("attached_title");
  if (reason == urnet::SidecarBotHoldTeam) return Loc("models_team_tee_floor");
  if (reason == urnet::SidecarBotHoldTeamTierOff) return Loc("model_tiers_model_off_team");
  if (reason == urnet::SidecarBotHoldTierOff) return Loc("model_tiers_model_off");
  if (reason == urnet::SidecarBotHoldRefused) return Loc("models_not_allowed");
  return {};
}

hstring CommandWords(const std::string& command) {
  if (command == urnet::SidecarBotCommandNew) return Loc("bot_run_new_session");
  if (command == urnet::SidecarBotCommandCompact) return Loc("bot_run_compact_title");
  if (command == urnet::SidecarBotCommandModel) return Loc("bot_run_models_title");
  if (command == urnet::SidecarBotCommandTemplates) return Loc("templates");
  return {};
}

// ---- the thread ----

hstring GoneWords(const std::string& gone) {
  if (gone == urnet::SidecarThreadGoneErased) return Loc("bot_run_gone_erased");
  if (gone == urnet::SidecarThreadGoneExpired) return Loc("bot_run_gone_expired");
  if (gone == urnet::SidecarThreadGoneAway) return Loc("bot_run_gone_away");
  return Loc("bot_run_gone_invalid");
}

hstring LineWords(const urnet::SidecarThreadLineView& line) {
  const std::string& what = line.what;
  if (what == urnet::SidecarThreadLinePickWarning) return winrt::to_hstring(line.text);
  if (what == urnet::SidecarThreadLinePlanCut) return Say("bot_deadline_cut", InSentence(line.text));
  if (what == urnet::SidecarThreadLineCompacting) return Loc("bot_run_compacting");
  if (what == urnet::SidecarThreadLineCompacted) {
    return Say("bot_run_compacted", CountIn(line.first), CountIn(line.second));
  }
  if (what == urnet::SidecarThreadLineCompactFailed) return Loc("bot_run_compact_failed");
  if (what == urnet::SidecarThreadLineAborted) return Loc("bot_run_stopped");
  if (what == urnet::SidecarThreadLineProblem) return Loc("bot_run_problem_reported");
  if (what == urnet::SidecarThreadLineWaited) return WaitedWords(line.wait_cause, line.first);
  if (what == urnet::SidecarThreadLineFailed) return Loc("bot_run_run_failed");
  if (what == urnet::SidecarThreadLineRetrying) {
    return Say("bot_run_retrying", CountIn(line.first), CountIn(line.second));
  }
  if (what == urnet::SidecarThreadLineSpawned) {
    // on another device, or on a cloud computer
    if (!line.detail.empty()) return Say("bot_run_spawned_on", InSentence(line.text), InSentence(line.detail));
    return Say("bot_run_spawned", InSentence(line.text));
  }
  if (what == urnet::SidecarThreadLineExited) return Say("bot_run_exited", InSentence(line.text));
  if (what == urnet::SidecarThreadLinePlanLimit) return Say("plan_limit_title", InSentence(line.text));
  if (what == urnet::SidecarThreadLineNotesNotStored) {
    return line.detail == urnet::SidecarThreadNotesNotRead ? Loc("bot_run_notes_not_read")
                                                           : Loc("bot_run_notes_unavailable");
  }
  if (what == urnet::SidecarThreadLineEnded) return Loc("bot_run_ended");
  return {};
}

kit::Tone LineTone(const std::string& what) {
  if (what == urnet::SidecarThreadLineFailed || what == urnet::SidecarThreadLineCompactFailed) return kit::Tone::Danger;
  if (what == urnet::SidecarThreadLinePickWarning || what == urnet::SidecarThreadLinePlanLimit) {
    return kit::Tone::Caution;
  }
  return kit::Tone::Neutral;
}

hstring ApprovalOutcomeWords(const urnet::SidecarThreadApprovalView& approval) {
  if (approval.changed) return Loc("bot_run_approval_changed");
  if (approval.automatic) return Loc("bot_run_approved_auto");
  if (approval.state == "approved") return Loc("bot_run_approved");
  if (approval.state == "denied") return Loc("bot_run_denied");
  if (approval.answer_unsent) return Loc("bot_run_approval_unsent");
  if (approval.state.empty()) return Loc("bot_run_approval_title");
  return Loc("bot_run_approval_closed");
}

hstring AnswerOnWords(const std::optional<urnet::StringList>& devices, bool more) {
  const std::vector<std::string>& names = ValuesOf(devices);
  if (names.empty()) return Loc("bot_run_request_elsewhere");
  const std::wstring first = InSentence(names[0]);
  if (names.size() == 1) return Say("bot_run_answer_on_one", first);
  const std::wstring second = InSentence(names[1]);
  if (more) return Say("bot_run_answer_on_more", first, second);
  if (names.size() == 2) return Say("bot_run_answer_on_two", first, second);
  return Say("bot_run_answer_on_three", first, second, InSentence(names[2]));
}

hstring RunFailedWords(const std::string& failedId) {
  if (failedId == urnet::SidecarThreadFailedPlanNotAllowed || failedId == urnet::SidecarThreadFailedModelRefused) {
    return Loc("bot_run_failed_model");
  }
  if (failedId == urnet::SidecarThreadFailedPlanLimit) return Loc("bot_run_failed_plan_limit");
  if (failedId == urnet::SidecarThreadFailedInsufficientQuota) return Loc("bot_run_failed_credit");
  if (failedId == urnet::SidecarThreadFailedCapacity) return Loc("bot_run_failed_busy");
  if (failedId == urnet::SidecarThreadFailedPaused) return Loc("bot_run_failed_paused");
  if (failedId == urnet::SidecarThreadFailedContextLength) return Loc("bot_run_failed_long");
  if (failedId == urnet::SidecarThreadFailedEngineFailed ||
      failedId == urnet::SidecarThreadFailedEgressUnavailable) {
    return Loc("bot_run_failed_engine");
  }
  if (failedId == urnet::SidecarThreadFailedDisclosureRequired) return Loc("bot_run_failed_disclosure");
  if (failedId == urnet::SidecarThreadFailedTeeUnverified) return Loc("bot_run_failed_unproved");
  if (failedId == urnet::SidecarThreadFailedServiceModel) return Loc("bot_run_failed_limited");
  return {};
}

hstring NeedsWords(const urnet::SidecarThreadToolView& tool, const std::string& device) {
  const std::string& needs = tool.needs;
  if (needs == urnet::SidecarThreadNeedsApproval) return Loc("bot_run_needs_approval");
  if (needs == urnet::SidecarThreadNeedsPrivateInput) {
    return device.empty() ? Loc("bot_run_needs_private_input")
                          : Say("bot_run_needs_private_input_on", InSentence(DeviceName(device)));
  }
  if (needs == urnet::SidecarThreadNeedsPrivateInputNotHere) return Loc("bot_run_needs_private_input_not_here");
  if (needs == urnet::SidecarThreadNeedsFile) return Say("bot_run_needs_file", InSentence(PathText(tool.needs_of)));
  if (needs == urnet::SidecarThreadNeedsDisclosure) return Loc("bot_run_needs_disclosure");
  if (needs == urnet::SidecarThreadNeedsConnection) return Loc("bot_run_needs_connection");
  if (needs == urnet::SidecarThreadNeedsConfirmation) return Loc("bot_run_needs_confirmation");
  return {};
}

hstring ParkedOutcomeWords(const std::string& outcome) {
  if (outcome.empty()) return {};
  if (outcome == "ran") return Loc("bot_run_approved");
  if (outcome == "changed") return Loc("bot_run_approval_changed");
  if (outcome == "refused" || outcome == "denied") return Loc("bot_run_denied");
  return Loc("bot_run_approval_closed");
}

hstring StepWords(const std::string& state) {
  if (state == urnet::SidecarWorkStepDoing) return Loc("bot_work_step_doing");
  if (state == urnet::SidecarWorkStepDone) return Loc("bot_work_step_done");
  if (state == urnet::SidecarWorkStepFailed) return Loc("bot_work_step_failed");
  if (state == urnet::SidecarWorkStepSkipped) return Loc("bot_work_step_skipped");
  if (state == urnet::SidecarWorkStepBlocked) return Loc("bot_work_step_blocked");
  return Loc("bot_work_step_todo");
}

hstring SeverityWords(const std::string& severity) {
  if (severity == urnet::SidecarReviewSeverityMinor) return Loc("delivery_review_minor");
  if (severity == urnet::SidecarReviewSeverityMajor) return Loc("delivery_review_major");
  if (severity == urnet::SidecarReviewSeverityBlocker) return Loc("delivery_review_blocker");
  return {};
}

hstring CheckWords(const std::string& check) {
  if (check == "passed") return Loc("amp_checked");
  if (check == "failed") return Loc("amp_failed");
  return Loc("amp_unchecked");
}

// ---- the deadline ----

hstring DeadlineTitle(const urnet::SidecarRunCard& card) {
  if (card.phase == urnet::SidecarRunStopped) return Loc("bot_run_stopped");
  if (0 < card.overdue_minutes) return Say("bot_deadline_overdue", InSentence(MinutesText(card.overdue_minutes)));
  if (0 < card.ready_millis) return Loc("bot_deadline_ready");
  if (card.skeleton_working) return Loc("bot_deadline_skeleton");
  if (0 < card.remaining_minutes) return Say("bot_deadline_estimate", InSentence(MinutesText(card.remaining_minutes)));
  return Loc("bot_deadline_first");
}

hstring DueWords(const urnet::SidecarRunCard& card) {
  if (card.due_millis <= 0) return Loc("bot_deadline_none");
  hstring from;
  if (card.due_from == urnet::SidecarRunDuePerson) from = Loc("bot_agents_you");
  if (card.due_from == urnet::SidecarRunDueProposal) from = Loc("plan_agent_proposal");
  if (card.due_from == urnet::SidecarRunDueDefault) from = Loc("bot_deadline_default");
  if (card.due_from == urnet::SidecarRunDueProgram) from = Loc("bot_agent_program");
  if (card.due_from == urnet::SidecarRunDueParent) from = Loc("bot_deadline_parent");
  if (card.due_from == urnet::SidecarRunDueSpec) from = Loc("bot_deadline_spec");
  return FactsLine({Say("bot_deadline_due", InSentence(ClockText(card.due_millis))), from});
}

hstring ResultWords(const std::string& kind) {
  if (kind == urnet::SidecarRunResultFirstPass) return Loc("bot_deadline_first");
  if (kind == urnet::SidecarRunResultNotKept) return Loc("bot_deadline_tried");
  return Loc("bot_deadline_later");
}

hstring NotTakenWords(const std::string& reason) {
  if (reason == "offline") return Loc("bot_thr_offline");
  if (reason == "changed") return Loc("bot_thr_changed");
  return Loc("bot_run_answer_failed");
}

hstring NothingDoneWords(const std::string& outcomeId) {
  if (outcomeId == urnet::SidecarLeftOpenOutcomeChanged) return Loc("bot_thr_changed");
  if (outcomeId == urnet::SidecarLeftOpenOutcomeOffline) return Loc("bot_thr_offline");
  if (outcomeId == urnet::SidecarLeftOpenOutcomeUnknown) return Loc("bot_thr_unsure");
  return Loc("bot_thr_refused");
}

}  // namespace urnw::sidecar::bot
