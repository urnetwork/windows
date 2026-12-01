// Executable spec for how the tray menu's network rows read
// (App/NetworkMenuPresentation.h): this device, the Devices submenu and the
// Listeners submenu. What is listed, its order, what a row copies and when
// anything is read are the sdk's (NetworkMenuViewController), tested there.
// Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App network-menu-tests.cpp -o /tmp/network-menu-tests && /tmp/network-menu-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <vector>

#include "NetworkMenuPresentation.h"

using namespace urnw::networkmenu;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The store's words stand in as their keys, so a check reads which key says it.
Text KeyText() {
  Text text;
  text.loc = [](const char* key) { return std::string("<") + key + ">"; };
  text.plural = [](const char* key, int64_t count) {
    return std::string("<") + key + ":" + std::to_string(count) + ">";
  };
  return text;
}

std::vector<std::string> Labels(const std::vector<Row>& rows) {
  std::vector<std::string> labels;
  for (const Row& row : rows) labels.push_back(row.kind == RowKind::Separator ? "---" : row.label);
  return labels;
}

Device MakeDevice(const std::string& name, const std::string& platform, bool online) {
  Device device;
  device.name = name;
  device.platform = platform;
  device.online = online;
  device.copyText = "id-" + name;
  return device;
}

void TestSignedOutShowsNothing() {
  Snapshot snapshot;
  const Menu menu = MenuOf(snapshot, KeyText());
  Check(!menu.active, "signed out: no network rows");
  Check(menu.top.empty() && menu.devices.empty() && !menu.showsListeners,
        "signed out: no rows and no submenus");
}

void TestThisDeviceAndPeers() {
  Snapshot snapshot;
  snapshot.active = true;
  snapshot.loaded = true;
  snapshot.hasThisDevice = true;
  snapshot.thisDevice = MakeDevice("Desk", "Windows", true);
  snapshot.peers = {MakeDevice("Laptop", "macOS", true), MakeDevice("Phone", "", true),
                    MakeDevice("Tablet", "iPadOS", false)};
  snapshot.peerOverflowCount = 3;
  const Menu menu = MenuOf(snapshot, KeyText());

  Check(menu.active, "signed in: network rows");
  Check(Labels(menu.top) == std::vector<std::string>{"<manage_devices_this_device>", "Desk — Windows"},
        "this device: its header, then its row");
  Check(menu.top[1].kind == RowKind::Copy && menu.top[1].copyText == "id-Desk",
        "this device's row copies its text");
  Check(menu.devicesTitle == "<devices>", "the submenu is Devices");
  Check(Labels(menu.devices) == std::vector<std::string>{"Laptop — macOS", "Phone", "---",
                                                         "<network_menu_offline>", "Tablet — iPadOS", "---",
                                                         "<network_menu_more:3>"},
        "online devices, then Offline and the offline ones, then how many more");
  Check(menu.devices[0].kind == RowKind::Copy && menu.devices[0].copyText == "id-Laptop",
        "a device's row copies its text");
  Check(menu.devices[3].kind == RowKind::Label, "the Offline header does nothing");
  Check(!menu.showsListeners, "no sidecar listeners here: no Listeners submenu");
}

void TestDevicesStates() {
  Snapshot snapshot;
  snapshot.active = true;
  Check(Labels(MenuOf(snapshot, KeyText()).devices) == std::vector<std::string>{"<loading>"},
        "before the first read: Loading");
  snapshot.errorId = kErrorSignInRequired;
  Check(Labels(MenuOf(snapshot, KeyText()).devices) ==
            std::vector<std::string>{"<manage_devices_sign_in_required>"},
        "no network credential: sign in again");
  snapshot.errorId = "load_failed";
  Check(Labels(MenuOf(snapshot, KeyText()).devices) ==
            std::vector<std::string>{"<manage_devices_load_failed>"},
        "a failed first read: couldn't load");
  snapshot.loaded = true;
  Check(Labels(MenuOf(snapshot, KeyText()).devices) == std::vector<std::string>{"<none>"},
        "no other device: None, even after a later failure");
  Check(!MenuOf(snapshot, KeyText()).top.size(), "no this device before it is read");
}

void TestListenersReviewInApp() {
  Snapshot snapshot;
  snapshot.active = true;
  snapshot.loaded = true;
  snapshot.listenersState = kListenersReviewInApp;
  Menu menu = MenuOf(snapshot, KeyText());
  Check(menu.showsListeners && menu.listenersTitle == "<network_menu_listeners>", "the Listeners submenu shows");
  Check(Labels(menu.listeners) == std::vector<std::string>{"<network_menu_review_in_app>"} &&
            menu.listeners[0].kind == RowKind::OpenApp,
        "not acknowledged: Review in app, which opens the app, never an empty list");
  snapshot.listenersState = kListenersFailed;
  menu = MenuOf(snapshot, KeyText());
  Check(Labels(menu.listeners) == std::vector<std::string>{"<network_menu_review_in_app>"},
        "an unreadable list: Review in app");
  snapshot.listenersState = kListenersLoading;
  Check(Labels(MenuOf(snapshot, KeyText()).listeners) == std::vector<std::string>{"<loading>"},
        "not read yet: Loading");
}

void TestListenersShown() {
  Snapshot snapshot;
  snapshot.active = true;
  snapshot.loaded = true;
  snapshot.listenersState = kListenersShown;
  ListenerGroup self;
  self.deviceName = "desk";
  self.thisDevice = true;
  self.reviewInApp = true;
  ListenerGroup phone;
  phone.deviceName = "phone";
  phone.badge = kBadgeWaiting;
  ListenerGroup laptop;
  laptop.deviceName = "laptop";
  ListenerEntry postgres;
  postgres.address = "192.0.2.20:5432";
  postgres.description = "postgres";
  postgres.badge = "reachable";
  postgres.rule = "listeners rule";
  postgres.copyText = "192.0.2.20:5432";
  ListenerEntry ssh;
  ssh.address = "198.51.100.7:22";
  ssh.badge = kBadgeBlocked;
  ssh.rule = "grant ssh-admins";
  ssh.copyText = "198.51.100.7:22";
  laptop.entries = {postgres, ssh};
  snapshot.listenerGroups = {self, phone, laptop};
  snapshot.listenerOverflowCount = 2;
  const Menu menu = MenuOf(snapshot, KeyText());

  Check(Labels(menu.listeners) ==
            std::vector<std::string>{"<manage_devices_this_device>", "<network_menu_review_in_app>", "---",
                                     "phone · <network_menu_badge_waiting>", "---", "laptop",
                                     "192.0.2.20:5432 (postgres)",
                                     "198.51.100.7:22 · <blocked> · grant ssh-admins", "---",
                                     "<network_menu_more:2>"},
        "each device's header and its entries, badges with the rule a blocked one names");
  Check(menu.listeners[1].kind == RowKind::OpenApp, "this desktop's unconfirmed list opens the app");
  Check(menu.listeners[6].kind == RowKind::Copy && menu.listeners[6].copyText == "192.0.2.20:5432",
        "an entry copies its address");
  Check(menu.listeners[5].kind == RowKind::Label, "a device's header does nothing");

  snapshot.listenerGroups.clear();
  snapshot.listenerOverflowCount = 0;
  Check(Labels(MenuOf(snapshot, KeyText()).listeners) == std::vector<std::string>{"<none>"},
        "no listener on the network: None");
}

}  // namespace

int main() {
  TestSignedOutShowsNothing();
  TestThisDeviceAndPeers();
  TestDevicesStates();
  TestListenersReviewInApp();
  TestListenersShown();
  std::cout << gCases << " checks, " << gFailures << " failures" << std::endl;
  return gFailures == 0 ? 0 : 1;
}
