// THE table. One list of IPv4 prefixes that must bypass the tunnel, and one
// derived list of the prefixes the tun therefore captures — and, since the
// tunnel went dual-stack (connect/IPV6.md C2), the same pair for IPv6. Everything
// that has an opinion about "is this address local" reads this file:
//
//   * NetworkConfig::Apply installs kTunCaptureV4 (and kTunCaptureV6) as the
//     tun's route set.
//   * WfpPolicy's LAN permits are built from kLocalBypassV4 (and kLocalBypassV6).
//
// That coupling is the whole point. The two lists are the SAME decision seen
// from opposite sides — the route table says "these go out the physical NIC",
// the firewall says "these may go out the physical NIC" — and the moment they
// are written from two tables they can disagree. A firewall that permits less
// than the routes send is a broken LAN; a firewall that permits MORE than the
// routes send is a silent leak, and it is silent precisely because the route
// table looks right. So the capture set is not a table at all here: it is
// COMPUTED from the bypass set at compile time, and cannot drift from it.
//
// (research: docs/superpowers/research/2026-08-08-windows-leak-prevention-wfp.md
//  §7.2, "the LAN exemption must match kIncludedV4Routes")
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace urnw::net {

// {network in HOST byte order, prefix length}
struct V4Prefix {
  uint32_t network;
  uint8_t prefix;

  constexpr bool operator==(const V4Prefix& o) const {
    return network == o.network && prefix == o.prefix;
  }
};

// ---------------------------------------------------------------------------
// The table: the only place in this app this decision is written down.
//
// These bypass the tunnel and are permitted by the firewall. They are the sdk's
// one list of local destinations (sdk tunnel_local_routes.go,
// tunnelExcludedRoutesIpv4), in its order; Android and Apple read that list
// from the sdk at run time, and tests/local_bypass_test.go holds this copy to
// it, as build.sh and the nightly do with the sdk's tools/localroutescopy.
//
// Every local destination stays off the tunnel, in every mode (owner decision,
// 2026-12-05): the private networks, the shared address space, link-local,
// multicast and the limited broadcast address. Only the addresses of a network's
// own devices go into the tunnel over it: the sdk lists them while the tunnel
// runs (NetworkRoutes.h), and they are no part of this table. Before the
// decision, link-local, the shared address space and all of 224.0.0.0/3 were
// captured on purpose. What that protected is kept another way:
//
//   100.64.0.0/10 — the shared address space (RFC 6598): a carrier's NAT and
//     the other overlay VPNs on this machine, never a public destination. The
//     Cure53 audit found the tunnel capturing it, and the owner decided it must
//     bypass (2026-12-05). The default tun address is never drawn from it.
//
//   169.254.0.0/16 — link-local. The tun's own fallback address
//     (169.254.2.1/24, TunnelController) stays reachable: its address
//     assignment installs the tun's on-link /24, which wins on longest prefix
//     over this bypass. The default tun address is a random 10.x, bypassed the
//     same way. The cloud metadata address, 169.254.169.254, now goes to the
//     physical adapter like the rest of link-local.
//
//   224.0.0.0/4 and 255.255.255.255/32 — multicast discovery (SSDP, mDNS,
//     LLMNR) and broadcast reach the LAN, as they do without the tunnel. Local
//     discovery stays open in every state (owner decision, 2026-12-05):
//     WfpPolicy lifts mDNS to 224.0.0.251 and LLMNR to 224.0.0.252 out of its
//     name-resolution blocks, and still blocks NetBIOS and every other use of
//     those ports by port in the DNS sublayer, where a block beats this table's
//     permit (block_local_name_resolution). The rest of the reserved
//     240.0.0.0/4 stays captured.
//
// Changing this table changes the machine's routing table. SelfTest.cpp's
// validated capture set, p7-gates.ps1's $P7RouteCnt and the static_assert below
// all have to move with it, on purpose.
// ---------------------------------------------------------------------------
inline constexpr V4Prefix kLocalBypassV4[] = {
    {0x0A000000u, 8},   // 10.0.0.0/8
    {0xAC100000u, 12},  // 172.16.0.0/12
    {0xC0A80000u, 16},  // 192.168.0.0/16
    {0x64400000u, 10},  // 100.64.0.0/10
    {0xA9FE0000u, 16},  // 169.254.0.0/16
    {0xE0000000u, 4},   // 224.0.0.0/4
    {0xFFFFFFFFu, 32},  // 255.255.255.255/32
};

namespace detail {

constexpr uint32_t PrefixMask(uint8_t prefix) {
  return prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - prefix));
}

// Is `inner` entirely inside `outer`?
constexpr bool Contains(const V4Prefix& outer, const V4Prefix& inner) {
  if (outer.prefix > inner.prefix) return false;
  return (inner.network & PrefixMask(outer.prefix)) == outer.network;
}

// The aligned complement of kLocalBypassV4 within 0.0.0.0/0, emitted low to
// high. Classic recursive prefix subtraction, done with an explicit stack so it
// is constexpr-evaluable: take a candidate; if a bypass prefix covers it, drop
// it; if it covers no bypass prefix, keep it; otherwise split in half and
// recurse. The result is minimal — no two emitted prefixes are adjacent-and-
// mergeable — because a node is only split when it genuinely straddles.
//
// `out == nullptr` counts without writing, which is how the array size below is
// derived from the same code that fills it.
//
// Each split pops one node and pushes two, and a node is split only above /32,
// so the stack holds at most one pending high half per level plus the node in
// hand: 33 entries for the /32 carve of 255.255.255.255, inside the 64 here.
constexpr std::size_t ComplementV4(V4Prefix* out) {
  V4Prefix stack[64]{};
  int sp = 0;
  stack[sp++] = V4Prefix{0u, 0};
  std::size_t n = 0;
  while (sp > 0) {
    const V4Prefix cur = stack[--sp];
    bool covered = false;
    bool straddles = false;
    for (const V4Prefix& b : kLocalBypassV4) {
      if (Contains(b, cur)) {
        covered = true;
        break;
      }
      if (Contains(cur, b)) straddles = true;
    }
    if (covered) continue;
    if (!straddles) {
      if (out) out[n] = cur;
      ++n;
      continue;
    }
    // A straddling node must be splittable: it strictly contains some bypass
    // prefix, so its own length is strictly less than 32.
    const uint8_t half = static_cast<uint8_t>(cur.prefix + 1);
    const uint32_t step = 1u << (32 - half);
    // Push high first so the low half pops first and the output stays sorted.
    stack[sp++] = V4Prefix{cur.network + step, half};
    stack[sp++] = V4Prefix{cur.network, half};
  }
  return n;
}

}  // namespace detail

// How many prefixes the tun captures. DERIVED, not typed in.
inline constexpr std::size_t kTunCaptureV4Count = detail::ComplementV4(nullptr);

// The tun's route set: all of 0.0.0.0/0 except kLocalBypassV4. Like the old
// 0.0.0.0/1 + 128.0.0.0/1 capture these sort above the physical default route
// without deleting it; the bypassed ranges fall through to the physical and
// connected routes.
inline constexpr std::array<V4Prefix, kTunCaptureV4Count> kTunCaptureV4 = [] {
  std::array<V4Prefix, kTunCaptureV4Count> a{};
  detail::ComplementV4(a.data());
  return a;
}();

// The capture set the sdk pins for every platform (sdk
// tunnel_local_routes_test.go), and what p7-gates.ps1 asserts against
// ($P7RouteCnt). A change here is a change to the machine's routing table, so
// it fails the build rather than surprising a gate.
static_assert(kTunCaptureV4Count == 74,
              "the tun capture set changed size; update SelfTest.cpp's validated "
              "set and p7-gates.ps1's $P7RouteCnt, and re-run gate D before "
              "shipping this");

// Would this address be sent out the PHYSICAL adapter while the tunnel is up?
// Used to sanity-check the tunnel's own resolvers: a resolver inside the bypass
// set is unreachable through the tun, and with the WFP port-53 block in force
// that is not a leak but a total DNS outage.
constexpr bool IsLocalBypassV4(uint32_t hostOrderAddr) {
  for (const V4Prefix& b : kLocalBypassV4) {
    if ((hostOrderAddr & detail::PrefixMask(b.prefix)) == b.network) return true;
  }
  return false;
}

// ===========================================================================
// IPv6 — the same decision, the same derivation (connect/IPV6.md C2).
// ===========================================================================

// {address as two host-order 64-bit halves, prefix length}. Two halves rather
// than 16 bytes so the prefix arithmetic below stays constexpr-trivial; Bytes()
// is the network-order form the route, address and filter APIs take.
struct V6Prefix {
  uint64_t hi;
  uint64_t lo;
  uint8_t prefix;

  constexpr bool operator==(const V6Prefix& o) const {
    return hi == o.hi && lo == o.lo && prefix == o.prefix;
  }

  constexpr std::array<uint8_t, 16> Bytes() const {
    std::array<uint8_t, 16> out{};
    for (int i = 0; i < 8; ++i) {
      out[static_cast<std::size_t>(i)] = static_cast<uint8_t>(hi >> (56 - 8 * i));
      out[static_cast<std::size_t>(8 + i)] = static_cast<uint8_t>(lo >> (56 - 8 * i));
    }
    return out;
  }

  static constexpr V6Prefix FromBytes(const uint8_t (&b)[16], uint8_t prefix) {
    uint64_t hi = 0, lo = 0;
    for (int i = 0; i < 8; ++i) {
      hi = (hi << 8) | b[i];
      lo = (lo << 8) | b[8 + i];
    }
    return V6Prefix{hi, lo, prefix};
  }
};

// ---------------------------------------------------------------------------
// THE IPv6 TABLE. These bypass the tunnel and are permitted by the firewall in
// every state, the kill switch with no tunnel included, as the IPv4 table is
// (owner decision, 2026-12-05, Question 50): the sdk's
// tunnelExcludedRoutesIpv6 (sdk tunnel_local_routes.go), which Android and
// Apple read at run time, and tests/local_bypass_test.go holds this copy to it.
//
// In the sdk's order, like the v4 table; the derived capture set below is in
// address order whatever this order is.
//
//   fe80::/10 — link-local. Not routable off the link; carving it out keeps
//     NDP-adjacent link traffic (printers, mDNS peers) on the physical link.
//   fc00::/7  — unique local. The tun's OWN address is a ULA (the SDK draws it
//     from fd00:7572:6e65::/48, DeviceLocal.tunnelLocalAddressIpv6), and it is
//     still reachable while the range bypasses: the address assignment installs
//     the tun's on-link /64, which wins on longest prefix over anything the
//     physical adapter has for fc00::/7. Every OTHER ULA — a home router's
//     fd00:: LAN — stays on the LAN, which is what the v4 RFC1918 bypass does.
//   ff00::/8  — multicast, bypassed like 224.0.0.0/4 for v4: v6 depends on
//     link-scope multicast (NDP, MLD, DHCPv6) to keep the physical link's own
//     v6 up, and none of it is routable off the link. The name-resolution
//     blocks live in the DNS sublayer, where block beats permit, and match on
//     port, so a multicast permit in Baseline cannot reopen them; only mDNS to
//     ff02::fb and LLMNR to ff02::1:3 are lifted out of them, for local
//     discovery (the selftest asserts the blocks are present in every state).
//
//   ::1/128 is NOT in this table, and does not need to be: the loopback
//     interface's own /128 route is the longest possible match and beats every
//     capture prefix below, and the firewall permits loopback by FLAG (filter
//     2). Listing it would cost 127 extra capture prefixes (every sibling on
//     the path from ::/0 down to ::1/128) to express a route the stack already
//     has. IsLocalBypassV6 still answers "bypass" for it, so a resolver at ::1
//     is correctly reported as unreachable through the tun.
//
// Changing this table changes the machine's routing table; the static_assert
// below has to move with it, on purpose.
// ---------------------------------------------------------------------------
inline constexpr V6Prefix kLocalBypassV6[] = {
    {0xFE80'0000'0000'0000ull, 0, 10},  // fe80::/10
    {0xFC00'0000'0000'0000ull, 0, 7},   // fc00::/7
    {0xFF00'0000'0000'0000ull, 0, 8},   // ff00::/8
};

namespace detail {

constexpr uint64_t MaskHi6(uint8_t prefix) {
  if (prefix == 0) return 0;
  if (prefix >= 64) return ~0ull;
  return ~0ull << (64 - prefix);
}

constexpr uint64_t MaskLo6(uint8_t prefix) {
  if (prefix <= 64) return 0;
  if (prefix >= 128) return ~0ull;
  return ~0ull << (128 - prefix);
}

// Is `inner` entirely inside `outer`?
constexpr bool Contains(const V6Prefix& outer, const V6Prefix& inner) {
  if (outer.prefix > inner.prefix) return false;
  return (inner.hi & MaskHi6(outer.prefix)) == outer.hi &&
         (inner.lo & MaskLo6(outer.prefix)) == outer.lo;
}

// ComplementV4 for 128-bit prefixes: the aligned complement of kLocalBypassV6
// within ::/0, emitted low to high, minimal. Same explicit stack, the halves
// split at bit `half` in whichever 64-bit word holds it.
constexpr std::size_t ComplementV6(V6Prefix* out) {
  V6Prefix stack[260]{};
  int sp = 0;
  stack[sp++] = V6Prefix{0, 0, 0};
  std::size_t n = 0;
  while (sp > 0) {
    const V6Prefix cur = stack[--sp];
    bool covered = false;
    bool straddles = false;
    for (const V6Prefix& b : kLocalBypassV6) {
      if (Contains(b, cur)) {
        covered = true;
        break;
      }
      if (Contains(cur, b)) straddles = true;
    }
    if (covered) continue;
    if (!straddles) {
      if (out) out[n] = cur;
      ++n;
      continue;
    }
    const uint8_t half = static_cast<uint8_t>(cur.prefix + 1);
    V6Prefix high = cur;
    high.prefix = half;
    if (half <= 64) {
      high.hi = cur.hi + (1ull << (64 - half));
    } else {
      high.lo = cur.lo + (1ull << (128 - half));
    }
    V6Prefix low = cur;
    low.prefix = half;
    // Push high first so the low half pops first and the output stays sorted.
    stack[sp++] = high;
    stack[sp++] = low;
  }
  return n;
}

}  // namespace detail

// How many prefixes the tun captures for IPv6. DERIVED, not typed in.
inline constexpr std::size_t kTunCaptureV6Count = detail::ComplementV6(nullptr);

// The tun's IPv6 route set: all of ::/0 except kLocalBypassV6. Like the v4 set
// these sort above the physical default route without deleting it.
inline constexpr std::array<V6Prefix, kTunCaptureV6Count> kTunCaptureV6 = [] {
  std::array<V6Prefix, kTunCaptureV6Count> a{};
  detail::ComplementV6(a.data());
  return a;
}();

// ::/1, 8000::/2, c000::/3, e000::/4, f000::/5, f800::/6, fe00::/9, fec0::/10.
// A change here is a change to the machine's routing table; it fails the build
// rather than surprising anyone reading `route print -6`.
static_assert(kTunCaptureV6Count == 8,
              "the IPv6 tun capture set changed size; re-validate the dual-stack "
              "route table before shipping this");

// Would this IPv6 address be sent out the PHYSICAL adapter while the tunnel is
// up? The table, plus loopback (see the ::1 note above).
constexpr bool IsLocalBypassV6(uint64_t hi, uint64_t lo) {
  if (hi == 0 && lo == 1) return true;  // ::1
  for (const V6Prefix& b : kLocalBypassV6) {
    if ((hi & detail::MaskHi6(b.prefix)) == b.hi &&
        (lo & detail::MaskLo6(b.prefix)) == b.lo)
      return true;
  }
  return false;
}

constexpr bool IsLocalBypassV6(const uint8_t (&addr)[16]) {
  const V6Prefix p = V6Prefix::FromBytes(addr, 128);
  return IsLocalBypassV6(p.hi, p.lo);
}

// Prefixes that are known only at run time and lie in the ranges above: the
// network's own routes (NetworkRoutes.h). They are added to the tun beside the
// capture set and never change either table; empty without Sidecar.
struct NetworkRouteSet {
  std::vector<V4Prefix> v4;
  std::vector<V6Prefix> v6;

  bool operator==(const NetworkRouteSet&) const = default;
  bool empty() const { return v4.empty() && v6.empty(); }
  std::size_t size() const { return v4.size() + v6.size(); }
};

}  // namespace urnw::net
