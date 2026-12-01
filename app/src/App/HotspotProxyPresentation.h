// Everything the Hotspot proxy sheet decides before it touches a XAML object
// (Settings > Hotspot proxy; sdk hotspot_proxy.go): whether its switch is on
// and can be changed, the line that says what keeps the proxy from sharing,
// the addresses and the credentials to copy, whether Copy connection details
// and New password show and work, and the connection details they copy.
//
// The data is the hotspot proxy status of the session's device
// (urnet::HotspotProxyStatus). The proxy runs in the service beside the device
// the session's DeviceRemote reaches, and listens only on the address of this
// computer's mobile hotspot or shared connection; SdkHost reads the status
// through the remote and pushes it. No status is no session: with no device
// there is nothing to read or to turn on, and connecting is what makes one.
//
// It is all here, and all pure, for the reason ExtenderPresentation.h gives:
// the windows solution has no test project and a WinUI 3 app cannot be built
// off Windows, so tools/hotspot-proxy-tests.cpp verifies every decision on any
// host with a C++20 compiler. ViewFor is a template over the status's field
// names, so the tests run it on a plain mirror, and again on the generated
// header's urnet::HotspotProxyStatus when one is available;
// HotspotProxySheet.cpp passes the sdk's status straight in.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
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

}  // namespace urnw::hotspotproxy
