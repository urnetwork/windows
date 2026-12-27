// What a removal may take along for good, and what it does to the app on the removed
// device, as keys of the words: for a person, a device, and this device's own sign-out.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// What would lose its keys (SidecarInboxKind*).
inline const char* InboxKeysNameKey(std::string_view kind) {
  if (kind == "admin") return "inbox_keys_admin";
  if (kind == "record") return "inbox_keys_record";
  if (kind == "moved") return "inbox_keys_moved";
  return "inbox_keys_group";
}

// Where they stand without who leaves (SidecarInboxKeys*). One of a later core says what is
// true of all of them: this device can't tell.
inline const char* InboxKeysTextKey(std::string_view kind, std::string_view keys) {
  if (kind == "moved") {
    if (keys == "waiting") return "inbox_keys_moved_waiting";
    if (keys == "nobody") return "inbox_keys_moved_nobody";
    if (keys == "unread") return "inbox_keys_moved_unread";
    return "inbox_keys_moved_others";
  }
  if (keys == "waiting") return "inbox_keys_waiting";
  if (keys == "nobody") return "inbox_keys_nobody";
  if (keys == "unhanded") return "inbox_keys_unhanded";
  return "inbox_keys_others";
}

// Whether the app on the device is signed out too (SidecarSignOutHint*). Null where nobody
// can say so.
inline const char* SignOutHintKey(std::string_view hint) {
  if (hint == "ends") return "other_device_signs_out";
  if (hint == "unless") return "other_device_signs_out_unless";
  return nullptr;
}

}  // namespace urnw::sidecar
