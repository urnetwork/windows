// The network's own routes (Sidecar): the addresses of a person's other devices, which lie in the ranges the tunnel
// leaves out (NetPolicy.h). The sdk names them (DeviceLocal::getBridgeRoutes, addBridgeRoutesChangeListener) as
// "address/length"; this turns that list into what the service installs:
//
//   * one more route on the tun for each prefix, beside the constant capture set (NetworkConfig::SetNetworkRoutes);
//   * in the firewall, each prefix permitted on the tun and held off every other adapter, over the LAN permits
//     (WfpPolicy.cpp, filters 4e).
//
// Both sides take the one plan PlanNetworkRoutes makes, for NetPolicy.h's reason: two readings of one list could
// disagree, and a firewall that lets out more than the routes capture is a silent leak. An empty list is the empty
// plan, which adds no route and no filter: a network without Sidecar keeps the tunnel it had.
//
// LocalAddressesOf is the other direction: what the sdk is told of this device's physical path, so the routes leave
// its own addresses, its gateways and its resolvers out.
//
// Pure but for the lock-free NetworkRouteLedger, and portable, so app/tools/network-routes-tests.cpp runs it on any
// host with a C++20 compiler.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#endif

#include "NetPolicy.h"

namespace urnw::net {

// More prefixes than any network has devices and holes; a longer list keeps its first ones.
inline constexpr std::size_t kMaxNetworkRoutes = 2048;

// Why a prefix is not installed. The sdk names none of these for a network whose rules are sound, but it doesn't rule
// all of them out (a granted subnet route can be any IPv4 prefix), and one of them in the routing table would take
// the machine's traffic, or its tunnel, with it.
enum class RouteRefusal {
  Malformed,     // no "address/length", or bits set past the length
  Default,       // 0.0.0.0/0 or ::/0
  Loopback,      // overlaps 127.0.0.0/8 or ::1
  LinkLocal,     // overlaps 169.254.0.0/16 or fe80::/10
  Multicast,     // overlaps 224.0.0.0/4 or ff00::/8
  Reserved,      // overlaps 0.0.0.0/8, 240.0.0.0/4 (broadcast) or ::/8 (mapped IPv4)
  TooWide,       // wider than the widest private range: half a default route is one too
  CoversTunnel,  // holds the tun's own address or one of the tunnel's resolvers
  TooMany,       // past kMaxNetworkRoutes
};

constexpr const char* ToString(RouteRefusal why) {
  switch (why) {
    case RouteRefusal::Malformed: return "malformed";
    case RouteRefusal::Default: return "default route";
    case RouteRefusal::Loopback: return "loopback";
    case RouteRefusal::LinkLocal: return "link-local";
    case RouteRefusal::Multicast: return "multicast";
    case RouteRefusal::Reserved: return "reserved";
    case RouteRefusal::TooWide: return "too wide";
    case RouteRefusal::CoversTunnel: return "covers the tunnel's own address or resolver";
    case RouteRefusal::TooMany: return "too many";
  }
  return "?";
}

struct RefusedRoute {
  std::string text;
  RouteRefusal why;

  bool operator==(const RefusedRoute&) const = default;
};

struct NetworkRoutePlan {
  NetworkRouteSet routes;  // sorted, none twice
  std::vector<RefusedRoute> refused;

  bool operator==(const NetworkRoutePlan&) const = default;
};

namespace detail {

template <typename Prefix>
constexpr bool Overlaps(const Prefix& a, const Prefix& b) {
  return Contains(a, b) || Contains(b, a);
}

template <typename Prefix>
struct RefusedRange {
  Prefix range;
  RouteRefusal why;
};

inline constexpr RefusedRange<V4Prefix> kRefusedV4[] = {
    {{0x7F000000u, 8}, RouteRefusal::Loopback},
    {{0xA9FE0000u, 16}, RouteRefusal::LinkLocal},
    {{0xE0000000u, 4}, RouteRefusal::Multicast},
    {{0x00000000u, 8}, RouteRefusal::Reserved},
    {{0xF0000000u, 4}, RouteRefusal::Reserved},
};
inline constexpr RefusedRange<V6Prefix> kRefusedV6[] = {
    {{0, 1, 128}, RouteRefusal::Loopback},
    {{0xFE80'0000'0000'0000ull, 0, 10}, RouteRefusal::LinkLocal},
    {{0xFF00'0000'0000'0000ull, 0, 8}, RouteRefusal::Multicast},
    {{0, 0, 8}, RouteRefusal::Reserved},
};
// 10.0.0.0/8 and fc00::/7
constexpr uint8_t WidestLength(const V4Prefix&) { return 8; }
constexpr uint8_t WidestLength(const V6Prefix&) { return 7; }

constexpr V4Prefix Masked(const V4Prefix& p) { return {p.network & PrefixMask(p.prefix), p.prefix}; }
constexpr V6Prefix Masked(const V6Prefix& p) {
  return {p.hi & MaskHi6(p.prefix), p.lo & MaskLo6(p.prefix), p.prefix};
}

constexpr bool Before(const V4Prefix& a, const V4Prefix& b) {
  return a.network != b.network ? a.network < b.network : a.prefix < b.prefix;
}
constexpr bool Before(const V6Prefix& a, const V6Prefix& b) {
  if (a.hi != b.hi) return a.hi < b.hi;
  return a.lo != b.lo ? a.lo < b.lo : a.prefix < b.prefix;
}

using AnyPrefix = std::variant<std::monostate, V4Prefix, V6Prefix>;

// An address with no length, as the prefix that holds it alone.
inline AnyPrefix ParseAddress(const std::string& text) {
  uint8_t b4[4];
  if (::inet_pton(AF_INET, text.c_str(), b4) == 1)
    return V4Prefix{uint32_t{b4[0]} << 24 | uint32_t{b4[1]} << 16 | uint32_t{b4[2]} << 8 | b4[3], 32};
  uint8_t b6[16];
  if (::inet_pton(AF_INET6, text.c_str(), b6) == 1) return V6Prefix::FromBytes(b6, 128);
  return {};
}

inline AnyPrefix ParsePrefix(const std::string& text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string::npos) return {};
  const std::string length = text.substr(slash + 1);
  if (length.empty() || length.size() > 3 || (length.size() > 1 && length[0] == '0') ||
      length.find_first_not_of("0123456789") != std::string::npos)
    return {};
  const int bits = std::stoi(length);
  AnyPrefix parsed = ParseAddress(text.substr(0, slash));
  if (auto* v4 = std::get_if<V4Prefix>(&parsed)) {
    if (bits > 32) return {};
    v4->prefix = static_cast<uint8_t>(bits);
  } else if (auto* v6 = std::get_if<V6Prefix>(&parsed)) {
    if (bits > 128) return {};
    v6->prefix = static_cast<uint8_t>(bits);
  }
  return parsed;
}

template <typename Prefix, std::size_t N>
std::optional<RouteRefusal> RefusalOf(const Prefix& p, const RefusedRange<Prefix> (&ranges)[N],
                                      const std::vector<Prefix>& tunnel) {
  if (!(Masked(p) == p)) return RouteRefusal::Malformed;
  if (p.prefix == 0) return RouteRefusal::Default;
  for (const auto& r : ranges) {
    if (Overlaps(r.range, p)) return r.why;
  }
  if (p.prefix < WidestLength(p)) return RouteRefusal::TooWide;
  for (const Prefix& address : tunnel) {
    if (Contains(p, address)) return RouteRefusal::CoversTunnel;
  }
  return std::nullopt;
}

template <typename Prefix>
void SortUnique(std::vector<Prefix>& prefixes) {
  std::sort(prefixes.begin(), prefixes.end(), [](const Prefix& a, const Prefix& b) { return Before(a, b); });
  prefixes.erase(std::unique(prefixes.begin(), prefixes.end()), prefixes.end());
}

}  // namespace detail

// The plan for the sdk's list. `tunnelAddresses` are the tun's own addresses and the tunnel's resolvers. The servers
// the tunnel itself connects to need no place here: the service's sockets are bound to the physical interface (R1)
// and its image is permitted over every filter of 4e, so no route or filter of this plan reaches them.
inline NetworkRoutePlan PlanNetworkRoutes(const std::vector<std::string>& prefixes,
                                          const std::vector<std::string>& tunnelAddresses) {
  std::vector<V4Prefix> tunnel4;
  std::vector<V6Prefix> tunnel6;
  for (const auto& text : tunnelAddresses) {
    const detail::AnyPrefix address = detail::ParseAddress(text);
    if (const auto* v4 = std::get_if<V4Prefix>(&address)) tunnel4.push_back(*v4);
    if (const auto* v6 = std::get_if<V6Prefix>(&address)) tunnel6.push_back(*v6);
  }
  NetworkRoutePlan plan;
  for (const auto& text : prefixes) {
    const detail::AnyPrefix parsed = detail::ParsePrefix(text);
    std::optional<RouteRefusal> why;
    if (const auto* v4 = std::get_if<V4Prefix>(&parsed)) {
      why = detail::RefusalOf(*v4, detail::kRefusedV4, tunnel4);
    } else if (const auto* v6 = std::get_if<V6Prefix>(&parsed)) {
      why = detail::RefusalOf(*v6, detail::kRefusedV6, tunnel6);
    } else {
      why = RouteRefusal::Malformed;
    }
    if (!why && plan.routes.size() >= kMaxNetworkRoutes) why = RouteRefusal::TooMany;
    if (why) {
      plan.refused.push_back({text, *why});
    } else if (const auto* v4 = std::get_if<V4Prefix>(&parsed)) {
      plan.routes.v4.push_back(*v4);
    } else {
      plan.routes.v6.push_back(std::get<V6Prefix>(parsed));
    }
  }
  detail::SortUnique(plan.routes.v4);
  detail::SortUnique(plan.routes.v6);
  return plan;
}

// The routes to have on the tun for the plan. A prefix that is a capture route already has its route, and must not
// be removed with this list; an IPv6 prefix needs a tun that carries IPv6 (the firewall holds it either way).
inline NetworkRouteSet TunRoutesFor(const NetworkRouteSet& planned, bool tunnelIpv6) {
  NetworkRouteSet out;
  for (const V4Prefix& p : planned.v4) {
    if (std::find(kTunCaptureV4.begin(), kTunCaptureV4.end(), p) == kTunCaptureV4.end()) out.v4.push_back(p);
  }
  if (!tunnelIpv6) return out;
  for (const V6Prefix& p : planned.v6) {
    if (std::find(kTunCaptureV6.begin(), kTunCaptureV6.end(), p) == kTunCaptureV6.end()) out.v6.push_back(p);
  }
  return out;
}

// What `from` has and `without` doesn't: the routes to add, or with the two swapped, to remove.
inline NetworkRouteSet RoutesOnlyIn(const NetworkRouteSet& from, const NetworkRouteSet& without) {
  NetworkRouteSet out;
  for (const V4Prefix& p : from.v4) {
    if (std::find(without.v4.begin(), without.v4.end(), p) == without.v4.end()) out.v4.push_back(p);
  }
  for (const V6Prefix& p : from.v6) {
    if (std::find(without.v6.begin(), without.v6.end(), p) == without.v6.end()) out.v6.push_back(p);
  }
  return out;
}

// The part of `prefix` that `route` holds, or nothing.
template <typename Prefix>
constexpr std::optional<Prefix> CommonPart(const Prefix& prefix, const Prefix& route) {
  if (detail::Contains(route, prefix)) return prefix;
  if (detail::Contains(prefix, route)) return route;
  return std::nullopt;
}

// The routes of this plan that are on the tun now, where the crash path can read them: NetworkConfig::CrashRevert
// runs in a dying process, so it takes no lock and allocates nothing. One writer at a time (the session's); a reader
// that meets a change deletes a route that is going anyway, or misses one that hardly began, and the adapter takes
// that one with it.
class NetworkRouteLedger {
 public:
  void Add(const V4Prefix& p) { Put(p.network, 0, kV4 | p.prefix); }
  void Add(const V6Prefix& p) { Put(p.hi, p.lo, kV6 | p.prefix); }
  void Remove(const V4Prefix& p) { Drop(p.network, 0, kV4 | p.prefix); }
  void Remove(const V6Prefix& p) { Drop(p.hi, p.lo, kV6 | p.prefix); }
  void Clear() {
    for (Slot& s : slots_) s.kind.store(0);
  }

  template <typename OnV4, typename OnV6>
  void ForEach(OnV4 onV4, OnV6 onV6) const {
    for (const Slot& s : slots_) {
      const uint32_t kind = s.kind.load(std::memory_order_acquire);
      const uint8_t length = static_cast<uint8_t>(kind);
      if (kind & kV4) onV4(V4Prefix{static_cast<uint32_t>(s.hi.load()), length});
      if (kind & kV6) onV6(V6Prefix{s.hi.load(), s.lo.load(), length});
    }
  }

 private:
  static constexpr uint32_t kV4 = 0x100;
  static constexpr uint32_t kV6 = 0x200;
  struct Slot {
    std::atomic<uint64_t> hi{0};
    std::atomic<uint64_t> lo{0};
    std::atomic<uint32_t> kind{0};  // the family and the length; 0 for a free slot
  };
  static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free);

  void Put(uint64_t hi, uint64_t lo, uint32_t kind) {
    Drop(hi, lo, kind);
    for (Slot& s : slots_) {
      if (s.kind.load() != 0) continue;
      s.hi.store(hi);
      s.lo.store(lo);
      s.kind.store(kind, std::memory_order_release);
      return;
    }
  }
  void Drop(uint64_t hi, uint64_t lo, uint32_t kind) {
    for (Slot& s : slots_) {
      if (s.kind.load() == kind && s.hi.load() == hi && s.lo.load() == lo) s.kind.store(0);
    }
  }

  // NetworkConfig never has more on the tun than one plan and the one it replaces.
  std::array<Slot, 2 * kMaxNetworkRoutes> slots_{};
};

// --- this device's own addresses ---------------------------------------------------------------------------------

// One adapter as GetAdaptersAddresses tells it, addresses as text with no zone.
struct PathAdapter {
  bool tunnel = false;  // our tun
  bool up = false;
  std::vector<std::string> addresses;
  std::vector<std::string> gateways;
  std::vector<std::string> resolvers;
};

// What the sdk leaves out of the network's routes: every address, gateway and resolver of the adapters that are up,
// but the tun's, each once. Nothing when the three are not all known, which is when no adapter names all of them:
// the sdk is then not told, and keeps to one address a device. Loopback (a resolver of this computer's own) and the
// addresses Windows fills in where there is none say that the system answered, but are no address of the path.
inline std::optional<std::vector<std::string>> LocalAddressesOf(const std::vector<PathAdapter>& adapters) {
  constexpr V6Prefix kSiteLocal{0xFEC0'0000'0000'0000ull, 0, 10};  // Windows' stand-ins for no IPv6 resolver
  const auto ofPath = [&](const std::string& text) {
    const detail::AnyPrefix address = detail::ParseAddress(text);
    if (const auto* v4 = std::get_if<V4Prefix>(&address)) return v4->network != 0 && v4->network >> 24 != 127;
    if (const auto* v6 = std::get_if<V6Prefix>(&address))
      return !(v6->hi == 0 && v6->lo <= 1) && !detail::Contains(kSiteLocal, *v6);
    return false;
  };
  const auto loopback = [](const std::string& text) {
    const detail::AnyPrefix address = detail::ParseAddress(text);
    if (const auto* v4 = std::get_if<V4Prefix>(&address)) return v4->network >> 24 == 127;
    if (const auto* v6 = std::get_if<V6Prefix>(&address)) return v6->hi == 0 && v6->lo == 1;
    return false;
  };
  bool known = false;
  std::vector<std::string> out;
  for (const PathAdapter& adapter : adapters) {
    if (adapter.tunnel || !adapter.up) continue;
    bool resolves = false;
    for (const auto& r : adapter.resolvers) resolves = resolves || ofPath(r) || loopback(r);
    known = known || (std::any_of(adapter.addresses.begin(), adapter.addresses.end(), ofPath) &&
                      std::any_of(adapter.gateways.begin(), adapter.gateways.end(), ofPath) && resolves);
    for (const auto* list : {&adapter.addresses, &adapter.gateways, &adapter.resolvers}) {
      for (const auto& text : *list) {
        if (ofPath(text) && std::find(out.begin(), out.end(), text) == out.end()) out.push_back(text);
      }
    }
  }
  if (!known) return std::nullopt;
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace urnw::net
