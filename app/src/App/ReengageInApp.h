// One network space's in-app re-engagement (owner's go, 2026-11-30), over the
// sdk's ReengageInApp (sdk reengage_in_app.go), which holds every rule: the
// local reminder after 14 and 30 days without a connection, and the
// welcome-back sheet on the first start after 30 quiet days. The app gives it
// the facts (each connection, the Settings switch, each plan response, the
// device's region, whether the app may notify, its offset from UTC) and shows
// what it decides: the reminder (ReengageReminders.h), the sheet
// (WelcomeBackSheet.h) and the Settings switch (SettingsPage.cpp). It also
// holds the one-time prompt after the first good week that points to the
// product-updates email field in Settings (ProductUpdatesPromptSheet.h).
//
// The sdk's third part is the one-time offer, after a successful connection, to
// connect automatically (MainWindow::OfferAutoConnect): its Turn on is both of
// Settings' switches, launch on system startup and connect when the app starts.
// Nothing turns either on without the user.
//
// The C ABI, the way ClientEvents.h wraps the event queue: SdkHost makes one
// beside each network space's ClientEventQueue, which carries the events the
// sdk records (reengage.reminder.*, reengage.welcome_back.*,
// reengage.reason.submitted, reengage.auto_connect.*, product_updates.prompt.*),
// and the handle is released with this object. A JSON answer is read into the
// generated structs of urnetwork_sdk.hpp and freed with urnet_free_string; a
// missing or unreadable answer is nothing (nullopt), never an exception.
//
// Threading: any thread. The sdk's object is safe for concurrent use; each call
// reads (and may write) a small file in the space's local state dir, which a
// sign-out clears.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Sdk.h"

namespace urnw {

class ReengageInApp {
 public:
  // networkSpace and eventQueue: the sdk's C handles of the space and of its
  // event queue (ClientEventQueue::Handle).
  ReengageInApp(uint64_t networkSpace, uint64_t eventQueue);
  ~ReengageInApp();

  ReengageInApp(const ReengageInApp&) = delete;
  ReengageInApp& operator=(const ReengageInApp&) = delete;

  // The sdk made one.
  bool Valid() const { return handle_ != 0; }

  // The device is connected now: the quiet stretch starts again. When the
  // tunnel connects, at a start that finds it connected, and when it stops
  // after being connected. The reminders to keep pending from now.
  std::optional<urnet::LocalNotificationPlan> RecordConnected(bool notificationsPermitted,
                                                              int64_t utcOffsetSeconds);
  // The reminders to keep pending now: at a start, after the Settings switch
  // changes, after a sign-out.
  std::optional<urnet::LocalNotificationPlan> GetReminderPlan(bool notificationsPermitted,
                                                              int64_t utcOffsetSeconds);
  // The reminder for `day` to post now, every rule checked again; nullopt for
  // none. Handed out once per quiet stretch.
  std::optional<urnet::LocalNotification> TakeDueReminder(int64_t day, bool notificationsPermitted);
  // The user opened the app from the reminder for `day` naming `highlight`.
  void RecordReminderOpened(int64_t day, const std::string& highlight);

  // Each plan response the app reads: the reminder test's arm and the dated
  // "what changed" items ride on it.
  void SetPlan(const urnet::SubscriptionBalanceResult& result);
  // The user's region setting, an ISO country code, never read from the
  // network.
  void SetDeviceRegion(const std::string& region);

  // The Settings switch, on unless the user turned it off.
  bool GetRemindersEnabled();
  void SetRemindersEnabled(bool enabled);

  // The welcome-back sheet to show at this start, or nullopt.
  std::optional<urnet::ReengageWelcomeBack> GetWelcomeBack();
  void WelcomeBackShown();
  void WelcomeBackConnect();
  void WelcomeBackDismissed();
  // A "why did you stop" answer; false for one outside the sdk's list.
  bool SubmitStopReason(const std::string& reason);

  // The one-time offer to connect automatically, asked right after a successful
  // connection: whether to make it now. `available`: this platform has it to
  // offer. `alreadyOn` settles it for good. Then what became of it; Shown means
  // it is never made again.
  bool ShouldOfferAutoConnect(bool available, bool alreadyOn);
  void AutoConnectOfferShown();
  void AutoConnectOfferAccepted();
  void AutoConnectOfferDismissed();

  // The one-time product-updates prompt (ProductUpdatesPromptSheet.h): due
  // from this device's own record, asked at a start or a return to the
  // foreground before the preferences are read; whether to show it for the
  // network's ProductUpdatesView.PromptEligible (an ineligible network settles
  // it for good); and what became of it. Shown settles it: it never shows
  // again, whatever the answer.
  bool ProductUpdatesPromptDue();
  bool ShouldShowProductUpdatesPrompt(bool eligible);
  void ProductUpdatesPromptShown();
  void ProductUpdatesPromptOpened();
  void ProductUpdatesPromptDismissed();

 private:
  uint64_t handle_ = 0;
};

// The "why did you stop" answers in the order their buttons show. Empty when
// the sdk answered nothing readable.
std::vector<std::string> ReengageReasons();
// Every reminder's notification key, for the autostart's look for one that
// came due while the app was not running (reengage::ReminderDaysLatestFirst).
std::vector<std::string> ReengageReminderKeys();

// ---- the platform's facts the sdk is given -----------------------------------

// Whether Windows lets this app's notifications show (the tray's notification
// is a toast): its two switches, read from the user's settings, or true when
// they cannot be read (reengage::NotificationsPermitted).
bool ReengageNotificationsPermitted();
// The device's offset from UTC now, in seconds, from the system time zone.
int64_t ReengageUtcOffsetSeconds();
// The user's region setting (Settings > Time & language > Region), its
// two-letter code, or empty when it cannot be read. Never from the network.
std::string ReengageDeviceRegion();

}  // namespace urnw
