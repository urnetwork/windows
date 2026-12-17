// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ReengageReminders.h"

#include <algorithm>
#include <chrono>
#include <exception>

#include "Localization.h"
#include "Log.h"
#include "ReengageInApp.h"

namespace urnw {
namespace {

// The wall clock, as the sdk's moments are written: unix milliseconds.
std::int64_t NowUnixMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::wstring ReengageReminderText(std::string const& highlight) {
  const reengage::ReminderWords words = reengage::ReminderWordsFor(highlight);
  if (!words.namesPlatform) return Localized(words.key);
  try {
    // the product name stands as it is in every language
    const std::wstring platform = reengage::kPlatformName;
    return Format(words.key, platform);
  } catch (const std::exception& e) {
    LogWarn("reengage: the reminder line for '{}' did not format: {}", highlight, e.what());
    return Localized(reengage::ReminderWordsFor("").key);
  }
}

ReengageReminders::~ReengageReminders() { Stop(); }

void ReengageReminders::Start(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
                              SdkHost& sdk, Callbacks callbacks) {
  sdk_ = &sdk;
  callbacks_ = std::move(callbacks);
  if (!queue) return;
  timer_ = queue.CreateTimer();
  timer_.IsRepeating(false);
  timer_.Tick([this](auto const&, auto const&) { OnTick(); });
  autostartTimer_ = queue.CreateTimer();
  autostartTimer_.IsRepeating(false);
  autostartTimer_.Tick([this](auto const&, auto const&) { OnAutostart(); });
}

void ReengageReminders::Stop() {
  if (timer_) timer_.Stop();
  if (autostartTimer_) autostartTimer_.Stop();
}

void ReengageReminders::Reschedule() {
  const std::shared_ptr<ReengageInApp> reengage = sdk_ ? sdk_->Reengage() : nullptr;
  if (!reengage) return;
  Apply(reengage->GetReminderPlan(ReengageNotificationsPermitted(), ReengageUtcOffsetSeconds()));
}

void ReengageReminders::ApplyPlan(std::optional<urnet::LocalNotificationPlan> const& plan) {
  Apply(plan);
}

void ReengageReminders::RecordConnected() {
  // nothing is recorded for a sign-out in progress: its tunnel stops after the
  // account's state is gone, and that stop is not this account's connection
  if (!SignedIn()) return;
  const std::shared_ptr<ReengageInApp> reengage = sdk_ ? sdk_->Reengage() : nullptr;
  if (!reengage) return;
  Withdraw();
  Apply(reengage->RecordConnected(ReengageNotificationsPermitted(), ReengageUtcOffsetSeconds()));
}

void ReengageReminders::CheckAfterAutostart() {
  if (!autostartTimer_ || autostartChecked_) return;
  autostartChecked_ = true;
  autostartTimer_.Stop();
  autostartTimer_.Interval(
      std::chrono::milliseconds((std::max)(static_cast<std::int64_t>(1), settings_.autostartDelayMillis)));
  autostartTimer_.Start();
  LogInfo("reengage: an autostart looks for a reminder that came due while the app was not running");
}

void ReengageReminders::Opened() {
  if (!posted_) return;
  if (const std::shared_ptr<ReengageInApp> reengage = sdk_ ? sdk_->Reengage() : nullptr) {
    reengage->RecordReminderOpened(posted_->day, posted_->highlight);
  }
  LogInfo("reengage: the day {} reminder was opened", posted_->day);
  posted_.reset();
}

void ReengageReminders::Cancel() {
  schedule_.Clear();
  Stop();
  Withdraw();
  posted_.reset();
}

void ReengageReminders::Apply(std::optional<urnet::LocalNotificationPlan> const& plan) {
  if (!plan) return;
  std::vector<reengage::Reminder> reminders;
  if (plan->notifications && SignedIn()) {
    for (const urnet::LocalNotification& notification : *plan->notifications) {
      reminders.push_back(reengage::Reminder{.key = notification.key,
                                             .kind = notification.kind,
                                             .day = notification.day,
                                             .fireAtMillis = notification.fire_at_unix_millis});
    }
  }
  schedule_.Apply(plan->keys.value_or(std::vector<std::string>{}), reminders);
  LogInfo("reengage: {} reminder(s) pending", schedule_.Pending().size());
  Arm();
}

void ReengageReminders::Arm() {
  if (!timer_) return;
  timer_.Stop();
  const std::int64_t wait = schedule_.WaitMillis(NowUnixMillis(), settings_);
  if (wait < 0) return;
  timer_.Interval(std::chrono::milliseconds((std::max)(static_cast<std::int64_t>(1), wait)));
  timer_.Start();
}

void ReengageReminders::OnTick() {
  // the trial reminder's moment: its code posts it, connected or not
  if (schedule_.TakeDueOf(reengage::kKindTrialReminder, NowUnixMillis()) && callbacks_.trialDue) {
    callbacks_.trialDue();
  }
  const std::vector<std::int64_t> due = schedule_.TakeDue(NowUnixMillis());
  if (!due.empty()) {
    if (Connected()) {
      // connected when the moment came: the stretch was not quiet, and it
      // starts again from now with a plan that moves with it
      RecordConnected();
      return;
    }
    PostFirstDue(due);
  }
  Arm();
}

void ReengageReminders::OnAutostart() {
  // a connection the service brought back was recorded when it was reported
  if (Connected()) return;
  PostFirstDue(reengage::ReminderDaysLatestFirst(ReengageReminderKeys()));
}

void ReengageReminders::PostFirstDue(std::vector<std::int64_t> const& days) {
  if (!SignedIn()) return;
  const std::shared_ptr<ReengageInApp> reengage = sdk_ ? sdk_->Reengage() : nullptr;
  if (!reengage) return;
  const bool permitted = ReengageNotificationsPermitted();
  for (const std::int64_t day : days) {
    const std::optional<urnet::LocalNotification> reminder = reengage->TakeDueReminder(day, permitted);
    if (!reminder) continue;
    const bool shown = callbacks_.post && callbacks_.post(ReengageReminderText(reminder->highlight));
    LogInfo("reengage: the day {} reminder {}", reminder->day,
            shown ? "was posted" : "could not be posted");
    if (shown) posted_ = Posted{.day = reminder->day, .highlight = reminder->highlight};
    return;
  }
}

void ReengageReminders::Withdraw() {
  if (posted_ && callbacks_.withdraw) callbacks_.withdraw();
}

bool ReengageReminders::SignedIn() const { return callbacks_.signedIn && callbacks_.signedIn(); }

bool ReengageReminders::Connected() const { return callbacks_.connected && callbacks_.connected(); }

}  // namespace urnw
