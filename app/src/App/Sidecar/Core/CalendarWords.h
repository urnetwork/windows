// What the ids of the calendars' page are called (DESIGN-UI.md B18), as keys of the words.
// Null for none. An id that this app doesn't know is never said to work.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// The kinds that can be added here, null too for one this app doesn't know.
inline const char* CalendarFormKey(std::string_view form) {
  if (form == "google") return "calendar_add_form_google";
  if (form == "microsoft") return "calendar_add_form_microsoft";
  if (form == "caldav") return "calendar_add_form_caldav";
  if (form == "ics") return "calendar_add_form_ics";
  return nullptr;
}

// How it was reached the last time, null while it was.
inline const char* CalendarStateKey(std::string_view state) {
  if (state.empty()) return nullptr;
  if (state == "rejected") return "calendar_row_rejected";
  if (state == "needs_connection") return "calendar_row_connection";
  return "calendar_row_unreached";
}

// Why a check, a save or another act was refused. `byAddress`: the secret is the address.
inline const char* CalendarErrorKey(std::string_view error, bool byAddress) {
  if (error.empty()) return nullptr;
  if (error == "rejected") return byAddress ? "calendar_add_error_rejected_address" : "calendar_add_error_rejected";
  if (error == "address") return "calendar_add_error_address";
  if (error == "unanswered") return "calendar_add_error_unanswered";
  if (error == "too_large") return "calendar_add_error_too_large";
  if (error == "max_count") return "calendar_add_full";
  if (error == "not_allowed") return "calendar_add_error_not_allowed";
  if (error == "connection") return "calendar_add_error_connection";
  if (error == "gone") return "calendar_add_error_gone";
  return "calendar_add_error_failed";
}

inline const char* CalendarLabelErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  return error == "taken" ? "calendar_add_name_taken" : "calendar_add_name_invalid";
}

// What else the app password opens. A kind that is new here says the same as another
// provider's.
inline const char* CalendarReachKey(std::string_view reach) {
  if (reach.empty()) return nullptr;
  if (reach == "icloud") return "calendar_add_reach_icloud";
  if (reach == "fastmail") return "calendar_add_reach_fastmail";
  if (reach == "nextcloud") return "calendar_add_reach_nextcloud";
  return "calendar_add_reach_other";
}

}  // namespace urnw::sidecar
