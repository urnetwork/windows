// Everything the Hotspot proxy sheet decides before it touches a XAML object
// (Settings > Hotspot proxy; sdk hotspot_proxy.go, PROXY-DEVICES.md): whether
// its switch is on and can be changed, the line that says what keeps the proxy
// from sharing, the addresses and the credentials to copy, whether Copy
// connection details and New password show and work, and the connection
// details they copy; under them, while the proxy is on, the devices using it,
// as a phone's hotspot screen lists them (DevicesFor), the pages a device's
// tap opens (Flow), and the join notification (JoinNotices). The sdk decides
// which join notifies (a rejoin does not), which device a notification's link
// brings first, and whether to warn that Windows blocks the notifications;
// this draws its answers.
//
// The data is the sheet's ProxyViewController (sdk proxy_view_controller.go),
// which SdkHost opens on the session's device while the sheet shows: its
// status (urnet::HotspotProxyStatus) and its devices, blocked devices, totals,
// limit and setting, gathered in a urnet::HotspotProxyDevices. The proxy runs
// in the service beside the device the session's DeviceRemote reaches, and
// listens only on the address of this computer's mobile hotspot or shared
// connection. No status is no session: with no device there is nothing to read
// or to turn on, and connecting is what makes one.
//
// It is all here, and all pure, for the reason ExtenderPresentation.h gives:
// the windows solution has no test project and a WinUI 3 app cannot be built
// off Windows, so tools/hotspot-proxy-tests.cpp verifies every decision on any
// host with a C++20 compiler. ViewFor, DevicesFor and JoinNoticeFor are
// templates over the sdk structs' field names, so the tests run them on plain
// mirrors, and again on the generated header's urnet:: structs when one is
// available; HotspotProxySheet.cpp and SdkHost.cpp pass the sdk's straight in.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::hotspotproxy {

// The sdk's status error ids (urnet::HotspotProxyError*), mirrored so a build
// that has not seen the SDK header agrees with it. Empty is no error.
inline constexpr std::string_view kErrorNoHotspot = "hotspot_proxy_error_no_hotspot";
inline constexpr std::string_view kErrorListenFailed = "hotspot_proxy_error_listen_failed";
inline constexpr std::string_view kErrorClosed = "hotspot_proxy_error_closed";
inline constexpr std::string_view kErrorNotRunning = "hotspot_proxy_error_not_running";

// Between the lines of the connection details, as Windows breaks lines. The
// details are the same urls in every language: tools read them.
inline constexpr std::string_view kDetailsLineBreak = "\r\n";

// The line under the description: what keeps the proxy from sharing.
enum class Line {
  // nothing to say: off, listening, or closed with its device (the next
  // device's proxy answers for it)
  None,
  // hotspot_proxy_waiting_for_computer_hotspot: on, and this computer shares
  // no connection to listen on
  WaitingForHotspot,
  // hotspot_proxy_connect_to_share: on, and the service that runs it cannot be
  // reached; or no session, so no device to run it
  ConnectToShare,
  // hotspot_proxy_listen_failed, an error: a hotspot address could not be
  // listened on, usually because another app holds its ports
  ListenFailed,
};

// The line for the sdk's error id while the proxy is on. An id this build does
// not know says nothing rather than something wrong.
constexpr Line LineFor(std::string_view errorId) {
  if (errorId == kErrorNoHotspot) return Line::WaitingForHotspot;
  if (errorId == kErrorNotRunning) return Line::ConnectToShare;
  if (errorId == kErrorListenFailed) return Line::ListenFailed;
  return Line::None;
}

// The store key of a line's text, empty for None.
constexpr std::string_view LineKey(Line line) {
  switch (line) {
    case Line::None: return {};
    case Line::WaitingForHotspot: return "hotspot_proxy_waiting_for_computer_hotspot";
    case Line::ConnectToShare: return "hotspot_proxy_connect_to_share";
    case Line::ListenFailed: return "hotspot_proxy_listen_failed";
  }
  return {};
}

// Whether a line is an error, drawn in the danger colour; the others are muted.
constexpr bool LineIsError(Line line) { return line == Line::ListenFailed; }

// An address as a proxy setting takes it: host:port, with an IPv6 host in
// brackets.
inline std::string HostPort(std::string_view host, int64_t port) {
  std::string address;
  if (host.find(':') != std::string_view::npos) {
    address.append("[").append(host).append("]");
  } else {
    address.append(host);
  }
  return address.append(":").append(std::to_string(port));
}

// One address the proxy listens on, as the sheet shows it.
struct Endpoint {
  // the HTTP proxy's host:port (hotspot_proxy_http)
  std::string http;
  // the SOCKS5 proxy's host:port (hotspot_proxy_socks)
  std::string socks;
};

// Everything the sheet draws.
struct View {
  // the switch (hotspot_proxy_share): the owner's choice, changeable only while
  // the service's device runs a proxy
  bool switchOn = false;
  bool switchEnabled = false;
  Line line = Line::None;
  // while on: the addresses, the credentials, Copy connection details, and New
  // password with its note
  bool detailsShown = false;
  std::vector<Endpoint> endpoints;
  // the credentials, once the proxy generated them (the first time it was on)
  bool credentialsShown = false;
  std::string username;
  std::string password;
  // every address's HTTP and SOCKS5 proxy url with the credentials, a line
  // each; Copy connection details shows only while listening, with something
  // to copy
  std::string connectionDetails;
  bool copyDetailsShown = false;
  // New credentials need a running proxy: the service cannot be asked while it
  // cannot be reached, and a device without a proxy drops the request
  bool newPasswordEnabled = false;
};

// The view of a status, or of none. Status is urnet::HotspotProxyStatus, or a
// type with its fields (the tests' mirror).
template <typename Status>
View ViewFor(const std::optional<Status>& status) {
  View view;
  if (!status) {
    view.line = Line::ConnectToShare;
    return view;
  }
  view.switchOn = status->enabled;
  view.switchEnabled = status->available;
  // off: no line and no details, though the credentials are kept for the next
  // time it is on
  if (!status->enabled) return view;
  view.line = LineFor(status->error_id);
  view.detailsShown = true;
  auto addDetailsLine = [&view](const std::string& url) {
    if (url.empty()) return;
    if (!view.connectionDetails.empty()) view.connectionDetails.append(kDetailsLineBreak);
    view.connectionDetails.append(url);
  };
  if (status->endpoints) {
    for (const auto& endpoint : *status->endpoints) {
      view.endpoints.push_back(Endpoint{
          .http = HostPort(endpoint.host, endpoint.http_port),
          .socks = HostPort(endpoint.host, endpoint.socks_port),
      });
      addDetailsLine(endpoint.http_proxy_url);
      addDetailsLine(endpoint.socks_proxy_url);
    }
  }
  if (!status->username.empty()) {
    view.credentialsShown = true;
    view.username = status->username;
    view.password = status->password;
  }
  view.copyDetailsShown = status->listening && !view.connectionDetails.empty();
  view.newPasswordEnabled = status->available && status->error_id != kErrorNotRunning;
  return view;
}

// ---- the devices on the proxy (sdk PROXY-DEVICES.md, "What the UI shows") ----
//
// Under the details, while the proxy is on: Connected devices with their count
// and a row each, the session's Data usage, Blocked devices with Allow and the
// note that a block is on the address, and Notify when a device joins. Off,
// the proxy runs nothing, so there are no devices and no usage, as the details
// hide while it is off. Every value is the controller's: the sdk keeps the
// devices, their order (the order they joined), their usage and the blocks.

// The sdk's device event types (urnet::HotspotProxyDeviceEvent*), mirrored as
// the error ids are.
inline constexpr std::string_view kDeviceEventJoined = "joined";
inline constexpr std::string_view kDeviceEventLeft = "left";

// The unit a device row words how long the device has been connected in, with
// the provider_connected_duration_* strings ("42s", "12m", "3h 5m").
enum class DurationUnit {
  // no join time to count from
  None,
  // under a minute
  Seconds,
  // under an hour
  Minutes,
  // hours, and the minutes past them
  Hours,
};

struct Duration {
  DurationUnit unit = DurationUnit::None;
  int64_t hours = 0;
  int64_t minutes = 0;
  int64_t seconds = 0;

  bool operator==(const Duration&) const = default;
};

// From the device's join (unix milliseconds, 0 for none) to now. A join ahead
// of a skewed clock reads as just now.
constexpr Duration ConnectedFor(int64_t firstSeenMillis, int64_t nowMillis) {
  if (firstSeenMillis <= 0) return {};
  const int64_t elapsedMillis = nowMillis - firstSeenMillis;
  const int64_t seconds = 0 < elapsedMillis ? elapsedMillis / 1000 : 0;
  constexpr int64_t kMinute = 60;
  constexpr int64_t kHour = 60 * kMinute;
  if (seconds < kMinute) return {DurationUnit::Seconds, 0, 0, seconds};
  if (seconds < kHour) return {DurationUnit::Minutes, 0, seconds / kMinute, 0};
  return {DurationUnit::Hours, seconds / kHour, (seconds % kHour) / kMinute, 0};
}

// The store key a duration reads with; empty for none.
constexpr std::string_view DurationKey(DurationUnit unit) {
  switch (unit) {
    case DurationUnit::None: return {};
    case DurationUnit::Seconds: return "provider_connected_duration_seconds";
    case DurationUnit::Minutes: return "provider_connected_duration_minutes";
    case DurationUnit::Hours: return "provider_connected_duration_hours";
  }
  return {};
}

// The count beside Connected devices: the plain count, or while the list is
// full, hotspot_proxy_device_count_full with the count and the limit.
struct Count {
  int64_t count = 0;
  int64_t max = 0;
  bool full = false;

  bool operator==(const Count&) const = default;
};

constexpr Count CountFor(int64_t count, int64_t max) {
  return Count{.count = count, .max = max, .full = 0 < max && max <= count};
}

// A device's name: the sdk's display name (the owner's label, else the host
// name, else the address), or the address when a device process sent none.
inline std::string NameOf(std::string_view displayName, std::string_view address) {
  return std::string(displayName.empty() ? address : displayName);
}

// One connected device's row, and the page its tap opens.
struct DeviceRow {
  // opaque: passed back to the actions
  std::string deviceId;
  std::string name;
  std::string address;
  // what the hotspot calls the device, "" when it does not (HostNameLine)
  std::string hostName;
  // the owner's label, which the page's name field starts with; empty for none
  std::string label;
  // when it joined, unix milliseconds: how long it has been connected
  int64_t firstSeenMillis = 0;
  // since it joined
  int64_t bytesUp = 0;
  int64_t bytesDown = 0;
  // bytes per second, on the right of the row only while it moves data
  bool rateShown = false;
  int64_t rateUp = 0;
  int64_t rateDown = 0;
  // the device a join notification's link opened the sheet on: first, and
  // marked
  bool focused = false;

  bool operator==(const DeviceRow&) const = default;
};

// One blocked device's row, with Allow.
struct BlockedRow {
  std::string deviceId;
  std::string name;
  std::string address;

  bool operator==(const BlockedRow&) const = default;
};

// Everything the device sections draw.
struct Devices {
  // the sections: only while the proxy is on
  bool shown = false;
  Count count;
  // the order they joined
  std::vector<DeviceRow> connected;
  // No devices connected, in the rows' place
  bool emptyShown = false;
  // Data usage: since the proxy was turned on, the devices that left included
  int64_t totalBytesUp = 0;
  int64_t totalBytesDown = 0;
  // Blocked devices and its note: only while a device is blocked
  bool blockedShown = false;
  std::vector<BlockedRow> blocked;
  // Notify when a device joins: the sdk's setting, off until turned on. It
  // can be changed with a device process that has a proxy: while that process
  // cannot be reached, the remote queues it for the next sync.
  bool notifyOn = false;
  bool notifyEnabled = false;
  // A row's page, Rename, Disconnect and Allow need a running proxy, as New
  // password does: the remote drops them while the service cannot be reached.
  bool actionsEnabled = false;
  // Under the notify switch: the line that says Windows blocks the app's
  // notifications, with Open Settings. The controller's answer
  // (GetNotificationsBlocked: the switch on and Windows blocking them), shown
  // with the sections.
  bool notificationsBlockedShown = false;

  bool operator==(const Devices&) const = default;
};

// The device sections of a snapshot. Status is urnet::HotspotProxyStatus and
// DeviceSet urnet::HotspotProxyDevices, or types with their fields (the tests'
// mirrors). `focusDeviceId` is the device a join notification's link opened the
// sheet on (the controller's GetFocusDeviceId, "" for none), and
// `notificationsBlocked` the controller's GetNotificationsBlocked. No snapshot
// (no session) draws Devices{}: nothing.
template <typename Status, typename DeviceSet>
Devices DevicesFor(const Status& status, const DeviceSet& devices, std::string_view focusDeviceId = {},
                   bool notificationsBlocked = false) {
  Devices view;
  view.shown = status.enabled;
  if (!view.shown) return view;
  view.notificationsBlockedShown = notificationsBlocked;
  view.actionsEnabled = status.available && status.error_id != kErrorNotRunning;
  view.notifyEnabled = status.available;
  view.notifyOn = devices.notify_on_join;
  if (devices.connected) {
    for (const auto& device : *devices.connected) {
      DeviceRow row;
      row.deviceId = device.device_id;
      row.name = NameOf(device.display_name, device.address);
      row.address = device.address;
      row.hostName = device.host_name;
      row.label = device.label;
      row.firstSeenMillis = device.first_seen_time;
      row.bytesUp = device.bytes_up;
      row.bytesDown = device.bytes_down;
      row.rateShown = 0 < device.rate_up || 0 < device.rate_down;
      if (row.rateShown) {
        row.rateUp = device.rate_up;
        row.rateDown = device.rate_down;
      }
      view.connected.push_back(std::move(row));
    }
  }
  // the focus device first, the others in the order they joined
  if (!focusDeviceId.empty()) {
    for (std::size_t i = 0; i < view.connected.size(); ++i) {
      if (view.connected[i].deviceId != focusDeviceId) continue;
      DeviceRow focused = std::move(view.connected[i]);
      focused.focused = true;
      view.connected.erase(view.connected.begin() + static_cast<std::ptrdiff_t>(i));
      view.connected.insert(view.connected.begin(), std::move(focused));
      break;
    }
  }
  view.count = CountFor(static_cast<int64_t>(view.connected.size()), devices.max_device_count);
  view.emptyShown = view.connected.empty();
  view.totalBytesUp = devices.total_bytes_up;
  view.totalBytesDown = devices.total_bytes_down;
  if (devices.blocked) {
    for (const auto& device : *devices.blocked) {
      view.blocked.push_back(BlockedRow{
          .deviceId = device.device_id,
          .name = NameOf(device.display_name, device.address),
          .address = device.address,
      });
    }
  }
  view.blockedShown = !view.blocked.empty();
  return view;
}

// The row of `deviceId`, or null when it is not connected.
inline const DeviceRow* RowOf(const Devices& devices, std::string_view deviceId) {
  for (const DeviceRow& row : devices.connected) {
    if (row.deviceId == deviceId) return &row;
  }
  return nullptr;
}

// ---- a device's pages ----
//
// A row's tap opens its device's page in the list's place: its name, address
// and host name, a name field with Rename, and Disconnect. Disconnect asks
// first, in the page's place again, since one ContentDialog shows at a time and
// the sheet is one. Only the confirmation's Disconnect disconnects, and it
// names the device as its page opened.

enum class Page {
  List,
  Device,
  Confirm,
};

struct Flow {
  Page page = Page::List;
  std::string deviceId;
  // the device's name as its page opened: the page's title and the
  // confirmation's
  std::string name;

  bool operator==(const Flow&) const = default;
};

// A row's tap: its device's page, while the proxy can take an action.
inline Flow OpenDevice(const Flow& flow, const DeviceRow& row, bool actionsEnabled) {
  if (!actionsEnabled || row.deviceId.empty()) return flow;
  return Flow{.page = Page::Device, .deviceId = row.deviceId, .name = row.name};
}

// The device page's Disconnect: the confirmation.
inline Flow AskDisconnect(const Flow& flow) {
  if (flow.page != Page::Device) return flow;
  Flow next = flow;
  next.page = Page::Confirm;
  return next;
}

// Cancel: the confirmation goes back to its device's page, the page to the
// list.
inline Flow Back(const Flow& flow) {
  if (flow.page != Page::Confirm) return Flow{};
  Flow next = flow;
  next.page = Page::Device;
  return next;
}

// What a page's answer does: the page to show next, and the device and the
// label to write, empty for nothing.
struct Answer {
  Flow flow;
  std::string deviceId{};
  std::string label{};
};

// The confirmation's Disconnect: the list again, and the one device to
// disconnect. Anywhere else, nothing.
inline Answer ConfirmDisconnect(const Flow& flow) {
  if (flow.page != Page::Confirm) return Answer{.flow = flow, .deviceId = {}, .label = {}};
  return Answer{.flow = Flow{}, .deviceId = flow.deviceId, .label = {}};
}

// The device page's Rename: the list again, and the device and the name typed,
// as typed (the sdk trims and cuts it, and an empty one removes the label).
inline Answer Rename(const Flow& flow, std::string label) {
  if (flow.page != Page::Device) return Answer{.flow = flow, .deviceId = {}, .label = {}};
  return Answer{.flow = Flow{}, .deviceId = flow.deviceId, .label = std::move(label)};
}

// A new snapshot: a page whose device left the list, or that can no longer
// act (the proxy off, or the service out of reach), closes to the list.
inline Flow Follow(const Flow& flow, const Devices& devices) {
  if (flow.page == Page::List) return flow;
  if (!devices.shown || !devices.actionsEnabled || !RowOf(devices, flow.deviceId)) return Flow{};
  return flow;
}

// The device page's line under its name: the host name, when there is one and
// the name is not already it (a label names the device).
inline std::string HostNameLine(const DeviceRow& row) {
  return row.hostName == row.name ? std::string() : row.hostName;
}

// The name field's placeholder: what the device is called without a label.
inline std::string NamePlaceholder(const DeviceRow& row) {
  return row.hostName.empty() ? row.address : row.hostName;
}

// ---- the join notification ----
//
// The app posts it (Windows has no device process with a screen): a join the
// sdk tells with its notify setting on, titled hotspot_proxy_device_joined_title
// and saying hotspot_proxy_device_joined_body with the device's name.

struct JoinNotice {
  std::string deviceId;
  std::string name;
  // what a click opens: the sheet on this device (the event's Link,
  // urnetwork://hotspot-proxy/devices?device_id=<id>)
  std::string link;
  // one per device, so its next join replaces it where a notification can be
  // replaced (the event's NotificationTag); the tray's cannot
  std::string tag;

  bool operator==(const JoinNotice&) const = default;
};

// The notice of an event: exactly a join whose Notify is true, which the sdk
// sets from the setting at the join and leaves false for a rejoin (after a
// proxy restart or new credentials). Never decided from Rejoin or the setting
// here. Event is urnet::HotspotProxyDeviceEvent, or a type with its fields.
template <typename Event>
std::optional<JoinNotice> JoinNoticeFor(const Event& event) {
  if (event.event_type != kDeviceEventJoined || !event.notify || !event.device) {
    return std::nullopt;
  }
  if (event.device->device_id.empty()) return std::nullopt;
  return JoinNotice{.deviceId = event.device->device_id,
                    .name = NameOf(event.device->display_name, event.device->address),
                    .link = event.link,
                    .tag = event.notification_tag};
}

// The joins a session has posted, so each is posted once: a join told twice (a
// second listener, an event delivered again) is not posted again. A join is its
// device and the time it joined; a device that leaves and joins again is a new
// join. Not safe for concurrent use: SdkHost holds a lock around it.
class JoinNotices {
 public:
  // The sdk keeps at most 64 devices at once; a join older than this many
  // later ones cannot be told again.
  static constexpr std::size_t kJoinsKept = 128;

  // The notice to post for `event`, once per join.
  template <typename Event>
  std::optional<JoinNotice> Take(const Event& event) {
    std::optional<JoinNotice> notice = JoinNoticeFor(event);
    if (!notice) return std::nullopt;
    // the join's own time, else the event's
    const int64_t joinTime =
        0 < event.device->first_seen_time ? event.device->first_seen_time : event.time;
    for (const Join& join : joins_) {
      if (join.deviceId == notice->deviceId && join.time == joinTime) return std::nullopt;
    }
    joins_.push_back(Join{.deviceId = notice->deviceId, .time = joinTime});
    if (kJoinsKept < joins_.size()) joins_.pop_front();
    return notice;
  }

  // A new session: nothing of the last one is told again.
  void Reset() { joins_.clear(); }

 private:
  struct Join {
    std::string deviceId;
    int64_t time = 0;
  };
  std::deque<Join> joins_;
};

}  // namespace urnw::hotspotproxy
