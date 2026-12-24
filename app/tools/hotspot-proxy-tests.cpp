// Executable spec for the Hotspot proxy sheet (App/HotspotProxyPresentation.h;
// sdk hotspot_proxy.go, PROXY-DEVICES.md): the switch, the line for each error
// id, the addresses and the credentials to copy, Copy connection details and
// the text it copies, and New password; the device sections (the count and
// its full form, the rows, the rate while a device moves data, how long it has
// been connected, Data usage, Blocked devices, the notify switch and what is
// enabled when); a device's pages, where only the confirmation disconnects; and
// the join notification, once per join.
//
//   c++ -std=c++20 -I ../src/App hotspot-proxy-tests.cpp -o /tmp/hotspot-proxy-tests && /tmp/hotspot-proxy-tests
//
// With URNW_HOTSPOT_PROXY_TESTS_SDK the views run on the generated header's own
// urnet:: structs, parsed through their json conversions, and the mirrored ids
// are held to the header's. The header needs nlohmann/json; both are system
// includes because the generated code does not build with -Wextra -Werror:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -DURNW_HOTSPOT_PROXY_TESTS_SDK -I ../src/App -isystem <dir of urnetwork_sdk.hpp> -isystem <dir of nlohmann/> hotspot-proxy-tests.cpp -o ...
//
// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "HotspotProxyPresentation.h"

#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
#include "urnetwork_sdk.hpp"
#endif

namespace proxy = urnw::hotspotproxy;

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

void CheckText(std::string_view want, std::string_view got, const std::string& what) {
  Check(want == got, what + ": want \"" + std::string(want) + "\", got \"" + std::string(got) + "\"");
}

const char* LineName(proxy::Line line) {
  switch (line) {
    case proxy::Line::None: return "None";
    case proxy::Line::WaitingForHotspot: return "WaitingForHotspot";
    case proxy::Line::ConnectToShare: return "ConnectToShare";
    case proxy::Line::ListenFailed: return "ListenFailed";
  }
  return "?";
}

void CheckLine(proxy::Line want, proxy::Line got, const std::string& what) {
  Check(want == got, what + ": want " + LineName(want) + ", got " + LineName(got));
}

#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
using Status = urnet::HotspotProxyStatus;
using StatusEndpoint = urnet::HotspotProxyEndpoint;
using Device = urnet::HotspotProxyDevice;
using BlockedDevice = urnet::HotspotProxyBlockedDevice;
using DeviceSet = urnet::HotspotProxyDevices;
using DeviceEvent = urnet::HotspotProxyDeviceEvent;
#else
// The fields of the sdk's structs, by the generated wrapper's names and types:
// the json names, Go's int as int64_t, a pointer as an optional.
struct Device {
  std::string device_id;
  std::string display_name;
  std::string label;
  std::string host_name;
  std::string address;
  int64_t first_seen_time = 0;
  int64_t last_active_time = 0;
  int64_t bytes_up = 0;
  int64_t bytes_down = 0;
  int64_t rate_up = 0;
  int64_t rate_down = 0;
  int64_t connection_count = 0;
};
struct BlockedDevice {
  std::string device_id;
  std::string display_name;
  std::string label;
  std::string host_name;
  std::string address;
  int64_t block_time = 0;
};
struct DeviceSet {
  std::optional<std::vector<Device>> connected;
  std::optional<std::vector<BlockedDevice>> blocked;
  int64_t total_bytes_up = 0;
  int64_t total_bytes_down = 0;
  int64_t total_rate_up = 0;
  int64_t total_rate_down = 0;
  int64_t max_device_count = 0;
  bool notify_on_join = false;
};
struct DeviceEvent {
  std::string event_type;
  std::string reason;
  std::optional<Device> device;
  bool notify = false;
  bool rejoin = false;
  std::string link;
  std::string notification_tag;
  int64_t time = 0;
};
struct StatusEndpoint {
  std::string interface_name;
  std::string host;
  int64_t http_port = 0;
  int64_t socks_port = 0;
  std::string http_proxy_url;
  std::string socks_proxy_url;
};
struct Status {
  bool available = false;
  bool enabled = false;
  bool listening = false;
  std::string error_id;
  std::string username;
  std::string password;
  std::optional<std::vector<StatusEndpoint>> endpoints;
};
#endif

// Synthetic credentials and documentation addresses (RFC 5737, RFC 3849).
constexpr std::string_view kUsername = "ur-example";
constexpr std::string_view kPassword = "examplePassword01234";
constexpr std::string_view kHttpUrl = "http://ur-example:examplePassword01234@192.0.2.1:8080";
constexpr std::string_view kSocksUrl = "socks5h://ur-example:examplePassword01234@192.0.2.1:1080";
constexpr std::string_view kSecondHttpUrl = "http://ur-example:examplePassword01234@198.51.100.1:8080";
constexpr std::string_view kSecondSocksUrl = "socks5h://ur-example:examplePassword01234@198.51.100.1:1080";

// fields set one by one, so the same helpers build the mirror and the sdk's
StatusEndpoint MakeEndpoint(std::string_view host, std::string_view httpUrl,
                            std::string_view socksUrl) {
  StatusEndpoint endpoint;
  endpoint.interface_name = "Example hotspot";
  endpoint.host = std::string(host);
  endpoint.http_port = 8080;
  endpoint.socks_port = 1080;
  endpoint.http_proxy_url = std::string(httpUrl);
  endpoint.socks_proxy_url = std::string(socksUrl);
  return endpoint;
}

Status MakeStatus(bool available, bool enabled, bool listening, std::string_view errorId,
                  std::vector<StatusEndpoint> endpoints) {
  Status status;
  status.available = available;
  status.enabled = enabled;
  status.listening = listening;
  status.error_id = std::string(errorId);
  status.username = std::string(kUsername);
  status.password = std::string(kPassword);
  status.endpoints = std::move(endpoints);
  return status;
}

// A synthetic clock, unix milliseconds.
constexpr int64_t kNowMillis = 1'000'000'000'000;
constexpr int64_t kSecond = 1000;
constexpr int64_t kMinute = 60 * kSecond;
constexpr int64_t kHour = 60 * kMinute;

// A connected device on a documentation address, joined `connectedMillis` ago.
Device MakeDevice(std::string_view id, std::string_view displayName, std::string_view address,
                  int64_t connectedMillis) {
  Device device;
  device.device_id = std::string(id);
  device.display_name = std::string(displayName);
  device.address = std::string(address);
  device.first_seen_time = kNowMillis - connectedMillis;
  device.last_active_time = kNowMillis;
  device.bytes_up = 1200;
  device.bytes_down = 34000;
  device.connection_count = 1;
  return device;
}

BlockedDevice MakeBlocked(std::string_view id, std::string_view displayName, std::string_view address) {
  BlockedDevice device;
  device.device_id = std::string(id);
  device.display_name = std::string(displayName);
  device.address = std::string(address);
  device.block_time = kNowMillis - kHour;
  return device;
}

DeviceSet MakeDevices(std::vector<Device> connected, std::vector<BlockedDevice> blocked) {
  DeviceSet devices;
  devices.connected = std::move(connected);
  devices.blocked = std::move(blocked);
  devices.total_bytes_up = 5000;
  devices.total_bytes_down = 70000;
  devices.max_device_count = 64;
  return devices;
}

// The sdk's link and tag for a device (HotspotProxyDeviceLink,
// HotspotProxyDeviceNotificationTag), spelled out for the mirror.
std::string LinkOf(std::string_view deviceId) {
  return "urnetwork://hotspot-proxy/devices?device_id=" + std::string(deviceId);
}
std::string TagOf(std::string_view deviceId) { return "hotspot-proxy-device-" + std::string(deviceId); }

DeviceEvent MakeEvent(std::string_view type, bool notify, const Device& device) {
  DeviceEvent event;
  event.event_type = std::string(type);
  event.notify = notify;
  event.device = device;
  event.link = LinkOf(device.device_id);
  event.notification_tag = TagOf(device.device_id);
  event.time = kNowMillis;
  return event;
}

#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
// The calls SdkHost.cpp makes on the sheet's ProxyViewController and on the
// session's device, with the types it hands them and reads from them, compiled
// against the header and never run: SdkHost cannot be built off Windows, so
// nothing else holds its calls to the binding. tests/hotspot_proxy_test.go
// holds SdkHost.cpp to these same calls.
// It is a template that is never instantiated: its calls name no template
// parameter, so the compiler still checks each against the header, but emits
// no code for them. An ordinary unused function is emitted by GCC at -O0, and
// its calls then need the sdk library this spec does not link.
template <typename NeverInstantiated = void>
void SdkHostCalls(const urnet::DeviceRemote& device) {
  auto controller = std::make_shared<urnet::ProxyViewController>(device.openProxyViewController());
  std::weak_ptr<urnet::ProxyViewController> weak = controller;
  std::optional<urnet::Sub> sub = controller->addProxyDevicesListener([weak] {
    if (auto live = weak.lock()) (void)live->getDeviceCount();
  });
  controller->start();
  urnet::HotspotProxyStatus status;
  urnet::HotspotProxyDevices devices;
  if (auto read = controller->getStatus()) status = std::move(*read);
  devices.connected = controller->getDevices();
  devices.blocked = controller->getBlockedDevices();
  devices.total_bytes_up = controller->getTotalBytesUp();
  devices.total_bytes_down = controller->getTotalBytesDown();
  devices.total_rate_up = controller->getTotalRateUp();
  devices.total_rate_down = controller->getTotalRateDown();
  devices.max_device_count = controller->getMaxDeviceCount();
  devices.notify_on_join = controller->getNotifyOnJoin();
  (void)proxy::DevicesFor(status, devices);
  const urnet::ProxyViewController& writer = *controller;
  const std::string deviceId = "192.0.2.20";
  const std::string label = "Example";
  writer.setEnabled(true);
  writer.regenerateCredentials();
  writer.setNotifyOnJoin(true);
  writer.disconnectDevice(deviceId);
  writer.allowDevice(deviceId);
  writer.setDeviceLabel(deviceId, label);
  // a join notification's link and the focus it sets, which the controller
  // clears itself once the showing that showed it ends, and Windows' answer
  // for the app's toasts, with the warning it decides
  const bool opened = writer.openLink(urnet::hotspotProxyDeviceLink(deviceId));
  const std::string focus = controller->getFocusDeviceId();
  writer.setSystemNotificationsAllowed(opened && focus.empty());
  (void)proxy::DevicesFor(status, devices, controller->getFocusDeviceId(), controller->getNotificationsBlocked());
  sub.reset();
  device.closeProxyViewController(*controller);
  proxy::JoinNotices joins;
  urnet::Sub events = device.addHotspotProxyDeviceEventListener(
      [&joins](std::optional<urnet::HotspotProxyDeviceEvent> event) {
        if (event) (void)joins.Take(*event);
      });
}

// AppController.cpp's route of a urnetwork:// link to the sheet: the sdk's
// parser, compiled against the header and never run (a template never
// instantiated, as SdkHostCalls is).
template <typename NeverInstantiated = void>
bool AppControllerCalls(const std::string& url) {
  const std::optional<urnet::HotspotProxyDevicesLinkTarget> target = urnet::parseHotspotProxyDevicesLink(url);
  return target.has_value() && !target->device_id.empty();
}
#endif

const char* PageName(proxy::Page page) {
  switch (page) {
    case proxy::Page::List: return "List";
    case proxy::Page::Device: return "Device";
    case proxy::Page::Confirm: return "Confirm";
  }
  return "?";
}

void CheckPage(proxy::Page want, proxy::Page got, const std::string& what) {
  Check(want == got, what + ": want " + PageName(want) + ", got " + PageName(got));
}

}  // namespace

int main() {
  // ---- the error ids and their lines ----
  {
    CheckLine(proxy::Line::WaitingForHotspot, proxy::LineFor(proxy::kErrorNoHotspot), "line: no hotspot");
    CheckLine(proxy::Line::ConnectToShare, proxy::LineFor(proxy::kErrorNotRunning), "line: not running");
    CheckLine(proxy::Line::ListenFailed, proxy::LineFor(proxy::kErrorListenFailed), "line: listen failed");
    CheckLine(proxy::Line::None, proxy::LineFor(proxy::kErrorClosed), "line: closed with its device");
    CheckLine(proxy::Line::None, proxy::LineFor(""), "line: no error");
    CheckLine(proxy::Line::None, proxy::LineFor("hotspot_proxy_error_from_a_later_sdk"),
              "line: an id this build does not know");

    CheckText("", proxy::LineKey(proxy::Line::None), "key: none");
    CheckText("hotspot_proxy_waiting_for_computer_hotspot", proxy::LineKey(proxy::Line::WaitingForHotspot),
              "key: waiting for the computer's hotspot");
    CheckText("hotspot_proxy_connect_to_share", proxy::LineKey(proxy::Line::ConnectToShare),
              "key: connect to share");
    CheckText("hotspot_proxy_listen_failed", proxy::LineKey(proxy::Line::ListenFailed), "key: listen failed");

    Check(proxy::LineIsError(proxy::Line::ListenFailed), "error styling: listen failed");
    Check(!proxy::LineIsError(proxy::Line::WaitingForHotspot), "muted: waiting for a hotspot");
    Check(!proxy::LineIsError(proxy::Line::ConnectToShare), "muted: connect to share");
    Check(!proxy::LineIsError(proxy::Line::None), "muted: none");
  }

  // ---- an address as a proxy setting takes it ----
  {
    CheckText("192.0.2.1:8080", proxy::HostPort("192.0.2.1", 8080), "address: ipv4");
    CheckText("[2001:db8::1]:1080", proxy::HostPort("2001:db8::1", 1080), "address: ipv6 in brackets");
    CheckText(":0", proxy::HostPort("", 0), "address: nothing to show is still well formed");
  }

  // ---- no session: nothing to read or to turn on ----
  {
    const proxy::View view = proxy::ViewFor<Status>(std::nullopt);
    Check(!view.switchOn && !view.switchEnabled, "no session: the switch is off and disabled");
    CheckLine(proxy::Line::ConnectToShare, view.line, "no session: connect to share");
    Check(!view.detailsShown && view.endpoints.empty() && !view.credentialsShown,
          "no session: no details");
    Check(!view.copyDetailsShown && !view.newPasswordEnabled, "no session: no actions");
  }

  // ---- a device process without a proxy (an older service) ----
  {
    Status unavailable;
    unavailable.endpoints = std::vector<StatusEndpoint>{};
    const proxy::View view = proxy::ViewFor(std::optional<Status>(unavailable));
    Check(!view.switchOn && !view.switchEnabled, "unavailable: the switch is off and disabled");
    CheckLine(proxy::Line::None, view.line, "unavailable: no line");
    Check(!view.detailsShown, "unavailable: no details");
  }

  // ---- off: the credentials are kept, and nothing shows ----
  {
    const Status off = MakeStatus(true, false, false, "", {});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(off));
    Check(!view.switchOn && view.switchEnabled, "off: the switch is off and can be turned on");
    CheckLine(proxy::Line::None, view.line, "off: no line");
    Check(!view.detailsShown && !view.credentialsShown && view.username.empty() && view.password.empty(),
          "off: the kept credentials are not shown");
    Check(!view.copyDetailsShown && !view.newPasswordEnabled, "off: no actions");
  }

  // ---- on, and no hotspot to listen on ----
  {
    const Status waiting = MakeStatus(true, true, false, proxy::kErrorNoHotspot, {});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(waiting));
    Check(view.switchOn && view.switchEnabled, "waiting: the switch is on");
    CheckLine(proxy::Line::WaitingForHotspot, view.line, "waiting: turn on a hotspot");
    Check(view.detailsShown && view.endpoints.empty(), "waiting: details, with no address");
    Check(view.credentialsShown, "waiting: the credentials show");
    CheckText(kUsername, view.username, "waiting: the user name");
    CheckText(kPassword, view.password, "waiting: the password");
    Check(!view.copyDetailsShown && view.connectionDetails.empty(), "waiting: nothing to copy as details");
    Check(view.newPasswordEnabled, "waiting: a new password works");
  }

  // ---- on and listening ----
  {
    const Status listening =
        MakeStatus(true, true, true, "", {MakeEndpoint("192.0.2.1", kHttpUrl, kSocksUrl)});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(listening));
    CheckLine(proxy::Line::None, view.line, "listening: no line");
    Check(view.endpoints.size() == 1, "listening: one address");
    if (view.endpoints.size() == 1) {
      CheckText("192.0.2.1:8080", view.endpoints[0].http, "listening: the http proxy");
      CheckText("192.0.2.1:1080", view.endpoints[0].socks, "listening: the socks proxy");
    }
    Check(view.copyDetailsShown, "listening: Copy connection details shows");
    CheckText(std::string(kHttpUrl) + "\r\n" + std::string(kSocksUrl), view.connectionDetails,
              "listening: the details, http then socks, a line each");
    Check(view.newPasswordEnabled, "listening: a new password works");
  }

  // ---- on and listening on two hotspot addresses ----
  {
    const Status two = MakeStatus(true, true, true, "",
                                  {MakeEndpoint("192.0.2.1", kHttpUrl, kSocksUrl),
                                   MakeEndpoint("198.51.100.1", kSecondHttpUrl, kSecondSocksUrl)});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(two));
    Check(view.endpoints.size() == 2, "two addresses: both show");
    if (view.endpoints.size() == 2) {
      CheckText("198.51.100.1:8080", view.endpoints[1].http, "two addresses: the second http proxy");
      CheckText("198.51.100.1:1080", view.endpoints[1].socks, "two addresses: the second socks proxy");
    }
    CheckText(std::string(kHttpUrl) + "\r\n" + std::string(kSocksUrl) + "\r\n" +
                  std::string(kSecondHttpUrl) + "\r\n" + std::string(kSecondSocksUrl),
              view.connectionDetails, "two addresses: every url in the status's order");
  }

  // ---- a listen failed, beside an address that listens ----
  {
    const Status failed = MakeStatus(true, true, true, proxy::kErrorListenFailed,
                                     {MakeEndpoint("192.0.2.1", kHttpUrl, kSocksUrl)});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(failed));
    CheckLine(proxy::Line::ListenFailed, view.line, "listen failed: the error line");
    Check(view.endpoints.size() == 1 && view.copyDetailsShown,
          "listen failed: the address that listens is still shown and copied");
  }

  // ---- on, and the service cannot be reached ----
  {
    const Status notRunning = MakeStatus(true, true, false, proxy::kErrorNotRunning, {});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(notRunning));
    Check(view.switchOn && view.switchEnabled, "not running: the switch stays on, and can be turned off");
    CheckLine(proxy::Line::ConnectToShare, view.line, "not running: connect to share");
    Check(view.credentialsShown, "not running: the kept credentials show");
    Check(!view.copyDetailsShown, "not running: nothing listens, nothing to copy");
    Check(!view.newPasswordEnabled, "not running: no new password, the service cannot be asked");
  }

  // ---- closed with its device ----
  {
    const Status closed = MakeStatus(true, true, false, proxy::kErrorClosed, {});
    const proxy::View view = proxy::ViewFor(std::optional<Status>(closed));
    CheckLine(proxy::Line::None, view.line, "closed: no line");
    Check(view.newPasswordEnabled, "closed: the next device's proxy takes the request");
  }

  // ---- the edges the status can have ----
  {
    Status fresh = MakeStatus(true, true, false, proxy::kErrorNoHotspot, {});
    fresh.username.clear();
    fresh.password.clear();
    const proxy::View view = proxy::ViewFor(std::optional<Status>(fresh));
    Check(!view.credentialsShown, "no credentials yet: none shown");

    // the sdk answers every list, but a status from json may have none
    Status noList = MakeStatus(true, true, true, "", {});
    noList.endpoints.reset();
    const proxy::View listless = proxy::ViewFor(std::optional<Status>(noList));
    Check(listless.endpoints.empty() && !listless.copyDetailsShown,
          "no address list: no address, nothing to copy");

    const Status noUrls = MakeStatus(true, true, true, "", {MakeEndpoint("192.0.2.1", "", "")});
    const proxy::View urlless = proxy::ViewFor(std::optional<Status>(noUrls));
    Check(urlless.endpoints.size() == 1 && !urlless.copyDetailsShown && urlless.connectionDetails.empty(),
          "no urls: the address shows, Copy connection details does not");

    // a choice the switch cannot change: shown as the device holds it
    const Status stale = MakeStatus(false, true, false, "", {});
    const proxy::View held = proxy::ViewFor(std::optional<Status>(stale));
    Check(held.switchOn && !held.switchEnabled && held.detailsShown && !held.newPasswordEnabled,
          "on without a proxy: shown on, nothing can change it");
  }

  // ---- how long a device has been connected ----
  {
    using Unit = proxy::DurationUnit;
    Check(proxy::ConnectedFor(0, kNowMillis) == proxy::Duration{}, "duration: no join time, none");
    Check(proxy::ConnectedFor(kNowMillis, kNowMillis) == proxy::Duration{Unit::Seconds, 0, 0, 0},
          "duration: just joined, 0s");
    Check(proxy::ConnectedFor(kNowMillis + kMinute, kNowMillis) == proxy::Duration{Unit::Seconds, 0, 0, 0},
          "duration: a join ahead of a skewed clock reads as just now");
    Check(proxy::ConnectedFor(kNowMillis - 42 * kSecond - 999, kNowMillis) ==
              proxy::Duration{Unit::Seconds, 0, 0, 42},
          "duration: 42s");
    Check(proxy::ConnectedFor(kNowMillis - kMinute + 1, kNowMillis) == proxy::Duration{Unit::Seconds, 0, 0, 59},
          "duration: under a minute in seconds");
    Check(proxy::ConnectedFor(kNowMillis - kMinute, kNowMillis) == proxy::Duration{Unit::Minutes, 0, 1, 0},
          "duration: a minute in minutes");
    Check(proxy::ConnectedFor(kNowMillis - kHour + 1, kNowMillis) == proxy::Duration{Unit::Minutes, 0, 59, 0},
          "duration: under an hour in minutes");
    Check(proxy::ConnectedFor(kNowMillis - kHour, kNowMillis) == proxy::Duration{Unit::Hours, 1, 0, 0},
          "duration: an hour in hours");
    Check(proxy::ConnectedFor(kNowMillis - 27 * kHour - 5 * kMinute - 30 * kSecond, kNowMillis) ==
              proxy::Duration{Unit::Hours, 27, 5, 0},
          "duration: past a day still in hours and minutes");
    CheckText("", proxy::DurationKey(Unit::None), "duration key: none");
    CheckText("provider_connected_duration_seconds", proxy::DurationKey(Unit::Seconds), "duration key: seconds");
    CheckText("provider_connected_duration_minutes", proxy::DurationKey(Unit::Minutes), "duration key: minutes");
    CheckText("provider_connected_duration_hours", proxy::DurationKey(Unit::Hours), "duration key: hours");
  }

  // ---- the count beside Connected devices ----
  {
    Check(!proxy::CountFor(0, 64).full, "count: none of 64, the plain count");
    Check(!proxy::CountFor(63, 64).full, "count: 63 of 64, the plain count");
    Check(proxy::CountFor(64, 64) == proxy::Count{64, 64, true}, "count: 64 of 64, full");
    Check(proxy::CountFor(65, 64).full, "count: past the limit, full");
    Check(!proxy::CountFor(3, 0).full, "count: no limit known, never full");
  }

  const Status on = MakeStatus(true, true, true, "", {MakeEndpoint("192.0.2.1", kHttpUrl, kSocksUrl)});

  // ---- off, or no session: no device sections ----
  {
    const Status off = MakeStatus(true, false, false, "", {});
    const DeviceSet some = MakeDevices({MakeDevice("192.0.2.20", "laptop", "192.0.2.20", kMinute)},
                                       {MakeBlocked("192.0.2.30", "tablet", "192.0.2.30")});
    const proxy::Devices view = proxy::DevicesFor(off, some);
    Check(view == proxy::Devices{}, "off: nothing of the devices shows");
    Check(proxy::Devices{}.shown == false, "no session: nothing shows");
  }

  // ---- on, and no device has joined ----
  {
    const proxy::Devices view = proxy::DevicesFor(on, MakeDevices({}, {}));
    Check(view.shown, "empty: the sections show");
    Check(view.emptyShown && view.connected.empty(), "empty: No devices connected in the rows' place");
    Check(view.count == proxy::Count{0, 64, false}, "empty: a count of 0");
    Check(view.totalBytesUp == 5000 && view.totalBytesDown == 70000, "empty: the session's usage still shows");
    Check(!view.blockedShown && view.blocked.empty(), "empty: no Blocked devices");
    Check(!view.notifyOn && view.notifyEnabled, "empty: the notify switch is off and can be turned on");
    Check(view.actionsEnabled, "empty: a running proxy takes actions");
  }

  // ---- on, with devices: the rows ----
  {
    Device labelled = MakeDevice("192.0.2.20", "Work laptop", "192.0.2.20", 3 * kMinute);
    labelled.label = "Work laptop";
    labelled.host_name = "example-laptop";
    labelled.rate_up = 2048;
    Device named = MakeDevice("192.0.2.21", "example-phone", "192.0.2.21", 10 * kSecond);
    named.host_name = "example-phone";
    Device bare = MakeDevice("192.0.2.22", "", "192.0.2.22", 2 * kHour);
    bare.rate_down = 1;
    const proxy::Devices view = proxy::DevicesFor(on, MakeDevices({labelled, named, bare}, {}));
    Check(view.connected.size() == 3 && !view.emptyShown, "rows: one per device, no empty line");
    Check(view.count == proxy::Count{3, 64, false}, "rows: the plain count");
    if (view.connected.size() == 3) {
      const proxy::DeviceRow& first = view.connected[0];
      CheckText("192.0.2.20", first.deviceId, "rows: the controller's order, the first to join first");
      CheckText("Work laptop", first.name, "rows: a label is the name");
      CheckText("example-laptop", proxy::HostNameLine(first), "rows: the host name under a label");
      CheckText("example-laptop", proxy::NamePlaceholder(first), "rows: the field's placeholder, the host name");
      CheckText("Work laptop", first.label, "rows: the label for the name field");
      CheckText("192.0.2.20", first.address, "rows: the address");
      Check(first.firstSeenMillis == kNowMillis - 3 * kMinute, "rows: the join time");
      Check(first.bytesUp == 1200 && first.bytesDown == 34000, "rows: the usage since the join");
      Check(first.rateShown && first.rateUp == 2048 && first.rateDown == 0,
            "rows: a rate while the device moves data");
      const proxy::DeviceRow& second = view.connected[1];
      CheckText("example-phone", second.name, "rows: the host name is the name");
      CheckText("", proxy::HostNameLine(second), "rows: a host name that is the name is not shown twice");
      Check(!second.rateShown && second.rateUp == 0 && second.rateDown == 0, "rows: no rate while idle");
      CheckText("example-phone", proxy::NamePlaceholder(second), "rows: the field's placeholder, the host name");
      const proxy::DeviceRow& third = view.connected[2];
      CheckText("192.0.2.22", third.name, "rows: no display name reads as the address");
      CheckText("", proxy::HostNameLine(third), "rows: no host name, no line for it");
      CheckText("192.0.2.22", proxy::NamePlaceholder(third), "rows: no host name, the address placeholder");
      Check(third.rateShown, "rows: any movement down shows the rate");
      Check(proxy::RowOf(view, "192.0.2.21") == &view.connected[1], "rows: found by id");
      Check(proxy::RowOf(view, "192.0.2.99") == nullptr, "rows: a device not connected has no row");
    }
  }

  // ---- a join notification's link: its device first, and marked ----
  {
    const Device first = MakeDevice("192.0.2.20", "laptop", "192.0.2.20", 3 * kMinute);
    const Device second = MakeDevice("192.0.2.21", "phone", "192.0.2.21", 2 * kMinute);
    const Device third = MakeDevice("192.0.2.22", "tablet", "192.0.2.22", kMinute);
    const DeviceSet three = MakeDevices({first, second, third}, {});
    const proxy::Devices focused = proxy::DevicesFor(on, three, "192.0.2.22");
    Check(focused.connected.size() == 3, "focus: every device still listed");
    if (focused.connected.size() == 3) {
      Check(focused.connected[0].deviceId == "192.0.2.22" && focused.connected[0].focused,
            "focus: the link's device first, marked");
      Check(focused.connected[1].deviceId == "192.0.2.20" && !focused.connected[1].focused &&
                focused.connected[2].deviceId == "192.0.2.21" && !focused.connected[2].focused,
            "focus: the others in the order they joined, unmarked");
    }
    Check(focused.count == proxy::Count{3, 64, false}, "focus: the count is unchanged");
    const proxy::Devices plain = proxy::DevicesFor(on, three, "");
    Check(plain.connected.size() == 3 && plain.connected[0].deviceId == "192.0.2.20" &&
              !plain.connected[0].focused && !plain.connected[2].focused,
          "focus: none, the order they joined and nothing marked");
    const proxy::Devices gone = proxy::DevicesFor(on, three, "192.0.2.99");
    Check(gone.connected == plain.connected, "focus: a device no longer connected changes nothing");
  }

  // ---- full: N of 64 ----
  {
    std::vector<Device> many;
    for (int i = 0; i < 64; ++i) {
      const std::string address = "198.51.100." + std::to_string(i + 1);
      many.push_back(MakeDevice(address, address, address, kMinute));
    }
    const proxy::Devices view = proxy::DevicesFor(on, MakeDevices(many, {}));
    Check(view.count == proxy::Count{64, 64, true}, "full: 64 of 64 devices");
  }

  // ---- blocked devices ----
  {
    const proxy::Devices view =
        proxy::DevicesFor(on, MakeDevices({}, {MakeBlocked("192.0.2.30", "tablet", "192.0.2.30"),
                                               MakeBlocked("192.0.2.31", "", "192.0.2.31")}));
    Check(view.blockedShown && view.blocked.size() == 2, "blocked: the section, a row each");
    if (view.blocked.size() == 2) {
      Check(view.blocked[0] == proxy::BlockedRow{"192.0.2.30", "tablet", "192.0.2.30"},
            "blocked: the oldest block first, its name and address");
      Check(view.blocked[1] == proxy::BlockedRow{"192.0.2.31", "192.0.2.31", "192.0.2.31"},
            "blocked: no display name reads as the address");
    }
  }

  // ---- the notify switch and what can act ----
  {
    DeviceSet notifying = MakeDevices({}, {});
    notifying.notify_on_join = true;
    const proxy::Devices view = proxy::DevicesFor(on, notifying);
    Check(view.notifyOn && view.notifyEnabled, "notify: on, as the sdk holds it");

    const Status notRunning = MakeStatus(true, true, false, proxy::kErrorNotRunning, {});
    const proxy::Devices away =
        proxy::DevicesFor(notRunning, MakeDevices({}, {MakeBlocked("192.0.2.30", "tablet", "192.0.2.30")}));
    Check(away.shown && away.notifyEnabled, "service away: the setting can still change, it is queued");
    Check(!away.actionsEnabled, "service away: no page, Rename, Disconnect or Allow");
    Check(away.blockedShown, "service away: the blocked list the remote last knew still shows");

    const Status stale = MakeStatus(false, true, false, "", {});
    const proxy::Devices held = proxy::DevicesFor(stale, MakeDevices({}, {}));
    Check(held.shown && !held.notifyEnabled && !held.actionsEnabled,
          "on without a proxy: nothing can change it");

    // the blocked line and Open Settings: the controller's answer only, shown
    // with the sections
    Check(proxy::DevicesFor(on, notifying, "", true).notificationsBlockedShown,
          "blocked: the controller warns, the line shows");
    Check(!view.notificationsBlockedShown, "blocked: the controller does not warn, no line");
    Check(proxy::DevicesFor(on, MakeDevices({}, {}), "", true).notificationsBlockedShown,
          "blocked: the line is the controller's, not decided here from the switch");
    Check(!proxy::DevicesFor(MakeStatus(true, false, false, "", {}), notifying, "", true).notificationsBlockedShown,
          "blocked: the proxy off, no sections and no line");
    Check(!proxy::Devices{}.notificationsBlockedShown, "blocked: no session, no line");

    DeviceSet listless = MakeDevices({}, {});
    listless.connected.reset();
    listless.blocked.reset();
    const proxy::Devices none = proxy::DevicesFor(on, listless);
    Check(none.emptyShown && !none.blockedShown && none.count == proxy::Count{0, 64, false},
          "no lists: no devices and nothing blocked");
  }

  // ---- a device's pages: only the confirmation disconnects ----
  {
    Device device = MakeDevice("192.0.2.20", "Work laptop", "192.0.2.20", kMinute);
    const proxy::Devices view = proxy::DevicesFor(on, MakeDevices({device}, {}));
    const proxy::DeviceRow& row = view.connected.at(0);
    const proxy::Flow list;

    CheckPage(proxy::Page::List, proxy::OpenDevice(list, row, false).page,
              "pages: a tap does nothing while the proxy cannot act");
    const proxy::Flow page = proxy::OpenDevice(list, row, view.actionsEnabled);
    CheckPage(proxy::Page::Device, page.page, "pages: a tap opens the device's page");
    CheckText("192.0.2.20", page.deviceId, "pages: the page's device");
    CheckText("Work laptop", page.name, "pages: the page's name");

    Check(proxy::ConfirmDisconnect(list).deviceId.empty(), "pages: nothing disconnects from the list");
    Check(proxy::ConfirmDisconnect(page).deviceId.empty(),
          "pages: nothing disconnects from the device's page without the confirmation");

    const proxy::Flow confirm = proxy::AskDisconnect(page);
    CheckPage(proxy::Page::Confirm, confirm.page, "pages: Disconnect asks first");
    CheckText("Work laptop", confirm.name, "pages: the confirmation names the device");
    CheckPage(proxy::Page::Confirm, proxy::AskDisconnect(confirm).page, "pages: asking again stays");
    CheckPage(proxy::Page::List, proxy::AskDisconnect(list).page, "pages: the list has no Disconnect");

    const proxy::Flow cancelled = proxy::Back(confirm);
    CheckPage(proxy::Page::Device, cancelled.page, "pages: Cancel goes back to the device's page");
    Check(cancelled == page, "pages: the same device's page");
    CheckPage(proxy::Page::List, proxy::Back(page).page, "pages: the page's Cancel goes to the list");

    const proxy::Answer confirmed = proxy::ConfirmDisconnect(confirm);
    CheckText("192.0.2.20", confirmed.deviceId, "pages: the confirmation disconnects its device");
    CheckPage(proxy::Page::List, confirmed.flow.page, "pages: and the list shows again");
    Check(proxy::ConfirmDisconnect(confirmed.flow).deviceId.empty(), "pages: once: nothing is asked again");

    // the name as the page opened, though the device's label changes meanwhile
    Device relabelled = device;
    relabelled.label = "Laptop";
    relabelled.display_name = "Laptop";
    const proxy::Devices later = proxy::DevicesFor(on, MakeDevices({relabelled}, {}));
    const proxy::Flow followed = proxy::Follow(confirm, later);
    CheckPage(proxy::Page::Confirm, followed.page, "pages: a snapshot with the device keeps the page");
    CheckText("Work laptop", followed.name, "pages: the confirmation names the device as its page opened");

    CheckPage(proxy::Page::List, proxy::Follow(confirm, proxy::DevicesFor(on, MakeDevices({}, {}))).page,
              "pages: the device left: back to the list, nothing to confirm");
    const Status notRunning = MakeStatus(true, true, false, proxy::kErrorNotRunning, {});
    CheckPage(proxy::Page::List, proxy::Follow(page, proxy::DevicesFor(notRunning, MakeDevices({device}, {}))).page,
              "pages: the service went away: back to the list");
    CheckPage(proxy::Page::List,
              proxy::Follow(page, proxy::DevicesFor(MakeStatus(true, false, false, "", {}), MakeDevices({}, {}))).page,
              "pages: the proxy turned off: back to the list");
    Check(proxy::Follow(list, proxy::Devices{}) == list, "pages: the list stays the list");

    const proxy::Answer renamed = proxy::Rename(page, "Desk laptop");
    CheckText("192.0.2.20", renamed.deviceId, "rename: its device");
    CheckText("Desk laptop", renamed.label, "rename: the name typed");
    CheckPage(proxy::Page::List, renamed.flow.page, "rename: back to the list");
    const proxy::Answer cleared = proxy::Rename(page, "");
    Check(cleared.deviceId == "192.0.2.20" && cleared.label.empty(), "rename: an empty name removes the label");
    Check(proxy::Rename(list, "x").deviceId.empty() && proxy::Rename(confirm, "x").deviceId.empty(),
          "rename: only from the device's page");
  }

  // ---- the join notification, once per join ----
  {
    const Device laptop = MakeDevice("192.0.2.20", "Work laptop", "192.0.2.20", 0);
    const std::optional<proxy::JoinNotice> notice = proxy::JoinNoticeFor(MakeEvent("joined", true, laptop));
    Check(notice == proxy::JoinNotice{"192.0.2.20", "Work laptop", LinkOf("192.0.2.20"), TagOf("192.0.2.20")},
          "notice: a join whose notify is true, with the event's link and tag");
    Check(!proxy::JoinNoticeFor(MakeEvent("joined", false, laptop)), "notice: none with the setting off");
    Check(!proxy::JoinNoticeFor(MakeEvent("left", true, laptop)), "notice: none for a leave");
    // a rejoin after a restart or new credentials comes with notify false: the
    // sdk's decision, and only notify is read
    DeviceEvent rejoin = MakeEvent("joined", false, laptop);
    rejoin.rejoin = true;
    Check(!proxy::JoinNoticeFor(rejoin), "notice: a rejoin, notify false, posts nothing");
    DeviceEvent told = MakeEvent("joined", true, laptop);
    told.rejoin = true;
    Check(proxy::JoinNoticeFor(told).has_value(), "notice: never decided from rejoin, only from notify");
    DeviceEvent bare = MakeEvent("joined", true, laptop);
    bare.device.reset();
    Check(!proxy::JoinNoticeFor(bare), "notice: none without a device");
    const Device nameless = MakeDevice("192.0.2.21", "", "192.0.2.21", 0);
    Check(proxy::JoinNoticeFor(MakeEvent("joined", true, nameless)) ==
              proxy::JoinNotice{"192.0.2.21", "192.0.2.21", LinkOf("192.0.2.21"), TagOf("192.0.2.21")},
          "notice: a device without a display name is named by its address");

    proxy::JoinNotices joins;
    Check(joins.Take(MakeEvent("joined", true, laptop)) == notice, "once: the join is posted");
    Check(!joins.Take(rejoin), "once: the sdk's rejoin is not posted");
    Check(!joins.Take(MakeEvent("joined", true, laptop)), "once: the same join told again is not");
    Check(!joins.Take(MakeEvent("left", true, laptop)), "once: its leave posts nothing");
    Device again = laptop;
    again.first_seen_time = laptop.first_seen_time + 6 * kMinute;
    Check(joins.Take(MakeEvent("joined", true, again)) == notice, "once: joining again is a new join");
    Check(!joins.Take(MakeEvent("joined", false, MakeDevice("192.0.2.22", "phone", "192.0.2.22", 0))),
          "once: a join with the setting off is not posted");
    Check(joins.Take(MakeEvent("joined", true, MakeDevice("192.0.2.22", "phone", "192.0.2.22", 0))).has_value(),
          "once: another device's join is posted");

    // a join without its own time is the event's
    Device timeless = MakeDevice("192.0.2.23", "tv", "192.0.2.23", 0);
    timeless.first_seen_time = 0;
    DeviceEvent first = MakeEvent("joined", true, timeless);
    Check(joins.Take(first).has_value(), "once: a join with no join time");
    Check(!joins.Take(first), "once: told again, by the event's time");
    DeviceEvent later = first;
    later.time += kSecond;
    Check(joins.Take(later).has_value(), "once: a later event is a later join");

    joins.Reset();
    Check(joins.Take(MakeEvent("joined", true, laptop)).has_value(), "once: a new session starts over");

    // the memory is bounded: a join this many later ones behind is forgotten
    proxy::JoinNotices bounded;
    Check(bounded.Take(MakeEvent("joined", true, laptop)).has_value(), "bounded: the first join");
    for (std::size_t i = 0; i < proxy::JoinNotices::kJoinsKept; ++i) {
      const std::string id = "198.51.100." + std::to_string(i % 250 + 1);
      Device other = MakeDevice(id, id, id, 0);
      other.first_seen_time = kNowMillis + static_cast<int64_t>(i);
      bounded.Take(MakeEvent("joined", true, other));
    }
    Check(bounded.Take(MakeEvent("joined", true, laptop)).has_value(),
          "bounded: a join behind the kept ones is no longer remembered");
  }

#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
  // ---- against the SDK header: the ids, and a status as the device hands it over ----
  {
    CheckText(urnet::HotspotProxyErrorNoHotspot, proxy::kErrorNoHotspot, "sdk: no hotspot id");
    CheckText(urnet::HotspotProxyErrorListenFailed, proxy::kErrorListenFailed, "sdk: listen failed id");
    CheckText(urnet::HotspotProxyErrorClosed, proxy::kErrorClosed, "sdk: closed id");
    CheckText(urnet::HotspotProxyErrorNotRunning, proxy::kErrorNotRunning, "sdk: not running id");

    const std::optional<urnet::HotspotProxyStatus> listening = nlohmann::json::parse(R"({
      "available": true,
      "enabled": true,
      "listening": true,
      "error_id": "",
      "username": "ur-example",
      "password": "examplePassword01234",
      "endpoints": [{
        "interface_name": "Example hotspot",
        "host": "192.0.2.1",
        "http_port": 8080,
        "socks_port": 1080,
        "http_proxy_url": "http://ur-example:examplePassword01234@192.0.2.1:8080",
        "socks_proxy_url": "socks5h://ur-example:examplePassword01234@192.0.2.1:1080"
      }]
    })").get<urnet::HotspotProxyStatus>();
    const proxy::View view = proxy::ViewFor(listening);
    Check(view.switchOn && view.switchEnabled, "sdk: the switch is on");
    Check(view.endpoints.size() == 1, "sdk: one address");
    if (view.endpoints.size() == 1) {
      CheckText("192.0.2.1:8080", view.endpoints[0].http, "sdk: the http proxy");
      CheckText("192.0.2.1:1080", view.endpoints[0].socks, "sdk: the socks proxy");
    }
    CheckText(std::string(kHttpUrl) + "\r\n" + std::string(kSocksUrl), view.connectionDetails,
              "sdk: the details");

    // a device process without a proxy, as the remote answers for one
    const std::optional<urnet::HotspotProxyStatus> unavailable = nlohmann::json::parse(R"({
      "available": false,
      "enabled": false,
      "listening": false,
      "error_id": "",
      "username": "",
      "password": "",
      "endpoints": []
    })").get<urnet::HotspotProxyStatus>();
    const proxy::View none = proxy::ViewFor(unavailable);
    Check(!none.switchEnabled && !none.detailsShown, "sdk: unavailable");

    // the service out of reach, with the choice on
    const std::optional<urnet::HotspotProxyStatus> notRunning = nlohmann::json::parse(R"({
      "available": true,
      "enabled": true,
      "listening": false,
      "error_id": "hotspot_proxy_error_not_running",
      "username": "ur-example",
      "password": "examplePassword01234",
      "endpoints": []
    })").get<urnet::HotspotProxyStatus>();
    const proxy::View unreachable = proxy::ViewFor(notRunning);
    CheckLine(proxy::Line::ConnectToShare, unreachable.line, "sdk: not running");
    Check(!unreachable.newPasswordEnabled, "sdk: not running, no new password");
  }

  // ---- against the SDK header: the devices and a join, as the controller hands them over ----
  {
    CheckText(urnet::HotspotProxyDeviceEventJoined, proxy::kDeviceEventJoined, "sdk: joined id");
    CheckText(urnet::HotspotProxyDeviceEventLeft, proxy::kDeviceEventLeft, "sdk: left id");

    const urnet::HotspotProxyStatus status = nlohmann::json::parse(R"({
      "available": true,
      "enabled": true,
      "listening": true,
      "error_id": "",
      "username": "ur-example",
      "password": "examplePassword01234",
      "endpoints": []
    })").get<urnet::HotspotProxyStatus>();
    const urnet::HotspotProxyDevices devices = nlohmann::json::parse(R"({
      "connected": [{
        "device_id": "192.0.2.20",
        "display_name": "Work laptop",
        "label": "Work laptop",
        "host_name": "example-laptop",
        "address": "192.0.2.20",
        "first_seen_time": 999999820000,
        "last_active_time": 1000000000000,
        "bytes_up": 1200,
        "bytes_down": 34000,
        "rate_up": 2048,
        "rate_down": 0,
        "connection_count": 2
      }],
      "blocked": [{
        "device_id": "192.0.2.30",
        "display_name": "tablet",
        "label": "",
        "host_name": "tablet",
        "address": "192.0.2.30",
        "block_time": 999996400000
      }],
      "total_bytes_up": 5000,
      "total_bytes_down": 70000,
      "total_rate_up": 2048,
      "total_rate_down": 0,
      "max_device_count": 64,
      "notify_on_join": true
    })").get<urnet::HotspotProxyDevices>();
    const proxy::Devices view = proxy::DevicesFor(status, devices);
    Check(view.shown && view.actionsEnabled && view.notifyOn && view.notifyEnabled, "sdk: the sections");
    Check(view.count == proxy::Count{1, 64, false}, "sdk: the count");
    Check(view.connected.size() == 1 && view.connected[0].name == "Work laptop" &&
              proxy::HostNameLine(view.connected[0]) == "example-laptop" && view.connected[0].rateShown &&
              view.connected[0].bytesDown == 34000 && view.connected[0].firstSeenMillis == 999999820000,
          "sdk: the row");
    Check(view.blockedShown && view.blocked.size() == 1 && view.blocked[0].deviceId == "192.0.2.30",
          "sdk: the blocked row");
    Check(view.totalBytesUp == 5000 && view.totalBytesDown == 70000, "sdk: the usage");

    const urnet::HotspotProxyDeviceEvent joined = nlohmann::json::parse(R"({
      "event_type": "joined",
      "reason": "",
      "device": {
        "device_id": "192.0.2.20",
        "display_name": "Work laptop",
        "label": "Work laptop",
        "host_name": "",
        "address": "192.0.2.20",
        "first_seen_time": 1000000000000,
        "last_active_time": 1000000000000,
        "bytes_up": 0,
        "bytes_down": 0,
        "rate_up": 0,
        "rate_down": 0,
        "connection_count": 1
      },
      "notify": true,
      "rejoin": false,
      "link": "urnetwork://hotspot-proxy/devices?device_id=192.0.2.20",
      "notification_tag": "hotspot-proxy-device-192.0.2.20",
      "time": 1000000000000
    })").get<urnet::HotspotProxyDeviceEvent>();
    Check(proxy::JoinNoticeFor(joined) ==
              proxy::JoinNotice{"192.0.2.20", "Work laptop", "urnetwork://hotspot-proxy/devices?device_id=192.0.2.20",
                                "hotspot-proxy-device-192.0.2.20"},
          "sdk: a join's notice, with its link and tag");
    CheckText("urnetwork://hotspot-proxy/devices", urnet::HotspotProxyDevicesLink, "sdk: the screen's link");
    urnet::HotspotProxyDeviceEvent rejoined = joined;
    rejoined.notify = false;
    rejoined.rejoin = true;
    Check(!proxy::JoinNoticeFor(rejoined), "sdk: a rejoin posts nothing");
    proxy::JoinNotices joins;
    Check(joins.Take(joined).has_value() && !joins.Take(joined).has_value(), "sdk: once per join");
  }
#endif

  std::cout << (gCases - gFailures) << "/" << gCases << " hotspot proxy checks passed"
#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
            << " (against urnetwork_sdk.hpp)"
#endif
            << "\n";
  return gFailures == 0 ? 0 : 1;
}
