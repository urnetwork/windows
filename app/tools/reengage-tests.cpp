// Executable spec for what the Windows app shows for the in-app re-engagement
// (App/ReengagePresentation.h, owner's go 2026-11-30): the words for the sdk's
// ids, the platform facts the sdk is given, and the timer that keeps a plan's
// reminders pending while the tray runs. The rules themselves (when a reminder
// is due and what it names, when the welcome back shows) are the sdk's, tested
// there. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App reengage-tests.cpp -o /tmp/reengage-tests && /tmp/reengage-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "ReengagePresentation.h"

using namespace urnw::reengage;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

bool Is(const char* key, const std::string& want) { return key != nullptr && want == key; }

// A plan's notification, as the sdk would send it (synthetic moments).
Reminder ReminderFor(std::int64_t day, std::int64_t fireAtMillis) {
  return Reminder{.key = std::string(kKindReminder) + "." + std::to_string(day),
                  .kind = kKindReminder,
                  .day = day,
                  .fireAtMillis = fireAtMillis};
}

const std::vector<std::string> kReminderKeys = {"reengage.reminder.14", "reengage.reminder.30"};

void TestTheReminderLines() {
  const ReminderWords fixes = ReminderWordsFor(kHighlightConnectionFixes);
  Check(Is(fixes.key, "reengage_reminder_connection_fixes") && fixes.namesPlatform,
        "reminder: the connection fixes line names the platform");
  Check(std::wstring(kPlatformName) == L"Windows", "reminder: the platform is Windows");
  const ReminderWords region = ReminderWordsFor(kHighlightConnectionRegion);
  Check(Is(region.key, "reengage_reminder_connection_region") && !region.namesPlatform,
        "reminder: the connection region line");
  const ReminderWords postQuantum = ReminderWordsFor(kHighlightPostQuantum);
  Check(Is(postQuantum.key, "reengage_reminder_post_quantum") && !postQuantum.namesPlatform,
        "reminder: the post-quantum line");
  for (const char* highlight : {"", "a_change_from_a_later_server"}) {
    const ReminderWords neutral = ReminderWordsFor(highlight);
    Check(Is(neutral.key, "reengage_reminder_neutral") && !neutral.namesPlatform,
          std::string("reminder: no change, or one without words, is the neutral line: '") +
              highlight + "'");
  }
}

void TestTheWelcomeBackWords() {
  Check(Is(HighlightParagraphFor(kHighlightConnectionFixes), "email_re_highlight_connection_fixes") &&
            Is(HighlightParagraphFor(kHighlightConnectionRegion),
               "email_re_highlight_connection_region") &&
            Is(HighlightParagraphFor(kHighlightPostQuantum), "email_re_highlight_post_quantum"),
        "welcome back: a paragraph per item");
  Check(HighlightParagraphFor("a_change_from_a_later_server") == nullptr &&
            HighlightParagraphFor("") == nullptr,
        "welcome back: an item without words has no paragraph");
  const std::vector<const char*> paragraphs = HighlightParagraphs(
      {kHighlightPostQuantum, "a_change_from_a_later_server", kHighlightConnectionFixes});
  Check(paragraphs.size() == 2 && Is(paragraphs[0], "email_re_highlight_post_quantum") &&
            Is(paragraphs[1], "email_re_highlight_connection_fixes"),
        "welcome back: the sdk's order, the item without words left out");
  Check(HighlightParagraphs({}).empty() && HighlightParagraphs({"a_change_from_a_later_server"}).empty(),
        "welcome back: no paragraphs, so the sheet says the connection is ready");

  Check(Is(ReasonButtonFor(kReasonStopped), "email_re_reason_stopped") &&
            Is(ReasonButtonFor(kReasonSlow), "email_re_reason_slow") &&
            Is(ReasonButtonFor(kReasonNotNeeded), "email_re_reason_not_needed") &&
            Is(ReasonButtonFor(kReasonSwitched), "email_re_reason_switched") &&
            Is(ReasonButtonFor(kReasonOther), "email_re_reason_other"),
        "welcome back: a button per answer");
  Check(ReasonButtonFor("an_answer_from_a_later_sdk") == nullptr && ReasonButtonFor("") == nullptr,
        "welcome back: an answer without words has no button");
  Check(ReasonOpensFeedback(kReasonOther) && !ReasonOpensFeedback(kReasonStopped) &&
            !ReasonOpensFeedback(kReasonSlow) && !ReasonOpensFeedback(kReasonNotNeeded) &&
            !ReasonOpensFeedback(kReasonSwitched),
        "welcome back: something else, and only it, also opens the feedback page");
}

void TestThePlatformFacts() {
  Check(NotificationsPermitted(std::nullopt, std::nullopt),
        "permission: no answer from Windows, so the app may notify");
  Check(NotificationsPermitted(1, 1) && NotificationsPermitted(1, std::nullopt) &&
            NotificationsPermitted(std::nullopt, 1),
        "permission: notifications on, and the app's on");
  Check(!NotificationsPermitted(0, std::nullopt) && !NotificationsPermitted(0, 1),
        "permission: notifications off for every app");
  Check(!NotificationsPermitted(std::nullopt, 0) && !NotificationsPermitted(1, 0),
        "permission: this app's notifications off");

  // Bias is UTC minus local time in minutes, and the standard or daylight bias
  // in force adds to it.
  Check(UtcOffsetSeconds(480, 0) == -8 * 3600, "offset: eight hours behind UTC, standard time");
  Check(UtcOffsetSeconds(480, -60) == -7 * 3600, "offset: the same zone in daylight time");
  Check(UtcOffsetSeconds(-330, 0) == 5 * 3600 + 30 * 60, "offset: five and a half hours ahead");
  Check(UtcOffsetSeconds(0, 0) == 0, "offset: UTC");
}

void TestTheScheduleKeepsAPlan() {
  const ReminderTimerSettings settings = DefaultReminderTimerSettings();
  Check(0 < settings.maxWaitMillis && 0 < settings.autostartDelayMillis,
        "timer: the defaults wait, and wake");

  ReminderSchedule schedule;
  Check(schedule.Empty() && schedule.WaitMillis(0, settings) == -1, "timer: nothing pending, no wait");

  // the plan of a connection: both reminders ahead
  const std::int64_t day = 24LL * 60 * 60 * 1000;
  schedule.Apply(kReminderKeys, {ReminderFor(14, 14 * day), ReminderFor(30, 30 * day)});
  Check(schedule.Pending().size() == 2, "plan: both reminders pending");
  Check(schedule.WaitMillis(0, settings) == settings.maxWaitMillis,
        "timer: a far moment wakes at the longest wait and looks again");
  Check(schedule.WaitMillis(14 * day - 1000, settings) == 1000, "timer: a near moment is waited for");
  Check(schedule.WaitMillis(14 * day + 5, settings) == 0, "timer: a moment that has come, no wait");
  ReminderTimerSettings uncapped = settings;
  uncapped.maxWaitMillis = 0;
  Check(schedule.WaitMillis(0, uncapped) == 14 * day, "timer: no longest wait, the moment in one wait");

  Check(schedule.TakeDue(14 * day - 1).empty() && schedule.Pending().size() == 2,
        "timer: nothing before its moment");
  const std::vector<std::int64_t> first = schedule.TakeDue(14 * day);
  Check(first == std::vector<std::int64_t>{14} && schedule.Pending().size() == 1,
        "timer: day 14 at its moment, taken out of the plan");
  Check(schedule.TakeDue(14 * day).empty(), "timer: a reminder comes due once");
  Check(schedule.WaitMillis(29 * day, settings) == settings.maxWaitMillis,
        "timer: then the day 30 reminder is waited for");

  // A connection replaces the plan: every key cancelled, the new moments kept.
  schedule.Apply(kReminderKeys, {ReminderFor(14, 45 * day), ReminderFor(30, 61 * day)});
  Check(schedule.Pending().size() == 2 && schedule.TakeDue(44 * day).empty(),
        "plan: a new plan moves both moments");

  // The switch off, the holdout arm or no permission: the plan cancels its keys
  // and keeps nothing.
  schedule.Apply(kReminderKeys, {});
  Check(schedule.Empty() && schedule.WaitMillis(0, settings) == -1,
        "plan: a plan with no notifications cancels every reminder");

  // a key the plan does not cancel stays; a repeated key replaces
  schedule.Apply({}, {ReminderFor(14, 3 * day)});
  schedule.Apply({}, {ReminderFor(14, 4 * day)});
  Check(schedule.Pending().size() == 1 && schedule.Pending()[0].fireAtMillis == 4 * day,
        "plan: one reminder per key, the later replacing the earlier");
  schedule.Clear();
  Check(schedule.Empty(), "plan: cleared at sign-out");

  // another family's notification is not this app's to show
  Reminder other = ReminderFor(14, day);
  other.kind = "another.feature";
  other.key = "another.feature.1";
  schedule.Apply({}, {other});
  Check(schedule.Empty(), "plan: another kind of notification is left out");
}

// The trial reminder is the timer's other family (SubscriptionState.h): kept
// under its own key, never cancelled by a connection reminders' plan nor taken
// as one of their days, and handed back on its own at its moment.
void TestTheTrialReminderSharesTheSchedule() {
  const std::int64_t day = 24LL * 60 * 60 * 1000;
  const ReminderTimerSettings settings = DefaultReminderTimerSettings();
  const std::vector<std::string> trialKeys = {"trial.reminder"};
  const Reminder trial{.key = "trial.reminder", .kind = kKindTrialReminder, .fireAtMillis = 12 * day};
  ReminderSchedule schedule;
  schedule.Apply(trialKeys, {trial});
  schedule.Apply(kReminderKeys, {ReminderFor(14, 14 * day), ReminderFor(30, 30 * day)});
  Check(schedule.Pending().size() == 3, "trial: kept beside the connection reminders");
  schedule.Apply(kReminderKeys, {ReminderFor(14, 17 * day), ReminderFor(30, 33 * day)});
  Check(schedule.Pending().size() == 3, "trial: a connection reminders' plan leaves it pending");
  Check(schedule.WaitMillis(12 * day - 1000, settings) == 1000, "trial: its moment is waited for too");
  Check(schedule.TakeDue(12 * day).empty() && schedule.Pending().size() == 3,
        "trial: never taken as a connection reminder's day");
  Check(!schedule.TakeDueOf(kKindTrialReminder, 12 * day - 1), "trial: nothing before its moment");
  Check(schedule.TakeDueOf(kKindTrialReminder, 12 * day) && schedule.Pending().size() == 2,
        "trial: handed back at its moment");
  Check(!schedule.TakeDueOf(kKindTrialReminder, 12 * day), "trial: due once");
  schedule.Apply(trialKeys, {Reminder{.key = "trial.reminder", .kind = kKindTrialReminder, .fireAtMillis = 13 * day}});
  schedule.Apply(trialKeys, {});
  Check(schedule.Pending().size() == 2, "trial: its own cancel leaves the connection reminders");
  schedule.Clear();
  Check(schedule.Empty(), "trial: a sign-out clears both families");
}

void TestTheLatestDueDayComesFirst() {
  const std::int64_t day = 24LL * 60 * 60 * 1000;
  ReminderSchedule schedule;
  // a machine asleep through both moments
  schedule.Apply(kReminderKeys, {ReminderFor(14, 14 * day), ReminderFor(30, 30 * day)});
  const std::vector<std::int64_t> due = schedule.TakeDue(31 * day);
  Check(due == std::vector<std::int64_t>({30, 14}) && schedule.Empty(),
        "timer: both due, day 30 asked for first (the sdk hands out one, the later)");
}

void TestTheKeysNameTheDays() {
  Check(ReminderDayOf("reengage.reminder.14") == 14 && ReminderDayOf("reengage.reminder.30") == 30,
        "keys: the day a reminder key marks");
  for (const char* key : {"", "reengage.reminder", "reengage.reminder.", "reengage.reminder14",
                          "reengage.reminder.x", "reengage.reminder.-1", "reengage.reminder.0",
                          "reengage.reminder.14.1", "another.feature.14",
                          "reengage.reminder.99999999999999999999"}) {
    Check(!ReminderDayOf(key).has_value(), std::string("keys: not a reminder day: '") + key + "'");
  }
  Check(ReminderDaysLatestFirst(kReminderKeys) == std::vector<std::int64_t>({30, 14}),
        "autostart: day 30, then day 14");
  Check(ReminderDaysLatestFirst({"another.feature.7", "reengage.reminder.14", "reengage.reminder.14",
                                 "reengage.reminder.30"}) == std::vector<std::int64_t>({30, 14}),
        "autostart: another family's key and a repeated key left out");
  Check(ReminderDaysLatestFirst({}).empty(), "autostart: no keys, nothing to ask for");
}

}  // namespace

int main() {
  TestTheReminderLines();
  TestTheWelcomeBackWords();
  TestThePlatformFacts();
  TestTheScheduleKeepsAPlan();
  TestTheTrialReminderSharesTheSchedule();
  TestTheLatestDueDayComesFirst();
  TestTheKeysNameTheDays();
  std::cout << (gCases - gFailures) << "/" << gCases << " re-engagement checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
