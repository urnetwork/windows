// The words' keys for the public names of a computer (Areas/Account/PublicNamesScreen.cpp),
// by the ids that the sdk's SidecarPublishNameViewController gives.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why a computer can have none, null where that isn't it. With one of them nothing else is
// drawn.
inline const char* PublicNamesUnavailableKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "old_device") return "publish_name_old_device";
  if (id == "enclave") return "publish_name_no_enclave";
  return "publish_name_none";
}

// Why a name is over. An id that this app doesn't know is `failed`.
inline const char* PublicNameEndedKey(std::string_view id) {
  if (id == "restarted") return "publish_name_ended_restarted";
  if (id == "time") return "publish_name_ended_time";
  if (id == "stopped") return "publish_name_ended_stopped";
  if (id == "refused") return "publish_name_ended_refused";
  if (id == "unanswered") return "publish_name_ended_unanswered";
  if (id == "changed") return "publish_name_ended_changed";
  if (id == "port_closed") return "publish_name_ended_port_closed";
  if (id == "rules") return "publish_name_ended_rules";
  if (id == "taken") return "publish_name_ended_taken";
  if (id == "certificate") return "publish_name_ended_certificate";
  return "publish_name_ended_failed";
}

// What is wrong with a name or the request, null for nothing.
inline const char* PublicNameErrorKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "invalid") return "publish_name_error_invalid";
  if (id == "port_closed") return "publish_name_error_port_closed";
  if (id == "port_own") return "publish_name_error_port_own";
  if (id == "taken") return "publish_name_error_taken";
  if (id == "rules") return "publish_name_error_rules";
  if (id == "limit") return "publish_name_error_limit";
  if (id == "not_reached") return "publish_name_error_not_reached";
  return "publish_name_error_failed";
}
// And with a port, whose `invalid` is about its number.
inline const char* PublicNamePortErrorKey(std::string_view id) {
  return id == "invalid" ? "publish_name_error_port_number" : PublicNameErrorKey(id);
}

}  // namespace urnw::sidecar
