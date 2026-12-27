// SPDX-License-Identifier: MPL-2.0
#include "WfpPolicy.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <fwpmu.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <optional>
#include <string_view>

#include "Ids.h"  // kServiceName: the persistent provider names its service
#include "Log.h"
#include "NetPolicy.h"
#include "NetworkRoutes.h"
#include "Strings.h"

#pragma comment(lib, "fwpuclnt.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "ws2_32.lib")

namespace urnw {
namespace {

// ---------------------------------------------------------------------------
// Our object identities. Fixed forever: the startup purge finds leftovers by
// provider GUID, so changing one of these orphans anything an older build left
// behind, permanently and invisibly.
// ---------------------------------------------------------------------------

// {6D2B1C40-9E77-4B58-8F5A-1C0E9D3A7B10}
constexpr GUID kProviderGuid = {
    0x6d2b1c40, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};
// {6D2B1C41-9E77-4B58-8F5A-1C0E9D3A7B10} — the persistent provider: the
// persistent floor's (ApplyPersistentFloor), with the kill switch on. Older
// builds never added it but already purged it by this key, so a floor this
// build leaves can be cleaned by any of them.
constexpr GUID kPersistentProviderGuid = {
    0x6d2b1c41, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};
// {6D2B1C42-...} baseline sublayer, {..43} dns sublayer, {..44} persistent.
constexpr GUID kSublayerBaselineGuid = {
    0x6d2b1c42, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};
constexpr GUID kSublayerDnsGuid = {
    0x6d2b1c43, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};
constexpr GUID kSublayerPersistentGuid = {
    0x6d2b1c44, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};
// {6D2B1C45-...} the persistent floor's DNS sublayer.
constexpr GUID kSublayerPersistentDnsGuid = {
    0x6d2b1c45, 0x9e77, 0x4b58, {0x8f, 0x5a, 0x1c, 0x0e, 0x9d, 0x3a, 0x7b, 0x10}};

std::string GuidText(const GUID& g) {
  return std::format(
      "{{{:08X}-{:04X}-{:04X}-{:02X}{:02X}-{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}}}",
      g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
      g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}

bool IsOurProvider(const GUID* key) {
  if (!key) return false;
  return ::IsEqualGUID(*key, kProviderGuid) ||
         ::IsEqualGUID(*key, kPersistentProviderGuid);
}

bool IsPersistentProvider(const GUID* key) {
  return key != nullptr && ::IsEqualGUID(*key, kPersistentProviderGuid);
}

// --- protocol numbers, in the one place they are written -------------------
constexpr uint8_t kProtoTcp = 6;
constexpr uint8_t kProtoUdp = 17;
constexpr uint8_t kProtoIcmpV6 = 58;

// Ports. HOST byte order everywhere — FWP_UINT16 is not network order.
constexpr uint16_t kPortDns = 53;
constexpr uint16_t kPortDhcpServer = 67;
constexpr uint16_t kPortDhcpClient = 68;
constexpr uint16_t kPortNetbiosNs = 137;
constexpr uint16_t kPortNetbiosDgm = 138;
constexpr uint16_t kPortNetbiosSsn = 139;
constexpr uint16_t kPortDhcpV6Client = 546;
constexpr uint16_t kPortDhcpV6Server = 547;
constexpr uint16_t kPortMdns = 5353;
constexpr uint16_t kPortLlmnr = 5355;

// ICMPv6 neighbour-discovery types.
constexpr uint16_t kIcmpV6RouterSolicit = 133;
constexpr uint16_t kIcmpV6RouterAdvert = 134;
constexpr uint16_t kIcmpV6NeighborSolicit = 135;
constexpr uint16_t kIcmpV6NeighborAdvert = 136;

// libwfp weight classes.
constexpr uint8_t kWeightMax = 15;
// The network's own routes (4e): what passes for them, and the hold that keeps
// them off every adapter but the tun. Both over the LAN permits, which the
// hold is there to beat, and under our own service and app, whose sockets to a
// device on the same LAN are the tunnel. The hold shares its class with the
// loopback permit, so 4e repeats that one at its own weight.
constexpr uint8_t kWeightNetwork = 14;
constexpr uint8_t kWeightNetworkHold = 13;
constexpr uint8_t kWeightLoopback = 13;
constexpr uint8_t kWeightExempt = 12;
// The split rules (owner decisions, 2026-12-21). Include mode's hold on an
// included app sits under everything that is not split-specific (the tun, the
// LAN, DHCP, NDP, the hosts routed locally, the tunnel's resolvers over the
// tun), so those still pass for it, and over the permits of the programs that
// go out directly, so the hold wins for the app it names.
constexpr uint8_t kWeightSplitHold = 11;
constexpr uint8_t kWeightSplitDirect = 10;
constexpr uint8_t kWeightMedium = 7;
constexpr uint8_t kWeightMin = 0;

// --- condition constructors -------------------------------------------------

WfpCondition CondAppId(const std::wstring& path) {
  WfpCondition c;
  c.field = WfpField::AppId;
  c.app_path = path;
  return c;
}

// Match on the FLAG, never on 127.0.0.0/8 or ::1: local-to-local traffic
// between two of the host's own REAL addresses also carries the loopback flag,
// and an address-based rule misses it.
WfpCondition CondLoopback() {
  WfpCondition c;
  c.field = WfpField::Flags;
  c.match = WfpMatch::FlagsAllSet;
  c.number = FWP_CONDITION_FLAG_IS_LOOPBACK;
  return c;
}

WfpCondition CondLocalInterface(uint64_t luid) {
  WfpCondition c;
  c.field = WfpField::LocalInterface;
  c.number = luid;
  return c;
}

WfpCondition CondProtocol(uint8_t proto) {
  WfpCondition c;
  c.field = WfpField::Protocol;
  c.number = proto;
  return c;
}

WfpCondition CondLocalPort(uint16_t port) {
  WfpCondition c;
  c.field = WfpField::LocalPort;
  c.number = port;
  return c;
}

WfpCondition CondRemotePort(uint16_t port) {
  WfpCondition c;
  c.field = WfpField::RemotePort;
  c.number = port;
  return c;
}

WfpCondition CondRemoteV4(uint32_t hostOrderAddr, uint8_t prefix) {
  WfpCondition c;
  c.field = WfpField::RemoteAddrV4;
  c.v4_addr = hostOrderAddr;
  c.v4_prefix = prefix;
  return c;
}

WfpCondition CondV6(WfpField field, const uint8_t (&addr)[16], uint8_t prefix) {
  WfpCondition c;
  c.field = field;
  std::memcpy(c.v6_addr, addr, 16);
  c.v6_prefix = prefix;
  return c;
}

// A remote-address condition from THE v6 table (NetPolicy.h), so the v6 LAN
// permit is built from the same prefixes the v6 routes are derived from.
WfpCondition CondRemoteV6Prefix(const net::V6Prefix& p) {
  WfpCondition c;
  c.field = WfpField::RemoteAddrV6;
  const std::array<uint8_t, 16> bytes = p.Bytes();
  std::memcpy(c.v6_addr, bytes.data(), 16);
  c.v6_prefix = p.prefix;
  return c;
}

// Link-local unicast, and the link-scope multicast range that carries every
// NDP/DHCPv6 group we care about (ff02::1, ff02::2, ff02::1:2, and the whole
// solicited-node block ff02::1:ff00:0/104). Neither can be routed off the link,
// so permitting them is not a v6 leak in the disconnected kill-switch states.
constexpr uint8_t kV6LinkLocal[16] = {0xfe, 0x80};
constexpr uint8_t kV6LinkLocalMcast[16] = {0xff, 0x02};
constexpr uint8_t kV6DhcpRelayAgentsAndServers[16] = {
    0xff, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0, 0x02};  // ff02::1:2
constexpr uint8_t kV6DhcpAllServers[16] = {
    0xff, 0x05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0, 0x03};  // ff05::1:3
constexpr uint8_t kV6AllRouters[16] = {
    0xff, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02};  // ff02::2

// The local discovery groups (owner decision, 2026-12-05): mDNS (RFC 6762) and
// LLMNR (RFC 4795), each family's link-scope group. Multicast to them never
// leaves the link.
constexpr uint32_t kV4MdnsGroup = 0xE00000FBu;   // 224.0.0.251, host order
constexpr uint32_t kV4LlmnrGroup = 0xE00000FCu;  // 224.0.0.252, host order
constexpr uint8_t kV6MdnsGroup[16] = {
    0xff, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xfb};  // ff02::fb
constexpr uint8_t kV6LlmnrGroup[16] = {
    0xff, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0, 0x03};  // ff02::1:3

// --- the two "UDP or TCP" conditions, kept adjacent -------------------------
// Consecutive conditions on the SAME field are OR'd by WFP; different fields
// are AND'd. That adjacency is the only way to express "UDP or TCP" in one
// filter, so it is a correctness property, not formatting.
void PushUdpTcp(std::vector<WfpCondition>& out) {
  out.push_back(CondProtocol(kProtoUdp));
  out.push_back(CondProtocol(kProtoTcp));
}

WfpFilterSpec Spec(std::string name, WfpLayer layer, WfpSublayer sublayer,
                   bool block, uint8_t weight,
                   std::vector<WfpCondition> conditions = {}) {
  WfpFilterSpec s;
  s.name = std::move(name);
  s.layer = layer;
  s.sublayer = sublayer;
  s.block = block;
  s.weight = weight;
  s.conditions = std::move(conditions);
  return s;
}

// A filter for one program the user named (WfpFilterSpec::optional).
WfpFilterSpec AppSpec(std::string name, WfpLayer layer, WfpSublayer sublayer,
                      bool block, uint8_t weight, std::vector<WfpCondition> conditions) {
  WfpFilterSpec s = Spec(std::move(name), layer, sublayer, block, weight, std::move(conditions));
  s.optional = true;
  return s;
}

// Whether two image paths name the same program. Windows compares paths
// without case, and the split-tunnel driver matches its set the same way.
bool SameImagePath(const std::wstring& a, const std::wstring& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::towlower(a[i]) != std::towlower(b[i])) return false;
  }
  return true;
}

// A host the user routes locally, as a remote-address condition: an IPv4 or
// IPv6 address, or a network in CIDR form, with the host bits cleared. Nothing
// for text that is not one (a name, or a prefix length out of range).
std::optional<WfpCondition> BypassRouteCondition(const std::string& text) {
  std::string addr = text;
  int prefix = -1;
  if (const size_t slash = text.find('/'); slash != std::string::npos) {
    addr = text.substr(0, slash);
    const std::string length = text.substr(slash + 1);
    if (length.empty() || length.size() > 3 ||
        length.find_first_not_of("0123456789") != std::string::npos)
      return std::nullopt;
    prefix = std::stoi(length);
  }
  IN_ADDR a4{};
  if (::inet_pton(AF_INET, addr.c_str(), &a4) == 1) {
    if (prefix > 32) return std::nullopt;
    const uint8_t bits = prefix < 0 ? 32 : static_cast<uint8_t>(prefix);
    const uint32_t mask = bits == 0 ? 0u : (0xFFFFFFFFu << (32 - bits));
    return CondRemoteV4(::ntohl(a4.S_un.S_addr) & mask, bits);
  }
  IN6_ADDR a6{};
  if (::inet_pton(AF_INET6, addr.c_str(), &a6) == 1) {
    if (prefix > 128) return std::nullopt;
    const uint8_t bits = prefix < 0 ? 128 : static_cast<uint8_t>(prefix);
    uint8_t bytes[16];
    std::memcpy(bytes, &a6, 16);
    for (int i = 0; i < 16; ++i) {
      const int keep = std::clamp(static_cast<int>(bits) - i * 8, 0, 8);
      bytes[i] &= static_cast<uint8_t>(0xFF00u >> keep);
    }
    return CondV6(WfpField::RemoteAddrV6, bytes, bits);
  }
  return std::nullopt;
}

// The network's own routes of one family, for the filters of 4e.
struct NetworkFamily {
  const char* suffix;
  WfpLayer out;
  WfpLayer in;
  // Remote-address conditions: the routes, the parts of them the user routes
  // locally, and the host's resolvers among them while an attempt resolves.
  std::vector<WfpCondition> routes;
  std::vector<WfpCondition> bypassed;
  std::vector<WfpCondition> hostResolvers;
  // The tun is up and carries this family.
  bool onTun = false;
};

// One filter takes this many addresses; a longer list takes more filters.
constexpr size_t kNetworkAddressesPerFilter = 256;

// Filters at `layers` for the traffic `scope` describes to any of `remotes`.
void PushNetworkSpecs(std::vector<WfpFilterSpec>& f, const std::string& name,
                      const std::vector<WfpLayer>& layers, bool block, bool optional,
                      const std::vector<WfpCondition>& scope,
                      const std::vector<WfpCondition>& remotes) {
  for (size_t from = 0; from < remotes.size(); from += kNetworkAddressesPerFilter) {
    const size_t to = std::min(from + kNetworkAddressesPerFilter, remotes.size());
    std::vector<WfpCondition> c = scope;
    for (size_t i = from; i < to; ++i) c.push_back(remotes[i]);
    for (WfpLayer l : layers) {
      WfpFilterSpec s = Spec(name, l, WfpSublayer::Baseline, block,
                             block ? kWeightNetworkHold : kWeightNetwork, c);
      s.optional = optional;
      f.push_back(std::move(s));
    }
  }
}

}  // namespace

const char* ToString(WfpState s) {
  switch (s) {
    case WfpState::Off: return "off";
    case WfpState::Armed: return "armed";
    case WfpState::Connecting: return "connecting";
    case WfpState::Connected: return "connected";
  }
  return "?";
}

// ---------------------------------------------------------------------------
// BuildFilterSet — pure, no Windows API, no BFE. This is the unit under test.
// ---------------------------------------------------------------------------
std::vector<WfpFilterSpec> BuildFilterSet(WfpState state, const WfpConfig& cfg) {
  std::vector<WfpFilterSpec> f;
  if (state == WfpState::Off) return f;

  const bool connected = state == WfpState::Connected;
  // The ONE state that carries filter 9b. Everything else about Connecting is
  // Armed, byte for byte — which is what makes the superset relation checkable.
  const bool connecting = state == WfpState::Connecting;
  // A connected DUAL-STACK tunnel: the tun carries v6, so v6 gets the full v4
  // shape — the floor, the tun permit, the resolver permit, and the bypass
  // permit every state carries (4b). A connected v4-only tunnel keeps the v6
  // floor without a tun to lift through it, so IPv6 cannot leave around a
  // tunnel that carries only IPv4 (owner, 2026-12-21). Before, it left host
  // IPv6 on the underlying network for every program. A WFP block fails at
  // once, so Happy Eyeballs falls back to IPv4 in milliseconds. Armed and
  // Connecting use the v6 floor as before; the bypass permit lifts the local
  // ranges through it in every state, and the split rules (4c, 4d) lift what
  // the user sends directly.
  const bool tunnelV6 = connected && cfg.tunnel_ipv6 && cfg.tun_luid != 0;
  const bool blockV6 = cfg.block_ipv6_off_tunnel || tunnelV6;
  // Include mode with no app is no rule at all: an empty keep-set never opens
  // the whole machine.
  const bool includeMode = cfg.app_split_include_mode && !cfg.app_split_paths.empty();

  // === BASELINE SUBLAYER ===================================================

  // 1. OUR OWN SERVICE. Rank-1 exemption: without it the machine is armed,
  //    blocked, and structurally unable to reconnect — no network and no way
  //    back except an elevated `urnetworkd revert`. This is R1 expressed in
  //    WFP, and it mirrors WireGuard's permitWireGuardService.
  //
  //    The app (URnetwork.exe) has its own permit below, in every state that
  //    installs a policy, Armed included (owner, 2026-12-15: "Permit the app's
  //    API calls"; the monetize spec's P20 and connect/CODESTYLE.md "Operator
  //    services are excluded from the tunnel"). The app's own platform calls
  //    (sign-in, the plan, redeem, the welcome offer) reach the API while the
  //    kill switch holds the machine; every other process stays blocked.
  if (!cfg.service_image_path.empty()) {
    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
      f.push_back(Spec("urnetwork-permit-service-v4", l, WfpSublayer::Baseline,
                       false, kWeightMax, {CondAppId(cfg.service_image_path)}));
    }
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(Spec("urnetwork-permit-service-v6", l, WfpSublayer::Baseline,
                       false, kWeightMax, {CondAppId(cfg.service_image_path)}));
    }
  }

  // The UI owns discovery/auth calls during bootstrap and has its own SDK.
  // Permit the exact installed image in Armed, Connecting and Connected (P20:
  // an app's own API and connect calls never go through the tunnel and are
  // never held by it, the owner preferring the whole app exempt to any part of
  // it held). Only that image: no other process, the app's browser and
  // WebView2 (msedgewebview2.exe, its own image) included. This pairs with
  // the app's physical-interface socket binding while a tunnel is up.
  if (!cfg.app_image_path.empty()) {
    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
      f.push_back(Spec("urnetwork-permit-app-v4", l, WfpSublayer::Baseline,
                       false, kWeightMax, {CondAppId(cfg.app_image_path)}));
    }
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(Spec("urnetwork-permit-app-v6", l, WfpSublayer::Baseline,
                       false, kWeightMax, {CondAppId(cfg.app_image_path)}));
    }
  }

  // 2. LOOPBACK. Rank-2: breaks local databases, dev servers, RPC-over-loopback
  //    and our OWN mTLS device-RPC channel, which the app dials on 127.0.0.1.
  for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
    f.push_back(Spec("urnetwork-permit-loopback-v4", l, WfpSublayer::Baseline,
                     false, kWeightLoopback, {CondLoopback()}));
  }
  for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
    f.push_back(Spec("urnetwork-permit-loopback-v6", l, WfpSublayer::Baseline,
                     false, kWeightLoopback, {CondLoopback()}));
  }

  // 3. THE TUN. Everything on it is tunnelled by definition. Connected only —
  //    in Armed there is no tun and a LUID of 0 would match nothing anyway.
  if (connected && cfg.tun_luid != 0) {
    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
      f.push_back(Spec("urnetwork-permit-tun-v4", l, WfpSublayer::Baseline,
                       false, kWeightExempt,
                       {CondLocalInterface(cfg.tun_luid)}));
    }
  }
  // 3b. THE TUN, v6. Only when the tun actually carries v6: with the v6 floor
  //     kept while connected (see blockV6) this is what lets the captured v6
  //     traffic through, the same way filter 3 does for v4.
  if (tunnelV6) {
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(Spec("urnetwork-permit-tun-v6", l, WfpSublayer::Baseline,
                       false, kWeightExempt,
                       {CondLocalInterface(cfg.tun_luid)}));
    }
  }

  // 4. LAN. Built from net::kLocalBypassV4 — THE SAME TABLE the tun's route set
  //    is derived from — so the firewall permits exactly what the routing table
  //    sends out the physical NIC, no more and no less. Writing this list a
  //    second time is the bug NetPolicy.h exists to prevent.
  //
  //    The table holds the shared address space (100.64.0.0/10), link-local,
  //    multicast (224.0.0.0/4) and the limited broadcast address as well as the
  //    private networks (owner decisions, 2026-12-05). The name-resolution
  //    blocks (filter 13) are port-scoped in the DNS sublayer, where block beats
  //    permit, so permitting multicast here does not reopen them; filter 13a
  //    lifts only mDNS and LLMNR to their discovery groups out of them.
  //
  //    The v6 LAN permit (4b) is the same permit for the v6 table, in the same
  //    states.
  if (cfg.allow_lan) {
    std::vector<WfpCondition> lan;
    for (const auto& p : net::kLocalBypassV4)
      lan.push_back(CondRemoteV4(p.network, p.prefix));
    f.push_back(Spec("urnetwork-permit-lan-out", WfpLayer::ConnectV4,
                     WfpSublayer::Baseline, false, kWeightExempt, lan));
    f.push_back(Spec("urnetwork-permit-lan-in", WfpLayer::RecvAcceptV4,
                     WfpSublayer::Baseline, false, kWeightExempt, lan));
  }
  // 4b. The v6 bypass ranges — link-local, ULA, multicast — permitted on the
  //     physical NIC in every state, gated like filter 4. Same coupling: the
  //     conditions ARE net::kLocalBypassV6, the table the v6 routes come from,
  //     so the firewall permits what a dual-stack tun leaves to the LAN. With
  //     the kill switch on and no tunnel (Armed, Connecting) it lifts local
  //     IPv6 through the v6 floor the way filter 4 lifts local IPv4 through the
  //     v4 floor (owner decision, 2026-12-05, Question 50: allow local IPv6
  //     too); every other IPv6 destination stays blocked by the floor. A
  //     connected v4-only tunnel has no v6 floor, so there it changes nothing.
  //     The name-resolution blocks (filter 13) are port-scoped in the DNS
  //     sublayer, where block beats permit, so permitting fe80::/10, fc00::/7
  //     and ff00::/8 here reopens neither DNS to a LAN resolver nor NetBIOS;
  //     filter 13a lifts only the discovery groups.
  if (cfg.allow_lan) {
    std::vector<WfpCondition> lan6;
    for (const auto& p : net::kLocalBypassV6) lan6.push_back(CondRemoteV6Prefix(p));
    f.push_back(Spec("urnetwork-permit-lan-v6-out", WfpLayer::ConnectV6,
                     WfpSublayer::Baseline, false, kWeightExempt, lan6));
    f.push_back(Spec("urnetwork-permit-lan-v6-in", WfpLayer::RecvAcceptV6,
                     WfpSublayer::Baseline, false, kWeightExempt, lan6));
  }

  // 4c. THE HOSTS THE USER ROUTES LOCALLY (owner decisions, 2026-12-21: a
  //     bypassed host always goes out directly, and the kill switch holds only
  //     the traffic meant for the VPN). Their addresses and networks are
  //     permitted off the tun in every state, Armed included, at the LAN's
  //     weight, so Include mode's hold on an included app (4d) does not stop
  //     it from reaching a host the user sends directly, as the sdk routes
  //     every app's traffic to it locally while a tunnel is up. A rule by
  //     name has no address here and is left to the sdk. Port 53 to such a
  //     host is still decided by the DNS sublayer, so a resolver routed
  //     locally does not open the shared resolver's queries to it.
  {
    std::vector<WfpCondition> hosts4;
    std::vector<WfpCondition> hosts6;
    for (const auto& route : cfg.bypass_routes) {
      const std::optional<WfpCondition> c = BypassRouteCondition(route);
      if (!c) continue;
      (c->field == WfpField::RemoteAddrV4 ? hosts4 : hosts6).push_back(*c);
    }
    if (!hosts4.empty()) {
      f.push_back(Spec("urnetwork-permit-bypass-hosts-v4-out", WfpLayer::ConnectV4,
                       WfpSublayer::Baseline, false, kWeightExempt, hosts4));
      f.push_back(Spec("urnetwork-permit-bypass-hosts-v4-in", WfpLayer::RecvAcceptV4,
                       WfpSublayer::Baseline, false, kWeightExempt, hosts4));
    }
    if (!hosts6.empty()) {
      f.push_back(Spec("urnetwork-permit-bypass-hosts-v6-out", WfpLayer::ConnectV6,
                       WfpSublayer::Baseline, false, kWeightExempt, hosts6));
      f.push_back(Spec("urnetwork-permit-bypass-hosts-v6-in", WfpLayer::RecvAcceptV6,
                       WfpSublayer::Baseline, false, kWeightExempt, hosts6));
    }
  }

  // 4d. THE APPS THE USER SPLIT (owner decisions, 2026-12-21), in every state,
  //     Armed included.
  //
  //     Exclude mode: each excluded app is permitted off the tun, both
  //     families, both directions. While a tunnel is up the split-tunnel
  //     driver moves the app's new sockets to the physical interface, and
  //     this permit is what lets them out: before it the floor below blocked
  //     them, so an excluded app was cut off rather than bypassed. With no
  //     tunnel it is what keeps the kill switch from holding an app the user
  //     sent around the VPN.
  //
  //     Include mode: only the included apps are meant for the VPN. Each one
  //     is held to the tun by a block under the tun, LAN, DHCP, NDP and
  //     locally-routed-host permits, and every other program is permitted off
  //     the tun by an unconditioned permit under the hold. With no tunnel the
  //     kill switch therefore holds the included apps alone.
  //
  //     One filter per app and layer, each optional: an app whose path no
  //     longer resolves loses its own filters and nothing else.
  for (const auto& path : cfg.app_split_paths) {
    if (path.empty()) continue;
    const char* name4 = includeMode ? "urnetwork-hold-included-app-v4"
                                    : "urnetwork-permit-excluded-app-v4";
    const char* name6 = includeMode ? "urnetwork-hold-included-app-v6"
                                    : "urnetwork-permit-excluded-app-v6";
    const uint8_t weight = includeMode ? kWeightSplitHold : kWeightSplitDirect;
    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
      f.push_back(AppSpec(name4, l, WfpSublayer::Baseline, includeMode, weight,
                          {CondAppId(path)}));
    }
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(AppSpec(name6, l, WfpSublayer::Baseline, includeMode, weight,
                          {CondAppId(path)}));
    }
  }
  if (includeMode) {
    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {
      f.push_back(Spec("urnetwork-permit-not-included-v4", l, WfpSublayer::Baseline,
                       false, kWeightSplitDirect));
    }
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(Spec("urnetwork-permit-not-included-v6", l, WfpSublayer::Baseline,
                       false, kWeightSplitDirect));
    }
  }

  // 4e. THE NETWORK'S OWN ROUTES (NetworkRoutes.h), in every state with a
  //     policy. The addresses of the person's other devices lie in the ranges
  //     filter 4 permits on every adapter, so the routes alone would not keep
  //     them in the tunnel: without the tun (Armed, Connecting, the moment
  //     between two sessions, the persistent floor of a dead service), with a
  //     socket bound to the physical adapter, or with a longer route on the
  //     LAN, the packet would leave to whoever has the address there. So each
  //     prefix is held off every adapter, over the LAN permits, and let
  //     through again only for:
  //
  //       * the tun, which is how the devices are reached;
  //       * loopback, which filter 2 permits at the hold's own class;
  //       * the hosts the user routes locally (4c) and, in Exclude mode, the
  //         excluded apps (4d): they go around the tunnel here as everywhere.
  //         In Include mode only the included apps are held, so every other
  //         program goes out directly here too;
  //       * a DHCP server's answer: a lease that ran out because its server's
  //         address lies in a prefix would cost the machine its network. The
  //         request itself is a broadcast (filter 5);
  //       * the host's own resolvers while an attempt resolves (9b), or a
  //         machine whose resolver lies in a prefix could not reconnect.
  //
  //     Our service and app keep their permits (1), over this hold: the tunnel
  //     itself reaches a device on the same LAN that way. Port 53 stays with
  //     the DNS sublayer. With no routes nothing here is emitted.
  {
    NetworkFamily v4{"-v4", WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4, {}, {}, {},
                     connected && cfg.tun_luid != 0};
    NetworkFamily v6{"-v6", WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6, {}, {}, {}, tunnelV6};
    for (const auto& p : cfg.network_routes.v4) v4.routes.push_back(CondRemoteV4(p.network, p.prefix));
    for (const auto& p : cfg.network_routes.v6) v6.routes.push_back(CondRemoteV6Prefix(p));
    for (const auto& route : cfg.bypass_routes) {
      const std::optional<WfpCondition> c = BypassRouteCondition(route);
      if (!c) continue;
      if (c->field == WfpField::RemoteAddrV4) {
        for (const auto& p : cfg.network_routes.v4) {
          if (const auto part = net::CommonPart(net::V4Prefix{c->v4_addr, c->v4_prefix}, p))
            v4.bypassed.push_back(CondRemoteV4(part->network, part->prefix));
        }
      } else {
        for (const auto& p : cfg.network_routes.v6) {
          if (const auto part = net::CommonPart(net::V6Prefix::FromBytes(c->v6_addr, c->v6_prefix), p))
            v6.bypassed.push_back(CondRemoteV6Prefix(*part));
        }
      }
    }
    if (connecting) {
      for (const auto& server : cfg.host_resolvers_v4) {
        const std::optional<WfpCondition> c = BypassRouteCondition(server);
        if (!c || c->field != WfpField::RemoteAddrV4) continue;
        for (const auto& p : cfg.network_routes.v4) {
          if (net::CommonPart(net::V4Prefix{c->v4_addr, c->v4_prefix}, p)) v4.hostResolvers.push_back(*c);
        }
      }
    }
    for (const NetworkFamily& family : {v4, v6}) {
      if (family.routes.empty()) continue;
      const std::string suffix = family.suffix;
      const std::vector<WfpLayer> both = {family.out, family.in};
      for (WfpLayer l : both) {
        f.push_back(Spec("urnetwork-permit-network-loopback" + suffix, l, WfpSublayer::Baseline,
                         false, kWeightNetwork, {CondLoopback()}));
      }
      if (family.onTun) {
        PushNetworkSpecs(f, "urnetwork-permit-network-tun" + suffix, both, false, false,
                         {CondLocalInterface(cfg.tun_luid)}, family.routes);
      }
      PushNetworkSpecs(f, "urnetwork-permit-network-bypass-hosts" + suffix, both, false, false, {},
                       family.bypassed);
      if (family.in == WfpLayer::RecvAcceptV4) {
        PushNetworkSpecs(f, "urnetwork-permit-network-dhcpv4-in", {family.in}, false, false,
                         {CondProtocol(kProtoUdp), CondLocalPort(kPortDhcpClient),
                          CondRemotePort(kPortDhcpServer)},
                         family.routes);
      }
      std::vector<WfpCondition> dns;
      PushUdpTcp(dns);
      dns.push_back(CondRemotePort(kPortDns));
      PushNetworkSpecs(f, "urnetwork-permit-network-host-resolver" + suffix, {family.out}, false,
                       false, dns, family.hostResolvers);
      for (const auto& path : cfg.app_split_paths) {
        if (path.empty()) continue;
        PushNetworkSpecs(f,
                         (includeMode ? "urnetwork-hold-network-included-app"
                                      : "urnetwork-permit-network-excluded-app") +
                             suffix,
                         both, includeMode, true, {CondAppId(path)}, family.routes);
      }
      if (!includeMode)
        PushNetworkSpecs(f, "urnetwork-hold-network" + suffix, both, true, false, {}, family.routes);
    }
  }

  // 5. DHCPv4. Rank-3: without it everything works for hours and then the lease
  //    expires and the machine loses its address — a delayed failure nobody
  //    attributes to the VPN. Outbound is scoped to the broadcast address
  //    (Mullvad's shape); a UNICAST renew to a server inside the LAN ranges is
  //    covered by the LAN permit above, which is another place the two tables
  //    have to agree. The LAN permit holds 255.255.255.255/32 too; this filter
  //    keeps the DHCP exchange permitted on its own, with allow_lan off.
  f.push_back(Spec("urnetwork-permit-dhcpv4-out", WfpLayer::ConnectV4,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondLocalPort(kPortDhcpClient),
                    CondRemotePort(kPortDhcpServer),
                    CondRemoteV4(0xFFFFFFFFu, 32)}));
  f.push_back(Spec("urnetwork-permit-dhcpv4-in", WfpLayer::RecvAcceptV4,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondLocalPort(kPortDhcpClient),
                    CondRemotePort(kPortDhcpServer)}));

  // 6. DHCPv6 + NDP. Kept while the v6 floor blocks other v6: rank-4 says the
  //    v6 link never comes up cleanly without NDP, DAD fails, and on some
  //    drivers that stalls interface init and slows the WHOLE stack, v4
  //    included. Every address here is link-scoped and cannot leave the link.
  //    The v6 LAN permit (4b) covers these too; they stay on their own so the
  //    link keeps working with allow_lan off, as DHCPv4 does.
  //
  //    ICMPv6 type is expressed on the ALE layers through IP_LOCAL_PORT
  //    (fwpmu.h literally #defines FWPM_CONDITION_ICMP_TYPE to it). It is only
  //    unambiguous because IP_PROTOCOL == 58 is AND'd with it — do not drop the
  //    protocol condition to "simplify".
  //
  //    ICMPv6 REDIRECT (type 137) is deliberately absent. Mullvad and WireGuard
  //    both permit it; we are blocking v6, so there is nothing to redirect.
  f.push_back(Spec("urnetwork-permit-dhcpv6-out", WfpLayer::ConnectV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp),
                    CondV6(WfpField::LocalAddrV6, kV6LinkLocal, 10),
                    CondLocalPort(kPortDhcpV6Client),
                    CondRemotePort(kPortDhcpV6Server),
                    // both groups: omitting ff05::1:3 breaks relayed
                    // enterprise DHCPv6
                    CondV6(WfpField::RemoteAddrV6, kV6DhcpRelayAgentsAndServers, 128),
                    CondV6(WfpField::RemoteAddrV6, kV6DhcpAllServers, 128)}));
  f.push_back(Spec("urnetwork-permit-dhcpv6-in", WfpLayer::RecvAcceptV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp),
                    CondV6(WfpField::LocalAddrV6, kV6LinkLocal, 10),
                    CondLocalPort(kPortDhcpV6Client),
                    CondV6(WfpField::RemoteAddrV6, kV6LinkLocal, 10),
                    CondRemotePort(kPortDhcpV6Server)}));

  f.push_back(Spec("urnetwork-permit-ndp-rs-out", WfpLayer::ConnectV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoIcmpV6),
                    CondLocalPort(kIcmpV6RouterSolicit),
                    CondV6(WfpField::RemoteAddrV6, kV6AllRouters, 128)}));
  f.push_back(Spec("urnetwork-permit-ndp-ra-in", WfpLayer::RecvAcceptV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoIcmpV6),
                    CondLocalPort(kIcmpV6RouterAdvert),
                    CondV6(WfpField::RemoteAddrV6, kV6LinkLocal, 10)}));
  for (uint16_t type : {kIcmpV6NeighborSolicit, kIcmpV6NeighborAdvert}) {
    const char* name = type == kIcmpV6NeighborSolicit
                           ? "urnetwork-permit-ndp-ns"
                           : "urnetwork-permit-ndp-na";
    for (WfpLayer l : {WfpLayer::ConnectV6, WfpLayer::RecvAcceptV6}) {
      f.push_back(Spec(name, l, WfpSublayer::Baseline, false, kWeightExempt,
                       {CondProtocol(kProtoIcmpV6), CondLocalPort(type),
                        CondV6(WfpField::RemoteAddrV6, kV6LinkLocal, 10),
                        CondV6(WfpField::RemoteAddrV6, kV6LinkLocalMcast, 16)}));
    }
  }

  // 6b. LOCAL DISCOVERY OVER IPv6. Local discovery stays open in every state,
  //     the kill switch included, as it is on iOS, macOS and Android (owner
  //     decision, 2026-12-05): mDNS to ff02::fb and LLMNR to ff02::1:3, UDP,
  //     and their answers from link-local peers (mDNS to its own port, LLMNR
  //     from the responder's port). The v6 LAN permit (4b) covers all of it in
  //     every state while allow_lan is on; these keep the discovery groups open
  //     through the v6 floor on their own, as the NDP permits above keep the
  //     link, and are emitted in every state like them. Every address here is
  //     link-scoped and cannot leave the link. IPv4 discovery needs no permit
  //     of its own here: 224.0.0.0/4 and the LAN hosts that answer are in the
  //     LAN permit (filter 4). Filter 13a lifts the same groups out of the
  //     name-resolution blocks.
  f.push_back(Spec("urnetwork-permit-mdns-v6-out", WfpLayer::ConnectV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondRemotePort(kPortMdns),
                    CondV6(WfpField::RemoteAddrV6, kV6MdnsGroup, 128)}));
  f.push_back(Spec("urnetwork-permit-llmnr-v6-out", WfpLayer::ConnectV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondRemotePort(kPortLlmnr),
                    CondV6(WfpField::RemoteAddrV6, kV6LlmnrGroup, 128)}));
  f.push_back(Spec("urnetwork-permit-mdns-v6-in", WfpLayer::RecvAcceptV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondLocalPort(kPortMdns),
                    CondV6(WfpField::RemoteAddrV6, kV6LinkLocal, 10)}));
  f.push_back(Spec("urnetwork-permit-llmnr-v6-in", WfpLayer::RecvAcceptV6,
                   WfpSublayer::Baseline, false, kWeightExempt,
                   {CondProtocol(kProtoUdp), CondRemotePort(kPortLlmnr),
                    CondV6(WfpField::RemoteAddrV6, kV6LinkLocal, 10)}));

  // 7. THE DNS LIFTING RULE. Rank-5, and the subtle one: it is not a breakage
  //    when missing, it is a SILENT LEAK. Without it the LAN permit above (a
  //    permit at weight 12) terminates evaluation in this sublayer for a query
  //    to 192.168.1.1:53 — the router's resolver — and the query leaves. This
  //    soft permit lifts port 53 out of the baseline decision so the DNS
  //    sublayer, which hard-blocks it, gets to decide instead.
  //
  //    CORRECTION to the reasoning above, kept next to it because the filter is
  //    right and the reason given for it is not. A permit terminates evaluation
  //    only WITHIN its own sublayer; every sublayer is still evaluated, and
  //    block beats permit across them — which is exactly what the header and
  //    filter 9's comment both say. So the DNS sublayer's block would defeat the
  //    LAN permit with or without this filter. What this filter actually does is
  //    the converse: it makes the DNS sublayer the SOLE authority on port 53, by
  //    lifting a query that the weight-0 floor would otherwise have blocked in
  //    the baseline.
  //
  //    That is why it must stay. Filter 9b permits the host's own resolvers in
  //    the DNS sublayer, and those are frequently NOT in the LAN bypass ranges
  //    (1.1.1.1, an ISP resolver). Without this lift the baseline floor blocks
  //    them and 9b permits into a sublayer whose verdict is overruled — the
  //    service still cannot resolve, and the armed state is unrecoverable
  //    again. Deleting this filter on the strength of its old rationale would
  //    silently reintroduce the defect 9b exists to fix.
  //
  //    The cost of it being a permit rather than a no-op is real and should be
  //    understood: off-tunnel DNS is defended by ONE layer (the DNS sublayer),
  //    not two. Filter 12 is therefore not optional depth, it is the whole
  //    defence, which is why 12 is coupled to a usable path rather than to a
  //    config flag.
  {
    std::vector<WfpCondition> lift;
    PushUdpTcp(lift);
    lift.push_back(CondRemotePort(kPortDns));
    f.push_back(Spec("urnetwork-lift-dns-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Baseline, false, kWeightMedium, lift));
    f.push_back(Spec("urnetwork-lift-dns-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Baseline, false, kWeightMedium, lift));
  }

  // 8. THE FLOOR. A filter's block is a HARD block by default, so this beats
  //    Windows Firewall's permits and every other VPN's permits in every
  //    sublayer. We can only ever be more restrictive than the rest of the
  //    system, never less — which is the right way round for a fail-closed
  //    policy.
  f.push_back(Spec("urnetwork-block-all-v4-out", WfpLayer::ConnectV4,
                   WfpSublayer::Baseline, true, kWeightMin));
  f.push_back(Spec("urnetwork-block-all-v4-in", WfpLayer::RecvAcceptV4,
                   WfpSublayer::Baseline, true, kWeightMin));
  if (blockV6) {
    // The v6 floor catches TCP connect, the first UDP packet per tuple and raw
    // sockets. In the disconnected kill-switch states it is the floor; for a
    // connected dual-stack tunnel it is what makes the tun the ONLY v6 path
    // (filters 3b and 4b lift the tun and the bypass ranges through it). A
    // connected v4-only tunnel keeps it too, with no tun lifted through it:
    // IPv6 fails at once rather than leaving around the tunnel, and the
    // split rules (4c, 4d) still send what the user chose directly.
    f.push_back(Spec("urnetwork-block-all-v6-out", WfpLayer::ConnectV6,
                     WfpSublayer::Baseline, true, kWeightMin));
    f.push_back(Spec("urnetwork-block-all-v6-in", WfpLayer::RecvAcceptV6,
                     WfpSublayer::Baseline, true, kWeightMin));
  }

  // === DNS SUBLAYER ========================================================
  // Enumerate what to ALLOW, never what to block.

  // Whether THIS state has a path by which Windows' shared DNS resolver can
  // reach a resolver. Set by the two address-scoped permits below (9b and 10)
  // and read by filter 12. The exact-image in-process paths in 9 and 9a do not
  // make Dnscache usable by other processes and therefore do not count here.
  //
  // It is NOT read as "install the block only if this is true" any more — that
  // form of the invariant died with the Armed/Connecting split, because Armed is
  // deliberately a blocked state with no path. It is read as the restated one:
  // every state that ATTEMPTS A CONNECTION must have a path, so in those states
  // (and only those) a missing path stands the block down rather than stranding
  // an attempt that can then never succeed — no resolution -> no connect -> still
  // armed -> no resolution. See AttemptsConnection in WfpPolicy.h and filter 12.
  //
  // Deliberately NOT set by filter 9 (app id) or filter 11 (loopback). See why
  // at each of them.
  bool sharedDnsPath = false;

  // 9. OUR OWN SERVICE, AGAIN. The SDK's Windows egress resolver deliberately
  //    issues its wire queries in-process so they can be bound to the physical
  //    interface. The baseline app-id permit cannot beat the DNS sublayer's
  //    hard block, so the exact service image needs a port-53 permit here too.
  //    Keep the protocol/port conditions: an unconditional app-id permit in
  //    this sublayer would also override the LLMNR, mDNS and NetBIOS blocks.
  if (!cfg.service_image_path.empty()) {
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    c.push_back(CondAppId(cfg.service_image_path));
    f.push_back(Spec("urnetwork-permit-service-dns-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightMax, c));
    f.push_back(Spec("urnetwork-permit-service-dns-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightMax, std::move(c)));
  }

  // The same exact UI identity must pass the higher-priority DNS sublayer in
  // every state with a policy (its egress resolver's queries leave
  // URnetwork.exe itself). Every other process keeps the Armed block.
  if (!cfg.app_image_path.empty()) {
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    c.push_back(CondAppId(cfg.app_image_path));
    f.push_back(Spec("urnetwork-permit-app-dns-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightMax, c));
    f.push_back(Spec("urnetwork-permit-app-dns-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightMax, std::move(c)));
  }

  // 9b. THE HOST'S OWN RESOLVERS, and ONLY while a connection attempt is
  //     ACTUALLY IN FLIGHT.
  //
  //     This is the filter that lets a kill-switched machine come back: the
  //     service resolves the platform host through the OS resolver, whose query
  //     leaves svchost.exe for one of these addresses. Without it in the state a
  //     connect runs in, arming is a one-way door — the attempt cannot resolve,
  //     so the tunnel never returns, so the policy never widens.
  //
  //     NOT IN Armed, AND THAT IS THE POINT OF THE Armed/Connecting SPLIT. The
  //     permit is address-scoped and therefore machine-wide (it cannot be scoped
  //     to us — the query is issued by Dnscache in svchost.exe by the time it
  //     reaches the filter engine), so while it is installed EVERY process on the
  //     machine can resolve in plaintext. Idle is where a kill switch spends its
  //     life; paying that for an attempt that is not happening is the wrong
  //     trade, and the owner's call was to open the hole per attempt instead.
  //
  //     Whoever attempts a connection is therefore responsible for entering
  //     Connecting BEFORE any resolution and returning to Armed after. There is
  //     exactly one such path (ControlServer -> TunnelController::StartLocked)
  //     and it is bounded by a watchdog; see TunnelController.h.
  //
  //     Scoped on the resolver ADDRESSES, exactly like filter 10, and for
  //     exactly filter 10's reason: app identity is the wrong axis when the
  //     query comes from a shared svchost. Permitting svchost.exe wholesale
  //     would permit dozens of unrelated services; hardcoding bootstrap IPs
  //     breaks when they change. The addresses are re-read on every policy
  //     application, and every reconnect attempt re-applies the armed policy
  //     (StartLocked -> StopLocked -> Apply(Armed)), so a roam is picked up on
  //     the next retry rather than needing its own notification path.
  //
  //     NOT emitted while Connected: there the tunnel's resolvers are the path
  //     (filter 10), and permitting the physical adapter's resolvers on top of
  //     them would be the R6 leak this whole sublayer exists to close.
  //
  //     ONE filter with the addresses as consecutive conditions on the same
  //     field, which WFP OR's — same shape as the LAN permit, and it keeps the
  //     filter count deterministic no matter how many resolvers the machine has.
  //
  //     DEPENDS ON FILTER 7. A resolver outside the LAN bypass ranges (1.1.1.1,
  //     an ISP resolver) is blocked by the weight-0 floor in the BASELINE
  //     sublayer, and a permit here cannot overrule a block there. Filter 7's
  //     lift is what keeps the baseline out of the port-53 decision. Read its
  //     comment before touching either.
  //
  //     Loopback resolvers are excluded upstream (NetworkConfig::HostResolversV4)
  //     rather than permitted here: a local stub at 127.0.0.1 is already covered
  //     by filter 11, but its OWN upstream is still blocked by filter 12, so
  //     counting it as a service DNS path would claim a route that does not
  //     resolve. Excluded, it correctly reports "no path" and filter 12 stands
  //     down instead.
  if (connecting && !cfg.host_resolvers_v4.empty()) {
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    size_t addrs = 0;
    for (const auto& server : cfg.host_resolvers_v4) {
      IN_ADDR a{};
      if (::inet_pton(AF_INET, server.c_str(), &a) != 1) continue;
      c.push_back(CondRemoteV4(::ntohl(a.S_un.S_addr), 32));
      ++addrs;
    }
    if (addrs > 0) {
      f.push_back(Spec("urnetwork-permit-dns-host-resolver", WfpLayer::ConnectV4,
                       WfpSublayer::Dns, false, kWeightMedium, std::move(c)));
      sharedDnsPath = true;
    }
  }

  // 10. The tunnel's own resolvers, and ONLY over the tun. Scoped on port +
  //     protocol + remote address + LOCAL INTERFACE, never on app identity:
  //     dnscache runs inside svchost.exe, so "permit 53 only from svchost"
  //     permits dozens of unrelated services and "deny 53 except svchost" is
  //     exactly the bypass an app with its own resolver uses. At the exempt
  //     weight, over Include mode's DNS holds (11b), which it outranks for the
  //     one path a held query may take.
  if (connected && cfg.tun_luid != 0) {
    for (const auto& server : cfg.tunnel_resolvers_v4) {
      IN_ADDR a{};
      if (::inet_pton(AF_INET, server.c_str(), &a) != 1) continue;
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      c.push_back(CondRemotePort(kPortDns));
      c.push_back(CondRemoteV4(::ntohl(a.S_un.S_addr), 32));
      c.push_back(CondLocalInterface(cfg.tun_luid));
      f.push_back(Spec("urnetwork-permit-dns-tunnel-resolver",
                       WfpLayer::ConnectV4, WfpSublayer::Dns, false,
                       kWeightExempt, std::move(c)));
      sharedDnsPath = true;
    }
  }
  // 10b. The tunnel's v6 resolvers, the same shape at the v6 connect layer.
  //      Only with a dual-stack tun: a v6 resolver on a v4-only tun has no
  //      route to be reached over, and NetworkConfig refuses that configuration
  //      before it gets here.
  if (tunnelV6) {
    for (const auto& server : cfg.tunnel_resolvers_v6) {
      IN6_ADDR a{};
      if (::inet_pton(AF_INET6, server.c_str(), &a) != 1) continue;
      uint8_t bytes[16];
      std::memcpy(bytes, &a, 16);
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      c.push_back(CondRemotePort(kPortDns));
      c.push_back(CondV6(WfpField::RemoteAddrV6, bytes, 128));
      c.push_back(CondLocalInterface(cfg.tun_luid));
      f.push_back(Spec("urnetwork-permit-dns-tunnel-resolver-v6",
                       WfpLayer::ConnectV6, WfpSublayer::Dns, false,
                       kWeightExempt, std::move(c)));
      sharedDnsPath = true;
    }
  }

  // 11. Local stub resolvers: dnscrypt-proxy, Docker's embedded DNS, WSL.
  //
  //     Does NOT count as a service DNS path. It permits the query to reach the
  //     stub; the stub's own upstream is a separate socket to a real resolver on
  //     port 53, which filter 12 still blocks. Treating this as a path would
  //     install the hard block on the strength of a hop that dead-ends. At the
  //     exempt weight, like filter 10, so a held query (11b) still reaches it.
  {
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    c.push_back(CondLoopback());
    f.push_back(Spec("urnetwork-permit-dns-loopback-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightExempt, c));
    f.push_back(Spec("urnetwork-permit-dns-loopback-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightExempt, c));
  }

  // 11b. THE SPLIT RULES' DNS (owner decisions, 2026-12-21: a bypassed app
  //      resolves natively, a tunneled one through the VPN). Only an app's
  //      OWN queries can be told apart here; the lookups Windows' shared DNS
  //      Client makes for every program leave svchost.exe and are decided as
  //      the machine's default below. Filters 10, 10b and 11 sit at the
  //      exempt weight, over Include mode's hold, so an included app and the
  //      shared DNS Client still reach the tunnel's resolver over the tun and
  //      a local stub; filter 9b stays under it, so an included app's own
  //      query is not let out to the host's resolver while an attempt runs.
  //
  //      Exclude mode: each excluded app's own port-53 queries go directly to
  //      any resolver. Never the shared DNS Client's image: it resolves for
  //      every program, so permitting it would send the tunneled apps' lookups
  //      around the tunnel.
  //
  //      Include mode: each included app's own queries are held to the tunnel
  //      (and a local stub), every other program's go directly, and the
  //      shared DNS Client is held to the tunnel's resolver while a tunnel is
  //      up, which keeps the included apps' lookups private. With no tunnel
  //      the machine's default is direct, so the shared DNS Client resolves
  //      natively too and the programs that go out directly can find their
  //      hosts; an included app's connection stays held by 4d. Its failure to
  //      resolve while connected would leak, so that hold is not optional.
  if (includeMode) {
    for (const auto& path : cfg.app_split_paths) {
      if (path.empty()) continue;
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      c.push_back(CondRemotePort(kPortDns));
      c.push_back(CondAppId(path));
      f.push_back(AppSpec("urnetwork-hold-included-app-dns-v4", WfpLayer::ConnectV4,
                          WfpSublayer::Dns, true, kWeightSplitHold, c));
      f.push_back(AppSpec("urnetwork-hold-included-app-dns-v6", WfpLayer::ConnectV6,
                          WfpSublayer::Dns, true, kWeightSplitHold, std::move(c)));
    }
    if (connected && !cfg.dns_client_image_path.empty()) {
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      c.push_back(CondRemotePort(kPortDns));
      c.push_back(CondAppId(cfg.dns_client_image_path));
      f.push_back(Spec("urnetwork-hold-dns-client-v4", WfpLayer::ConnectV4,
                       WfpSublayer::Dns, true, kWeightSplitHold, c));
      f.push_back(Spec("urnetwork-hold-dns-client-v6", WfpLayer::ConnectV6,
                       WfpSublayer::Dns, true, kWeightSplitHold, std::move(c)));
    }
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    f.push_back(Spec("urnetwork-permit-not-included-dns-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightSplitDirect, c));
    f.push_back(Spec("urnetwork-permit-not-included-dns-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightSplitDirect, std::move(c)));
  } else {
    for (const auto& path : cfg.app_split_paths) {
      if (path.empty() || SameImagePath(path, cfg.dns_client_image_path)) continue;
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      c.push_back(CondRemotePort(kPortDns));
      c.push_back(CondAppId(path));
      f.push_back(AppSpec("urnetwork-permit-excluded-app-dns-v4", WfpLayer::ConnectV4,
                          WfpSublayer::Dns, false, kWeightSplitDirect, c));
      f.push_back(AppSpec("urnetwork-permit-excluded-app-dns-v6", WfpLayer::ConnectV6,
                          WfpSublayer::Dns, false, kWeightSplitDirect, std::move(c)));
    }
  }

  // 12. THE R6 FIX. Deny broadly with no interface condition — deliberately NOT
  //     "local interface != tun", which needs negation/enumeration and
  //     reintroduces the adapter-arrival race the whole approach exists to
  //     avoid. A dock, a phone hotspot or a Hyper-V vSwitch appearing
  //     mid-session is covered the instant it appears, because we match on the
  //     remote port and not on a list of interfaces we have to keep current.
  //
  //     ALWAYS INSTALLED IN Armed. INSTALLED IN Connecting/Connected ONLY WHEN
  //     THE SERVICE HAS A DNS PATH. That asymmetry IS the restated invariant
  //     (AttemptsConnection, WfpPolicy.h), expressed as a dependency rather than
  //     as a comment.
  //
  //     Armed first, because it is the half that changed. Armed is idle: nothing
  //     is trying to resolve, so there is nothing to strand and no reconnect to
  //     break. Blocking port 53 with no permit lifted through it is what "the
  //     kill switch is on and nothing leaves" MEANS, and standing the block down
  //     there — which the old, path-shaped invariant would have done on a host
  //     with no resolver — would reopen plaintext DNS machine-wide on exactly
  //     the machine that has no way to use it.
  //
  //     Connecting and Connected keep the fail-safe, because they are the states
  //     that must be able to resolve: without a permit the OS resolver's query
  //     can actually match, this block makes an ATTEMPT unable to resolve, so
  //     the tunnel never returns, so the policy never widens. That state has no
  //     way out from inside the product — only `sc stop urnetworkd` or an
  //     elevated revert — so it must not be reachable.
  //
  //     What is open when it stands down, named exactly: filter 7 lifts port 53
  //     to a weight-7 permit in the BASELINE sublayer, so with no block here
  //     plaintext DNS to ANY server is permitted, from any process, for as long
  //     as that state lasts. Everything that is not port 53 stays blocked by the
  //     floor, and LLMNR/mDNS/NetBIOS stay hard-blocked below, but for local
  //     discovery to its two groups (13a). That is a
  //     deliberately narrower failure than an attempt that can never succeed. It
  //     is only reachable when the host has no usable IPv4 resolver at all — no
  //     adapter DNS, or loopback-only — and the log line in Apply() names it so
  //     it is never silent. It now also ends with the attempt: the next return to
  //     Armed reinstates the block unconditionally.
  if (!AttemptsConnection(state) || sharedDnsPath) {
    std::vector<WfpCondition> c;
    PushUdpTcp(c);
    c.push_back(CondRemotePort(kPortDns));
    f.push_back(Spec("urnetwork-block-dns-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, true, kWeightMin, c));
    f.push_back(Spec("urnetwork-block-dns-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, true, kWeightMin, c));
  }

  // 13. The other name-resolution channels. Port 53 is not the only way a name
  //     becomes an address. NetBIOS name service is blocked outright, and every
  //     use of the mDNS and LLMNR ports but local discovery (13a): a unicast
  //     query to some host's 5353 or 5355 is a name lookup around the tunnel
  //     resolver. Mullvad's published design does not cover these; that is a
  //     gap, not a precedent.
  //
  //     NetBIOS is one filter over three ports rather than three: the OR groups
  //     are per-field, so (UDP|TCP) x (137|138|139) also covers TCP/137 and
  //     UDP/139, which are not real services. Blocking strictly more here is
  //     free.
  //
  // 13a. LOCAL DISCOVERY, lifted out of those blocks: mDNS to 224.0.0.251 and
  //     ff02::fb, LLMNR to 224.0.0.252 and ff02::1:3, UDP, in every state, the
  //     kill switch included, as iOS, macOS and Android allow it (owner
  //     decision, 2026-12-05: allow local discovery). LLMNR can carry a
  //     single-label name, or one the tunnel resolver did not answer, to the
  //     LAN: link scope only, never past the router. A permit that outweighs
  //     the blocks inside this sublayer is how the groups are carved out, the
  //     way filter 10 is carved out of filter 12. Only the link-scope groups
  //     match: the routes leave 224.0.0.0/4 and ff00::/8 to the physical NIC
  //     (NetPolicy.h), the baseline permits them (filters 4 and 6b), and
  //     multicast to them never leaves the link. Ordinary DNS is untouched:
  //     port 53 is filters 9-12.
  if (cfg.block_local_name_resolution) {
    f.push_back(Spec("urnetwork-permit-mdns-group-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightMedium,
                     {CondProtocol(kProtoUdp), CondRemotePort(kPortMdns),
                      CondRemoteV4(kV4MdnsGroup, 32)}));
    f.push_back(Spec("urnetwork-permit-mdns-group-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightMedium,
                     {CondProtocol(kProtoUdp), CondRemotePort(kPortMdns),
                      CondV6(WfpField::RemoteAddrV6, kV6MdnsGroup, 128)}));
    f.push_back(Spec("urnetwork-permit-llmnr-group-v4", WfpLayer::ConnectV4,
                     WfpSublayer::Dns, false, kWeightMedium,
                     {CondProtocol(kProtoUdp), CondRemotePort(kPortLlmnr),
                      CondRemoteV4(kV4LlmnrGroup, 32)}));
    f.push_back(Spec("urnetwork-permit-llmnr-group-v6", WfpLayer::ConnectV6,
                     WfpSublayer::Dns, false, kWeightMedium,
                     {CondProtocol(kProtoUdp), CondRemotePort(kPortLlmnr),
                      CondV6(WfpField::RemoteAddrV6, kV6LlmnrGroup, 128)}));
    struct { const char* name; uint16_t ports[3]; int count; } sets[] = {
        {"urnetwork-block-llmnr", {kPortLlmnr}, 1},
        {"urnetwork-block-mdns", {kPortMdns}, 1},
        {"urnetwork-block-netbios",
         {kPortNetbiosNs, kPortNetbiosDgm, kPortNetbiosSsn}, 3},
    };
    for (const auto& s : sets) {
      std::vector<WfpCondition> c;
      PushUdpTcp(c);
      for (int i = 0; i < s.count; ++i) c.push_back(CondRemotePort(s.ports[i]));
      f.push_back(Spec(std::string(s.name) + "-v4", WfpLayer::ConnectV4,
                       WfpSublayer::Dns, true, kWeightMin, c));
      f.push_back(Spec(std::string(s.name) + "-v6", WfpLayer::ConnectV6,
                       WfpSublayer::Dns, true, kWeightMin, c));
    }
  }

  return f;
}

// ---------------------------------------------------------------------------
// The two structural questions Apply() asks about a spec. See WfpPolicy.h for
// why they are structural and not name comparisons.
// ---------------------------------------------------------------------------

bool IsMachineWideDnsPermit(const WfpFilterSpec& f) {
  if (f.block || f.sublayer != WfpSublayer::Dns) return false;
  bool port53 = false;
  bool byAddress = false;
  for (const auto& c : f.conditions) {
    switch (c.field) {
      case WfpField::RemotePort:
        if (c.number == kPortDns) port53 = true;
        break;
      case WfpField::RemoteAddrV4:
      case WfpField::RemoteAddrV6:
        byAddress = true;
        break;
      // Each of these NARROWS the permit to something smaller than "every
      // process on this machine", so any one of them disqualifies it:
      //   AppId          — scoped to one executable (filter 9)
      //   Flags          — the loopback flag, i.e. a local stub (filter 11)
      //   LocalInterface — pinned to the tun (filter 10)
      case WfpField::AppId:
      case WfpField::Flags:
      case WfpField::LocalInterface:
        return false;
      default:
        break;
    }
  }
  return port53 && byAddress;
}

bool IsDnsPort53Block(const WfpFilterSpec& f) {
  if (!f.block || f.sublayer != WfpSublayer::Dns) return false;
  for (const auto& c : f.conditions) {
    if (c.field == WfpField::RemotePort && c.number == kPortDns) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
std::vector<WfpFilterSpec> BuildPersistentFilterSet(WfpState state, const WfpConfig& cfg) {
  if (state == WfpState::Off) return {};
  // Connected's shape only while connected; Armed's otherwise. Connecting is
  // Armed plus filter 9b, the machine-wide host-DNS permit, and a floor that
  // outlives the process must never carry that: nothing would close it.
  const WfpState shape = state == WfpState::Connected ? WfpState::Connected : WfpState::Armed;
  std::vector<WfpFilterSpec> f = BuildFilterSet(shape, cfg);
  bool v6FloorOut = false;
  bool v6FloorIn = false;
  for (auto& spec : f) {
    if (spec.block && spec.conditions.empty() && spec.layer == WfpLayer::ConnectV6)
      v6FloorOut = true;
    if (spec.block && spec.conditions.empty() && spec.layer == WfpLayer::RecvAcceptV6)
      v6FloorIn = true;
    constexpr std::string_view kPrefix = "urnetwork-";
    if (spec.name.starts_with(kPrefix))
      spec.name = "urnetwork-persistent-" + spec.name.substr(kPrefix.size());
    spec.sublayer = spec.sublayer == WfpSublayer::Dns ? WfpSublayer::PersistentDns
                                                       : WfpSublayer::Persistent;
  }
  // The IPv6 floor always. A connected v4-only tunnel leaves host IPv6 on the
  // physical network in the live policy; once the process is gone there is no
  // tunnel for that to describe, and the floor's job is to block.
  if (!v6FloorOut)
    f.push_back(Spec("urnetwork-persistent-block-all-v6-out", WfpLayer::ConnectV6,
                     WfpSublayer::Persistent, true, kWeightMin));
  if (!v6FloorIn)
    f.push_back(Spec("urnetwork-persistent-block-all-v6-in", WfpLayer::RecvAcceptV6,
                     WfpSublayer::Persistent, true, kWeightMin));
  return f;
}

// ---------------------------------------------------------------------------
// Turning specs into filters. Everything below here talks to BFE.
// ---------------------------------------------------------------------------
namespace {

const GUID& LayerGuid(WfpLayer l) {
  switch (l) {
    case WfpLayer::ConnectV4: return FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    case WfpLayer::ConnectV6: return FWPM_LAYER_ALE_AUTH_CONNECT_V6;
    case WfpLayer::RecvAcceptV4: return FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4;
    case WfpLayer::RecvAcceptV6: return FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6;
  }
  return FWPM_LAYER_ALE_AUTH_CONNECT_V4;
}

const GUID& SublayerGuid(WfpSublayer s) {
  switch (s) {
    case WfpSublayer::Baseline: return kSublayerBaselineGuid;
    case WfpSublayer::Dns: return kSublayerDnsGuid;
    case WfpSublayer::Persistent: return kSublayerPersistentGuid;
    case WfpSublayer::PersistentDns: return kSublayerPersistentDnsGuid;
  }
  return kSublayerBaselineGuid;
}

const GUID& FieldGuid(WfpField f) {
  switch (f) {
    case WfpField::AppId: return FWPM_CONDITION_ALE_APP_ID;
    case WfpField::Flags: return FWPM_CONDITION_FLAGS;
    case WfpField::LocalInterface: return FWPM_CONDITION_IP_LOCAL_INTERFACE;
    case WfpField::Protocol: return FWPM_CONDITION_IP_PROTOCOL;
    // NOTE: FWPM_CONDITION_ICMP_TYPE *is* FWPM_CONDITION_IP_LOCAL_PORT and
    // FWPM_CONDITION_ICMP_CODE *is* FWPM_CONDITION_IP_REMOTE_PORT. That is not
    // a shortcut here — fwpmu.h defines them as the same GUID.
    case WfpField::LocalPort: return FWPM_CONDITION_IP_LOCAL_PORT;
    case WfpField::RemotePort: return FWPM_CONDITION_IP_REMOTE_PORT;
    case WfpField::LocalAddrV4:
    case WfpField::LocalAddrV6: return FWPM_CONDITION_IP_LOCAL_ADDRESS;
    case WfpField::RemoteAddrV4:
    case WfpField::RemoteAddrV6: return FWPM_CONDITION_IP_REMOTE_ADDRESS;
  }
  return FWPM_CONDITION_FLAGS;
}

// Per-filter backing store for the values FWP_CONDITION_VALUE0 holds BY
// POINTER. These must outlive FwpmFilterAdd0, and the vectors are reserved up
// front so a push_back can never reallocate under a pointer we already handed
// to WFP.
struct CondStore {
  std::vector<UINT64> u64;
  std::vector<FWP_V4_ADDR_AND_MASK> v4;
  std::vector<FWP_V6_ADDR_AND_MASK> v6;
  std::vector<FWP_BYTE_BLOB*> blobs;

  void Reserve(size_t n) {
    u64.reserve(n);
    v4.reserve(n);
    v6.reserve(n);
    blobs.reserve(n);
  }
  ~CondStore() {
    for (auto* b : blobs) {
      if (b) ::FwpmFreeMemory0(reinterpret_cast<void**>(&b));
    }
  }
};

uint32_t V4Mask(uint8_t prefix) {
  return prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - prefix));
}

bool BuildConditions(const WfpFilterSpec& spec, CondStore& store,
                     std::vector<FWPM_FILTER_CONDITION0>& out,
                     std::string& error) {
  store.Reserve(spec.conditions.size());
  out.reserve(spec.conditions.size());
  for (const auto& c : spec.conditions) {
    FWPM_FILTER_CONDITION0 fc{};
    fc.fieldKey = FieldGuid(c.field);
    fc.matchType = c.match == WfpMatch::FlagsAllSet ? FWP_MATCH_FLAGS_ALL_SET
                                                    : FWP_MATCH_EQUAL;
    switch (c.field) {
      case WfpField::AppId: {
        FWP_BYTE_BLOB* blob = nullptr;
        DWORD err = ::FwpmGetAppIdFromFileName0(c.app_path.c_str(), &blob);
        if (err != ERROR_SUCCESS || !blob) {
          error = std::format("FwpmGetAppIdFromFileName0({}) failed: {:#x}",
                              Narrow(c.app_path), err);
          return false;
        }
        store.blobs.push_back(blob);
        fc.conditionValue.type = FWP_BYTE_BLOB_TYPE;
        fc.conditionValue.byteBlob = blob;
        break;
      }
      case WfpField::Flags:
        fc.conditionValue.type = FWP_UINT32;
        fc.conditionValue.uint32 = static_cast<UINT32>(c.number);
        break;
      case WfpField::LocalInterface:
        store.u64.push_back(static_cast<UINT64>(c.number));
        fc.conditionValue.type = FWP_UINT64;
        fc.conditionValue.uint64 = &store.u64.back();
        break;
      case WfpField::Protocol:
        fc.conditionValue.type = FWP_UINT8;
        fc.conditionValue.uint8 = static_cast<UINT8>(c.number);
        break;
      case WfpField::LocalPort:
      case WfpField::RemotePort:
        // HOST byte order. htons() here yields a filter on the wrong port and a
        // leak that reads clean.
        fc.conditionValue.type = FWP_UINT16;
        fc.conditionValue.uint16 = static_cast<UINT16>(c.number);
        break;
      case WfpField::LocalAddrV4:
      case WfpField::RemoteAddrV4: {
        FWP_V4_ADDR_AND_MASK m{};
        m.addr = c.v4_addr;  // host order, as WFP expects
        m.mask = V4Mask(c.v4_prefix);
        store.v4.push_back(m);
        fc.conditionValue.type = FWP_V4_ADDR_MASK;
        fc.conditionValue.v4AddrMask = &store.v4.back();
        break;
      }
      case WfpField::LocalAddrV6:
      case WfpField::RemoteAddrV6: {
        FWP_V6_ADDR_AND_MASK m{};
        std::memcpy(m.addr, c.v6_addr, 16);
        m.prefixLength = c.v6_prefix;
        store.v6.push_back(m);
        fc.conditionValue.type = FWP_V6_ADDR_MASK;
        fc.conditionValue.v6AddrMask = &store.v6.back();
        break;
      }
    }
    out.push_back(fc);
  }
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------

std::vector<std::string> WfpPolicy::ObjectGuidsText() {
  return {"provider " + GuidText(kProviderGuid),
          "provider(persistent floor, kill switch on) " + GuidText(kPersistentProviderGuid),
          "sublayer(baseline) " + GuidText(kSublayerBaselineGuid),
          "sublayer(dns) " + GuidText(kSublayerDnsGuid),
          "sublayer(persistent floor) " + GuidText(kSublayerPersistentGuid),
          "sublayer(persistent floor dns) " + GuidText(kSublayerPersistentDnsGuid)};
}

WfpPolicy::~WfpPolicy() {
  std::scoped_lock lock(mutex_);
  CloseEngine();
}

bool WfpPolicy::OpenEngine() {
  if (engine_) return true;

  // THE DYNAMIC SESSION. This one flag is the entire crash-safety story: BFE
  // destroys the provider, both sublayers and every filter when this process
  // dies, however it dies. Nothing else in this file has to be crash-safe.
  FWPM_SESSION0 session{};
  session.flags = FWPM_SESSION_FLAG_DYNAMIC;
  std::wstring sessionName = L"URnetwork tunnel policy";
  session.displayData.name = sessionName.data();

  HANDLE engine = nullptr;
  DWORD err = ::FwpmEngineOpen0(nullptr, RPC_C_AUTHN_DEFAULT, nullptr, &session,
                                &engine);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmEngineOpen0 failed: {:#x}", err);
    LogError("wfp: {} — the leak-prevention layer is NOT in force. This needs "
             "LocalSystem or an elevated administrator; unelevated it cannot "
             "run, exactly like step 1/8's wintun adapter.",
             lastError_);
    return false;
  }

  err = ::FwpmTransactionBegin0(engine, 0);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionBegin0 failed: {:#x}", err);
    ::FwpmEngineClose0(engine);
    return false;
  }

  // The provider carries NO serviceName. It is tempting to set
  // FWPM_PROVIDER0.serviceName = L"urnetworkd" — the research argues for it,
  // and it is genuinely the right field for the PERSISTENT provider, where BFE
  // refuses to enable objects at boot whose named service is absent or not
  // auto-start. But that gate is documented for objects BFE adds at boot, and
  // what it does to a DYNAMIC provider added by a running process — especially
  // by `urnetworkd console`, where no such service is installed at all — is not
  // documented. If BFE were to mark the provider FWPM_PROVIDER_FLAG_DISABLED,
  // every filter under it would be disabled and we would believe we were
  // protected while leaking. That failure is silent, so it is not a risk to
  // take on an unverified reading. The field belongs on the persistent
  // provider, and the persistent path is gated off (see the header).
  FWPM_PROVIDER0 provider{};
  provider.providerKey = kProviderGuid;
  std::wstring providerName = L"URnetwork";
  std::wstring providerDesc = L"URnetwork VPN leak prevention";
  provider.displayData.name = providerName.data();
  provider.displayData.description = providerDesc.data();
  err = ::FwpmProviderAdd0(engine, &provider, nullptr);
  if (err != ERROR_SUCCESS && err != FWP_E_ALREADY_EXISTS) {
    lastError_ = std::format("FwpmProviderAdd0 failed: {:#x}", err);
    ::FwpmTransactionAbort0(engine);
    ::FwpmEngineClose0(engine);
    return false;
  }

  struct { const GUID* key; const wchar_t* name; UINT16 weight; } subs[] = {
      {&kSublayerBaselineGuid, L"URnetwork baseline", 0xFFFF},
      {&kSublayerDnsGuid, L"URnetwork DNS", 0xFFFE},
  };
  for (const auto& s : subs) {
    FWPM_SUBLAYER0 sub{};
    sub.subLayerKey = *s.key;
    std::wstring n = s.name;
    sub.displayData.name = n.data();
    sub.providerKey = const_cast<GUID*>(&kProviderGuid);
    sub.weight = s.weight;
    err = ::FwpmSubLayerAdd0(engine, &sub, nullptr);
    if (err != ERROR_SUCCESS && err != FWP_E_ALREADY_EXISTS) {
      lastError_ = std::format("FwpmSubLayerAdd0({}) failed: {:#x}",
                               Narrow(s.name), err);
      ::FwpmTransactionAbort0(engine);
      ::FwpmEngineClose0(engine);
      return false;
    }
  }

  err = ::FwpmTransactionCommit0(engine);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionCommit0(objects) failed: {:#x}", err);
    ::FwpmEngineClose0(engine);
    return false;
  }

  // Turn the unverified assumption above into a runtime check rather than a
  // belief. If BFE ever DOES disable our provider, every filter beneath it is
  // inert and we would otherwise report success while protecting nothing.
  FWPM_PROVIDER0* readback = nullptr;
  if (::FwpmProviderGetByKey0(engine, &kProviderGuid, &readback) ==
          ERROR_SUCCESS && readback) {
    if (readback->flags & FWPM_PROVIDER_FLAG_DISABLED) {
      LogError("wfp: BFE marked our provider DISABLED (flags {:#x}). Every "
               "filter under it is inert — the leak-prevention layer is NOT in "
               "force despite being installed. Refusing to report success.",
               readback->flags);
      ::FwpmFreeMemory0(reinterpret_cast<void**>(&readback));
      lastError_ = "provider disabled by BFE";
      ::FwpmEngineClose0(engine);
      return false;
    }
    ::FwpmFreeMemory0(reinterpret_cast<void**>(&readback));
  }

  engine_ = engine;
  LogInfo("wfp: dynamic session open (provider {}); BFE removes everything "
          "below it when this process dies",
          GuidText(kProviderGuid));
  return true;
}

void WfpPolicy::CloseEngine() {
  if (!engine_) return;
  // Closing a DYNAMIC session is the teardown: BFE deletes the provider, both
  // sublayers and every filter. This is why WireGuard's DisableFirewall() is
  // literally just an engine close.
  ::FwpmEngineClose0(engine_);
  engine_ = nullptr;
  filterIds_.clear();
  state_ = WfpState::Off;
}

WfpState WfpPolicy::State() const {
  std::scoped_lock lock(mutex_);
  return state_;
}

std::string WfpPolicy::LastError() const {
  std::scoped_lock lock(mutex_);
  return lastError_;
}

size_t WfpPolicy::FilterCount() const {
  std::scoped_lock lock(mutex_);
  return filterIds_.size();
}

bool WfpPolicy::Apply(WfpState state, const WfpConfig& cfg) {
  std::scoped_lock lock(mutex_);
  return ApplyLocked(state, cfg);
}

bool WfpPolicy::ApplyLocked(WfpState state, const WfpConfig& cfg) {
  lastError_.clear();
  if (state == WfpState::Off) {
    RevertLocked();
    return true;
  }
  if (!OpenEngine()) return false;

  const std::vector<WfpFilterSpec> specs = BuildFilterSet(state, cfg);
  HANDLE engine = engine_;

  DWORD err = ::FwpmTransactionBegin0(engine, 0);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionBegin0 failed: {:#x}", err);
    LogError("wfp: {}", lastError_);
    return false;
  }

  // ONE transaction for the whole swap. Adding a permit and a deny
  // non-atomically means a window in which either everything is blocked or
  // everything leaks.
  //
  // AND THE DELETES ARE CHECKED. Ignoring the return here was silent in the
  // worst possible direction: a filter that failed to delete stays installed
  // alongside the new set for the rest of the session, and BLOCK BEATS PERMIT
  // ACROSS SUBLAYERS — so a leftover block from a narrower policy quietly
  // overrules the wider one we just committed (the tun permit stops working, or
  // the port-53 permit does), while a leftover permit from a wider policy is a
  // leak the new policy believes it closed. Neither shows up anywhere: the
  // filter count reported to the log and to the selftest is `ids`, which does
  // not know about the orphan.
  //
  // FWP_E_FILTER_NOT_FOUND is the one benign outcome — the filter is already
  // gone, which is the state the delete was asking for — so it is tolerated.
  // Anything else aborts, which leaves the PREVIOUS state in force. That is the
  // contract this method already documents, and it is the fail-safe direction:
  // one coherent policy that is out of date beats two policies at once.
  for (uint64_t id : filterIds_) {
    DWORD del = ::FwpmFilterDeleteById0(engine, id);
    if (del != ERROR_SUCCESS && del != FWP_E_FILTER_NOT_FOUND) {
      lastError_ = std::format(
          "FwpmFilterDeleteById0({}) failed: {:#x} — the previous filter set "
          "cannot be removed, so installing the new one would leave BOTH in "
          "force",
          id, del);
      LogError("wfp: {}. Aborting the swap; the {} policy stays in force.",
               lastError_, ToString(state_));
      ::FwpmTransactionAbort0(engine);
      return false;
    }
  }

  std::vector<uint64_t> ids;
  ids.reserve(specs.size());
  for (const auto& spec : specs) {
    CondStore store;
    std::vector<FWPM_FILTER_CONDITION0> conds;
    if (!BuildConditions(spec, store, conds, lastError_)) {
      if (spec.optional) {
        // One program the split rules name, whose path no longer resolves:
        // its filter is left out whole and the rest of the policy installs.
        LogWarn("wfp: leaving out '{}': {}", spec.name, lastError_);
        lastError_.clear();
        continue;
      }
      LogError("wfp: building '{}': {}", spec.name, lastError_);
      ::FwpmTransactionAbort0(engine);
      return false;
    }

    std::wstring name = Widen(spec.name);
    FWPM_FILTER0 filter{};
    filter.displayData.name = name.data();
    filter.layerKey = LayerGuid(spec.layer);
    filter.subLayerKey = SublayerGuid(spec.sublayer);
    filter.providerKey = const_cast<GUID*>(&kProviderGuid);
    filter.weight.type = FWP_UINT8;
    filter.weight.uint8 = spec.weight;
    filter.action.type = spec.block ? FWP_ACTION_BLOCK : FWP_ACTION_PERMIT;
    filter.numFilterConditions = static_cast<UINT32>(conds.size());
    filter.filterCondition = conds.empty() ? nullptr : conds.data();

    UINT64 id = 0;
    err = ::FwpmFilterAdd0(engine, &filter, nullptr, &id);
    if (err != ERROR_SUCCESS) {
      lastError_ = std::format("FwpmFilterAdd0('{}') failed: {:#x}", spec.name, err);
      LogError("wfp: {}", lastError_);
      ::FwpmTransactionAbort0(engine);
      return false;
    }
    ids.push_back(id);
  }

  err = ::FwpmTransactionCommit0(engine);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionCommit0 failed: {:#x}", err);
    LogError("wfp: {} — nothing was changed", lastError_);
    return false;
  }

  filterIds_ = std::move(ids);
  const WfpState prior = state_;
  state_ = state;
  LogInfo("wfp: policy {} -> {} ({} filters; tun_luid={:#x} tunnel_resolvers={} "
          "host_resolvers={} ipv6_floor={} lan={} split_apps={} ({}) bypass_routes={})",
          ToString(prior), ToString(state), filterIds_.size(), cfg.tun_luid,
          cfg.tunnel_resolvers_v4.size(), cfg.host_resolvers_v4.size(),
          cfg.block_ipv6_off_tunnel ? "yes" : "no",
          cfg.allow_lan ? "permitted" : "blocked", cfg.app_split_paths.size(),
          cfg.app_split_include_mode ? "include" : "exclude", cfg.bypass_routes.size());

  // THE DNS HOLE, AT BOTH EDGES. The owner has to be able to read off the log
  // when machine-wide plaintext DNS was open and when it closed again, because
  // that window is the entire cost of the Armed/Connecting split and it is
  // otherwise invisible from outside the filter engine.
  //
  // ASKED OF THE FILTERS' STRUCTURE, NOT OF THEIR NAMES. Both facts used to be
  // decided by comparing spec.name against a literal, which reports on the name
  // rather than on the policy: a rename silences the disclosure, and a new
  // filter of the same shape under a different name opens the window with the
  // log still saying it is closed. See IsMachineWideDnsPermit / IsDnsPort53Block
  // in WfpPolicy.h.
  bool hostResolverPermit = false;
  bool dnsBlocked = false;
  for (const auto& spec : specs) {
    if (IsMachineWideDnsPermit(spec)) hostResolverPermit = true;
    if (IsDnsPort53Block(spec)) dnsBlocked = true;
  }
  if (hostResolverPermit) {
    LogWarn("wfp: DNS WINDOW OPEN ({} -> {}). While a connection attempt is in "
            "flight the host's own resolvers [{}] are permitted on port 53 — and "
            "that permit is ADDRESS-scoped, so it is machine-wide: every process "
            "on this box can resolve in plaintext until the attempt ends. It "
            "closes on the next transition, and at the latest when the "
            "connecting watchdog fires.",
            ToString(prior), ToString(state), cfg.host_resolvers_v4.size());
  } else if (state == WfpState::Armed) {
    LogInfo("wfp: DNS WINDOW CLOSED ({} -> armed). No DNS permit is installed and "
            "the port-53 hard block is in force: nothing on this machine resolves "
            "in plaintext, including us. A connection attempt reopens it for the "
            "length of the attempt.",
            ToString(prior));
  }

  // The states where the port-53 hard block stands down. It is never silent:
  // this is a real, named leak, and the alternative it was chosen over is an
  // attempt that cannot resolve, so a machine that cannot connect and cannot be
  // recovered from inside the product.
  //
  // Armed is excluded BY THE INVARIANT, not by omission: armed-with-a-block-and-
  // no-path is the design, so warning there would cry leak about the one state
  // that has none.
  if (!dnsBlocked && AttemptsConnection(state)) {
    LogWarn("wfp: the port-53 hard block is NOT in force in state {} — this host "
            "has no usable IPv4 resolver for the service to reach ({} tunnel, {} "
            "host), and blocking DNS with no path back would leave the attempt "
            "unable to resolve and the machine unable to connect. PLAINTEXT DNS "
            "TO ANY SERVER IS PERMITTED while this holds; everything else is "
            "still blocked. It clears as soon as an adapter has a resolver, and "
            "at the latest on the return to armed.",
            ToString(state), cfg.tunnel_resolvers_v4.size(),
            cfg.host_resolvers_v4.size());
  }
  return true;
}

void WfpPolicy::Revert() {
  std::scoped_lock lock(mutex_);
  RevertLocked();
}

void WfpPolicy::RevertLocked() {
  if (!engine_) {
    state_ = WfpState::Off;
    return;
  }
  const size_t n = filterIds_.size();
  CloseEngine();
  LogInfo("wfp: policy off ({} filters removed with the session)", n);
}

// --- the persistent floor ----------------------------------------------------
namespace {

// A STANDARD session: persistent objects cannot be added from a dynamic one,
// and must not belong to one.
HANDLE OpenStandardEngine(std::string& error) {
  FWPM_SESSION0 session{};
  std::wstring name = L"URnetwork kill switch floor";
  session.displayData.name = name.data();
  HANDLE engine = nullptr;
  const DWORD err =
      ::FwpmEngineOpen0(nullptr, RPC_C_AUTHN_DEFAULT, nullptr, &session, &engine);
  if (err != ERROR_SUCCESS) {
    error = std::format("FwpmEngineOpen0(persistent floor) failed: {:#x}", err);
    return nullptr;
  }
  return engine;
}

// The persistent floor's filters in the engine now. Collected before any
// transaction that deletes them: an object cannot be deleted while the
// enumeration that produced it is open.
std::vector<UINT64> PersistentFilterIds(HANDLE engine) {
  std::vector<UINT64> ids;
  HANDLE en = nullptr;
  if (::FwpmFilterCreateEnumHandle0(engine, nullptr, &en) != ERROR_SUCCESS) return ids;
  for (;;) {
    FWPM_FILTER0** entries = nullptr;
    UINT32 count = 0;
    if (::FwpmFilterEnum0(engine, en, 256, &entries, &count) != ERROR_SUCCESS) break;
    if (count == 0) {
      if (entries) ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
      break;
    }
    for (UINT32 i = 0; i < count; ++i) {
      if (entries[i] && IsPersistentProvider(entries[i]->providerKey))
        ids.push_back(entries[i]->filterId);
    }
    ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
    if (count < 256) break;
  }
  ::FwpmFilterDestroyEnumHandle0(engine, en);
  return ids;
}

bool SublayerPresent(HANDLE engine, const GUID& key) {
  FWPM_SUBLAYER0* sub = nullptr;
  if (::FwpmSubLayerGetByKey0(engine, &key, &sub) != ERROR_SUCCESS || !sub) return false;
  ::FwpmFreeMemory0(reinterpret_cast<void**>(&sub));
  return true;
}

// The persistent provider's flags, or nullopt when it is not installed.
std::optional<UINT32> PersistentProviderFlags(HANDLE engine) {
  FWPM_PROVIDER0* provider = nullptr;
  if (::FwpmProviderGetByKey0(engine, &kPersistentProviderGuid, &provider) != ERROR_SUCCESS ||
      !provider)
    return std::nullopt;
  const UINT32 flags = provider->flags;
  ::FwpmFreeMemory0(reinterpret_cast<void**>(&provider));
  return flags;
}

// FloorProviderActionFor (WfpPolicy.h) reads the disabled bit without the
// Windows headers.
static_assert(kFloorProviderFlagDisabled == FWPM_PROVIDER_FLAG_DISABLED);

// Take every object of the persistent floor out of the engine: its filters in
// one transaction, then its sublayers and provider, each only if present, so
// a missing one cannot spoil the transaction. `removed` is how many filters
// went. False, with `error`, when any of it is left.
bool RemovePersistentObjects(HANDLE engine, std::string& error, size_t& removed) {
  const std::vector<UINT64> ids = PersistentFilterIds(engine);
  removed = 0;
  if (!ids.empty()) {
    if (::FwpmTransactionBegin0(engine, 0) != ERROR_SUCCESS) {
      error = "FwpmTransactionBegin0(remove persistent floor) failed";
      return false;
    }
    for (UINT64 id : ids) {
      const DWORD del = ::FwpmFilterDeleteById0(engine, id);
      if (del != ERROR_SUCCESS && del != FWP_E_FILTER_NOT_FOUND) {
        error = std::format("FwpmFilterDeleteById0({}) failed: {:#x}", id, del);
        ::FwpmTransactionAbort0(engine);
        return false;
      }
    }
    if (::FwpmTransactionCommit0(engine) != ERROR_SUCCESS) {
      error = "FwpmTransactionCommit0(remove persistent floor filters) failed";
      ::FwpmTransactionAbort0(engine);
      return false;
    }
    removed = ids.size();
  }
  if (::FwpmTransactionBegin0(engine, 0) != ERROR_SUCCESS) {
    error = "FwpmTransactionBegin0(remove persistent floor containers) failed";
    return false;
  }
  for (const GUID* key : {&kSublayerPersistentDnsGuid, &kSublayerPersistentGuid}) {
    if (SublayerPresent(engine, *key)) ::FwpmSubLayerDeleteByKey0(engine, key);
  }
  if (PersistentProviderFlags(engine)) ::FwpmProviderDeleteByKey0(engine, &kPersistentProviderGuid);
  if (::FwpmTransactionCommit0(engine) != ERROR_SUCCESS) {
    error = "FwpmTransactionCommit0(remove persistent floor containers) failed";
    return false;
  }
  return true;
}

}  // namespace

bool WfpPolicy::PersistentFloorInstalled() const {
  std::scoped_lock lock(mutex_);
  return persistentFloor_;
}

bool WfpPolicy::ApplyPersistentFloor(WfpState state, const WfpConfig& cfg) {
  std::scoped_lock lock(mutex_);
  lastError_.clear();
  const std::vector<WfpFilterSpec> specs = BuildPersistentFilterSet(state, cfg);
  if (specs.empty()) {
    lastError_ = "there is no persistent floor for the off state";
    return false;
  }
  // Never a floor that would block our own service: a machine blocked with no
  // way for urnetworkd to reach the platform is the stuck state this exists
  // never to produce.
  if (cfg.service_image_path.empty()) {
    lastError_ = "no service image path: refusing a persistent floor that would block urnetworkd";
    LogError("wfp: {}", lastError_);
    return false;
  }
  HANDLE engine = OpenStandardEngine(lastError_);
  if (!engine) {
    LogError("wfp: {} — no persistent floor: the kill switch holds only while "
             "urnetworkd runs",
             lastError_);
    return false;
  }
  // A PROVIDER BFE DISABLED AT BOOT IS REGISTERED AGAIN. BFE disabled it because
  // urnetworkd was not auto-start when BFE started (the last way back, which
  // that boot took: it came up open), and it stays disabled, its filters in the
  // engine blocking nothing, until it is registered again
  // (FloorProviderActionFor). urnetworkd is running now with the kill switch on,
  // so the floor is meant to hold if it dies: take the old one out and add it
  // again below. The live policy holds the machine meanwhile — this is called
  // only with the kill switch on and a live policy in force
  // (TunnelController::SyncPersistentFloorLocked).
  const std::optional<UINT32> before = PersistentProviderFlags(engine);
  const bool reregister = FloorProviderActionFor(before) == FloorProviderAction::Reregister;
  if (reregister) {
    LogWarn("wfp: the kill switch's persistent floor is installed but BFE disabled it "
            "at boot (provider flags {:#x}): urnetworkd was not an auto-start service "
            "then. Registering it again, so it holds if urnetworkd dies",
            before.value_or(0));
    size_t removed = 0;
    if (!RemovePersistentObjects(engine, lastError_, removed)) {
      LogError("wfp: persistent floor: could not remove the disabled floor to register "
               "it again ({}); it stays as it was, holding nothing if urnetworkd dies. "
               "The live policy holds while urnetworkd runs.",
               lastError_);
      ::FwpmEngineClose0(engine);
      return false;
    }
    // What is left of this process's record until the add below commits: none.
    persistentFloor_ = false;
  }
  const std::vector<UINT64> previous = PersistentFilterIds(engine);
  // After a re-registration took the disabled floor out, a failure below leaves
  // none, and the disabled one held nothing.
  const char* const leftAfterFailure =
      reregister ? "there is no persistent floor now (the disabled one held nothing)"
                 : "the previous floor stays as it was";
  const auto fail = [&](std::string why) {
    lastError_ = std::move(why);
    LogError("wfp: persistent floor: {} — {}", lastError_, leftAfterFailure);
    ::FwpmTransactionAbort0(engine);
    ::FwpmEngineClose0(engine);
    return false;
  };
  DWORD err = ::FwpmTransactionBegin0(engine, 0);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionBegin0(persistent floor) failed: {:#x}", err);
    LogError("wfp: {} — {}", lastError_, leftAfterFailure);
    ::FwpmEngineClose0(engine);
    return false;
  }

  // THE SERVICE NAME IS THE LAST WAY BACK. BFE enables a persistent provider's
  // objects at boot only when the service it names exists and starts
  // automatically, so a machine whose urnetworkd was deleted without the purge
  // gets its network back at the next reboot. (The live policy's provider
  // names no service, for the reason given in OpenEngine.)
  FWPM_PROVIDER0 provider{};
  provider.providerKey = kPersistentProviderGuid;
  std::wstring providerName = L"URnetwork kill switch";
  std::wstring providerDesc =
      L"URnetwork kill switch floor: blocks traffic while urnetworkd is not running";
  std::wstring serviceName = ids::kServiceName;
  provider.displayData.name = providerName.data();
  provider.displayData.description = providerDesc.data();
  provider.flags = FWPM_PROVIDER_FLAG_PERSISTENT;
  provider.serviceName = serviceName.data();
  err = ::FwpmProviderAdd0(engine, &provider, nullptr);
  if (err != ERROR_SUCCESS && err != FWP_E_ALREADY_EXISTS)
    return fail(std::format("FwpmProviderAdd0(persistent) failed: {:#x}", err));

  struct { const GUID* key; const wchar_t* name; UINT16 weight; } subs[] = {
      {&kSublayerPersistentGuid, L"URnetwork kill switch floor", 0xFFFD},
      {&kSublayerPersistentDnsGuid, L"URnetwork kill switch floor DNS", 0xFFFC},
  };
  for (const auto& sl : subs) {
    FWPM_SUBLAYER0 sub{};
    sub.subLayerKey = *sl.key;
    std::wstring n = sl.name;
    sub.displayData.name = n.data();
    sub.providerKey = const_cast<GUID*>(&kPersistentProviderGuid);
    sub.flags = FWPM_SUBLAYER_FLAG_PERSISTENT;
    sub.weight = sl.weight;
    err = ::FwpmSubLayerAdd0(engine, &sub, nullptr);
    if (err != ERROR_SUCCESS && err != FWP_E_ALREADY_EXISTS)
      return fail(std::format("FwpmSubLayerAdd0({}) failed: {:#x}", Narrow(sl.name), err));
  }

  // The swap is one transaction, as the live policy's is: no instant with two
  // floors or none.
  for (UINT64 id : previous) {
    const DWORD del = ::FwpmFilterDeleteById0(engine, id);
    if (del != ERROR_SUCCESS && del != FWP_E_FILTER_NOT_FOUND)
      return fail(std::format("FwpmFilterDeleteById0({}) failed: {:#x}", id, del));
  }
  for (const auto& spec : specs) {
    CondStore store;
    std::vector<FWPM_FILTER_CONDITION0> conds;
    std::string error;
    if (!BuildConditions(spec, store, conds, error)) {
      if (spec.optional) {
        LogWarn("wfp: persistent floor: leaving out '{}': {}", spec.name, error);
        continue;
      }
      return fail(std::format("building '{}': {}", spec.name, error));
    }
    std::wstring name = Widen(spec.name);
    FWPM_FILTER0 filter{};
    filter.displayData.name = name.data();
    filter.flags = FWPM_FILTER_FLAG_PERSISTENT;
    filter.layerKey = LayerGuid(spec.layer);
    filter.subLayerKey = SublayerGuid(spec.sublayer);
    filter.providerKey = const_cast<GUID*>(&kPersistentProviderGuid);
    filter.weight.type = FWP_UINT8;
    filter.weight.uint8 = spec.weight;
    filter.action.type = spec.block ? FWP_ACTION_BLOCK : FWP_ACTION_PERMIT;
    filter.numFilterConditions = static_cast<UINT32>(conds.size());
    filter.filterCondition = conds.empty() ? nullptr : conds.data();
    UINT64 id = 0;
    err = ::FwpmFilterAdd0(engine, &filter, nullptr, &id);
    if (err != ERROR_SUCCESS)
      return fail(std::format("FwpmFilterAdd0('{}') failed: {:#x}", spec.name, err));
  }
  err = ::FwpmTransactionCommit0(engine);
  if (err != ERROR_SUCCESS) {
    lastError_ = std::format("FwpmTransactionCommit0(persistent floor) failed: {:#x}", err);
    LogError("wfp: {} — {}", lastError_, leftAfterFailure);
    ::FwpmEngineClose0(engine);
    return false;
  }

  // Read back, as the live provider is: a disabled provider protects nothing,
  // and believing otherwise would be the silent failure this file refuses.
  // Disabled here, right after it was added (and, if BFE had disabled it,
  // registered again), is not the boot verdict above: it is a failure.
  const std::optional<UINT32> flags = PersistentProviderFlags(engine);
  ::FwpmEngineClose0(engine);
  persistentFloor_ = true;
  if (!flags || (*flags & FWPM_PROVIDER_FLAG_DISABLED)) {
    lastError_ = !flags ? "BFE reports the persistent provider missing just after it was added"
                        : "BFE reports the persistent provider DISABLED just after it was added";
    LogError("wfp: {} (flags {:#x}{}): the persistent floor does NOT hold if urnetworkd "
             "dies. The live policy holds while urnetworkd runs.",
             lastError_, flags.value_or(0), reregister ? ", after registering it again" : "");
    return false;
  }
  if (reregister)
    LogInfo("wfp: the kill switch's persistent floor is registered again and enabled "
            "(provider flags {:#x})",
            *flags);
  LogInfo("wfp: persistent floor in force ({} shape, {} filters, tun_luid={:#x}): "
          "the kill switch holds while urnetworkd is not running, across a crash, "
          "a kill, an upgrade and a reboot",
          state == WfpState::Connected ? "connected" : "armed", specs.size(), cfg.tun_luid);
  return true;
}

bool WfpPolicy::RemovePersistentFloor() {
  std::scoped_lock lock(mutex_);
  HANDLE engine = OpenStandardEngine(lastError_);
  if (!engine) {
    LogError("wfp: {} — cannot remove the persistent floor", lastError_);
    return false;
  }
  size_t removed = 0;
  const bool ok = RemovePersistentObjects(engine, lastError_, removed);
  ::FwpmEngineClose0(engine);
  if (!ok) {
    LogError("wfp: removing the persistent floor failed ({}); it stays in force. "
             "`urnetworkd revert` from an elevated prompt removes it.",
             lastError_);
    return false;
  }
  persistentFloor_ = false;
  if (removed > 0)
    LogInfo("wfp: persistent floor removed ({} filters): nothing of ours outlives "
            "urnetworkd now",
            removed);
  return true;
}

int WfpPolicy::CountPersistentFloor() {
  std::string error;
  HANDLE engine = OpenStandardEngine(error);
  if (!engine) return -1;
  int count = static_cast<int>(PersistentFilterIds(engine).size());
  for (const GUID* key : {&kSublayerPersistentGuid, &kSublayerPersistentDnsGuid})
    if (SublayerPresent(engine, *key)) ++count;
  if (PersistentProviderFlags(engine)) ++count;
  ::FwpmEngineClose0(engine);
  return count;
}

int WfpPolicy::SweepOrphanedObjects(bool remove, bool keepPersistentFloor) {
  // A STANDARD (non-dynamic) session: we are deleting objects that belong to a
  // process that is gone, not registering any of our own.
  HANDLE engine = nullptr;
  DWORD err = ::FwpmEngineOpen0(nullptr, RPC_C_AUTHN_DEFAULT, nullptr, nullptr,
                                &engine);
  if (err != ERROR_SUCCESS) {
    // Unelevated this is the normal outcome, and rpc-only mode runs here. Not
    // an error: it is the same "no privilege, and none claimed" story the rest
    // of that mode tells.
    LogInfo("wfp: cannot open the filter engine to check for leftovers ({:#x}); "
            "skipping the sweep (this needs elevation)",
            err);
    return 0;
  }

  std::vector<UINT64> filterIds;
  std::vector<GUID> sublayerKeys;
  std::vector<GUID> providerKeys;

  // Collect keys first and drop every enumerator before deleting anything:
  // objects cannot be deleted while the enumeration that produced them is in
  // progress, and a sublayer still holding filters cannot be deleted at all.
  HANDLE en = nullptr;
  if (::FwpmFilterCreateEnumHandle0(engine, nullptr, &en) == ERROR_SUCCESS) {
    for (;;) {
      FWPM_FILTER0** entries = nullptr;
      UINT32 count = 0;
      if (::FwpmFilterEnum0(engine, en, 256, &entries, &count) != ERROR_SUCCESS)
        break;
      if (count == 0) {
        if (entries) ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
        break;
      }
      for (UINT32 i = 0; i < count; ++i) {
        if (entries[i] && IsOurProvider(entries[i]->providerKey) &&
            !(keepPersistentFloor && IsPersistentProvider(entries[i]->providerKey)))
          filterIds.push_back(entries[i]->filterId);
      }
      ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
      if (count < 256) break;
    }
    ::FwpmFilterDestroyEnumHandle0(engine, en);
  }

  en = nullptr;
  if (::FwpmSubLayerCreateEnumHandle0(engine, nullptr, &en) == ERROR_SUCCESS) {
    for (;;) {
      FWPM_SUBLAYER0** entries = nullptr;
      UINT32 count = 0;
      if (::FwpmSubLayerEnum0(engine, en, 256, &entries, &count) != ERROR_SUCCESS)
        break;
      if (count == 0) {
        if (entries) ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
        break;
      }
      for (UINT32 i = 0; i < count; ++i) {
        if (entries[i] && IsOurProvider(entries[i]->providerKey) &&
            !(keepPersistentFloor && IsPersistentProvider(entries[i]->providerKey)))
          sublayerKeys.push_back(entries[i]->subLayerKey);
      }
      ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
      if (count < 256) break;
    }
    ::FwpmSubLayerDestroyEnumHandle0(engine, en);
  }

  en = nullptr;
  if (::FwpmProviderCreateEnumHandle0(engine, nullptr, &en) == ERROR_SUCCESS) {
    for (;;) {
      FWPM_PROVIDER0** entries = nullptr;
      UINT32 count = 0;
      if (::FwpmProviderEnum0(engine, en, 256, &entries, &count) != ERROR_SUCCESS)
        break;
      if (count == 0) {
        if (entries) ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
        break;
      }
      for (UINT32 i = 0; i < count; ++i) {
        if (entries[i] && IsOurProvider(&entries[i]->providerKey) &&
            !(keepPersistentFloor && IsPersistentProvider(&entries[i]->providerKey)))
          providerKeys.push_back(entries[i]->providerKey);
      }
      ::FwpmFreeMemory0(reinterpret_cast<void**>(&entries));
      if (count < 256) break;
    }
    ::FwpmProviderDestroyEnumHandle0(engine, en);
  }

  if (keepPersistentFloor) {
    const int kept = static_cast<int>(PersistentFilterIds(engine).size());
    if (kept > 0) {
      // Say what held. A floor BFE disabled at boot (urnetworkd was not
      // auto-start then) held nothing; the start registers it again.
      const std::optional<UINT32> flags = PersistentProviderFlags(engine);
      if (FloorProviderActionFor(flags) == FloorProviderAction::Reregister)
        LogWarn("wfp: the kill switch's persistent floor is installed ({} filters) but "
                "BFE disabled it at boot (provider flags {:#x}): urnetworkd was not an "
                "auto-start service then, so it did not hold. Keeping it; the kill switch "
                "is on and this start registers it again",
                kept, flags.value_or(0));
      else
        LogInfo("wfp: the kill switch's persistent floor held while urnetworkd was not "
                "running ({} filters); keeping it, the kill switch is on",
                kept);
    }
  }
  const int found = static_cast<int>(filterIds.size() + sublayerKeys.size() +
                                     providerKeys.size());
  if (found == 0) {
    ::FwpmEngineClose0(engine);
    return 0;
  }

  if (!remove) {
    // Same discipline as SweepOrphanedTunnel: report, do not mutate.
    LogWarn("wfp: {} LEFTOVER filter-engine object(s) from a previous run "
            "({} filters, {} sublayers, {} providers). NOT cleaning them: this "
            "process is OBSERVE-ONLY (rpc-only). To take them back: STOP THIS "
            "PROCESS FIRST, then run `urnetworkd revert` from an elevated "
            "prompt.",
            found, filterIds.size(), sublayerKeys.size(), providerKeys.size());
    ::FwpmEngineClose0(engine);
    return found;
  }

  // The live policy's dynamic session leaves nothing. What is here is the
  // kill switch's persistent floor (purged: the switch is off, or this is a
  // revert), or static state an older build or a hand-installed lockdown left.
  LogWarn("wfp: {} leftover filter-engine object(s) from a previous run "
          "({} filters, {} sublayers, {} providers): the kill switch's persistent "
          "floor or other static state. Purging.",
          found, filterIds.size(), sublayerKeys.size(), providerKeys.size());

  if (::FwpmTransactionBegin0(engine, 0) == ERROR_SUCCESS) {
    // Filters first, then sublayers, then providers: a sublayer holding filters
    // cannot be deleted, and a provider owning either cannot be either.
    for (UINT64 id : filterIds) ::FwpmFilterDeleteById0(engine, id);
    for (const GUID& key : sublayerKeys) ::FwpmSubLayerDeleteByKey0(engine, &key);
    for (const GUID& key : providerKeys) ::FwpmProviderDeleteByKey0(engine, &key);
    DWORD commit = ::FwpmTransactionCommit0(engine);
    if (commit != ERROR_SUCCESS) {
      LogError("wfp: purge commit failed: {:#x} — the leftovers are still in "
               "place. `net stop bfe` / `net start bfe` from an elevated prompt "
               "clears every non-persistent filter on the machine if you are "
               "stuck.",
               commit);
    } else {
      LogWarn("wfp: purged {} leftover object(s)", found);
    }
  }
  ::FwpmEngineClose0(engine);
  return found;
}

}  // namespace urnw
