// Executable spec for the Hotspot proxy sheet (App/HotspotProxyPresentation.h;
// sdk hotspot_proxy.go): the switch, the line for each error id, the addresses
// and the credentials to copy, Copy connection details and the text it copies,
// and New password.
//
//   c++ -std=c++20 -I ../src/App hotspot-proxy-tests.cpp -o /tmp/hotspot-proxy-tests && /tmp/hotspot-proxy-tests
//
// With URNW_HOTSPOT_PROXY_TESTS_SDK the view runs on the generated header's own
// urnet::HotspotProxyStatus, parsed through its json conversions, and the
// mirrored error ids are held to the header's. The header needs nlohmann/json;
// both are system includes because the generated code does not build with
// -Wextra -Werror:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -DURNW_HOTSPOT_PROXY_TESTS_SDK -I ../src/App -isystem <dir of urnetwork_sdk.hpp> -isystem <dir of nlohmann/> hotspot-proxy-tests.cpp -o ...
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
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
#else
// The fields of the sdk's structs, by the generated wrapper's names and types.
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
#endif

  std::cout << (gCases - gFailures) << "/" << gCases << " hotspot proxy checks passed"
#if defined(URNW_HOTSPOT_PROXY_TESTS_SDK)
            << " (against urnetwork_sdk.hpp)"
#endif
            << "\n";
  return gFailures == 0 ? 0 : 1;
}
