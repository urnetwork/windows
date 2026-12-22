// What the Windows app shows for the in-app re-engagement (owner's go,
// 2026-11-30): the words for the sdk's ids, and the timer that stands in for a
// platform scheduler of local notifications. Every rule is the sdk's
// (reengage_in_app.go, ReengageInApp): when a reminder is due and what it
// names, and when the welcome-back sheet shows. Nothing here decides any of
// that. (The sdk's auto-connect offer is not made on Windows: ReengageInApp.h.)
//
// The reminder on Windows. The sdk hands the app a plan (LocalNotificationPlan):
// cancel every key it lists, then keep each of its notifications pending under
// its key until its moment. This unpackaged app has no scheduled toasts (its
// app user model id is set on the process, not registered with a shortcut or a
// COM activator, which a scheduled toast needs), so the app keeps the plan
// itself (ReminderSchedule) while the tray runs, and when a moment comes it asks
// the sdk for the reminder to post then (TakeDueReminder, which checks every
// rule again and names the change known by then), latest day first, because
// the sdk hands out one of them. The tray shows it as a toast. A reminder that
// comes due while the app is not running is looked for at the next autostart at
// sign-in (ReminderDaysLatestFirst).
//
// Pure, header-only and free of Windows and sdk headers: tools/reengage-tests.cpp
// runs it on any host. The sdk's ids are spelled here; ReengageInApp.cpp holds
// them to the sdk's at compile time, and tests/reengage_in_app_test.go to the
// sdk header when one is around.
//
// The same timer keeps the trial reminder (SubscriptionState.h), the sdk's
// other family of local notifications, under its own key: a connection
// reminders' plan never cancels it, it is never taken as one of their days,
// and when its moment comes it is handed back to the trial's code
// (TakeDueOf), which posts it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::reengage {

// ---- the sdk's ids ----------------------------------------------------------

// The "what changed" items (ReengageHighlight*).
inline constexpr const char* kHighlightConnectionFixes = "connection_fixes";
inline constexpr const char* kHighlightConnectionRegion = "connection_region";
inline constexpr const char* kHighlightPostQuantum = "post_quantum";

// The "why did you stop" answers (ReengageReason*). Their order is the sdk's
// (ReengageReasons), never this list's.
inline constexpr const char* kReasonStopped = "stopped";
inline constexpr const char* kReasonSlow = "slow";
inline constexpr const char* kReasonNotNeeded = "not_needed";
inline constexpr const char* kReasonSwitched = "switched";
inline constexpr const char* kReasonOther = "other";

// A reminder notification's kind (LocalNotificationKindReengageReminder).
inline constexpr const char* kKindReminder = "reengage.reminder";
// The trial reminder's kind (LocalNotificationKindTrialReminder, sdk
// subscription_state.go): the other family the timer keeps.
inline constexpr const char* kKindTrialReminder = "trial.reminder";

// The kinds of local notification the app's one timer keeps: the connection
// reminders and the trial reminder.
inline bool KeepsKind(std::string_view kind) { return kind == kKindReminder || kind == kKindTrialReminder; }

// The platform's product name, which the connection fixes line names.
inline constexpr const wchar_t* kPlatformName = L"Windows";

// ---- the words --------------------------------------------------------------

// A reminder's line: the store key, and whether it takes the platform's name.
struct ReminderWords {
  const char* key = nullptr;
  bool namesPlatform = false;
};

// The line for the change a reminder names; the neutral line for none, or for
// an id this app has no words for.
constexpr ReminderWords ReminderWordsFor(std::string_view highlight) {
  if (highlight == kHighlightConnectionFixes) {
    return ReminderWords{.key = "reengage_reminder_connection_fixes", .namesPlatform = true};
  }
  if (highlight == kHighlightConnectionRegion) {
    return ReminderWords{.key = "reengage_reminder_connection_region"};
  }
  if (highlight == kHighlightPostQuantum) {
    return ReminderWords{.key = "reengage_reminder_post_quantum"};
  }
  return ReminderWords{.key = "reengage_reminder_neutral"};
}

// The welcome-back sheet's paragraph for a "what changed" item; nullptr for an
// id this app has no words for, which the sheet leaves out.
constexpr const char* HighlightParagraphFor(std::string_view highlight) {
  if (highlight == kHighlightConnectionFixes) return "email_re_highlight_connection_fixes";
  if (highlight == kHighlightConnectionRegion) return "email_re_highlight_connection_region";
  if (highlight == kHighlightPostQuantum) return "email_re_highlight_post_quantum";
  return nullptr;
}

// An answer's button; nullptr for an answer this app has no words for, which
// the sheet leaves out.
constexpr const char* ReasonButtonFor(std::string_view reason) {
  if (reason == kReasonStopped) return "email_re_reason_stopped";
  if (reason == kReasonSlow) return "email_re_reason_slow";
  if (reason == kReasonNotNeeded) return "email_re_reason_not_needed";
  if (reason == kReasonSwitched) return "email_re_reason_switched";
  if (reason == kReasonOther) return "email_re_reason_other";
  return nullptr;
}

// The paragraphs the welcome-back sheet shows for its items, in the sdk's
// order, the ones without words left out. None: the sheet says the connection
// is ready instead.
inline std::vector<const char*> HighlightParagraphs(const std::vector<std::string>& highlights) {
  std::vector<const char*> paragraphs;
  for (const std::string& highlight : highlights) {
    if (const char* paragraph = HighlightParagraphFor(highlight)) paragraphs.push_back(paragraph);
  }
  return paragraphs;
}

// The answer that also opens the app's feedback page, as the sdk asks
// (SubmitStopReason).
constexpr bool ReasonOpensFeedback(std::string_view reason) { return reason == kReasonOther; }

// ---- the platform's facts ---------------------------------------------------

// Whether Windows lets the app's notifications show, from the two switches it
// keeps for them: notifications at all (PushNotifications ToastEnabled) and
// this app's own (Notifications\Settings\<app user model id> Enabled). A switch
// with no value is no answer, and with no answer the app may notify: it never
// asks for this permission.
constexpr bool NotificationsPermitted(std::optional<std::uint32_t> notificationsEnabled,
                                      std::optional<std::uint32_t> appEnabled) {
  return notificationsEnabled.value_or(1) != 0 && appEnabled.value_or(1) != 0;
}

// The device's offset from UTC in seconds, from the system time zone's biases
// in minutes (TIME_ZONE_INFORMATION: UTC = local time + Bias + the standard or
// daylight bias in force).
constexpr std::int64_t UtcOffsetSeconds(std::int64_t biasMinutes, std::int64_t inForceBiasMinutes) {
  return -(biasMinutes + inForceBiasMinutes) * 60;
}

// ---- the reminder timer -----------------------------------------------------

// The timer's tunables.
struct ReminderTimerSettings {
  // The longest single wait, in milliseconds: the timer wakes at least this
  // often and compares the wall clock with the next reminder's moment, so a
  // sleep, a hibernation or a clock change delays a reminder by at most this.
  // Non-positive waits for the moment in one wait.
  std::int64_t maxWaitMillis = 0;
  // How long an autostart at sign-in waits, in milliseconds, before it looks
  // for a reminder that came due while the app was not running: long enough
  // for the service's first status to reach the app, so a tunnel the service
  // still holds (which the launch reattaches to; it never starts one) is
  // recorded as a connection first, which makes that reminder moot.
  // Non-positive looks at once.
  std::int64_t autostartDelayMillis = 0;
};

inline ReminderTimerSettings DefaultReminderTimerSettings() {
  return ReminderTimerSettings{
      .maxWaitMillis = 15 * 60 * 1000,
      .autostartDelayMillis = 60 * 1000,
  };
}

// One notification of a plan (the sdk's LocalNotification).
struct Reminder {
  std::string key;
  std::string kind;
  std::int64_t day = 0;
  std::int64_t fireAtMillis = 0;

  bool operator==(const Reminder&) const = default;
};

// The reminders kept pending while the app runs: the platform scheduler a
// desktop timer stands in for. Not safe for concurrent use: the UI thread owns
// it (ReengageReminders).
class ReminderSchedule {
 public:
  // A plan: every key in `cancelKeys` is cancelled, then each reminder is kept
  // under its key, a later one with the same key replacing an earlier one. A
  // notification of a kind the timer does not keep (KeepsKind) is not this
  // app's to show: it is left out. A family's plan names only its own keys, so
  // it never cancels the other family's reminder.
  void Apply(const std::vector<std::string>& cancelKeys, const std::vector<Reminder>& reminders) {
    std::erase_if(pending_, [&](const Reminder& pending) {
      return std::find(cancelKeys.begin(), cancelKeys.end(), pending.key) != cancelKeys.end();
    });
    for (const Reminder& reminder : reminders) {
      if (!KeepsKind(reminder.kind) || reminder.key.empty()) continue;
      std::erase_if(pending_, [&](const Reminder& pending) { return pending.key == reminder.key; });
      pending_.push_back(reminder);
    }
  }

  void Clear() { pending_.clear(); }

  bool Empty() const { return pending_.empty(); }

  const std::vector<Reminder>& Pending() const { return pending_; }

  // The days of the connection reminders whose moment has come at
  // `nowMillis`, latest day first, taken out of the pending set: the app asks
  // the sdk for each in turn until it hands one out. The trial reminder stays
  // (TakeDueOf).
  std::vector<std::int64_t> TakeDue(std::int64_t nowMillis) {
    std::vector<std::int64_t> days;
    std::erase_if(pending_, [&](const Reminder& pending) {
      if (pending.kind != kKindReminder || nowMillis < pending.fireAtMillis) return false;
      days.push_back(pending.day);
      return true;
    });
    std::sort(days.begin(), days.end(), std::greater<>());
    days.erase(std::unique(days.begin(), days.end()), days.end());
    return days;
  }

  // Whether a reminder of `kind` (the trial reminder's) came due at
  // `nowMillis`, taken out of the pending set: its family's code posts it.
  bool TakeDueOf(std::string_view kind, std::int64_t nowMillis) {
    const std::size_t before = pending_.size();
    std::erase_if(pending_, [&](const Reminder& pending) {
      return pending.kind == kind && pending.fireAtMillis <= nowMillis;
    });
    return pending_.size() != before;
  }

  // How long to wait before looking again, in milliseconds, at most the
  // settings' longest wait; 0 when a moment has come, -1 with nothing pending.
  std::int64_t WaitMillis(std::int64_t nowMillis, const ReminderTimerSettings& settings) const {
    if (pending_.empty()) return -1;
    std::int64_t next = pending_.front().fireAtMillis;
    for (const Reminder& pending : pending_) next = (std::min)(next, pending.fireAtMillis);
    std::int64_t wait = (std::max)(static_cast<std::int64_t>(0), next - nowMillis);
    if (0 < settings.maxWaitMillis) wait = (std::min)(wait, settings.maxWaitMillis);
    return wait;
  }

 private:
  std::vector<Reminder> pending_;
};

// The day a reminder's notification key marks: the sdk keys each reminder by
// its kind and its whole days ("reengage.reminder.14", ReengageReminderKeys).
// nullopt for any other key.
inline std::optional<std::int64_t> ReminderDayOf(std::string_view reminder) {
  const std::string_view kind = kKindReminder;
  if (reminder.size() <= kind.size() + 1 || reminder.substr(0, kind.size()) != kind ||
      reminder[kind.size()] != '.') {
    return std::nullopt;
  }
  std::int64_t day = 0;
  for (const char c : reminder.substr(kind.size() + 1)) {
    if (c < '0' || '9' < c || 100000 <= day) return std::nullopt;
    day = day * 10 + (c - '0');
  }
  if (day <= 0) return std::nullopt;
  return day;
}

// The reminder days the sdk's keys name, latest first: the order an autostart
// asks for a reminder that came due while the app was not running, since the
// sdk hands out the latest one due and never two.
inline std::vector<std::int64_t> ReminderDaysLatestFirst(const std::vector<std::string>& keys) {
  std::vector<std::int64_t> days;
  for (const std::string& key : keys) {
    if (const std::optional<std::int64_t> day = ReminderDayOf(key)) days.push_back(*day);
  }
  std::sort(days.begin(), days.end(), std::greater<>());
  days.erase(std::unique(days.begin(), days.end()), days.end());
  return days;
}

}  // namespace urnw::reengage
