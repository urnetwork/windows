// The App split rules sheet's and its Settings row's words for per-app split
// tunneling's availability on this PC (Common/AppSplit.h, which the service
// reports and SdkHost::CurrentAppSplit holds): when the split-tunnel driver
// does not load, the summary says per-app split tunneling is not available on
// this PC, and why, from the service's reason (windows#28: until the driver is
// Microsoft-signed, a release install leaves it out, and Windows refuses an
// unsigned build on any PC without test signing). WinRT-free and header-only,
// so tools/app-split-presentation-tests.cpp runs the code the sheet runs.
//
// What the rows offer and draw while it is unavailable (no new rule, a rule
// already set kept and only cleared, nothing drawn as applied) is the sdk's
// (AppSplitViewController, from the capabilities' AppSplitAvailability).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>

#include "AppSplit.h"

namespace urnw::appsplit {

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
