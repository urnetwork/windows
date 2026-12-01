// The tray menu's network rows (owner, 2026-12-01: "can the desktop menu bar
// apps show the peer clients and active listeners on the network in the menu,
// similar to the tailscale menu bar apps?"; sidecar DESIGN-UI.md D1 to D3):
// this device, the Devices submenu and the Listeners submenu. The sdk's
// NetworkMenuViewController decides what is listed, in what order, what a row
// copies and when anything is read: SdkHost opens it on the account api and
// tells it when the menu opens and closes, and it reads the devices at most
// once a minute, only while the menu is open. This header holds only how a
// snapshot reads as menu rows, as the apple app's NetworkMenuSection draws
// them. Pure, with no Win32, WinRT or sdk header, so
// tools/network-menu-tests.cpp runs it on any host; SdkHost copies the sdk's
// snapshot into the plain values below, and TrayIcon draws the rows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace urnw::networkmenu {

// The sdk's spellings (sdk network_menu_view_controller.go), here so this
// header needs no sdk header; tests/network_menu_test.go holds them to
// urnetwork_sdk.hpp.
inline constexpr const char* kErrorSignInRequired = "sign_in_required";
inline constexpr const char* kListenersUnavailable = "unavailable";
inline constexpr const char* kListenersLoading = "loading";
inline constexpr const char* kListenersReviewInApp = "review_in_app";
inline constexpr const char* kListenersShown = "shown";
inline constexpr const char* kListenersFailed = "failed";
inline constexpr const char* kBadgeBlocked = "blocked";
inline constexpr const char* kBadgeSharedPort = "shared_port";
inline constexpr const char* kBadgeNotFromHere = "not_from_here";
inline constexpr const char* kBadgeNoAddress = "no_address";
inline constexpr const char* kBadgeWaiting = "waiting";
inline constexpr const char* kBadgeOffline = "offline";

// One NetworkMenuDevice in plain values.
struct Device {
  // never empty: the sdk names an unnamed device by its spec or id
  std::string name;
  // "macOS", "Android", ...; empty when its spec names none
  std::string platform;
  bool online = false;
  // what a click copies
  std::string copyText;
};

// One NetworkMenuListenerEntry in plain values.
struct ListenerEntry {
  // what a client dials: ip:port, a tls name:port, or a socket name
  std::string address;
  // the listing device's words for it; may be empty
  std::string description;
  // sidecar's badge for this device, "reachable" or one of the kBadge words
  std::string badge;
  // the rule the badge names; may be empty
  std::string rule;
  std::string copyText;
};

// One NetworkMenuListenerGroup in plain values.
struct ListenerGroup {
  std::string deviceName;
  bool thisDevice = false;
  // the device's own badge; empty for none
  std::string badge;
  // this desktop's own list waits for the person to confirm it in the app
  bool reviewInApp = false;
  std::vector<ListenerEntry> entries;
};

// One NetworkMenuSnapshot in plain values; `active` is false with no
// controller (no one signed in).
struct Snapshot {
  bool active = false;
  bool hasThisDevice = false;
  Device thisDevice;
  // online ones first, as the sdk orders them
  std::vector<Device> peers;
  int64_t peerOverflowCount = 0;
  bool loaded = false;
  // a NetworkMenuError constant, "" after a success
  std::string errorId;
  // a NetworkMenuListeners constant
  std::string listenersState = kListenersUnavailable;
  std::vector<ListenerGroup> listenerGroups;
  int64_t listenerOverflowCount = 0;
};

// The words, from the store (Localized and Plural), so this header carries no
// strings of its own.
struct Text {
  std::function<std::string(const char* key)> loc;
  // `key`'s form for `count`, the count filled in
  std::function<std::string(const char* key, int64_t count)> plural;
};

// The keys, each looked up here and nowhere else.
inline constexpr const char* kThisDeviceKey = "manage_devices_this_device";
inline constexpr const char* kDevicesKey = "devices";
inline constexpr const char* kLoadingKey = "loading";
inline constexpr const char* kSignInRequiredKey = "manage_devices_sign_in_required";
inline constexpr const char* kLoadFailedKey = "manage_devices_load_failed";
inline constexpr const char* kNoneKey = "none";
inline constexpr const char* kOfflineKey = "network_menu_offline";
inline constexpr const char* kMoreKey = "network_menu_more";
inline constexpr const char* kListenersKey = "network_menu_listeners";
inline constexpr const char* kReviewInAppKey = "network_menu_review_in_app";
inline constexpr const char* kBlockedKey = "blocked";
inline constexpr const char* kSharedPortKey = "network_menu_badge_shared_port";
inline constexpr const char* kNotFromHereKey = "network_menu_badge_not_from_here";
inline constexpr const char* kNoAddressKey = "network_menu_badge_no_address";
inline constexpr const char* kWaitingKey = "network_menu_badge_waiting";

enum class RowKind {
  // says something; a click does nothing
  Label,
  // a click copies copyText
  Copy,
  // a click opens the app's window
  OpenApp,
  Separator,
};

struct Row {
  RowKind kind = RowKind::Label;
  std::string label;
  std::string copyText;
};

// The menu's network rows: the rows above the submenus, then the two
// submenus.
struct Menu {
  // shown at all: someone is signed in
  bool active = false;
  // "This device", then its row, which copies; empty before the first read
  std::vector<Row> top;
  std::string devicesTitle;
  std::vector<Row> devices;
  // the Listeners submenu, only where sidecar's listeners are
  bool showsListeners = false;
  std::string listenersTitle;
  std::vector<Row> listeners;
};

// A badge's words; empty for plainly reachable and for a badge this build
// doesn't know.
inline std::string BadgeText(const std::string& badge, const Text& text) {
  if (badge == kBadgeBlocked) return text.loc(kBlockedKey);
  if (badge == kBadgeSharedPort) return text.loc(kSharedPortKey);
  if (badge == kBadgeNotFromHere) return text.loc(kNotFromHereKey);
  if (badge == kBadgeNoAddress) return text.loc(kNoAddressKey);
  if (badge == kBadgeWaiting) return text.loc(kWaitingKey);
  if (badge == kBadgeOffline) return text.loc(kOfflineKey);
  return std::string();
}

// "Laptop — macOS", or the name alone.
inline std::string DeviceLabel(const Device& device) {
  if (device.platform.empty()) return device.name;
  return device.name + " — " + device.platform;
}

// "192.0.2.20:5432 (postgres)", then the badge when the entry is not plainly
// reachable: " · Blocked · <rule>".
inline std::string ListenerLabel(const ListenerEntry& entry, const Text& text) {
  std::string label = entry.address;
  if (!entry.description.empty()) label += " (" + entry.description + ")";
  const std::string badge = BadgeText(entry.badge, text);
  if (!badge.empty()) {
    label += " · " + badge;
    if (entry.badge == kBadgeBlocked && !entry.rule.empty()) label += " · " + entry.rule;
  }
  return label;
}

// The device's name, "This device" for this one, with its own badge.
inline std::string GroupHeader(const ListenerGroup& group, const Text& text) {
  std::string header = group.thisDevice ? text.loc(kThisDeviceKey) : group.deviceName;
  const std::string badge = BadgeText(group.badge, text);
  if (!badge.empty()) header += " · " + badge;
  return header;
}

inline Menu MenuOf(const Snapshot& snapshot, const Text& text) {
  Menu menu;
  menu.active = snapshot.active;
  if (!snapshot.active) return menu;

  if (snapshot.hasThisDevice) {
    menu.top.push_back(Row{RowKind::Label, text.loc(kThisDeviceKey), std::string()});
    menu.top.push_back(Row{RowKind::Copy, DeviceLabel(snapshot.thisDevice), snapshot.thisDevice.copyText});
  }

  menu.devicesTitle = text.loc(kDevicesKey);
  if (!snapshot.loaded) {
    const char* key = snapshot.errorId == kErrorSignInRequired ? kSignInRequiredKey
                      : !snapshot.errorId.empty()             ? kLoadFailedKey
                                                              : kLoadingKey;
    menu.devices.push_back(Row{RowKind::Label, text.loc(key), std::string()});
  } else if (snapshot.peers.empty()) {
    menu.devices.push_back(Row{RowKind::Label, text.loc(kNoneKey), std::string()});
  } else {
    bool offlineHeader = false;
    for (const Device& peer : snapshot.peers) {
      if (!peer.online && !offlineHeader) {
        offlineHeader = true;
        if (!menu.devices.empty()) menu.devices.push_back(Row{RowKind::Separator, std::string(), std::string()});
        menu.devices.push_back(Row{RowKind::Label, text.loc(kOfflineKey), std::string()});
      }
      menu.devices.push_back(Row{RowKind::Copy, DeviceLabel(peer), peer.copyText});
    }
    if (0 < snapshot.peerOverflowCount) {
      menu.devices.push_back(Row{RowKind::Separator, std::string(), std::string()});
      menu.devices.push_back(Row{RowKind::Label, text.plural(kMoreKey, snapshot.peerOverflowCount), std::string()});
    }
  }

  // the listeners are sidecar's: no section where there are none, and until
  // the person acknowledges listeners:publish, "Review in app" in the list's
  // place, never an empty list
  if (snapshot.listenersState == kListenersUnavailable) return menu;
  menu.showsListeners = true;
  menu.listenersTitle = text.loc(kListenersKey);
  if (snapshot.listenersState == kListenersLoading) {
    menu.listeners.push_back(Row{RowKind::Label, text.loc(kLoadingKey), std::string()});
    return menu;
  }
  if (snapshot.listenersState != kListenersShown) {
    // review_in_app, or a list that could not be read: the app's Bridge says why
    menu.listeners.push_back(Row{RowKind::OpenApp, text.loc(kReviewInAppKey), std::string()});
    return menu;
  }
  if (snapshot.listenerGroups.empty()) {
    menu.listeners.push_back(Row{RowKind::Label, text.loc(kNoneKey), std::string()});
  }
  for (const ListenerGroup& group : snapshot.listenerGroups) {
    if (!menu.listeners.empty()) menu.listeners.push_back(Row{RowKind::Separator, std::string(), std::string()});
    menu.listeners.push_back(Row{RowKind::Label, GroupHeader(group, text), std::string()});
    if (group.reviewInApp) {
      menu.listeners.push_back(Row{RowKind::OpenApp, text.loc(kReviewInAppKey), std::string()});
    }
    for (const ListenerEntry& entry : group.entries) {
      menu.listeners.push_back(Row{RowKind::Copy, ListenerLabel(entry, text), entry.copyText});
    }
  }
  if (0 < snapshot.listenerOverflowCount) {
    menu.listeners.push_back(Row{RowKind::Separator, std::string(), std::string()});
    menu.listeners.push_back(Row{RowKind::Label, text.plural(kMoreKey, snapshot.listenerOverflowCount), std::string()});
  }
  return menu;
}

}  // namespace urnw::networkmenu
