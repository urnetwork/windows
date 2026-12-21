// Executable spec for the split rules' upkeep in the service
// (Service/SplitRules.h; owner decisions 2026-12-21): which programs go out
// directly, which children of a named app the firewall names with it (the
// split-tunnel driver excludes them), which open connections a change of the
// rules resets so they reconnect on their new path, and the service's kept
// copy of the rules. Run against the header the service compiles, on any host
// with a C++20 compiler; tests/split_rules_test.go builds and runs it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "SplitRules.h"

using namespace urnw::split;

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

// Synthetic programs.
const std::string kGame = "C:\\Program Files\\Example Games\\game.exe";
const std::string kGameHelper = "C:\\Program Files\\Example Games\\helper\\web-helper.exe";
const std::string kBrowser = "C:\\Program Files\\Example Browser\\browser.exe";
const std::string kMail = "C:\\Program Files\\Example Mail\\mail.exe";
const std::string kShell = "C:\\Windows\\System32\\cmd.exe";
const std::string kService = "C:\\Program Files\\URnetwork\\urnetworkd.exe";
const std::string kApp = "C:\\Program Files\\URnetwork\\URnetwork.exe";

Rules Exclude(std::vector<std::string> apps, std::vector<std::string> routes = {}) {
  Rules r;
  r.app_paths = std::move(apps);
  r.bypass_routes = std::move(routes);
  return r;
}

Rules Include(std::vector<std::string> apps) {
  Rules r;
  r.include_mode = true;
  r.app_paths = std::move(apps);
  return r;
}

uint32_t V4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  return (uint32_t{a} << 24) | (uint32_t{b} << 16) | (uint32_t{c} << 8) | d;
}

Connection Tcp(const std::string& image, uint32_t remote, bool onTun, bool local = false) {
  Connection c;
  c.pid = 100;
  c.image_path = image;
  c.remote = remote;
  c.on_tun = onTun;
  c.local_destination = local;
  return c;
}

void TestGoesDirect() {
  std::cout << "GoesDirect\n";
  Check(GoesDirect(Exclude({kGame}), kGame), "an excluded app goes out directly");
  Check(GoesDirect(Exclude({kGame}), "c:/program files/example games/GAME.EXE"),
        "paths compare without case and either separator, as the driver's do");
  Check(!GoesDirect(Exclude({kGame}), kMail), "a program Exclude mode does not name is meant for the VPN");
  Check(!GoesDirect(Include({kBrowser}), kBrowser), "an included app is meant for the VPN");
  Check(GoesDirect(Include({kBrowser}), kMail), "in Include mode a program it does not name goes out directly");
  Check(!GoesDirect(Include({}), kMail) && IncludesNothing(Include({})),
        "Include mode with no app is no rule: nothing goes out directly");
  Check(!GoesDirect(Rules{}, kMail), "no rules: nothing goes out directly");
}

void TestDescendantImages() {
  std::cout << "DescendantImages\n";
  const std::vector<Process> processes = {
      {10, 1, kGame, 1000},
      {11, 10, kGameHelper, 1100},      // a child with an image of its own
      {12, 11, kGameHelper, 1200},      // a grandchild with the same image
      {13, 10, kShell, 1300},           // a system tool: never named
      {14, 11, kMail, 1400},            // a grandchild with another image
      {20, 1, kBrowser, 900},
      {21, 10, kBrowser + ".old", 500}, // older than its "parent": a reused id
      {30, 99, kMail, 50},              // under no named app
  };
  const std::vector<std::string> images = DescendantImages(Exclude({kGame}), processes, "C:\\Windows");
  Check(images == std::vector<std::string>{kGameHelper, kMail},
        "the running descendants' own images, each once, without system tools or a reused parent id");
  Check(DescendantImages(Exclude({kGame}), processes, "").size() == 3,
        "with no system root even the system tool is named");
  Check(DescendantImages(Include({kGame}), processes, "C:\\Windows") == images,
        "Include mode names an included app's children too (the driver keeps them in the tunnel)");
  Check(DescendantImages(Include({}), processes, "C:\\Windows").empty() &&
            DescendantImages(Rules{}, processes, "C:\\Windows").empty(),
        "no named app, no children");
  std::vector<Process> many = {{1, 0, kGame, 1}};
  for (uint32_t i = 0; i < 100; ++i)
    many.push_back({1000 + i, 1, "C:\\Example\\tool-" + std::to_string(i) + ".exe", 2});
  Check(DescendantImages(Exclude({kGame}), many, "C:\\Windows").size() == kMaxDescendantImages,
        "at most kMaxDescendantImages images, so the policy stays a bounded size");
  const Rules with = WithDescendants(Exclude({kGame}), images);
  Check(with.app_paths == std::vector<std::string>{kGame, kGameHelper, kMail} && GoesDirect(with, kGameHelper),
        "the firewall's rules name the children with their parent's rule");
}

void TestConnectionsToReset() {
  std::cout << "ConnectionsToReset\n";
  const uint32_t pub = V4(192, 0, 2, 1);
  const uint32_t lan = V4(192, 168, 1, 20);
  const std::vector<std::string> own = {kService, kApp};
  const std::vector<Connection> conns = {
      Tcp(kGame, pub, true),        // 0: the game, through the tunnel
      Tcp(kGame, pub, false),       // 1: the game, on the physical interface
      Tcp(kGame, lan, false, true), // 2: the game, to the LAN
      Tcp(kMail, pub, true),        // 3: mail, through the tunnel
      Tcp(kMail, pub, false),       // 4: mail, on the physical interface
      Tcp(kService, pub, false),    // 5: our service
      Tcp(kApp, pub, false),        // 6: our app
      Tcp(kMail, V4(203, 0, 113, 140), false),  // 7: mail, to a host routed locally
  };
  // Exclude the game: its tunnel connection moves out, while the driver can
  // move its new sockets.
  Check(ConnectionsToReset(Rules{}, Exclude({kGame}), conns, true, own) == std::vector<size_t>{0},
        "excluding an app resets its connection through the tunnel, and only that");
  Check(ConnectionsToReset(Rules{}, Exclude({kGame}), conns, false, own).empty(),
        "without the driver a reconnect would take the tunnel again: nothing is reset");
  // Stop excluding it: its physical connection is now held by the firewall.
  Check(ConnectionsToReset(Exclude({kGame}), Rules{}, conns, true, own) == std::vector<size_t>{1},
        "an app no longer excluded has its connection on the physical interface reset");
  // Include the browser: every other program now goes out directly, mail's
  // tunnel connection moves out; our own images are never reset.
  Check(ConnectionsToReset(Rules{}, Include({kBrowser}), conns, true, own) == std::vector<size_t>{0, 3},
        "Include mode moves every program it does not name out of the tunnel, ours left alone");
  // From Include mode back to none: the physical connections of what went out
  // directly are held now; the host routed locally stays direct.
  Rules includeWithRoute = Include({kBrowser});
  includeWithRoute.bypass_routes = {"203.0.113.136/29"};
  Rules routeOnly = Exclude({}, {"203.0.113.136/29"});
  Check(ConnectionsToReset(includeWithRoute, routeOnly, conns, true, own) == std::vector<size_t>{1, 4},
        "leaving Include mode resets what went out directly, but a host still routed locally");
  Check(ConnectionsToReset(routeOnly, Rules{}, conns, true, own) == std::vector<size_t>{7},
        "a host no longer routed locally has its connection on the physical interface reset");
  Check(ConnectionsToReset(Rules{}, routeOnly, conns, true, own).empty(),
        "a host newly routed locally is the sdk's to move inside the tunnel: nothing is reset");
  Check(ConnectionsToReset(Exclude({kGame}), Exclude({kGame}), conns, true, own).empty(),
        "unchanged rules reset nothing");
}

void TestParseV4Network() {
  std::cout << "ParseV4Network\n";
  const auto n = ParseV4Network("203.0.113.137/29");
  Check(n && n->Contains(V4(203, 0, 113, 136)) && n->Contains(V4(203, 0, 113, 143)) &&
            !n->Contains(V4(203, 0, 113, 144)),
        "a network with host bits set holds its whole range");
  Check(ParseV4Network("192.0.2.77") && ParseV4Network("192.0.2.77")->prefix == 32, "a host is a /32");
  for (const char* bad : {"example.com", "2001:db8::/32", "192.0.2.256", "192.0.2.1/33", "192.0.2/24",
                          "192.0.2.1/", "", "1.2.3.4.5"}) {
    Check(!ParseV4Network(bad), std::string("not an IPv4 network: ") + bad);
  }
}

void TestRulesFile() {
  std::cout << "the kept rules\n";
  Rules r = Include({kBrowser, kMail});
  r.bypass_routes = {"192.0.2.77", "example.com"};
  const auto back = RulesFromJson(RulesToJson(r));
  Check(back && *back == r, "the kept copy reads back as written");
  Check(!RulesFromJson("{\"version\":2,\"app_paths\":[\"x\"]}"), "a version this build does not know is no rules");
  Check(!RulesFromJson("not json") && !RulesFromJson("{\"version\":1,\"app_paths\":7}"),
        "a file that does not parse is no rules");
}

}  // namespace

int main() {
  TestGoesDirect();
  TestDescendantImages();
  TestConnectionsToReset();
  TestParseV4Network();
  TestRulesFile();
  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
