// Executable spec for the network's own routes (Service/NetworkRoutes.h, NetworkRoutesFeed.h): which prefixes of the
// sdk's list become routes and which are refused, what a changed list adds and removes, that a capture route never
// goes with the list, what the crash path finds, which of the computer's addresses the sdk is told, and that the
// listener's list reaches the installing thread once, newest first and never from an ended session.
//
//   c++ -std=c++20 -pthread -I ../src/Service network-routes-tests.cpp -o network-routes-tests && ./network-routes-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "NetworkRoutes.h"
#include "NetworkRoutesFeed.h"

using namespace urnw::net;
using namespace std::chrono_literals;

namespace {

int gFailures = 0;

void Check(bool condition, const std::string& what) {
  if (condition) return;
  ++gFailures;
  std::printf("FAIL: %s\n", what.c_str());
}

const std::vector<std::string> kTunnel = {"10.200.7.1", "fd00:7572:6e65::1", "192.0.2.53", "2001:db8::53"};

void ListBecomesRoutes() {
  const NetworkRoutePlan none = PlanNetworkRoutes({}, kTunnel);
  Check(none.routes.empty() && none.refused.empty(), "an empty list is the empty plan");

  const NetworkRoutePlan plan =
      PlanNetworkRoutes({"192.168.40.0/24", "100.96.1.2/32", "10.77.0.0/16", "100.96.1.2/32", "fd12:3456::/48"}, kTunnel);
  Check(plan.refused.empty(), "sound prefixes are all taken");
  Check(plan.routes.v4 == std::vector<V4Prefix>{{0x0A4D0000u, 16}, {0x64600102u, 32}, {0xC0A82800u, 24}},
        "the IPv4 routes, sorted and none twice");
  Check(plan.routes.v6 == std::vector<V6Prefix>{{0xFD12'3456'0000'0000ull, 0, 48}}, "the IPv6 route");
}

void Refusals() {
  const struct {
    const char* text;
    RouteRefusal why;
  } cases[] = {
      {"", RouteRefusal::Malformed},
      {"10.77.0.0", RouteRefusal::Malformed},
      {"10.77.0.0/", RouteRefusal::Malformed},
      {"10.77.0.0/33", RouteRefusal::Malformed},
      {"10.77.0.0/016", RouteRefusal::Malformed},
      {"10.77.0.0/-1", RouteRefusal::Malformed},
      {"10.77.0.0/16 ", RouteRefusal::Malformed},
      {"10.77.0.1/16", RouteRefusal::Malformed},  // bits past the length
      {"nas.example/32", RouteRefusal::Malformed},
      {"fd12::/129", RouteRefusal::Malformed},
      {"fd12::1/64", RouteRefusal::Malformed},
      {"0.0.0.0/0", RouteRefusal::Default},
      {"::/0", RouteRefusal::Default},
      {"0.0.0.0/1", RouteRefusal::Loopback},
      {"128.0.0.0/1", RouteRefusal::LinkLocal},
      {"127.0.0.1/32", RouteRefusal::Loopback},
      {"::1/128", RouteRefusal::Loopback},
      {"169.254.0.0/16", RouteRefusal::LinkLocal},
      {"169.254.169.254/32", RouteRefusal::LinkLocal},
      {"fe80::/10", RouteRefusal::LinkLocal},
      {"fe80::1/128", RouteRefusal::LinkLocal},
      {"224.0.0.251/32", RouteRefusal::Multicast},
      {"ff02::fb/128", RouteRefusal::Multicast},
      {"0.0.0.0/32", RouteRefusal::Reserved},
      {"255.255.255.255/32", RouteRefusal::Reserved},
      {"::ffff:10.77.0.1/128", RouteRefusal::Reserved},
      {"8.0.0.0/6", RouteRefusal::TooWide},
      {"2000::/3", RouteRefusal::TooWide},
      {"10.0.0.0/8", RouteRefusal::CoversTunnel},
      {"10.200.7.0/24", RouteRefusal::CoversTunnel},
      {"10.200.7.1/32", RouteRefusal::CoversTunnel},
      {"192.0.2.0/24", RouteRefusal::CoversTunnel},  // a resolver of the tunnel
      {"fd00:7572:6e65::/64", RouteRefusal::CoversTunnel},
      {"2001:db8::53/128", RouteRefusal::CoversTunnel},
  };
  for (const auto& c : cases) {
    const NetworkRoutePlan plan = PlanNetworkRoutes({c.text, "10.77.0.0/16"}, kTunnel);
    Check(plan.refused == std::vector<RefusedRoute>{{c.text, c.why}},
          std::string("refused as ") + ToString(c.why) + ": \"" + c.text + "\"" +
              (plan.refused.empty() ? ", was taken" : std::string(", was ") + ToString(plan.refused[0].why)));
    Check(plan.routes.v4 == std::vector<V4Prefix>{{0x0A4D0000u, 16}} && plan.routes.v6.empty(),
          std::string("the sound prefix beside it stays: ") + c.text);
  }
  Check(PlanNetworkRoutes({"10.0.0.0/8"}, {"not an address", ""}).refused.empty(),
        "10.0.0.0/8 alone is a network's, with no tun address in it");

  std::vector<std::string> many;
  for (int i = 0; i < static_cast<int>(kMaxNetworkRoutes) + 3; ++i)
    many.push_back("10.77." + std::to_string(i / 256) + "." + std::to_string(i % 256) + "/32");
  const NetworkRoutePlan full = PlanNetworkRoutes(many, kTunnel);
  Check(full.routes.size() == kMaxNetworkRoutes && full.refused.size() == 3 &&
            full.refused[0].why == RouteRefusal::TooMany,
        "a list past the limit keeps its first prefixes");
}

void ChangesAndTheCaptureSet() {
  const NetworkRouteSet before = PlanNetworkRoutes({"10.77.0.0/16", "100.96.1.2/32", "fd12::/48"}, {}).routes;
  const NetworkRouteSet after = PlanNetworkRoutes({"10.77.0.0/17", "100.96.1.2/32"}, {}).routes;
  const NetworkRouteSet add = RoutesOnlyIn(after, before);
  const NetworkRouteSet remove = RoutesOnlyIn(before, after);
  Check(add.v4 == std::vector<V4Prefix>{{0x0A4D0000u, 17}} && add.v6.empty(), "only the new route is added");
  Check(remove.v4 == std::vector<V4Prefix>{{0x0A4D0000u, 16}} && remove.v6.size() == 1, "only the gone ones are removed");
  Check(RoutesOnlyIn(before, before).empty(), "the same list changes nothing");
  Check(RoutesOnlyIn(before, {}) == before, "an empty list removes every one");

  Check(TunRoutesFor(before, true) == before, "a dual-stack tun takes both families");
  Check(TunRoutesFor(before, false).v6.empty() && TunRoutesFor(before, false).v4 == before.v4,
        "a tun without IPv6 gets no IPv6 route");
  // a prefix that is a capture route has its route already, and must not go with the list
  NetworkRouteSet captured;
  captured.v4 = {kTunCaptureV4[10], {0x0A4D0000u, 16}};
  captured.v6 = {kTunCaptureV6[3]};
  Check(TunRoutesFor(captured, true).v4 == std::vector<V4Prefix>{{0x0A4D0000u, 16}} &&
            TunRoutesFor(captured, true).v6.empty(),
        "a capture route is never one of the list's");

  Check(CommonPart(V4Prefix{0x0A4D0909u, 32}, V4Prefix{0x0A4D0000u, 16}) == V4Prefix{0x0A4D0909u, 32},
        "a host in a route");
  Check(CommonPart(V4Prefix{0x0A000000u, 8}, V4Prefix{0x0A4D0000u, 16}) == V4Prefix{0x0A4D0000u, 16},
        "a network around a route");
  Check(!CommonPart(V4Prefix{0x0A4E0000u, 16}, V4Prefix{0x0A4D0000u, 16}), "two networks apart");
}

void TheCrashPathFindsThem() {
  static NetworkRouteLedger ledger;
  const auto read = [] {
    NetworkRouteSet found;
    ledger.ForEach([&](const V4Prefix& p) { found.v4.push_back(p); }, [&](const V6Prefix& p) { found.v6.push_back(p); });
    detail::SortUnique(found.v4);
    detail::SortUnique(found.v6);
    return found;
  };
  Check(read().empty(), "nothing before the first route");
  const NetworkRouteSet routes = PlanNetworkRoutes({"10.77.0.0/16", "100.96.1.2/32", "fd12::/48"}, {}).routes;
  for (const auto& p : routes.v4) ledger.Add(p);
  for (const auto& p : routes.v4) ledger.Add(p);  // again: once
  for (const auto& p : routes.v6) ledger.Add(p);
  std::size_t count = 0;
  ledger.ForEach([&](const V4Prefix&) { ++count; }, [&](const V6Prefix&) { ++count; });
  Check(read() == routes && count == 3, "every route on the tun, once");
  ledger.Remove(routes.v4[0]);
  Check(read().v4 == std::vector<V4Prefix>{routes.v4[1]} && read().v6 == routes.v6, "a removed one is gone");
  ledger.Clear();
  Check(read().empty(), "cleared with the tunnel");
}

void OwnAddresses() {
  PathAdapter wifi{false, true, {"192.168.1.20", "fe80::20", "2001:db8:1::20"}, {"192.168.1.1", "fe80::1"},
                   {"192.168.1.1", "203.0.113.53", "fec0:0:0:ffff::1"}};
  const PathAdapter tun{true, true, {"10.200.7.1", "fd00:7572:6e65::1"}, {}, {"192.0.2.53"}};
  const PathAdapter vm{false, true, {"172.20.0.1"}, {}, {}};
  const PathAdapter unplugged{false, false, {"169.254.9.9"}, {"198.51.100.1"}, {"198.51.100.1"}};

  const auto told = LocalAddressesOf({wifi, tun, vm, unplugged});
  Check(told == std::vector<std::string>{"172.20.0.1", "192.168.1.1", "192.168.1.20", "2001:db8:1::20", "203.0.113.53",
                                         "fe80::1", "fe80::20"},
        "every address, gateway and resolver of the adapters that are up, once, and nothing of the tun");

  Check(!LocalAddressesOf({}), "no adapter: not known");
  Check(!LocalAddressesOf({tun}), "the tun alone: not known");
  PathAdapter part = wifi;
  part.gateways.clear();
  Check(!LocalAddressesOf({part, tun, vm}), "no gateway: not known");
  part = wifi;
  part.resolvers = {"fec0:0:0:ffff::1"};
  Check(!LocalAddressesOf({part, tun, vm}), "no resolver but Windows' stand-in: not known");
  part = wifi;
  part.addresses.clear();
  Check(!LocalAddressesOf({part, tun, vm}), "no address: not known");
  part = wifi;
  part.up = false;
  Check(!LocalAddressesOf({part, tun, vm}), "an adapter that is down says nothing");
  part = wifi;
  part.resolvers = {"127.0.0.1"};
  const auto stub = LocalAddressesOf({part});
  Check(stub && std::find(stub->begin(), stub->end(), "127.0.0.1") == stub->end(),
        "a resolver on this computer is known, and no address of the path");
}

void TheFeed() {
  using Work = NetworkRoutesFeed::Work;
  NetworkRoutesFeed feed;
  feed.Tell(1, {"10.77.0.0/16"});  // no session yet
  const uint64_t first = feed.Begin();
  Check(feed.Current(first) && !feed.Current(first + 1) && !feed.Current(0), "one session is current");
  feed.Tell(first, {"10.77.0.0/16"});
  feed.Tell(first, {"10.78.0.0/16"});
  std::optional<Work> work = feed.Wait();
  Check(work && work->session == first && work->routes == std::vector<std::string>{"10.78.0.0/16"},
        "the newest list alone");

  // work that could not be done waits its turn, and gives way to a newer list
  feed.Retry(*work, 1h);
  feed.Tell(first, {});
  work = feed.Wait();
  Check(work && work->routes && work->routes->empty(), "an empty list is a list");
  feed.Tell(first, {"10.79.0.0/16"});
  feed.Retry(Work{first, std::vector<std::string>{"10.78.0.0/16"}}, 0ms);
  feed.AskAgainAfter(first, 0ms);
  work = feed.Wait();
  Check(work && work->routes == std::vector<std::string>{"10.79.0.0/16"}, "a retry never replaces a newer list");
  feed.AskAgainAfter(first, 1ms);
  work = feed.Wait();
  Check(work && work->session == first && !work->routes, "asked to read the device again");

  feed.Tell(first, {"10.80.0.0/16"});
  feed.End();
  const uint64_t second = feed.Begin();
  Check(second != first, "a session's number is its own");
  feed.Tell(first, {"10.81.0.0/16"});
  feed.Retry(Work{first, std::nullopt}, 0ms);
  feed.Tell(second, {"10.82.0.0/16"});
  work = feed.Wait();
  Check(work && work->session == second && work->routes == std::vector<std::string>{"10.82.0.0/16"},
        "nothing of an ended session");

  // the installing thread waits, and ends with Stop
  std::future<bool> waiting = std::async(std::launch::async, [&] { return feed.Wait().has_value(); });
  Check(waiting.wait_for(20ms) == std::future_status::timeout, "nothing to do: it waits");
  feed.Stop();
  Check(!waiting.get(), "stopped: it ends");
  feed.Tell(second, {"10.83.0.0/16"});
  Check(!feed.Wait() && !feed.Current(second), "nothing after the stop");
}

}  // namespace

int main() {
  ListBecomesRoutes();
  Refusals();
  ChangesAndTheCaptureSet();
  TheCrashPathFindsThem();
  OwnAddresses();
  TheFeed();
  if (gFailures == 0) std::printf("network routes: all cases pass\n");
  return gFailures == 0 ? 0 : 1;
}
