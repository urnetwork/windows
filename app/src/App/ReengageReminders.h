// The in-app re-engagement's reminder on Windows (owner's go, 2026-11-30): the
// sdk's plan kept pending while the tray runs, and the reminder posted as the
// tray's notification, which Windows shows as a toast, when its moment comes.
// ReengagePresentation.h has why this is a timer and not a scheduled toast.
//
// The sdk keeps every rule (ReengageInApp.h): it hands out the plan (cancel
// these keys, keep these pending), and when a moment comes this asks it for
// the reminder to post then (TakeDueReminder), which checks every rule again
// and names the change known by then. The app only adds the facts it alone
// has: a tunnel up when a moment comes is a connection, recorded instead of a
// reminder; a signed-out app keeps nothing pending. An autostart at sign-in
// looks for a reminder that came due while the app was not running, latest day
// first, once the service has had time to report a tunnel it still holds.
// A click on the reminder is recorded (RecordReminderOpened).
//
// It is the app's one scheduler of local notifications: it keeps the trial
// reminder too (SubscriptionState.h), the sdk's other family, under its own
// key (ApplyPlan). A connection reminders' plan never cancels it, its moment
// hands it back to the trial's code (Callbacks::trialDue), and a sign-out
// drops both families (Cancel).
//
// Limits: nothing posts while the app is not running; a reminder whose moment
// passed then comes at the next autostart, or not at all after a start the
// user made (the welcome-back sheet covers the long absence). A sleep delays a
// reminder by at most the timer's longest wait.
//
// UI thread only, all of it: the timers are the UI thread's DispatcherQueue's,
// and so is the tray.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "ReengagePresentation.h"
#include "SdkHost.h"

namespace urnw {

class ReengageReminders {
 public:
  struct Callbacks {
    // Posts a reminder's line as the tray's notification; true when the shell
    // took it.
    std::function<bool(std::wstring const& text)> post;
    // Takes the posted reminder down, when it is still the tray's notification:
    // a connection made it moot.
    std::function<void()> withdraw;
    // The tunnel is up now.
    std::function<bool()> connected;
    // The app is signed in: with no account there is nothing to come back to.
    std::function<bool()> signedIn;
    // The trial reminder's moment came (the other family): its code reads the
    // plan again and posts it while the plan keeps it.
    std::function<void()> trialDue;
  };

  ReengageReminders() = default;
  ~ReengageReminders();

  ReengageReminders(const ReengageReminders&) = delete;
  ReengageReminders& operator=(const ReengageReminders&) = delete;

  // Makes the timers on the UI thread's queue. Nothing is pending until a plan
  // is kept.
  void Start(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, SdkHost& sdk,
             Callbacks callbacks);
  // Both timers stop: the app is ending.
  void Stop();

  // Keeps the sdk's plan for now (GetReminderPlan): at a sign-in, after the
  // Settings switch changes, after a sign-out.
  void Reschedule();
  // Keeps the other family's plan (the trial reminder's, the sdk's
  // TrialReminderNotificationPlan): its keys cancelled, its notifications kept
  // pending, the connection reminders untouched. No plan changes nothing.
  void ApplyPlan(std::optional<urnet::LocalNotificationPlan> const& plan);
  // The tunnel connected, was found connected, or stopped after being
  // connected (RecordConnected): the quiet stretch starts again from now, and
  // the plan moves with it. A reminder still on screen goes.
  void RecordConnected();
  // An autostart at sign-in: after the settings' wait, a reminder that came
  // due while the app was not running is asked for. Once per process: an
  // autostart that reaches the app already running finds the plan's timer
  // has run all along.
  void CheckAfterAutostart();
  // The tray's reminder was clicked.
  void Opened();
  // A sign-out: nothing pending, of either family, and the connection
  // reminder on screen goes.
  void Cancel();

 private:
  // Cancels the plan's keys and keeps its reminders, none while signed out,
  // then waits for the next moment. No plan changes nothing.
  void Apply(std::optional<urnet::LocalNotificationPlan> const& plan);
  void Arm();
  void OnTick();
  void OnAutostart();
  // Asks the sdk for the reminder of each day in turn and posts the first it
  // hands out: it hands out one, the latest due, once per quiet stretch.
  void PostFirstDue(std::vector<std::int64_t> const& days);
  void Withdraw();
  bool SignedIn() const;
  bool Connected() const;

  SdkHost* sdk_ = nullptr;
  Callbacks callbacks_;
  reengage::ReminderTimerSettings settings_ = reengage::DefaultReminderTimerSettings();
  reengage::ReminderSchedule schedule_;
  // the wait for the next moment, at most the settings' longest wait
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
  // the autostart's one look, after its wait, and whether it was asked for
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer autostartTimer_{nullptr};
  bool autostartChecked_ = false;
  // The reminder the tray posted last, for its click: the day and the change
  // it named.
  struct Posted {
    std::int64_t day = 0;
    std::string highlight;
  };
  std::optional<Posted> posted_;
};

// A reminder's line for the change it names (reengage::ReminderWordsFor): the
// connection fixes line names Windows, and no change is the neutral line.
std::wstring ReengageReminderText(std::string const& highlight);

}  // namespace urnw
