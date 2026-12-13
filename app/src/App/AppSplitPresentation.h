// The App split rules sheet and its Settings row, as per-app split tunneling's
// availability on this PC draws them (Common/AppSplit.h, which the service
// reports and SdkHost::CurrentAppSplit holds). WinRT-free and header-only, so
// tools/app-split-presentation-tests.cpp runs the code the sheet runs.
//
// Unavailable: per-app rules cannot take effect on this PC (windows#28: until
// the split-tunnel driver is Microsoft-signed, a release install leaves it out,
// and Windows refuses an unsigned build on any PC without test signing).
// Nothing may add a rule, so an app without one offers no choice. A rule
// already set is kept, stored as it was so it applies once the driver loads,
// and can only be cleared: its row offers Default beside its own choice, never
// the other one. Its chip is drawn inactive, and the summary says the feature
// is not available on this PC, and why, in place of the active behavior. Route
// and site split rules are the sdk's and are untouched.
//
// Unknown (no load tried yet, or a service too old to say) and Available draw
// the sheet as before this existed.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>

#include "AppSplit.h"

namespace urnw::appsplit {

// One row's rule combo (StatsSheets.cpp AppRulesSheet::BuildRow): item 0 is
// Default (no rule), always offered; item 1 Include in VPN; item 2 Bypass VPN.
struct RowControls {
  // the combo takes input at all
  bool enabled = true;
  bool includeEnabled = true;
  bool bypassEnabled = true;
};

// `rule` is the app's rule (true: included in the VPN, false: bypasses it), or
// none for an app without one.
inline RowControls RowControlsFor(Availability availability, std::optional<bool> rule) {
  if (availability != Availability::Unavailable) return {};
  RowControls controls;
  controls.enabled = rule.has_value();
  controls.includeEnabled = rule.has_value() && *rule;
  controls.bypassEnabled = rule.has_value() && !*rule;
  return controls;
}

// Whether a new per-app rule may be made.
inline bool CanAddRule(Availability availability) {
  return availability != Availability::Unavailable;
}

// The combo item that shows `rule`: 0 Default for none, 1 included, 2 bypass.
inline int ChoiceFor(std::optional<bool> rule) {
  if (!rule.has_value()) return 0;
  return *rule ? 1 : 2;
}

// Whether choosing combo item `choice` for an app with `rule` may be written:
// what RowControlsFor offers, for a choice that reaches the combo anyway (a
// keyboard selection, a render the availability has since moved past).
// Clearing never adds a rule, so Default is always allowed.
inline bool AllowsChoice(Availability availability, std::optional<bool> rule, int choice) {
  if (choice <= 0) return true;
  const RowControls controls = RowControlsFor(availability, rule);
  if (!controls.enabled) return false;
  return choice == 1 ? controls.includeEnabled : controls.bypassEnabled;
}

// A ruled app's chip is active while its rule takes effect: the driver applies
// it, and an exclusion only while no app is included (inclusions take
// precedence).
inline bool ChipActive(Availability availability, bool included, bool includeMode) {
  return CanAddRule(availability) && (included || !includeMode);
}

// What the sheet's summary card says in place of the active behavior, and the
// line under the App split rules row in Settings. Store keys.
struct Notice {
  bool shown = false;
  const char* titleKey = nullptr;
  const char* noteKey = nullptr;
};

// The note says it is coming once the driver is signed when that is why
// (not installed, which a release install is until a signed driver ships, or
// refused for its signature); a policy that blocked it or any other failure
// says Windows did not load it.
inline Notice NoticeFor(const State& state) {
  if (state.availability != Availability::Unavailable) return {};
  Notice notice;
  notice.shown = true;
  notice.titleKey = "app_split_unavailable";
  notice.noteKey = state.reason == Reason::NotInstalled || state.reason == Reason::NotSigned
                       ? "app_split_unavailable_unsigned_note"
                       : "app_split_unavailable_blocked_note";
  return notice;
}

}  // namespace urnw::appsplit
