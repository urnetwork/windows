// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ReengageInApp.h"

#include <exception>
#include <string_view>

#include <nlohmann/json.hpp>
#include <winrt/Windows.System.UserProfile.h>

#include "Ids.h"
#include "Log.h"
#include "ReengagePresentation.h"
#include "Strings.h"

namespace urnw {

// ReengagePresentation.h spells the sdk's ids so its spec needs no sdk header;
// they are the sdk's.
static_assert(std::string_view(urnet::ReengageHighlightConnectionFixes) ==
              reengage::kHighlightConnectionFixes);
static_assert(std::string_view(urnet::ReengageHighlightConnectionRegion) ==
              reengage::kHighlightConnectionRegion);
static_assert(std::string_view(urnet::ReengageHighlightPostQuantum) == reengage::kHighlightPostQuantum);
static_assert(std::string_view(urnet::ReengageReasonStopped) == reengage::kReasonStopped);
static_assert(std::string_view(urnet::ReengageReasonSlow) == reengage::kReasonSlow);
static_assert(std::string_view(urnet::ReengageReasonNotNeeded) == reengage::kReasonNotNeeded);
static_assert(std::string_view(urnet::ReengageReasonSwitched) == reengage::kReasonSwitched);
static_assert(std::string_view(urnet::ReengageReasonOther) == reengage::kReasonOther);
static_assert(std::string_view(urnet::LocalNotificationKindReengageReminder) ==
              reengage::kKindReminder);
static_assert(std::string_view(urnet::LocalNotificationKindTrialReminder) ==
              reengage::kKindTrialReminder);

namespace {

// Where Windows keeps its notification switches for the user: notifications
// at all, and each app's own, under its app user model id (Ids.h).
constexpr wchar_t kPushNotificationsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications";
constexpr wchar_t kNotificationSettingsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings";

// The sdk's JSON answer as T, freeing it; nullopt for no answer, a null one
// or one that does not read.
template <typename T>
std::optional<T> Take(char* json, const char* what) {
  if (!json) return std::nullopt;
  std::optional<T> value;
  try {
    const nlohmann::json document = nlohmann::json::parse(json);
    if (!document.is_null()) value = document.get<T>();
  } catch (const std::exception& e) {
    LogWarn("reengage: the sdk's {} did not read: {}", what, e.what());
  }
  urnet_free_string(json);
  return value;
}

std::optional<std::uint32_t> ReadUserDword(const wchar_t* key, const wchar_t* name) {
  DWORD data = 0;
  DWORD size = sizeof(data);
  if (::RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &data, &size) !=
      ERROR_SUCCESS) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(data);
}

}  // namespace

ReengageInApp::ReengageInApp(uint64_t networkSpace, uint64_t eventQueue)
    : handle_(urnet_new_reengage_in_app(networkSpace, urnet::EventPlatformWindows, eventQueue)) {}

ReengageInApp::~ReengageInApp() {
  if (!handle_) return;
  urnet_release(handle_);
  handle_ = 0;
}

std::optional<urnet::LocalNotificationPlan> ReengageInApp::RecordConnected(
    bool notificationsPermitted, int64_t utcOffsetSeconds) {
  if (!handle_) return std::nullopt;
  return Take<urnet::LocalNotificationPlan>(
      urnet_reengage_in_app_record_connected(handle_, notificationsPermitted, utcOffsetSeconds),
      "reminder plan");
}

std::optional<urnet::LocalNotificationPlan> ReengageInApp::GetReminderPlan(
    bool notificationsPermitted, int64_t utcOffsetSeconds) {
  if (!handle_) return std::nullopt;
  return Take<urnet::LocalNotificationPlan>(
      urnet_reengage_in_app_get_reminder_plan(handle_, notificationsPermitted, utcOffsetSeconds),
      "reminder plan");
}

std::optional<urnet::LocalNotification> ReengageInApp::TakeDueReminder(int64_t day,
                                                                      bool notificationsPermitted) {
  if (!handle_) return std::nullopt;
  std::optional<urnet::LocalNotification> reminder = Take<urnet::LocalNotification>(
      urnet_reengage_in_app_take_due_reminder(handle_, day, notificationsPermitted), "due reminder");
  // an empty object is no reminder either
  if (reminder && reminder->key.empty()) reminder.reset();
  return reminder;
}

void ReengageInApp::RecordReminderOpened(int64_t day, const std::string& highlight) {
  if (handle_) urnet_reengage_in_app_record_reminder_opened(handle_, day, highlight.c_str());
}

void ReengageInApp::SetPlan(const urnet::SubscriptionBalanceResult& result) {
  if (!handle_) return;
  std::string json;
  try {
    // the generated struct's own JSON, the plan response's fields by their
    // wire names (urnetwork_sdk.hpp ReengageInApp::setPlan writes the same)
    json = nlohmann::json(result).dump();
  } catch (const std::exception& e) {
    LogWarn("reengage: the plan response could not be handed to the sdk: {}", e.what());
    return;
  }
  urnet_reengage_in_app_set_plan(handle_, json.c_str());
}

void ReengageInApp::SetDeviceRegion(const std::string& region) {
  if (handle_) urnet_reengage_in_app_set_device_region(handle_, region.c_str());
}

bool ReengageInApp::GetRemindersEnabled() {
  // the switch defaults on, as the sdk's does
  return handle_ ? urnet_reengage_in_app_get_reminders_enabled(handle_) : true;
}

void ReengageInApp::SetRemindersEnabled(bool enabled) {
  if (handle_) urnet_reengage_in_app_set_reminders_enabled(handle_, enabled);
}

std::optional<urnet::ReengageWelcomeBack> ReengageInApp::GetWelcomeBack() {
  if (!handle_) return std::nullopt;
  return Take<urnet::ReengageWelcomeBack>(urnet_reengage_in_app_get_welcome_back(handle_),
                                          "welcome back");
}

void ReengageInApp::WelcomeBackShown() {
  if (handle_) urnet_reengage_in_app_welcome_back_shown(handle_);
}

void ReengageInApp::WelcomeBackConnect() {
  if (handle_) urnet_reengage_in_app_welcome_back_connect(handle_);
}

void ReengageInApp::WelcomeBackDismissed() {
  if (handle_) urnet_reengage_in_app_welcome_back_dismissed(handle_);
}

bool ReengageInApp::SubmitStopReason(const std::string& reason) {
  return handle_ ? urnet_reengage_in_app_submit_stop_reason(handle_, reason.c_str()) : false;
}

bool ReengageInApp::ShouldOfferAutoConnect(bool available, bool alreadyOn) {
  return handle_ ? urnet_reengage_in_app_should_offer_auto_connect(handle_, available, alreadyOn)
                 : false;
}

void ReengageInApp::AutoConnectOfferShown() {
  if (handle_) {
    urnet_reengage_in_app_auto_connect_offer_shown(handle_, urnet::ReengageAutoConnectLaunchAtStartup);
  }
}

void ReengageInApp::AutoConnectOfferAccepted() {
  if (handle_) {
    urnet_reengage_in_app_auto_connect_offer_accepted(handle_,
                                                      urnet::ReengageAutoConnectLaunchAtStartup);
  }
}

void ReengageInApp::AutoConnectOfferDismissed() {
  if (handle_) {
    urnet_reengage_in_app_auto_connect_offer_dismissed(handle_,
                                                       urnet::ReengageAutoConnectLaunchAtStartup);
  }
}

bool ReengageInApp::ProductUpdatesPromptDue() {
  return handle_ ? urnet_reengage_in_app_product_updates_prompt_due(handle_) : false;
}

bool ReengageInApp::ShouldShowProductUpdatesPrompt(bool eligible) {
  return handle_ ? urnet_reengage_in_app_should_show_product_updates_prompt(handle_, eligible)
                 : false;
}

void ReengageInApp::ProductUpdatesPromptShown() {
  if (handle_) urnet_reengage_in_app_product_updates_prompt_shown(handle_);
}

void ReengageInApp::ProductUpdatesPromptOpened() {
  if (handle_) urnet_reengage_in_app_product_updates_prompt_opened(handle_);
}

void ReengageInApp::ProductUpdatesPromptDismissed() {
  if (handle_) urnet_reengage_in_app_product_updates_prompt_dismissed(handle_);
}

std::vector<std::string> ReengageReasons() {
  return Take<std::vector<std::string>>(urnet_reengage_reasons(), "reasons")
      .value_or(std::vector<std::string>{});
}

std::vector<std::string> ReengageReminderKeys() {
  return Take<std::vector<std::string>>(urnet_reengage_reminder_keys(), "reminder keys")
      .value_or(std::vector<std::string>{});
}

bool ReengageNotificationsPermitted() {
  const std::wstring appKey = std::wstring(kNotificationSettingsKey) + L"\\" + ids::kAppUserModelId;
  return reengage::NotificationsPermitted(ReadUserDword(kPushNotificationsKey, L"ToastEnabled"),
                                          ReadUserDword(appKey.c_str(), L"Enabled"));
}

int64_t ReengageUtcOffsetSeconds() {
  TIME_ZONE_INFORMATION zone{};
  switch (::GetTimeZoneInformation(&zone)) {
    case TIME_ZONE_ID_STANDARD:
      return reengage::UtcOffsetSeconds(zone.Bias, zone.StandardBias);
    case TIME_ZONE_ID_DAYLIGHT:
      return reengage::UtcOffsetSeconds(zone.Bias, zone.DaylightBias);
    case TIME_ZONE_ID_UNKNOWN:
      // a zone without daylight time
      return reengage::UtcOffsetSeconds(zone.Bias, 0);
    default:
      return 0;
  }
}

std::string ReengageDeviceRegion() {
  try {
    return Narrow(std::wstring{
        winrt::Windows::System::UserProfile::GlobalizationPreferences::HomeGeographicRegion()});
  } catch (...) {
    return std::string();
  }
}

}  // namespace urnw
