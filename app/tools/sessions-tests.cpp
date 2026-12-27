// Executable spec for the Account > Sessions page (App/SessionsPresentation.h)
// and the relative time it shares with the rest of the app
// (App/RelativeTimeSpan.h), against server session/REVOKE-UI-FINAL.md §10:
// snapshot shapes (never loaded, loading, empty, current and other rows, a
// known and a nil LastUsed, Unix seconds, long and missing location, device
// type and app version), every device label and logo, every method label and
// the omitted legacy kinds, the country circle's colour and its empty-code
// fallback, the 8-character id, relative times across seconds, minutes,
// hours, days and the 7-day date cut-over, the pending, failed and bulk
// states and their words, the confirmations, the error states (sign-in
// required and the trusted remote sign-out among them) and the fence that
// drops an old controller's snapshots. The sessions at scale: the device
// sign-ins' Show more, the client groups below them (each kind's heading
// with its count in the user's grouping and "+" while the list is
// truncated, its row label, its rows only while open, its Show more), the
// hosted proxy's confirmation, "Sign out all other sessions" offered by the
// controller's count and its body when hosted proxies stay, and the empty
// state. And the app-wide half of §5 (App/AuthLogoutNotice.h): the logout
// cause the sdk reports mapped to the sign-in page's notice, shown once, for
// one sign-out per rejection, never for the app's own sign-out; and a
// sign-in the account's session cap refused (App/SessionLimitNotice.h): the
// token SdkHost hands the sign-in screens for it and the words they show.
// The WinUI half (App/SessionsPage.cpp, the sign-in page) cannot be built off
// Windows; this is every decision it makes before it touches a XAML object,
// run on the same headers the app compiles.
//
//   c++ -std=c++20 -I ../src/App sessions-tests.cpp -o /tmp/sessions-tests && /tmp/sessions-tests
//
// With URNW_SESSIONS_TESTS_SDK the snapshot reader also runs on the generated
// header's own classes (urnet::ClientSessionSnapshot and its family, the
// groups among them), over a fake of the C ABI functions they call: the real
// wrapper's handles, strings and lists are what SnapshotFrom reads, and every
// handle it takes is released once. So do the logout listeners' reads of the
// cause (App/AuthLogoutCause.h) and the wrapper's own getters, against the
// header's constant, and the account sign-in listener's read of its own
// report's cause; the group kinds and the session cap's error code are the
// header's, and the session cap's refusal reads the same through the
// header's own result structs. The header needs nlohmann/json; both are
// system includes because the generated code does not build with -Wextra
// -Werror:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -DURNW_SESSIONS_TESTS_SDK -I ../src/App -isystem <dir of urnetwork_sdk.hpp> -isystem <dir of nlohmann/> sessions-tests.cpp -o ...
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AuthLogoutNotice.h"
#include "RelativeTimeSpan.h"
#include "SessionLimitNotice.h"
#include "SessionsPresentation.h"

#if defined(URNW_SESSIONS_TESTS_SDK)
#include "urnetwork_sdk.hpp"
#include "AuthLogoutCause.h"
#endif

namespace al = urnw::authlogout;
namespace rt = urnw::relativetime;
namespace sl = urnw::sessionlimit;
namespace ss = urnw::sessions;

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

void CheckText(const std::string& want, const std::string& got, const std::string& what) {
  Check(want == got, what + ": want \"" + want + "\", got \"" + got + "\"");
}

void CheckEq(int64_t want, int64_t got, const std::string& what) {
  Check(want == got, what + ": want " + std::to_string(want) + ", got " + std::to_string(got));
}

// ---- the store's English ------------------------------------------------------
//
// The catalog's own English for every key the page reads, with its
// placeholders as the catalog lowers them ({} for one, {0} and {1} for two).
// tests/sessions_test.go checks each entry against Strings/en/Resources.resw,
// so the cases below read the words the app shows.
const std::map<std::string, std::string, std::less<>> kEnglish = {
    {"now", "now"},
    {"seconds_ago_abbrev", "{}s ago"},
    {"minutes_ago_abbrev", "{}m ago"},
    {"hours_ago_abbrev", "{}h ago"},
    {"days_ago_abbrev", "{}d ago"},
    {"sessions_device_android", "Android"},
    {"sessions_device_ios", "iOS"},
    {"sessions_device_macos", "macOS"},
    {"sessions_device_windows", "Windows"},
    {"sessions_device_linux", "Linux"},
    {"sessions_device_web", "Web"},
    {"sessions_device_extension", "Browser extension"},
    {"sessions_device_cli", "Command line"},
    {"sessions_device_server", "Server"},
    {"sessions_device_unknown", "Unknown device"},
    {"sessions_kind_password", "Password"},
    {"sessions_kind_verify", "Verification code"},
    {"sessions_kind_apple", "Apple"},
    {"sessions_kind_google", "Google"},
    {"sessions_kind_microsoft", "Microsoft"},
    {"sessions_kind_x", "X"},
    {"sessions_kind_sso", "Single sign-on"},
    {"sessions_kind_wallet", "Wallet"},
    {"sessions_kind_seedphrase", "Recovery phrase"},
    {"sessions_kind_signup", "New account"},
    {"sessions_kind_auth_code", "Auth code"},
    {"sessions_kind_device_adopt", "Device pairing"},
    {"sessions_kind_api_key_client", "API key"},
    {"sessions_last_used", "Last used {}"},
    {"sessions_last_use_unavailable", "Last use unavailable"},
    {"sessions_signed_in", "Signed in {}"},
    {"sessions_id", "ID {}"},
    {"sessions_sign_out_accessibility", "Sign out {}"},
    {"sessions_confirm_title", "Sign out this session?"},
    {"sessions_confirm_body", "{0} in {1} will be signed out."},
    {"sessions_confirm_body_no_place", "{} will be signed out."},
    {"sessions_confirm_self_body",
     "This is the session you're using. This app will be signed out."},
    {"sessions_confirm_others_title", "Sign out all other sessions?"},
    {"sessions_confirm_others_body",
     "Every other session in this list will be signed out. This session stays signed in. Anyone "
     "who knows your sign-in details can still sign in again."},
    {"sessions_action_failed", "Couldn't sign out this session. Try again."},
    {"sessions_sign_out_others_failed", "Couldn't sign out the other sessions. Try again."},
    {"sessions_sign_in_required", "Sign in again to manage sessions."},
    {"sessions_signed_out_remotely", "This session was signed out from another device."},
    {"sessions_group_hosted_proxies", "Hosted proxies ({})"},
    {"sessions_group_api_clients", "API clients ({})"},
    {"sessions_group_paired_devices", "Paired devices ({})"},
    {"sessions_group_other_clients", "Other clients ({})"},
    {"manage_devices_proxy", "Hosted proxy"},
    {"sessions_client_api_key", "API client"},
    {"sessions_client_device", "Paired device"},
    {"sessions_client_other", "Other client"},
    {"sessions_confirm_body_hosted_proxy",
     "This hosted proxy will stop working. Create a new one to replace it."},
    {"sessions_confirm_others_body_keeps_proxies",
     "Every other session in this list will be signed out, except hosted proxies. This session "
     "stays signed in. Anyone who knows your sign-in details can still sign in again."},
    {"sessions_limit_reached_sign_in",
     "Too many active sessions. On a device that's signed in to this account, go to Account > "
     "Sessions and sign out sessions you no longer use, then try again."},
};

std::string English(std::string_view key) {
  const auto found = kEnglish.find(key);
  if (found == kEnglish.end()) {
    Check(false, "the spec has no English for " + std::string(key));
    return std::string(key);
  }
  return found->second;
}

std::string Replace(std::string text, std::string_view placeholder, const std::string& value) {
  const auto at = text.find(placeholder);
  if (at != std::string::npos) text.replace(at, placeholder.size(), value);
  return text;
}

// a key a lookup may not have, as text a case can compare
std::string KeyText(const char* key) { return key ? std::string(key) : std::string("<none>"); }

// a digit grouping as a user's is: "1,204", "10,000"
std::string Grouped(int64_t count) {
  std::string digits = std::to_string(count);
  for (int at = static_cast<int>(digits.size()) - 3; 0 < at; at -= 3) {
    digits.insert(static_cast<size_t>(at), ",");
  }
  return digits;
}

// a fixed clock: 2026-10-09T12:00:00Z
constexpr int64_t kNowMillis = 1'791'547'200'000;
constexpr int64_t kSecond = 1000;
constexpr int64_t kMinute = 60 * kSecond;
constexpr int64_t kHour = 60 * kMinute;
constexpr int64_t kDay = 24 * kHour;

// what a platform date reads as here: the millis it was asked for, so a case
// can tell which time a line used
std::string FakeDate(int64_t millis) { return "<date " + std::to_string(millis) + ">"; }
std::string FakeDateTime(int64_t millis) { return "<full " + std::to_string(millis) + ">"; }

// urnw::RelativeTime's composition (StatsFormat.cpp) with the English above
std::string FakeRelative(int64_t millis) {
  const rt::Span span = rt::SpanFor(millis, kNowMillis);
  if (span.unit == rt::Unit::Date) return FakeDate(millis);
  if (span.unit == rt::Unit::Now) return English(rt::KeyFor(span.unit));
  return Replace(English(rt::KeyFor(span.unit)), "{}", std::to_string(span.count));
}

ss::Text EnglishText() {
  ss::Text text;
  text.localized = [](std::string_view key) { return English(key); };
  text.format = [](std::string_view key, const std::string& value) {
    return Replace(English(key), "{}", value);
  };
  text.format2 = [](std::string_view key, const std::string& first, const std::string& second) {
    return Replace(Replace(English(key), "{0}", first), "{1}", second);
  };
  text.relative = FakeRelative;
  text.date = FakeDate;
  text.dateTime = FakeDateTime;
  text.count = Grouped;
  return text;
}

// ---- snapshots ------------------------------------------------------------------

constexpr const char* kCurrentId = "01a1f3c2-7d1e-4b8a-9f00-1c2d3e4f5a6b";
constexpr const char* kOtherId = "02b2e4d3-8e2f-4c9b-8e11-2d3e4f5a6b7c";
constexpr const char* kThirdId = "03c3f5e4-9f30-4dac-9d22-3e4f5a6b7c8d";
// client sessions: a hosted proxy's and an API client's
constexpr const char* kProxyId = "04d4a6f5-a041-4ebd-8c33-4f5a6b7c8d9e";
constexpr const char* kApiClientId = "05e5b7a6-b152-4fce-9b44-5a6b7c8d9eaf";

ss::LastUsed Used(std::string deviceType, std::string appVersion, int64_t agoMillis,
                  std::string city = "Chicago", std::string region = "Illinois",
                  std::string country = "United States", std::string countryCode = "us") {
  ss::LastUsed used;
  used.unixTime = (kNowMillis - agoMillis) / 1000;  // the server's seconds
  used.city = std::move(city);
  used.region = std::move(region);
  used.country = std::move(country);
  used.countryCode = std::move(countryCode);
  used.deviceType = std::move(deviceType);
  used.appVersion = std::move(appVersion);
  return used;
}

ss::Session MakeSession(std::string id, bool current, std::string kind, int64_t createMillis,
                        std::optional<ss::LastUsed> used) {
  ss::Session session;
  session.sessionId = std::move(id);
  session.current = current;
  session.kind = std::move(kind);
  session.createTimeMillis = createMillis;
  session.lastUsed = std::move(used);
  return session;
}

// A loaded list of device sign-ins and no client group, with the controller's
// counts for it: every sign-in, and every one but the current session for the
// bulk sign-out.
ss::Snapshot Loaded(std::vector<ss::Session> sessions) {
  ss::Snapshot snapshot;
  snapshot.loaded = true;
  snapshot.currentSessionId = kCurrentId;
  snapshot.legacyCoverage = "complete";
  snapshot.sessionCount = static_cast<int64_t>(sessions.size());
  for (const auto& session : sessions) {
    if (!ss::IsCurrent(session, kCurrentId)) ++snapshot.otherSessionCount;
  }
  snapshot.sessions = std::move(sessions);
  return snapshot;
}

// A client group as the controller publishes it: rows only while expanded.
ss::Group MakeGroup(std::string kind, int64_t count, bool expanded,
                    std::vector<ss::Session> sessions = {}, bool hasMore = false) {
  ss::Group group;
  group.kind = std::move(kind);
  group.count = count;
  group.expanded = expanded;
  if (expanded) group.sessions = std::move(sessions);
  group.hasMore = expanded && hasMore;
  return group;
}

ss::Error MakeError(bool retryable, bool signInRequired, bool unsupported,
                    bool sessionRevoked = false) {
  ss::Error error;
  error.message = "Session request could not be completed.";
  error.retryable = retryable;
  error.signInRequired = signInRequired;
  error.sessionRevoked = sessionRevoked;
  error.unsupported = unsupported;
  return error;
}

ss::Action MakeAction(std::string sessionId, bool loading, bool pending,
                      std::optional<ss::Error> error = std::nullopt) {
  ss::Action action;
  action.sessionId = std::move(sessionId);
  action.loading = loading;
  action.pending = pending;
  action.error = std::move(error);
  return action;
}

// ---- fakes of the generated wrapper's classes -----------------------------------
//
// The getters SnapshotFrom calls, by the generated names and return types. A
// nil object tests false, as a handle of 0 does.

struct FakeError {
  bool present = false;
  ss::Error value;
  explicit operator bool() const { return present; }
  std::string getMessage() const { return value.message; }
  bool getRetryable() const { return value.retryable; }
  bool getSignInRequired() const { return value.signInRequired; }
  bool getSessionRevoked() const { return value.sessionRevoked; }
  bool getUnsupported() const { return value.unsupported; }
};

struct FakeAction {
  bool present = false;
  std::string sessionId;
  bool loading = false;
  bool pending = false;
  FakeError error;
  explicit operator bool() const { return present; }
  std::string getSessionId() const { return sessionId; }
  bool getLoading() const { return loading; }
  bool getPending() const { return pending; }
  FakeError getError() const { return error; }
};

struct FakeLastUsed {
  bool present = false;
  ss::LastUsed value;
  explicit operator bool() const { return present; }
  int64_t getUnixTime() const { return value.unixTime; }
  std::string getCity() const { return value.city; }
  std::string getRegion() const { return value.region; }
  std::string getCountry() const { return value.country; }
  std::string getCountryCode() const { return value.countryCode; }
  std::string getDeviceType() const { return value.deviceType; }
  // the sdk's device kind; empty reads as an sdk without it (the type)
  std::string deviceKind;
  std::string getDeviceKind() const { return deviceKind; }
  std::string getAppVersion() const { return value.appVersion; }
};

struct FakeSession {
  std::string sessionId;
  bool current = false;
  std::string kind;
  int64_t createTime = 0;
  FakeLastUsed lastUsed;
  std::string getSessionId() const { return sessionId; }
  bool getCurrent() const { return current; }
  std::string getKind() const { return kind; }
  int64_t getCreateTime() const { return createTime; }
  FakeLastUsed getLastUsed() const { return lastUsed; }
};

template <typename T>
struct FakeList {
  bool present = true;
  std::vector<T> values;
  explicit operator bool() const { return present; }
  int64_t len() const { return static_cast<int64_t>(values.size()); }
  T get(int64_t i) const { return values[static_cast<size_t>(i)]; }
};

struct FakeGroup {
  bool present = true;
  std::string kind;
  int64_t count = 0;
  bool expanded = false;
  FakeList<FakeSession> sessions;
  bool hasMore = false;
  explicit operator bool() const { return present; }
  std::string getKind() const { return kind; }
  int64_t getCount() const { return count; }
  bool getExpanded() const { return expanded; }
  FakeList<FakeSession> getSessions() const { return sessions; }
  bool getHasMore() const { return hasMore; }
};

struct FakeSnapshot {
  FakeList<FakeSession> sessions;
  int64_t sessionCount = 0;
  bool sessionsHasMore = false;
  FakeList<FakeGroup> groups;
  int64_t otherSessionCount = 0;
  bool truncated = false;
  std::string currentSessionId;
  std::string legacyCoverage;
  bool loaded = false;
  bool loading = false;
  bool refreshing = false;
  bool supported = true;
  FakeAction bulkAction;
  FakeList<FakeAction> actions;
  FakeError error;
  FakeList<FakeSession> getSessions() const { return sessions; }
  int64_t getSessionCount() const { return sessionCount; }
  bool getSessionsHasMore() const { return sessionsHasMore; }
  FakeList<FakeGroup> getGroups() const { return groups; }
  int64_t getOtherSessionCount() const { return otherSessionCount; }
  bool getTruncated() const { return truncated; }
  std::string getCurrentSessionId() const { return currentSessionId; }
  std::string getLegacyCoverage() const { return legacyCoverage; }
  bool getLoaded() const { return loaded; }
  bool getLoading() const { return loading; }
  bool getRefreshing() const { return refreshing; }
  bool getSupported() const { return supported; }
  FakeAction getBulkAction() const { return bulkAction; }
  FakeList<FakeAction> getActions() const { return actions; }
  FakeError getError() const { return error; }
};

#if defined(URNW_SESSIONS_TESTS_SDK)
// ---- a fake of the C ABI the generated classes call -------------------------------
//
// One snapshot's objects behind numbered handles, the way the sdk hands them
// out: each getter that returns an object hands out a NEW handle the caller
// must release, nil is 0, and strings are malloc'd for urnet_free_string.
namespace abi {

enum class Kind {
  Snapshot,
  SessionList,
  Session,
  LastUsed,
  ActionList,
  Action,
  Error,
  GroupList,
  Group,
  Api,
  Device,
};

struct Object {
  Kind kind;
  const void* value;
};

// An Api or a Device as its causes read: what GetAuthLogoutCause returns, and
// on an Api what GetAccountSignInRequiredCause returns, or nil.
struct FakeLogout {
  std::optional<std::string> cause;
  std::optional<std::string> accountSignInCause;
};

std::map<uint64_t, Object> gLive;
uint64_t gNext = 1000;
int64_t gIssued = 0;
int64_t gReleased = 0;
int64_t gUnknownReleases = 0;
// strings handed out, and freed through urnet_free_string
int64_t gStringsIssued = 0;
int64_t gStringsFreed = 0;

uint64_t Issue(Kind kind, const void* value) {
  const uint64_t handle = gNext++;
  gLive[handle] = Object{kind, value};
  ++gIssued;
  return handle;
}

template <typename T>
const T* Get(uint64_t handle, Kind kind) {
  const auto found = gLive.find(handle);
  if (found == gLive.end() || found->second.kind != kind) return nullptr;
  return static_cast<const T*>(found->second.value);
}

char* Copy(const std::string& value) {
  char* out = static_cast<char*>(std::malloc(value.size() + 1));
  std::memcpy(out, value.c_str(), value.size() + 1);
  ++gStringsIssued;
  return out;
}

}  // namespace abi
#endif

}  // namespace

#if defined(URNW_SESSIONS_TESTS_SDK)
extern "C" {

void urnet_free_string(char* s) {
  if (s != nullptr) ++abi::gStringsFreed;
  std::free(s);
}

// an AuthLogout's cause, on the Api and on a Device
char* urnet_api_get_auth_logout_cause(uint64_t self) {
  const auto* l = abi::Get<abi::FakeLogout>(self, abi::Kind::Api);
  return l && l->cause ? abi::Copy(*l->cause) : nullptr;
}
char* urnet_device_get_auth_logout_cause(uint64_t self) {
  const auto* l = abi::Get<abi::FakeLogout>(self, abi::Kind::Device);
  return l && l->cause ? abi::Copy(*l->cause) : nullptr;
}
// an AccountSignInRequired's cause, on the Api
char* urnet_api_get_account_sign_in_required_cause(uint64_t self) {
  const auto* l = abi::Get<abi::FakeLogout>(self, abi::Kind::Api);
  return l && l->accountSignInCause ? abi::Copy(*l->accountSignInCause) : nullptr;
}

bool urnet_release(uint64_t handle) {
  if (abi::gLive.erase(handle) == 0) {
    ++abi::gUnknownReleases;
    return false;
  }
  ++abi::gReleased;
  return true;
}

// the snapshot
uint64_t urnet_client_session_snapshot_get_sessions(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->sessions.present ? abi::Issue(abi::Kind::SessionList, &s->sessions) : 0;
}
char* urnet_client_session_snapshot_get_current_session_id(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s ? abi::Copy(s->currentSessionId) : nullptr;
}
char* urnet_client_session_snapshot_get_legacy_coverage(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s ? abi::Copy(s->legacyCoverage) : nullptr;
}
bool urnet_client_session_snapshot_get_loaded(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->loaded;
}
bool urnet_client_session_snapshot_get_loading(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->loading;
}
bool urnet_client_session_snapshot_get_refreshing(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->refreshing;
}
bool urnet_client_session_snapshot_get_supported(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->supported;
}
uint64_t urnet_client_session_snapshot_get_bulk_action(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->bulkAction.present ? abi::Issue(abi::Kind::Action, &s->bulkAction) : 0;
}
uint64_t urnet_client_session_snapshot_get_actions(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->actions.present ? abi::Issue(abi::Kind::ActionList, &s->actions) : 0;
}
uint64_t urnet_client_session_snapshot_get_error(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->error.present ? abi::Issue(abi::Kind::Error, &s->error) : 0;
}
int64_t urnet_client_session_snapshot_get_session_count(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s ? s->sessionCount : 0;
}
bool urnet_client_session_snapshot_get_sessions_has_more(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->sessionsHasMore;
}
uint64_t urnet_client_session_snapshot_get_groups(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->groups.present ? abi::Issue(abi::Kind::GroupList, &s->groups) : 0;
}
int64_t urnet_client_session_snapshot_get_other_session_count(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s ? s->otherSessionCount : 0;
}
bool urnet_client_session_snapshot_get_truncated(uint64_t self) {
  const auto* s = abi::Get<FakeSnapshot>(self, abi::Kind::Snapshot);
  return s && s->truncated;
}

// the group list and a group
int64_t urnet_client_session_group_list_len(uint64_t self) {
  const auto* l = abi::Get<FakeList<FakeGroup>>(self, abi::Kind::GroupList);
  return l ? l->len() : 0;
}
uint64_t urnet_client_session_group_list_get(uint64_t self, int64_t i) {
  const auto* l = abi::Get<FakeList<FakeGroup>>(self, abi::Kind::GroupList);
  return l ? abi::Issue(abi::Kind::Group, &l->values[static_cast<size_t>(i)]) : 0;
}
char* urnet_client_session_group_get_kind(uint64_t self) {
  const auto* g = abi::Get<FakeGroup>(self, abi::Kind::Group);
  return g ? abi::Copy(g->kind) : nullptr;
}
int64_t urnet_client_session_group_get_count(uint64_t self) {
  const auto* g = abi::Get<FakeGroup>(self, abi::Kind::Group);
  return g ? g->count : 0;
}
bool urnet_client_session_group_get_expanded(uint64_t self) {
  const auto* g = abi::Get<FakeGroup>(self, abi::Kind::Group);
  return g && g->expanded;
}
uint64_t urnet_client_session_group_get_sessions(uint64_t self) {
  const auto* g = abi::Get<FakeGroup>(self, abi::Kind::Group);
  return g && g->sessions.present ? abi::Issue(abi::Kind::SessionList, &g->sessions) : 0;
}
bool urnet_client_session_group_get_has_more(uint64_t self) {
  const auto* g = abi::Get<FakeGroup>(self, abi::Kind::Group);
  return g && g->hasMore;
}

// the session list and a session
int64_t urnet_network_session_info_list_len(uint64_t self) {
  const auto* l = abi::Get<FakeList<FakeSession>>(self, abi::Kind::SessionList);
  return l ? l->len() : 0;
}
uint64_t urnet_network_session_info_list_get(uint64_t self, int64_t i) {
  const auto* l = abi::Get<FakeList<FakeSession>>(self, abi::Kind::SessionList);
  return l ? abi::Issue(abi::Kind::Session, &l->values[static_cast<size_t>(i)]) : 0;
}
char* urnet_network_session_info_get_session_id(uint64_t self) {
  const auto* s = abi::Get<FakeSession>(self, abi::Kind::Session);
  return s ? abi::Copy(s->sessionId) : nullptr;
}
bool urnet_network_session_info_get_current(uint64_t self) {
  const auto* s = abi::Get<FakeSession>(self, abi::Kind::Session);
  return s && s->current;
}
char* urnet_network_session_info_get_kind(uint64_t self) {
  const auto* s = abi::Get<FakeSession>(self, abi::Kind::Session);
  return s ? abi::Copy(s->kind) : nullptr;
}
int64_t urnet_network_session_info_get_create_time(uint64_t self) {
  const auto* s = abi::Get<FakeSession>(self, abi::Kind::Session);
  return s ? s->createTime : 0;
}
uint64_t urnet_network_session_info_get_last_used(uint64_t self) {
  const auto* s = abi::Get<FakeSession>(self, abi::Kind::Session);
  return s && s->lastUsed.present ? abi::Issue(abi::Kind::LastUsed, &s->lastUsed) : 0;
}

// last used
int64_t urnet_session_last_used_get_unix_time(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? u->value.unixTime : 0;
}
char* urnet_session_last_used_get_city(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.city) : nullptr;
}
char* urnet_session_last_used_get_region(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.region) : nullptr;
}
char* urnet_session_last_used_get_country(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.country) : nullptr;
}
char* urnet_session_last_used_get_country_code(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.countryCode) : nullptr;
}
char* urnet_session_last_used_get_device_type(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.deviceType) : nullptr;
}
char* urnet_session_last_used_get_device_kind(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->deviceKind) : nullptr;
}
char* urnet_session_last_used_get_app_version(uint64_t self) {
  const auto* u = abi::Get<FakeLastUsed>(self, abi::Kind::LastUsed);
  return u ? abi::Copy(u->value.appVersion) : nullptr;
}

// the action list, an action and an error
int64_t urnet_client_session_action_list_len(uint64_t self) {
  const auto* l = abi::Get<FakeList<FakeAction>>(self, abi::Kind::ActionList);
  return l ? l->len() : 0;
}
uint64_t urnet_client_session_action_list_get(uint64_t self, int64_t i) {
  const auto* l = abi::Get<FakeList<FakeAction>>(self, abi::Kind::ActionList);
  return l ? abi::Issue(abi::Kind::Action, &l->values[static_cast<size_t>(i)]) : 0;
}
char* urnet_client_session_action_get_session_id(uint64_t self) {
  const auto* a = abi::Get<FakeAction>(self, abi::Kind::Action);
  return a ? abi::Copy(a->sessionId) : nullptr;
}
bool urnet_client_session_action_get_loading(uint64_t self) {
  const auto* a = abi::Get<FakeAction>(self, abi::Kind::Action);
  return a && a->loading;
}
bool urnet_client_session_action_get_pending(uint64_t self) {
  const auto* a = abi::Get<FakeAction>(self, abi::Kind::Action);
  return a && a->pending;
}
uint64_t urnet_client_session_action_get_error(uint64_t self) {
  const auto* a = abi::Get<FakeAction>(self, abi::Kind::Action);
  return a && a->error.present ? abi::Issue(abi::Kind::Error, &a->error) : 0;
}
char* urnet_client_session_error_get_message(uint64_t self) {
  const auto* e = abi::Get<FakeError>(self, abi::Kind::Error);
  return e ? abi::Copy(e->value.message) : nullptr;
}
bool urnet_client_session_error_get_retryable(uint64_t self) {
  const auto* e = abi::Get<FakeError>(self, abi::Kind::Error);
  return e && e->value.retryable;
}
bool urnet_client_session_error_get_sign_in_required(uint64_t self) {
  const auto* e = abi::Get<FakeError>(self, abi::Kind::Error);
  return e && e->value.signInRequired;
}
bool urnet_client_session_error_get_session_revoked(uint64_t self) {
  const auto* e = abi::Get<FakeError>(self, abi::Kind::Error);
  return e && e->value.sessionRevoked;
}
bool urnet_client_session_error_get_unsupported(uint64_t self) {
  const auto* e = abi::Get<FakeError>(self, abi::Kind::Error);
  return e && e->value.unsupported;
}

}  // extern "C"
#endif

namespace {

// A FakeSnapshot holding `snapshot`, field for field.
FakeSnapshot FakeOf(const ss::Snapshot& snapshot) {
  FakeSnapshot fake;
  const auto fakeSessions = [](const std::vector<ss::Session>& sessions) {
    FakeList<FakeSession> list;
    for (const auto& session : sessions) {
      FakeSession s;
      s.sessionId = session.sessionId;
      s.current = session.current;
      s.kind = session.kind;
      s.createTime = session.createTimeMillis;
      if (session.lastUsed) {
        s.lastUsed.present = true;
        s.lastUsed.value = *session.lastUsed;
      }
      list.values.push_back(s);
    }
    return list;
  };
  fake.sessions = fakeSessions(snapshot.sessions);
  fake.sessionCount = snapshot.sessionCount;
  fake.sessionsHasMore = snapshot.sessionsHasMore;
  for (const auto& group : snapshot.groups) {
    FakeGroup g;
    g.kind = group.kind;
    g.count = group.count;
    g.expanded = group.expanded;
    g.sessions = fakeSessions(group.sessions);
    g.hasMore = group.hasMore;
    fake.groups.values.push_back(g);
  }
  fake.otherSessionCount = snapshot.otherSessionCount;
  fake.truncated = snapshot.truncated;
  const auto fakeError = [](const std::optional<ss::Error>& error) {
    FakeError e;
    if (error) {
      e.present = true;
      e.value = *error;
    }
    return e;
  };
  const auto fakeAction = [&](const ss::Action& action) {
    FakeAction a;
    a.present = true;
    a.sessionId = action.sessionId;
    a.loading = action.loading;
    a.pending = action.pending;
    a.error = fakeError(action.error);
    return a;
  };
  fake.currentSessionId = snapshot.currentSessionId;
  fake.legacyCoverage = snapshot.legacyCoverage;
  fake.loaded = snapshot.loaded;
  fake.loading = snapshot.loading;
  fake.refreshing = snapshot.refreshing;
  fake.supported = snapshot.supported;
  if (snapshot.bulkAction) fake.bulkAction = fakeAction(*snapshot.bulkAction);
  for (const auto& action : snapshot.actions) fake.actions.values.push_back(fakeAction(action));
  fake.error = fakeError(snapshot.error);
  return fake;
}

// Every field of a snapshot the readers can carry, nil and set.
ss::Snapshot RichSnapshot() {
  ss::Snapshot snapshot =
      Loaded({MakeSession(kCurrentId, true, "google", kNowMillis - 6 * kDay,
                          Used("windows", "2026.10.9-1", 5 * kMinute)),
              MakeSession(kOtherId, false, "legacy", 0, std::nullopt),
              MakeSession(kThirdId, false, "password", kNowMillis - 40 * kDay,
                          Used("android", "", 3 * kHour, "", "", "Germany", "de"))});
  snapshot.legacyCoverage = "partial";
  snapshot.refreshing = true;
  snapshot.bulkAction = MakeAction("", false, true);
  snapshot.actions = {MakeAction(kOtherId, true, false),
                      MakeAction(kThirdId, false, false, MakeError(true, false, false))};
  snapshot.error = MakeError(false, true, false, /*sessionRevoked=*/true);
  // more sign-ins than shown, an open group with more rows than shown, a
  // collapsed one, and counts the controller says are lower bounds
  snapshot.sessionCount = 51;
  snapshot.sessionsHasMore = true;
  snapshot.groups = {
      MakeGroup(ss::kGroupHostedProxies, 1204, /*expanded=*/true,
                {MakeSession(kProxyId, false, "hosted_proxy", kNowMillis - kDay,
                             Used("server", "", kMinute, "", "", "Germany", "de"))},
                /*hasMore=*/true),
      MakeGroup(ss::kGroupApiClients, 3, /*expanded=*/false)};
  snapshot.otherSessionCount = 53;
  snapshot.truncated = true;
  return snapshot;
}

void TestRelativeTime() {
  // the buckets, at every boundary
  const struct {
    int64_t agoMillis;
    rt::Span want;
    const char* what;
  } cases[] = {
      {0, {rt::Unit::Now, 0}, "the same instant is now"},
      {4 * kSecond + 999, {rt::Unit::Now, 0}, "4.999s is still now"},
      {5 * kSecond, {rt::Unit::Seconds, 5}, "5s is the first second count"},
      {59 * kSecond + 999, {rt::Unit::Seconds, 59}, "59.999s is 59s"},
      {kMinute, {rt::Unit::Minutes, 1}, "60s is 1m"},
      {59 * kMinute + 59 * kSecond, {rt::Unit::Minutes, 59}, "59m59s is 59m"},
      {kHour, {rt::Unit::Hours, 1}, "60m is 1h"},
      {23 * kHour + 59 * kMinute, {rt::Unit::Hours, 23}, "23h59m is 23h"},
      {kDay, {rt::Unit::Days, 1}, "24h is 1d"},
      {6 * kDay + 23 * kHour, {rt::Unit::Days, 6}, "6d23h is 6d"},
      {7 * kDay - kSecond, {rt::Unit::Days, 6}, "a second short of a week is still 6d"},
      {7 * kDay, {rt::Unit::Date, 0}, "a week is a date"},
      {400 * kDay, {rt::Unit::Date, 0}, "a year back is a date"},
      {-3 * kMinute, {rt::Unit::Now, 0}, "a time ahead of the clock (skew) is now"},
  };
  for (const auto& c : cases) {
    const rt::Span got = rt::SpanFor(kNowMillis - c.agoMillis, kNowMillis);
    Check(got == c.want, std::string(c.what) + ": got unit " +
                             std::to_string(static_cast<int>(got.unit)) + " count " +
                             std::to_string(got.count));
  }
  CheckText("now", rt::KeyFor(rt::Unit::Now), "now's key");
  CheckText("seconds_ago_abbrev", rt::KeyFor(rt::Unit::Seconds), "seconds' key");
  CheckText("minutes_ago_abbrev", rt::KeyFor(rt::Unit::Minutes), "minutes' key");
  CheckText("hours_ago_abbrev", rt::KeyFor(rt::Unit::Hours), "hours' key");
  CheckText("days_ago_abbrev", rt::KeyFor(rt::Unit::Days), "days' key");
  CheckText("", rt::KeyFor(rt::Unit::Date), "a date has no key: the platform formats it");

  // the words, through RelativeTime's composition
  CheckText("now", FakeRelative(kNowMillis - 2 * kSecond), "2s ago reads now");
  CheckText("12s ago", FakeRelative(kNowMillis - 12 * kSecond), "seconds");
  CheckText("3m ago", FakeRelative(kNowMillis - 3 * kMinute - 10 * kSecond), "minutes");
  CheckText("2h ago", FakeRelative(kNowMillis - 2 * kHour), "hours");
  CheckText("6d ago", FakeRelative(kNowMillis - 6 * kDay - kHour), "days, up to a week");
  CheckText(FakeDate(kNowMillis - 7 * kDay), FakeRelative(kNowMillis - 7 * kDay),
            "from a week on, the localized date of that time");
}

void TestLabels() {
  const struct {
    const char* deviceType;
    const char* label;
    ss::DeviceGlyph glyph;
    const wchar_t* path;
  } devices[] = {
      {"android", "Android", ss::DeviceGlyph::Android, urnw::glyph::kDeviceAndroidPath},
      {"ios", "iOS", ss::DeviceGlyph::Apple, urnw::glyph::kDeviceApplePath},
      {"macos", "macOS", ss::DeviceGlyph::Apple, urnw::glyph::kDeviceApplePath},
      {"windows", "Windows", ss::DeviceGlyph::Windows, urnw::glyph::kDeviceWindowsPath},
      {"linux", "Linux", ss::DeviceGlyph::Linux, urnw::glyph::kDeviceLinuxPath},
      {"web", "Web", ss::DeviceGlyph::Web, urnw::glyph::kDeviceWebPath},
      // the browser extension's own sign-in, the sdk's device kind
      {"extension", "Browser extension", ss::DeviceGlyph::Web, urnw::glyph::kDeviceWebPath},
      {"cli", "Command line", ss::DeviceGlyph::Cli, urnw::glyph::kDeviceCliPath},
      {"server", "Server", ss::DeviceGlyph::Server, urnw::glyph::kDeviceServerPath},
      {"unknown", "Unknown device", ss::DeviceGlyph::Unknown, urnw::glyph::kDeviceUnknownPath},
      {"", "Unknown device", ss::DeviceGlyph::Unknown, urnw::glyph::kDeviceUnknownPath},
      {"toaster", "Unknown device", ss::DeviceGlyph::Unknown, urnw::glyph::kDeviceUnknownPath},
      {"Windows", "Unknown device", ss::DeviceGlyph::Unknown, urnw::glyph::kDeviceUnknownPath},
  };
  for (const auto& d : devices) {
    const std::string what = std::string("device type \"") + d.deviceType + "\"";
    CheckText(d.label, English(ss::DeviceLabelKey(d.deviceType)), what + ": label");
    Check(ss::DeviceGlyphFor(d.deviceType) == d.glyph, what + ": logo");
    Check(ss::GlyphPath(ss::DeviceGlyphFor(d.deviceType)) == d.path, what + ": logo path");
  }
  // the account row's glyph is its own, not a device's
  Check(std::wstring_view(urnw::glyph::kSessionFaceProfilePath).starts_with(L"M13 1C8.4 1"),
        "the Sessions row's head-outline path");

  const struct {
    const char* kind;
    const char* label;  // "" is omitted
  } kinds[] = {
      {"password", "Password"},
      {"verify", "Verification code"},
      {"apple", "Apple"},
      {"google", "Google"},
      {"microsoft", "Microsoft"},
      // a session signed in with X (auth_jwt_type x)
      {"x", "X"},
      // the kind is the server's lowercase name: another spelling is unknown
      {"X", ""},
      {"sso", "Single sign-on"},
      {"wallet", "Wallet"},
      {"seedphrase", "Recovery phrase"},
      {"signup", "New account"},
      {"auth_code", "Auth code"},
      {"device_adopt", "Device pairing"},
      {"api_key_client", "API key"},
      {"legacy", ""},
      {"legacy_proxy", ""},
      {"", ""},
      {"magic_link", ""},
  };
  for (const auto& k : kinds) {
    const char* key = ss::KindLabelKey(k.kind);
    CheckText(k.label, *key ? English(key) : std::string(),
              std::string("kind \"") + k.kind + "\": method label");
  }

  CheckText("01a1f3c2", ss::ShortId(kCurrentId), "the short id is the first 8 characters");
  CheckText("abc", ss::ShortId("abc"), "a shorter id is shown whole");
  CheckText("", ss::ShortId(""), "no id, nothing");

  CheckText("Chicago, Illinois, United States", ss::PlaceText(Used("web", "", 0)), "the place");
  CheckText("Illinois, United States", ss::PlaceText(Used("web", "", 0, "", "Illinois")),
            "a missing city is left out");
  CheckText("Germany", ss::PlaceText(Used("web", "", 0, "", "", "Germany", "de")), "country only");
  CheckText("", ss::PlaceText(Used("web", "", 0, "", "", "", "")), "no location at all");
}

// The rows read the sdk's device kind, which names the browser extension, and
// the device type from an sdk without it.
void TestDeviceKind() {
  FakeLastUsed extension;
  extension.present = true;
  extension.value.deviceType = "web";
  extension.deviceKind = "extension";
  auto read = ss::LastUsedFrom(extension);
  Check(read && read->deviceType == "extension", "the sdk's device kind names the browser extension");
  CheckText("Browser extension", English(ss::DeviceLabelKey(read->deviceType)), "the extension's label");
  FakeLastUsed older;
  older.present = true;
  older.value.deviceType = "web";
  read = ss::LastUsedFrom(older);
  Check(read && read->deviceType == "web", "an sdk without the kind keeps the device type");
}

void TestCircleColor() {
  // the sdk colours any string, the empty one too, which is why an empty code
  // must not reach it
  std::vector<std::string> asked;
  const auto colorHex = [&asked](const std::string& code) {
    asked.push_back(code);
    if (code == "us") return std::string("3cdd67");
    if (code == "de") return std::string("#DD4F3C");
    if (code.empty()) return std::string("0a0b0c");
    return std::string("not a colour");
  };
  Check(ss::CircleColorFor("us", colorHex) == ss::Rgb{0x3c, 0xdd, 0x67}, "the sdk's colour");
  Check(ss::CircleColorFor("de", colorHex) == ss::Rgb{0xdd, 0x4f, 0x3c},
        "a leading # and upper case parse");
  Check(ss::CircleColorFor("zz", colorHex) == ss::kUnknownCountryRgb,
        "a colour that does not parse is the unknown-country colour");
  const size_t before = asked.size();
  Check(ss::CircleColorFor("", colorHex) == ss::kUnknownCountryRgb,
        "an empty code is the unknown-country colour");
  CheckEq(static_cast<int64_t>(before), static_cast<int64_t>(asked.size()),
          "an empty code does not ask the sdk");
  Check(ss::kUnknownCountryRgb == ss::Rgb{0x00, 0x99, 0xFF}, "the globe's neutral blue");
}

void TestRows() {
  const ss::Text text = EnglishText();
  const int64_t created = kNowMillis - 6 * kDay;
  const ss::Snapshot snapshot = Loaded(
      {MakeSession(kCurrentId, true, "google", created,
                   Used("windows", "2026.10.9-101", 5 * kMinute + 7 * kSecond)),
       MakeSession(kOtherId, false, "legacy", 0, std::nullopt),
       MakeSession(kThirdId, false, "password", kNowMillis - 40 * kDay,
                   Used("android", "", 9 * kDay, "", "", "Germany", "de"))});
  const ss::View view = ss::ViewFor(snapshot, text);
  Check(view.body == ss::Body::Rows, "a loaded list shows its rows");
  if (view.rows.size() != 3) {
    Check(false, "three sessions, three rows");
    return;
  }

  // the current session, everything known
  const ss::Row& current = view.rows[0];
  CheckText(kCurrentId, current.sessionId, "the row keeps the whole id for the copy");
  Check(current.current, "the current session is tagged This session");
  Check(current.glyph == ss::DeviceGlyph::Windows, "the windows logo");
  CheckText("us", current.countryCode, "the circle's country");
  CheckText("Windows", current.device, "the device label");
  CheckText("Windows \xC2\xB7 2026.10.9-101", current.line1, "line 1: device and version");
  CheckText("Windows, 2026.10.9-101", current.line1Spoken,
            "line 1 is read with a pause, not a dot");
  CheckText("Chicago, Illinois, United States \xC2\xB7 Last used 5m ago", current.line2,
            "line 2: place and the relative last use");
  const int64_t usedMillis = (kNowMillis - 5 * kMinute - 7 * kSecond) / 1000 * 1000;
  CheckText("Chicago, Illinois, United States, Last used " + FakeDateTime(usedMillis),
            current.line2Spoken, "line 2 is read with the full date and time, in milliseconds");
  CheckText("Signed in " + FakeDate(created) + " \xC2\xB7 Google \xC2\xB7 ID 01a1f3c2",
            current.line3, "line 3: signed in, method, short id");
  CheckText("Signed in " + FakeDateTime(created) + ", Google, ID 01a1f3c2", current.line3Spoken,
            "line 3 is read with the full date and time");
  CheckText("01a1f3c2", current.shortId, "the short id");
  CheckText("ID 01a1f3c2", current.idText, "what the copy button's id is");
  CheckText("Sign out Windows", current.signOutName, "the sign-out action's name");
  Check(current.action == ss::ActionState::Idle, "no action: Sign out is offered");

  // no last use known: unknown device, no version, no place, legacy method
  const ss::Row& legacy = view.rows[1];
  Check(!legacy.current, "another session is not tagged");
  Check(legacy.glyph == ss::DeviceGlyph::Unknown, "a nil LastUsed draws the unknown logo");
  CheckText("", legacy.countryCode, "a nil LastUsed has no country: the unknown colour");
  CheckText("Unknown device", legacy.line1, "line 1 without a version");
  CheckText("Unknown device", legacy.line1Spoken, "and read without one");
  CheckText("Last use unavailable", legacy.line2, "line 2 says the last use is unknown");
  CheckText("Last use unavailable", legacy.line2Spoken, "and is read the same");
  CheckText("ID 02b2e4d3", legacy.line3, "a legacy kind omits its method; no create time");
  CheckText("", legacy.place, "no place");

  // last used more than a week ago, no app version, country only
  const ss::Row& old = view.rows[2];
  CheckText("Android", old.line1, "an empty app version is left out");
  CheckText("Germany \xC2\xB7 Last used " + FakeDate((kNowMillis - 9 * kDay) / 1000 * 1000),
            old.line2, "a last use over a week ago is a date");
  CheckText("Germany", old.place, "the place is the country alone");
  CheckText("Signed in " + FakeDate(kNowMillis - 40 * kDay) +
                " \xC2\xB7 Password \xC2\xB7 ID 03c3f5e4",
            old.line3, "password method");

  // the current session found by id when the flag is not set
  ss::Snapshot byId = snapshot;
  byId.sessions[0].current = false;
  Check(ss::ViewFor(byId, text).rows[0].current, "the snapshot's current id marks the row");

  // long strings are carried whole: the page trims, the screen reader reads all
  const std::string longCity(120, 'x');
  const std::string longVersion = "2026.10.9-" + std::string(80, '9');
  const ss::Row longRow = ss::RowFor(
      MakeSession(kOtherId, false, "sso", created, Used("linux", longVersion, kHour, longCity)),
      snapshot, text);
  CheckText("Linux \xC2\xB7 " + longVersion, longRow.line1, "a long version is kept whole");
  Check(longRow.line2.starts_with(longCity + ", Illinois"), "a long city is kept whole");
  CheckText("Single sign-on", longRow.line3.substr(longRow.line3.find(" \xC2\xB7 ") + 4, 14),
            "the sso method label");

  // a last use the server stamped 0 is not 1970
  ss::LastUsed zero = Used("web", "1.0", 0);
  zero.unixTime = 0;
  const ss::Row unstamped =
      ss::RowFor(MakeSession(kOtherId, false, "", created, zero), snapshot, text);
  CheckText("Chicago, Illinois, United States \xC2\xB7 Last use unavailable", unstamped.line2,
            "no time: the place, and the last use unavailable");
}

void TestStates() {
  const ss::Text text = EnglishText();
  const auto body = [&](const ss::Snapshot& snapshot) { return ss::ViewFor(snapshot, text).body; };

  ss::Snapshot never;  // before the first snapshot lands
  Check(body(never) == ss::Body::Progress, "never loaded: progress");
  ss::Snapshot loading;
  loading.loading = true;
  Check(body(loading) == ss::Body::Progress, "the first load running: progress");

  ss::Snapshot failed;
  failed.error = MakeError(true, false, false);
  Check(body(failed) == ss::Body::LoadFailed, "the first load failed: Couldn't load + Try again");
  ss::Snapshot nonRetryable;
  nonRetryable.error = MakeError(false, false, false);
  Check(body(nonRetryable) == ss::Body::LoadFailed, "a non-retryable first failure too");
  ss::Snapshot retrying = failed;
  retrying.loading = true;
  Check(body(retrying) == ss::Body::Progress, "Try again shows progress while it runs");

  ss::Snapshot unsupported;
  unsupported.supported = false;
  unsupported.error = MakeError(false, false, true);
  Check(body(unsupported) == ss::Body::Unsupported, "no sessions route: unsupported");
  ss::Snapshot unsupportedFlagOnly;
  unsupportedFlagOnly.supported = false;
  Check(body(unsupportedFlagOnly) == ss::Body::Unsupported, "Supported == false alone");

  // sign-in required (§5): the screen's own words, which name no cause, and
  // the remote sign-out's only with the controller's trusted cause
  ss::Snapshot signIn = Loaded({MakeSession(kCurrentId, true, "google", 1, std::nullopt)});
  signIn.error = MakeError(false, true, false);
  const ss::View signInView = ss::ViewFor(signIn, text);
  Check(signInView.body == ss::Body::SignInRequired, "sign-in required wins over a loaded list");
  Check(!signInView.signedOutRemotely, "a rejection without the trusted cause names none");
  CheckText("Sign in again to manage sessions.",
            English(ss::SignInRequiredKey(signInView.signedOutRemotely)),
            "sign-in required shows the sessions screen's sign-in words");
  ss::Snapshot signInFirst;
  signInFirst.error = MakeError(false, true, false);
  Check(body(signInFirst) == ss::Body::SignInRequired,
        "sign-in required before anything loaded is not a failed load");
  ss::Snapshot revoked = signIn;
  revoked.error = MakeError(false, true, false, /*sessionRevoked=*/true);
  const ss::View revokedView = ss::ViewFor(revoked, text);
  Check(revokedView.body == ss::Body::SignInRequired && revokedView.signedOutRemotely,
        "the controller's trusted cause: signed out from another device");
  CheckText("This session was signed out from another device.",
            English(ss::SignInRequiredKey(revokedView.signedOutRemotely)),
            "the remote sign-out's words, only with the trusted cause");
  ss::Snapshot causeAlone = signIn;
  causeAlone.error = MakeError(true, false, false, /*sessionRevoked=*/true);
  const ss::View causeAloneView = ss::ViewFor(causeAlone, text);
  Check(causeAloneView.body == ss::Body::Rows && !causeAloneView.signedOutRemotely,
        "the cause without sign-in required changes nothing");

  ss::Snapshot empty = Loaded({});
  const ss::View emptyView = ss::ViewFor(empty, text);
  Check(emptyView.body == ss::Body::Empty, "loaded and empty: No active sessions");
  Check(!emptyView.bulkShown, "no rows, no bulk sign-out");
  Check(!emptyView.lastUsedHelp, "no rows, no Last used note");
  Check(!emptyView.legacyNote, "complete coverage: no legacy note");
  empty.legacyCoverage = "partial";
  Check(ss::ViewFor(empty, text).legacyNote, "partial coverage: the legacy note, even when empty");

  ss::Snapshot refreshing = Loaded({MakeSession(kCurrentId, true, "google", 1, std::nullopt)});
  refreshing.refreshing = true;
  const ss::View refreshingView = ss::ViewFor(refreshing, text);
  Check(refreshingView.body == ss::Body::Rows && refreshingView.refreshing,
        "a refresh keeps the rows and shows the indicator");
  Check(refreshingView.lastUsedHelp, "rows carry the Last used note");
  Check(!refreshingView.refreshFailed, "no error, no notice");

  ss::Snapshot refreshFailed = refreshing;
  refreshFailed.refreshing = false;
  refreshFailed.error = MakeError(true, false, false);
  const ss::View refreshFailedView = ss::ViewFor(refreshFailed, text);
  Check(refreshFailedView.body == ss::Body::Rows && refreshFailedView.refreshFailed,
        "a failed refresh keeps the rows with the notice");
  CheckEq(1, static_cast<int64_t>(refreshFailedView.rows.size()), "the last list stays");
}

void TestActions() {
  const ss::Text text = EnglishText();
  const auto current = MakeSession(kCurrentId, true, "google", 1, Used("windows", "1", kMinute));
  const auto other = MakeSession(kOtherId, false, "password", 1, Used("android", "2", kHour));
  const auto third = MakeSession(kThirdId, false, "", 1, std::nullopt);

  // the bulk button: a current session and at least one other
  Check(!ss::ViewFor(Loaded({current}), text).bulkShown, "the current session alone: no bulk");
  ss::Snapshot othersOnly = Loaded({other, third});
  othersOnly.currentSessionId.clear();
  Check(!ss::ViewFor(othersOnly, text).bulkShown, "no current session: no bulk");
  Check(ss::ViewFor(Loaded({current, other}), text).bulkShown, "current and another: bulk");

  // row states: loading and 202 pending show progress until the snapshot drops
  // the row; an error offers Sign out again; the other rows are untouched
  ss::Snapshot acting = Loaded({current, other, third});
  acting.actions = {MakeAction(kOtherId, true, false),
                    MakeAction(kThirdId, false, false, MakeError(true, false, false))};
  ss::View view = ss::ViewFor(acting, text);
  Check(view.rows[0].action == ss::ActionState::Idle, "a row with no action is idle");
  Check(view.rows[1].action == ss::ActionState::Pending, "a request out: Signing out…");
  Check(view.rows[2].action == ss::ActionState::Failed, "an error: Couldn't sign out");
  acting.actions[0] = MakeAction(kOtherId, false, true);
  Check(ss::ViewFor(acting, text).rows[1].action == ss::ActionState::Pending,
        "a 202 stays pending until enforcement is confirmed");
  acting.actions[0] = MakeAction(kOtherId, false, true, MakeError(true, false, false));
  Check(ss::ViewFor(acting, text).rows[1].action == ss::ActionState::Pending,
        "a retryable status error while pending is still pending");
  // the controller drops a confirmed row from its next snapshot
  acting.sessions = {current, third};
  acting.actions = {MakeAction(kOtherId, false, false)};
  view = ss::ViewFor(acting, text);
  CheckEq(2, static_cast<int64_t>(view.rows.size()), "the confirmed row is gone");

  // the bulk button's states
  ss::Snapshot bulk = Loaded({current, other});
  bulk.bulkAction = MakeAction("", true, false);
  Check(ss::ViewFor(bulk, text).bulk == ss::ActionState::Pending, "bulk loading");
  bulk.bulkAction = MakeAction("", false, true);
  Check(ss::ViewFor(bulk, text).bulk == ss::ActionState::Pending, "bulk pending");
  bulk.bulkAction = MakeAction("", false, false, MakeError(false, false, false));
  const ss::View bulkFailed = ss::ViewFor(bulk, text);
  Check(bulkFailed.bulk == ss::ActionState::Failed, "bulk failed");
  Check(bulkFailed.bulkShown, "a failed bulk sign-out keeps its button");
  // under the button: the bulk failure's own words, not a row's or a generic
  // error; the button is not pending, so it is enabled for a retry
  CheckText("Couldn't sign out the other sessions. Try again.",
            English(ss::ActionFailedKey(/*bulk=*/true)),
            "a failed bulk sign-out says so under its button");
  CheckText("Couldn't sign out this session. Try again.",
            English(ss::ActionFailedKey(/*bulk=*/false)), "a row's failure keeps its words");
  bulk.bulkAction = MakeAction("", false, false, MakeError(true, false, false));
  Check(ss::ViewFor(bulk, text).bulk == ss::ActionState::Failed,
        "a failed bulk sign-out the controller no longer retries is offered again, whatever its "
        "error's flags");
  bulk.bulkAction = MakeAction("", false, false);
  Check(ss::ViewFor(bulk, text).bulk == ss::ActionState::Idle, "bulk done");
  Check(ss::ActionStateFor(std::nullopt) == ss::ActionState::Idle, "no bulk action yet");

  // the confirmations
  const ss::View confirmView = ss::ViewFor(Loaded({current, other, third}), text);
  const ss::Confirmation self = ss::ConfirmationFor(confirmView.rows[0], text);
  CheckText("Sign out this session?", self.title, "the confirmation title");
  CheckText("This is the session you're using. This app will be signed out.", self.body,
            "the current session warns this app signs out");
  CheckText("Android in Chicago, Illinois, United States will be signed out.",
            ss::ConfirmationFor(confirmView.rows[1], text).body,
            "another session is named with its place");
  CheckText("Unknown device will be signed out.",
            ss::ConfirmationFor(confirmView.rows[2], text).body, "no place, the device alone");
  const ss::Confirmation others = ss::BulkConfirmationFor(confirmView, text);
  CheckText("Sign out all other sessions?", others.title, "the bulk title");
  Check(others.body.starts_with("Every other session in this list will be signed out.") &&
            others.body.find("all devices") == std::string::npos,
        "the bulk body, which never claims every device is signed out");
  CheckText(English("sessions_confirm_others_body"), others.body,
            "with no hosted proxies listed, the plain bulk body");
}

// The sessions at scale (the sdk's groups): the device sign-ins' Show more,
// every kind's heading and row label, the count's grouping and "+", rows only
// while a group is open, its Show more, the hosted proxy's confirmation, the
// bulk sign-out by the controller's count and its body, and the empty state.
void TestGroups() {
  const ss::Text text = EnglishText();
  const auto current =
      MakeSession(kCurrentId, true, "google", kNowMillis - kDay, Used("windows", "1", kMinute));
  const auto other = MakeSession(kOtherId, false, "password", 1, Used("android", "2", kHour));
  const auto proxy =
      MakeSession(kProxyId, false, "hosted_proxy", kNowMillis - 2 * kDay,
                  Used("server", "2026.11.17-1", 3 * kHour, "", "", "Germany", "de"));
  const auto apiClient = MakeSession(kApiClientId, false, "api_key_client", 0, std::nullopt);

  // the device sign-ins' Show more is the controller's
  ss::Snapshot more = Loaded({current, other});
  more.sessionCount = 120;
  more.sessionsHasMore = true;
  Check(ss::ViewFor(more, text).showMore, "more sign-ins than shown: Show more");
  more.sessionsHasMore = false;
  Check(!ss::ViewFor(more, text).showMore, "every sign-in shown: no Show more");

  // every kind's heading and row label; a kind this build does not know is
  // another client's
  const struct {
    const char* kind;
    const char* heading;
    const char* label;
  } kinds[] = {
      {ss::kGroupHostedProxies, "Hosted proxies (1,204)", "Hosted proxy"},
      {ss::kGroupApiClients, "API clients (1,204)", "API client"},
      {ss::kGroupPairedDevices, "Paired devices (1,204)", "Paired device"},
      {ss::kGroupOtherClients, "Other clients (1,204)", "Other client"},
      {"a_kind_from_a_newer_sdk", "Other clients (1,204)", "Other client"},
  };
  for (const auto& k : kinds) {
    const std::string what = std::string("group \"") + k.kind + "\"";
    ss::Snapshot snapshot = Loaded({current});
    snapshot.groups = {MakeGroup(k.kind, 1204, /*expanded=*/true, {apiClient})};
    const ss::View view = ss::ViewFor(snapshot, text);
    if (view.groups.size() != 1 || view.groups[0].rows.size() != 1) {
      Check(false, what + ": one group, one row");
      continue;
    }
    const ss::GroupView& group = view.groups[0];
    CheckText(k.kind, group.kind, what + ": its kind, for SetGroupExpanded");
    CheckText(k.heading, group.label, what + ": the heading, its count grouped");
    const ss::Row& row = group.rows[0];
    CheckText(k.label, row.device, what + ": the row's label in place of the device's");
    CheckText(k.label, row.line1, what + ": line 1, no version known");
    CheckText(std::string("Sign out ") + k.label, row.signOutName,
              what + ": the sign-out's name, by the row's label");
    CheckText(k.kind, row.group, what + ": the row knows its group");
    Check(!row.current, what + ": a client's session is never this session");
  }

  // the count: the user's grouping, and "+" while the list was truncated
  ss::Snapshot counted = Loaded({current});
  counted.groups = {MakeGroup(ss::kGroupHostedProxies, 10000, /*expanded=*/false),
                    MakeGroup(ss::kGroupApiClients, 7, /*expanded=*/false)};
  CheckText("Hosted proxies (10,000)", ss::ViewFor(counted, text).groups[0].label,
            "a count in the user's grouping");
  counted.truncated = true;
  const ss::View truncated = ss::ViewFor(counted, text);
  CheckText("Hosted proxies (10,000+)", truncated.groups[0].label,
            "a truncated list's count is a lower bound: 10,000+");
  CheckText("API clients (7+)", truncated.groups[1].label, "every group's count, while truncated");
  CheckText("7+", ss::CountText(7, true, text), "the count text");
  CheckText("1,204", ss::CountText(1204, false, text), "the count text, whole");

  // collapsed: the heading alone; open: its rows (the same row as a sign-in,
  // named for its client) and its Show more
  ss::Snapshot grouped = Loaded({current});
  grouped.groups = {MakeGroup(ss::kGroupHostedProxies, 2, /*expanded=*/false),
                    MakeGroup(ss::kGroupApiClients, 60, /*expanded=*/true, {apiClient},
                              /*hasMore=*/true)};
  grouped.otherSessionCount = 60;
  ss::View view = ss::ViewFor(grouped, text);
  if (view.groups.size() != 2) {
    Check(false, "two groups, in the controller's order");
    return;
  }
  Check(view.body == ss::Body::Rows, "a list with groups shows its rows");
  CheckText(ss::kGroupHostedProxies, view.groups[0].kind, "the controller's order, first");
  CheckText(ss::kGroupApiClients, view.groups[1].kind, "the controller's order, second");
  Check(!view.groups[0].expanded && view.groups[0].rows.empty() && !view.groups[0].showMore,
        "a collapsed group: its heading alone");
  Check(view.groups[1].expanded && view.groups[1].rows.size() == 1 && view.groups[1].showMore,
        "an open group: its rows and Show more");
  CheckEq(1, static_cast<int64_t>(view.rows.size()), "the device sign-ins stay as they are");
  // a collapsed group's rows are not shown, should a snapshot carry any
  ss::Snapshot stray = grouped;
  stray.groups[0].sessions = {proxy};
  Check(ss::ViewFor(stray, text).groups[0].rows.empty(), "a collapsed group shows no rows");
  grouped.groups[1].hasMore = false;
  Check(!ss::ViewFor(grouped, text).groups[1].showMore, "every row of an open group: no Show more");

  // a hosted proxy's row: its label, its version, the device's logo and its
  // country, and its confirmation says the proxy stops working
  ss::Snapshot proxies = Loaded({current});
  proxies.groups = {MakeGroup(ss::kGroupHostedProxies, 1, /*expanded=*/true, {proxy})};
  const ss::View proxyView = ss::ViewFor(proxies, text);
  const ss::Row& proxyRow = proxyView.groups[0].rows[0];
  CheckText("Hosted proxy \xC2\xB7 2026.11.17-1", proxyRow.line1,
            "a group's row keeps the app version after its label");
  Check(proxyRow.glyph == ss::DeviceGlyph::Server, "the logo is the device type's");
  CheckText("de", proxyRow.countryCode, "the circle is the session's country");
  CheckText("Germany \xC2\xB7 Last used 3h ago", proxyRow.line2, "line 2 as a sign-in's");
  const ss::Confirmation proxyConfirmation = ss::ConfirmationFor(proxyRow, text);
  CheckText("Sign out this session?", proxyConfirmation.title, "the hosted proxy's title");
  CheckText("This hosted proxy will stop working. Create a new one to replace it.",
            proxyConfirmation.body, "the hosted proxy's confirmation body");
  // another group's row: the device-style body, with its label as {device}
  const ss::View apiView = ss::ViewFor(grouped, text);
  CheckText("API client will be signed out.",
            ss::ConfirmationFor(apiView.groups[1].rows[0], text).body,
            "an API client's body, named by its label");
  // a group row's action is the session's, as a sign-in's
  ss::Snapshot acting = proxies;
  acting.actions = {MakeAction(kProxyId, false, true)};
  Check(ss::ViewFor(acting, text).groups[0].rows[0].action == ss::ActionState::Pending,
        "a group row's pending sign-out");
  acting.actions = {MakeAction(kProxyId, false, false, MakeError(true, false, false))};
  Check(ss::ViewFor(acting, text).groups[0].rows[0].action == ss::ActionState::Failed,
        "a group row's failed sign-out");
  // the confirmation finds a group's row as it finds a sign-in's
  const ss::Row* found = ss::FindRow(proxyView, kProxyId);
  Check(found && found->group == ss::kGroupHostedProxies, "a group's row is found");
  const ss::Row* foundCurrent = ss::FindRow(proxyView, kCurrentId);
  Check(foundCurrent && foundCurrent->current, "a sign-in's row is found");
  Check(ss::FindRow(proxyView, kOtherId) == nullptr, "a row not shown is not found");

  // "Sign out all other sessions": a current session and the controller's
  // count of the sessions it signs out, which leaves the hosted proxies out
  ss::Snapshot onlyProxies = Loaded({current});
  onlyProxies.groups = {MakeGroup(ss::kGroupHostedProxies, 3, /*expanded=*/false)};
  Check(!ss::ViewFor(onlyProxies, text).bulkShown,
        "this session and hosted proxies alone: no bulk, it would sign nothing out");
  ss::Snapshot apiClients = Loaded({current});
  apiClients.groups = {MakeGroup(ss::kGroupApiClients, 2, /*expanded=*/false)};
  apiClients.otherSessionCount = 2;
  Check(ss::ViewFor(apiClients, text).bulkShown,
        "this session and API clients: bulk, though no other row is shown");
  apiClients.currentSessionId.clear();
  apiClients.sessions[0].current = false;
  Check(!ss::ViewFor(apiClients, text).bulkShown, "no current session: no bulk, whatever the count");

  // its body: hosted proxies stay when the list has any
  ss::Snapshot mixed = Loaded({current, other});
  mixed.groups = {MakeGroup(ss::kGroupHostedProxies, 3, /*expanded=*/false)};
  const ss::View mixedView = ss::ViewFor(mixed, text);
  Check(mixedView.bulkShown && mixedView.bulkKeepsProxies, "the bulk keeps the hosted proxies");
  CheckText(
      "Every other session in this list will be signed out, except hosted proxies. This "
      "session stays signed in. Anyone who knows your sign-in details can still sign in again.",
      ss::BulkConfirmationFor(mixedView, text).body, "the bulk body says hosted proxies stay");
  Check(!ss::ViewFor(Loaded({current, other}), text).bulkKeepsProxies,
        "no hosted proxies listed: the plain body");

  // empty: no device sign-in and no group
  ss::Snapshot none = Loaded({});
  Check(ss::ViewFor(none, text).body == ss::Body::Empty, "nothing at all: No active sessions");
  none.groups = {MakeGroup(ss::kGroupPairedDevices, 1, /*expanded=*/false)};
  const ss::View groupsOnly = ss::ViewFor(none, text);
  Check(groupsOnly.body == ss::Body::Rows && groupsOnly.rows.empty() &&
            groupsOnly.groups.size() == 1,
        "no device sign-in but a group: the group, not No active sessions");
  ss::Snapshot uncounted = Loaded({current});
  uncounted.sessionCount = 0;
  Check(ss::ViewFor(uncounted, text).body == ss::Body::Rows,
        "a row on screen is never hidden behind No active sessions");
}

// A sign-in the account's session cap refused (App/SessionLimitNotice.h):
// the token SdkHost hands the sign-in screens in place of the server's
// message, for every result error of the sdk's shape, and the words they
// show for it and for the client limit's tokens.
void TestSessionLimitSignIn() {
  // the sdk's result errors: an optional code and a message
  struct ResultError {
    std::optional<std::string> code;
    std::string message;
  };
  const auto errorOf = [](std::optional<std::string> code, std::string message) {
    ResultError error;
    error.code = std::move(code);
    error.message = std::move(message);
    return sl::SignInErrorOf(std::optional<ResultError>(std::move(error)));
  };
  const std::string fallback =
      "Too many active sessions. Sign out sessions you no longer use in Account > Sessions, then "
      "try again.";
  CheckText("", sl::SignInErrorOf(std::optional<ResultError>()), "no error, nothing to show");
  CheckText("", errorOf(std::nullopt, ""), "an error with no message reads as none, as before");
  CheckText("Incorrect password.", errorOf(std::nullopt, "Incorrect password."),
            "another error keeps the server's message");
  CheckText(sl::kSignInRefused, errorOf(std::string("session_limit_reached"), fallback),
            "the session cap's refusal: the token, never the sdk's English");
  CheckText(sl::kSignInRefused, errorOf(std::string("session_limit_reached"), ""),
            "the session cap's refusal, whatever its message");
  CheckText("Retention.", errorOf(std::string("session_retention_limit_reached"), "Retention."),
            "the retention limit is not the session cap: signing out frees nothing there");
  CheckText("Other.", errorOf(std::string("Session_Limit_Reached"), "Other."),
            "only the sdk's exact code");
  CheckText("Wrong account.", errorOf(std::string("wallet_mismatch"), "Wrong account."),
            "another code keeps the server's message");

  // the words
  CheckText("sessions_limit_reached_sign_in", KeyText(sl::SignInRefusalMessageKey(sl::kSignInRefused)),
            "the token's words");
  CheckText(English("sessions_limit_reached_sign_in"),
            English(sl::SignInRefusalMessageKey(sl::kSignInRefused)),
            "they send the user to a device that is signed in");
  CheckText("<none>", KeyText(sl::SignInRefusalMessageKey(fallback)),
            "the sdk's English is not the token");
  CheckText("<none>", KeyText(sl::SignInRefusalMessageKey("")), "no error is not the token");
  // either refusal token a sign-in ends with
  CheckText("sessions_limit_reached_sign_in", KeyText(sl::SignInRefusalKey(sl::kSignInRefused)),
            "the session cap's token");
  CheckText("client_limit_upgrade_message_count",
            KeyText(sl::SignInRefusalKey(urnw::clientlimit::kSignInRefusedUpgrade)),
            "the client limit's token, a plan an upgrade lifts: the free plan's body, with its limit");
  CheckText("client_limit_remove_client_message",
            KeyText(sl::SignInRefusalKey(urnw::clientlimit::kSignInRefusedRemoveClient)),
            "the client limit's token, a plan only a free slot lifts");
  CheckText("<none>", KeyText(sl::SignInRefusalKey("not_configured")),
            "any other error is no refusal");
  CheckText("<none>", KeyText(sl::SignInRefusalKey("Incorrect password.")),
            "a server's message is no refusal");
  Check(std::string_view(sl::kSignInRefused) != urnw::clientlimit::kSignInRefusedUpgrade &&
            std::string_view(sl::kSignInRefused) != urnw::clientlimit::kSignInRefusedRemoveClient,
        "the session cap's token is its own");
}

void TestFence() {
  // a snapshot read under one open applies only while that open is current
  ss::OpenFence fence;
  Check(!fence.Admits(0), "nothing open admits nothing");
  CheckEq(0, static_cast<int64_t>(fence.Current()), "nothing open is 0");
  const uint64_t first = fence.Open();
  Check(fence.Admits(first), "the open controller's snapshots apply");
  Check(fence.Current() == first, "a confirmation opened now is for this controller");
  fence.Close();
  Check(!fence.Admits(first), "a closed controller's queued snapshot is dropped");
  Check(!fence.Admits(fence.Current()), "a confirmation from a closed page signs nothing out");
  const uint64_t second = fence.Open();
  Check(second != first, "every open is a new number");
  Check(!fence.Admits(first) && fence.Admits(second),
        "after switching accounts the older controller's response cannot repaint the page");
  const uint64_t third = fence.Open();
  Check(!fence.Admits(second) && fence.Admits(third), "reopening without a close fences too");
}

// The app-wide sign-out a rejection takes, and the sign-in page's notice for
// it (AuthLogoutNotice.h), as AppController drives them: each report of a
// rejection arrives on the UI thread with the cause its listener read, and a
// report that signs the app out runs SdkHost::Logout there at once, which
// signs the app out before anything else runs.
struct FakeApp {
  al::SignedOutNotice notice;
  bool signedIn = true;
  int signOuts = 0;

  // AppController::OnAuthInvalid
  void Report(std::string_view cause) {
    if (!notice.Rejected(signedIn, cause)) return;
    ++signOuts;
    signedIn = false;
  }
  // the user's own Sign out (Settings, the account menu): SdkHost::Logout,
  // with no rejection behind it
  void SignOut() {
    ++signOuts;
    signedIn = false;
  }
  // AppController::OnAuthState(LoggedIn)
  void SignIn() {
    signedIn = true;
    notice.Clear();
  }
};

void TestSignedOutNotice() {
  // the cause the sdk reports with an AuthLogout: only the trusted
  // session-revoked cause, spelled exactly, is explained
  Check(al::NoticeFor("session_revoked") == al::Notice::SignedOutRemotely,
        "session_revoked: signed out from another device");
  for (const char* cause : {"", "Session_Revoked", "SESSION_REVOKED", "session_revoked ",
                            " session_revoked", "session_revoked\n", "session-revoked", "revoked",
                            "client_removed", "sign_in_required"}) {
    Check(al::NoticeFor(cause) == al::Notice::None,
          std::string("the cause \"") + cause + "\" shows nothing new");
  }
  CheckText("This session was signed out from another device.",
            English(al::NoticeKey(al::Notice::SignedOutRemotely)), "the sign-in page's notice");
  Check(al::NoticeFor("network_deleted") == al::Notice::NetworkDeleted, "network_deleted: the account or team is gone");
  CheckText("deleted_network_either", al::NoticeKey(al::Notice::NetworkDeleted), "and the sign-in page says so");
  Check(al::NoticeFor("network_deleted ") == al::Notice::None, "that cause too is spelled exactly");
  // a deletion confirmed here, and what the erase of this computer's copy came to
  Check(al::NoticeForErase(true, "") == al::Notice::None, "all of it is erased: nothing is left to say");
  Check(al::NoticeForErase(false, "other_member") == al::Notice::None,
        "a colleague's sidecar here keeps its own");
  Check(al::NoticeForErase(false, "deletion_unheard") == al::Notice::NotErased &&
            al::NoticeForErase(false, "") == al::Notice::NotErased,
        "anything else left something here");
  CheckText("deleted_network_failed", al::NoticeKey(al::Notice::NotErased), "and the sign-in page says that");
  Check(al::NoticeForErase(false, "erase_pending") == al::Notice::ErasePending, "an erase that goes on hasn't failed");
  CheckText("deleted_network_waits", al::NoticeKey(al::Notice::ErasePending), "and the sign-in page says when it ends");
  CheckText("", al::NoticeKey(al::Notice::None), "nothing new has no words");
  CheckText(ss::SignInRequiredKey(/*signedOutRemotely=*/true),
            al::NoticeKey(al::Notice::SignedOutRemotely),
            "the sign-in page says what a sessions screen still up says");
  {
    // the person left their Team here: the sign-in page says which, once
    al::SignedOutNotice left;
    left.Left("northwind");
    Check(left.team() == "northwind", "the Team that was left has its name");
    Check(left.Take() == al::Notice::LeftTeam, "the sign-in page says that they left it");
    Check(left.Take() == al::Notice::None, "and not again");
    CheckText("team_left", al::NoticeKey(al::Notice::LeftTeam), "in the words of that");
    // it isn't what a deletion says: the Team is still there
    Check(al::NoticeFor("network_deleted") != al::Notice::LeftTeam, "a deleted Team is not one that was left");
  }

  // Another device signed this session out while a session was up: the Api's
  // listener reports the rejection, then the device's, built on that Api,
  // reports it again (a 401 that came back over the rpc as well).
  {
    FakeApp app;
    app.Report("session_revoked");
    app.Report("session_revoked");
    CheckEq(1, app.signOuts, "the Api's and the device's reports of one rejection sign out once");
    Check(app.notice.Take() == al::Notice::SignedOutRemotely,
          "the sign-in page says this session was signed out from another device");
    Check(app.notice.Take() == al::Notice::None,
          "once: the sign-in page shown again says nothing new");
  }
  // the device's report first, should the order ever change
  {
    FakeApp app;
    app.Report("session_revoked");
    app.Report("");
    CheckEq(1, app.signOuts, "the second report signs nothing out, whichever comes first");
    Check(app.notice.Take() == al::Notice::SignedOutRemotely,
          "and a later report does not take the notice away");
  }
  // signed in with no session up: the Api's listener alone
  {
    FakeApp app;
    app.Report("session_revoked");
    CheckEq(1, app.signOuts, "the Api's report alone signs out");
    Check(app.notice.Take() == al::Notice::SignedOutRemotely, "and says why");
  }
  // any other rejection: the generic sign-out, as before
  {
    FakeApp app;
    app.Report("");
    app.Report("");
    CheckEq(1, app.signOuts, "a generic rejection signs out once");
    Check(app.notice.Take() == al::Notice::None, "a generic rejection says nothing new");
  }
  // this session signed out from the Sessions screen: the sdk reports ""
  {
    FakeApp app;
    app.Report("");
    CheckEq(1, app.signOuts, "signing this session out from the list signs the app out");
    Check(app.notice.Take() == al::Notice::None,
          "signing this session out here is not another device's sign-out");
  }
  // the account deleted here: its sign-out has the erase's notice, once
  {
    FakeApp app;
    app.notice.Deleted(al::Notice::NotErased);
    app.SignOut();
    app.Report("network_deleted");
    CheckEq(1, app.signOuts, "the server's report behind it signs nothing out again");
    Check(app.notice.Take() == al::Notice::NotErased, "and leaves the erase's notice as it is");
    Check(app.notice.Take() == al::Notice::None, "said once");
  }
  // the server ends the sign-in with the account, and says so before the deletion's answer
  {
    al::DeletionHere deletion;
    Check(!deletion.Holds("network_deleted", false), "no deletion here: a report signs out at once");
    Check(!deletion.Failed(), "and nothing waited");
    deletion.Sent();
    Check(deletion.Holds("network_deleted", false), "from the request on the report waits");
    Check(deletion.Holds("", true), "so does the second report of the same rejection");
    const auto held = deletion.Failed();
    Check(held && held->cause == "network_deleted" && !held->accountOnly, "the first one is what waited");
    Check(al::SaysDeleted(held), "an answer that was lost doesn't undo what the server said");
    Check(!deletion.Holds("session_revoked", false), "after it nothing waits any more");
    deletion.Sent();
    Check(deletion.Holds("session_revoked", false), "another device's sign-out waits too");
    const auto other = deletion.Failed();
    Check(other && !al::SaysDeleted(other), "it says nothing of the account, and signs out after a refusal");
    deletion.Sent();
    Check(!al::SaysDeleted(deletion.Failed()), "a refused deletion with no report leaves the sign-in");
    deletion.Sent();
    (void)deletion.Holds("network_deleted", false);
    deletion.Over();
    Check(!deletion.Failed(), "what waited is over with the sign-out");
  }
  // its sheet was closed and opened again while the request was out: there are two
  {
    al::DeletionHere deletion;
    deletion.Sent();
    (void)deletion.Holds("network_deleted", false);
    deletion.Sent();
    Check(al::SaysDeleted(deletion.Failed()), "a second request forgets no report");
    Check(deletion.Holds("network_deleted", false), "and the other's answer is still waited for");
    deletion.Over();
    Check(!deletion.Holds("network_deleted", false), "until the sign-out, which ends both");
    deletion.Sent();
    deletion.Sent();
    (void)deletion.Holds("session_revoked", false);
    Check(!deletion.Failed(), "one refusal signs out nobody while the other may have deleted it");
    Check(deletion.Holds("network_deleted", false), "the account's end takes the place of another cause");
    Check(al::SaysDeleted(deletion.Failed()), "and is what the last answer finds");
  }
  // the app's own Sign out, and a revocation that raced it
  {
    FakeApp app;
    app.SignOut();
    Check(app.notice.Take() == al::Notice::None, "the user's own sign-out says nothing");
    app.Report("session_revoked");
    CheckEq(1, app.signOuts, "a report behind the user's sign-out signs nothing out again");
    Check(app.notice.Take() == al::Notice::None,
          "and leaves no notice for the user's own sign-out");
  }
  // a notice the page never showed, then a sign-in while the window was
  // hidden (a deep link's auth code): the next sign-out does not explain the
  // old one
  {
    FakeApp app;
    app.Report("session_revoked");
    app.SignIn();
    Check(app.notice.Take() == al::Notice::None, "a sign-in forgets an unshown notice");
    app.SignOut();
    Check(app.notice.Take() == al::Notice::None,
          "the user's sign-out after it does not show the old notice");
  }
  // every remote sign-out of a later sign-in is explained again, once
  {
    FakeApp app;
    app.Report("session_revoked");
    Check(app.notice.Take() == al::Notice::SignedOutRemotely, "the first sign-out's notice");
    app.SignIn();
    app.Report("session_revoked");
    CheckEq(2, app.signOuts, "the second sign-in's rejection signs out");
    Check(app.notice.Take() == al::Notice::SignedOutRemotely, "and is explained too");
    Check(app.notice.Take() == al::Notice::None, "once");
  }
  // nothing signed in: a report changes nothing
  {
    FakeApp app;
    app.signedIn = false;
    app.Report("session_revoked");
    CheckEq(0, app.signOuts, "a signed-out app is not signed out again");
    Check(app.notice.Take() == al::Notice::None, "and says nothing");
  }

  // The account's own sign-in refused while this device's client stays
  // signed in (the sdk's AccountSignInRequired, when the client is not of
  // that sign-in's session): only this app's own session, signed out from
  // Sessions, signs the app out, and says nothing; otherwise the device stays
  // signed in and the main window says the account needs a sign-in again.
  Check(al::AccountSignInStepFor(true, true) == al::AccountSignInStep::SignOut,
        "this app signed its own session out from Sessions: its sign-out follows, as the "
        "confirmation said, with no notice");
  Check(al::AccountSignInStepFor(true, false) == al::AccountSignInStep::Notice,
        "the account was signed out from elsewhere: this device stays signed in, and the "
        "window says so");
  Check(al::AccountSignInStepFor(false, true) == al::AccountSignInStep::None &&
            al::AccountSignInStepFor(false, false) == al::AccountSignInStep::None,
        "a report behind a sign-out changes nothing");

  // the notice's words: the remote sign-out's line only for the trusted cause,
  // spelled exactly, and the sign-in line for every cause
  Check(al::AccountSignInNoticeFor("session_revoked") == al::AccountSignInNotice::SignedOutRemotely,
        "session_revoked: signed out from another device, then sign in again");
  for (const char* cause : {"", "Session_Revoked", "SESSION_REVOKED", "session_revoked ",
                            " session_revoked", "session_revoked\n", "session-revoked", "revoked",
                            "client_removed", "sign_in_required"}) {
    Check(al::AccountSignInNoticeFor(cause) == al::AccountSignInNotice::SignInRequired,
          std::string("the cause \"") + cause + "\" says only to sign in again");
  }
  const auto words = [](al::AccountSignInNotice notice) {
    // as MainWindow::ApplyAccountSignInNotice: the lead, a space, the line
    const char* lead = al::AccountSignInLeadKey(notice);
    const char* line = al::AccountSignInLineKey(notice);
    if (!*line) return std::string();
    return *lead ? English(lead) + " " + English(line) : English(line);
  };
  CheckText("This session was signed out from another device. Sign in again to manage sessions.",
            words(al::AccountSignInNotice::SignedOutRemotely),
            "the window's words for a session signed out from another device");
  CheckText("Sign in again to manage sessions.", words(al::AccountSignInNotice::SignInRequired),
            "the window's words for any other cause");
  CheckText("", al::AccountSignInLineKey(al::AccountSignInNotice::None), "no notice has no words");
  CheckText("", al::AccountSignInLeadKey(al::AccountSignInNotice::None), "and no lead");
  CheckText("", al::AccountSignInLeadKey(al::AccountSignInNotice::SignInRequired),
            "any other cause has no lead");
  CheckText(ss::SignInRequiredKey(/*signedOutRemotely=*/true),
            al::AccountSignInLeadKey(al::AccountSignInNotice::SignedOutRemotely),
            "the window says what the Sessions page says of a remote sign-out");
  CheckText(ss::SignInRequiredKey(/*signedOutRemotely=*/false),
            al::AccountSignInLineKey(al::AccountSignInNotice::SignedOutRemotely),
            "and of the sign-in it needs");
  CheckText(ss::SignInRequiredKey(/*signedOutRemotely=*/false),
            al::AccountSignInLineKey(al::AccountSignInNotice::SignInRequired), "for every cause");
}

void TestReader() {
  // fakes of the generated classes, every field
  const ss::Snapshot rich = RichSnapshot();
  const ss::Snapshot read = ss::SnapshotFrom(FakeOf(rich));
  Check(read == rich, "SnapshotFrom reads every field of the snapshot");
  Check(read.sessions.size() == 3 && !read.sessions[1].lastUsed, "a nil LastUsed stays nil");
  Check(read.bulkAction && read.bulkAction->pending, "the bulk action");
  Check(read.actions.size() == 2 && read.actions[1].error && read.actions[1].error->retryable,
        "an action's error");
  Check(read.error && read.error->signInRequired && read.error->sessionRevoked,
        "the error's trusted session-revoked cause is read");

  Check(read.groups.size() == 2 && read.groups[0].expanded && read.groups[0].hasMore &&
            read.groups[0].sessions.size() == 1 && read.groups[0].count == 1204,
        "an open group: its count, its rows and its Show more");
  Check(!read.groups[1].expanded && read.groups[1].sessions.empty(),
        "a collapsed group carries no rows");
  Check(read.sessionCount == 51 && read.sessionsHasMore && read.otherSessionCount == 53 &&
            read.truncated,
        "the counts, the sign-ins' Show more and the truncation");

  // nil lists and objects
  FakeSnapshot nils;
  nils.sessions.present = false;
  nils.actions.present = false;
  nils.groups.present = false;
  const ss::Snapshot empty = ss::SnapshotFrom(nils);
  Check(empty.sessions.empty() && empty.actions.empty() && empty.groups.empty(),
        "nil lists read as empty");
  Check(!empty.bulkAction && !empty.error, "nil objects read as nullopt");
  // a nil group's list of rows, and a nil group in the list
  FakeSnapshot nilRows;
  FakeGroup collapsed;
  collapsed.kind = ss::kGroupPairedDevices;
  collapsed.count = 2;
  collapsed.sessions.present = false;
  FakeGroup missing;
  missing.present = false;
  nilRows.groups.values = {collapsed, missing};
  const ss::Snapshot nilRowsRead = ss::SnapshotFrom(nilRows);
  Check(nilRowsRead.groups.size() == 1 && nilRowsRead.groups[0].sessions.empty() &&
            nilRowsRead.groups[0].count == 2,
        "a group's nil rows read as none, and a nil group as no group");

  // the Unix seconds become milliseconds only where a line uses them
  CheckEq(rich.sessions[0].lastUsed->unixTime, read.sessions[0].lastUsed->unixTime,
          "LastUsed.UnixTime is carried in seconds");
}

#if defined(URNW_SESSIONS_TESTS_SDK)
void TestSdkReader() {
  // the same snapshot through the generated header's own classes
  const ss::Snapshot rich = RichSnapshot();
  const FakeSnapshot fake = FakeOf(rich);
  const uint64_t handle = abi::Issue(abi::Kind::Snapshot, &fake);
  {
    // the listener receives an owned handle (urnetwork_sdk.h)
    const urnet::ClientSessionSnapshot snapshot(handle);
    const ss::Snapshot read = ss::SnapshotFrom(snapshot);
    Check(read == rich, "SnapshotFrom reads every field through urnet::ClientSessionSnapshot");
  }
  CheckEq(abi::gIssued, abi::gReleased, "every handle the reader took is released");
  CheckEq(0, abi::gUnknownReleases, "no handle is released twice");
  CheckEq(0, static_cast<int64_t>(abi::gLive.size()), "nothing is left live");

  FakeSnapshot nils;
  nils.sessions.present = false;
  nils.actions.present = false;
  nils.groups.present = false;
  const int64_t issuedBefore = abi::gIssued;
  {
    const urnet::ClientSessionSnapshot snapshot(abi::Issue(abi::Kind::Snapshot, &nils));
    const ss::Snapshot read = ss::SnapshotFrom(snapshot);
    Check(read.sessions.empty() && read.actions.empty() && read.groups.empty() &&
              !read.bulkAction && !read.error,
          "nil handles (0) read as empty lists and nullopt through the wrapper");
  }
  CheckEq(1, abi::gIssued - issuedBefore, "a nil getter hands out no handle");
  CheckEq(abi::gIssued, abi::gReleased, "and the snapshot handle is released");

  // the sdk's own spellings of the strings the page compares against
  Check(std::string_view(ss::DeviceLabelKey("windows")) == "sessions_device_windows",
        "the device type windows reports");
  CheckEq(abi::gStringsIssued, abi::gStringsFreed, "every string the snapshot reader took is freed");
}

// The logout listeners' read of the cause (AuthLogoutCause.h), by the handle
// each listener was added on, through the c abi the generated header
// declares; the wrapper's own getters read the same; and the header's
// constant is the cause the notice is shown for.
void TestSdkLogoutCause() {
  CheckText(std::string(al::kCauseSessionRevoked), URNET_AUTH_LOGOUT_CAUSE_SESSION_REVOKED,
            "the c abi's session-revoked cause");
  CheckText(std::string(al::kCauseSessionRevoked), urnet::AuthLogoutCauseSessionRevoked,
            "the wrapper's session-revoked cause");

  abi::FakeLogout revoked{std::string(URNET_AUTH_LOGOUT_CAUSE_SESSION_REVOKED), std::nullopt};
  abi::FakeLogout generic{std::string(), std::nullopt};
  abi::FakeLogout nil{std::nullopt, std::nullopt};
  const uint64_t api = abi::Issue(abi::Kind::Api, &revoked);
  const uint64_t device = abi::Issue(abi::Kind::Device, &revoked);
  const int64_t stringsBefore = abi::gStringsIssued;
  const int64_t freedBefore = abi::gStringsFreed;

  // what each listener reads before it marshals, and the notice it leads to
  CheckText("session_revoked", al::ApiCause(api), "the Api's listener reads the Api's cause");
  CheckText("session_revoked", al::DeviceCause(device),
            "the device's listener reads the device's cause");
  Check(al::NoticeFor(al::ApiCause(api)) == al::Notice::SignedOutRemotely &&
            al::NoticeFor(al::DeviceCause(device)) == al::Notice::SignedOutRemotely,
        "either listener's read of a revoked session leads to the notice");
  CheckEq(4, abi::gStringsIssued - stringsBefore, "each read takes the sdk's string");
  CheckEq(abi::gStringsIssued - stringsBefore, abi::gStringsFreed - freedBefore,
          "and frees every one of them");
  CheckText("", al::ApiCause(0), "a nil Api reads no cause");
  Check(al::DeviceCause(api).empty() && al::ApiCause(device).empty(),
        "a handle of another kind reads no cause");
  // a listener still in flight while its session is torn down
  const uint64_t released = abi::Issue(abi::Kind::Device, &revoked);
  urnet_release(released);
  CheckText("", al::DeviceCause(released), "a device handle released since reads no cause");

  const uint64_t genericApi = abi::Issue(abi::Kind::Api, &generic);
  const uint64_t nilDevice = abi::Issue(abi::Kind::Device, &nil);
  CheckText("", al::ApiCause(genericApi), "a generic rejection's cause is empty");
  Check(al::NoticeFor(al::ApiCause(genericApi)) == al::Notice::None,
        "and leads to no notice");
  CheckText("", al::DeviceCause(nilDevice), "a nil string reads as no cause");

  // the generated wrapper's own getters make the same calls
  {
    const urnet::Api wrapped(abi::Issue(abi::Kind::Api, &revoked));
    CheckText("session_revoked", wrapped.getAuthLogoutCause(), "Api::getAuthLogoutCause");
    const urnet::Device wrappedDevice(abi::Issue(abi::Kind::Device, &generic));
    CheckText("", wrappedDevice.getAuthLogoutCause(), "Device::getAuthLogoutCause");
  }
  CheckEq(abi::gStringsIssued, abi::gStringsFreed, "every cause string is freed");
  for (const uint64_t handle : {api, device, genericApi, nilDevice}) urnet_release(handle);
  CheckEq(0, static_cast<int64_t>(abi::gLive.size()), "every handle is released");
}

// The account sign-in listener's read of its own report's cause
// (AuthLogoutCause.h AccountSignInCause), by the Api's handle through the c
// abi, which is the call the wrapper's Api::getAccountSignInRequiredCause
// makes; the window's notice it leads to; and never the Api's logout cause,
// which each Api here holds with the other value.
void TestSdkAccountSignInCause() {
  abi::FakeLogout revoked{std::string(), std::string(urnet::AuthLogoutCauseSessionRevoked)};
  abi::FakeLogout generic{std::string(URNET_AUTH_LOGOUT_CAUSE_SESSION_REVOKED), std::string()};
  abi::FakeLogout nil{std::nullopt, std::nullopt};
  const uint64_t api = abi::Issue(abi::Kind::Api, &revoked);
  const uint64_t genericApi = abi::Issue(abi::Kind::Api, &generic);
  const uint64_t nilApi = abi::Issue(abi::Kind::Api, &nil);
  const uint64_t device = abi::Issue(abi::Kind::Device, &revoked);
  const int64_t stringsBefore = abi::gStringsIssued;
  const int64_t freedBefore = abi::gStringsFreed;

  CheckText("session_revoked", al::AccountSignInCause(api),
            "the account sign-in listener reads its own report's cause");
  Check(al::AccountSignInNoticeFor(al::AccountSignInCause(api)) ==
            al::AccountSignInNotice::SignedOutRemotely,
        "a session signed out from another device: the window says so, then to sign in again");
  CheckText("", al::AccountSignInCause(genericApi), "not the Api's logout cause");
  Check(al::AccountSignInNoticeFor(al::AccountSignInCause(genericApi)) ==
            al::AccountSignInNotice::SignInRequired,
        "any other refusal: the window says only to sign in again");
  CheckEq(4, abi::gStringsIssued - stringsBefore, "each read takes the sdk's string");
  CheckEq(abi::gStringsIssued - stringsBefore, abi::gStringsFreed - freedBefore,
          "and frees every one of them");
  CheckText("", al::AccountSignInCause(nilApi), "a nil string reads as no cause");
  CheckText("", al::AccountSignInCause(0), "a nil Api reads no cause");
  CheckText("", al::AccountSignInCause(device), "a device's handle is not an Api's");

  // the generated wrapper's own getter makes the same call
  {
    const urnet::Api wrapped(abi::Issue(abi::Kind::Api, &revoked));
    CheckText("session_revoked", wrapped.getAccountSignInRequiredCause(),
              "Api::getAccountSignInRequiredCause");
    CheckText("", wrapped.getAuthLogoutCause(), "beside the Api's own logout cause");
  }
  CheckEq(abi::gStringsIssued, abi::gStringsFreed, "every cause string is freed");
  for (const uint64_t handle : {api, genericApi, nilApi, device}) urnet_release(handle);
  CheckEq(0, static_cast<int64_t>(abi::gLive.size()), "every handle is released");
}

// The group kinds and the session cap's code the app spells itself are the
// generated header's, and the cap's refusal reads as the token through each
// of the header's result errors a sign-in route answers with.
void TestSdkGroupsAndSessionLimit() {
  CheckText(urnet::ClientSessionGroupSignIns, ss::kGroupSignIns, "the device sign-ins' kind");
  CheckText(urnet::ClientSessionGroupHostedProxies, ss::kGroupHostedProxies,
            "the hosted proxies' kind");
  CheckText(urnet::ClientSessionGroupApiClients, ss::kGroupApiClients, "the API clients' kind");
  CheckText(urnet::ClientSessionGroupPairedDevices, ss::kGroupPairedDevices,
            "the paired devices' kind");
  CheckText(urnet::ClientSessionGroupOtherClients, ss::kGroupOtherClients,
            "the other clients' kind");
  CheckText(urnet::SessionErrorCodeLimitReached, sl::kErrorCodeLimitReached,
            "the wrapper's session cap code");
  CheckText(URNET_SESSION_ERROR_CODE_LIMIT_REACHED, sl::kErrorCodeLimitReached,
            "the c abi's session cap code");

  const auto refused = [](auto error) {
    error.code = std::string(urnet::SessionErrorCodeLimitReached);
    error.message = "Too many active sessions.";
    return sl::SignInErrorOf(std::optional<decltype(error)>(std::move(error)));
  };
  CheckText(sl::kSignInRefused, refused(urnet::ApiError{}),
            "ApiError: a password, a verify code, an auth code");
  CheckText(sl::kSignInRefused, refused(urnet::AuthLoginResultError{}),
            "AuthLoginResultError: Google, Apple, a wallet, a recovery phrase");
  CheckText(sl::kSignInRefused, refused(urnet::NetworkCreateResultError{}),
            "NetworkCreateResultError: a new network, an instant account");
  CheckText(sl::kSignInRefused, refused(urnet::AuthNetworkClientError{}),
            "AuthNetworkClientError: the device's registration");
  urnet::ApiError wrongCode;
  wrongCode.message = "Invalid code.";
  CheckText("Invalid code.", sl::SignInErrorOf(std::optional<urnet::ApiError>(wrongCode)),
            "another error keeps the server's message");
}
#endif

}  // namespace

int main() {
  TestRelativeTime();
  TestLabels();
  TestDeviceKind();
  TestCircleColor();
  TestRows();
  TestStates();
  TestActions();
  TestGroups();
  TestSessionLimitSignIn();
  TestFence();
  TestSignedOutNotice();
  TestReader();
#if defined(URNW_SESSIONS_TESTS_SDK)
  TestSdkReader();
  TestSdkLogoutCause();
  TestSdkAccountSignInCause();
  TestSdkGroupsAndSessionLimit();
#endif
  if (gFailures != 0) {
    std::cout << gFailures << " of " << gCases << " sessions checks failed\n";
    return 1;
  }
  std::cout << gCases << "/" << gCases << " sessions checks passed\n";
  return 0;
}
