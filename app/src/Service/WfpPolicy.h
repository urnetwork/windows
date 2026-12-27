// The leak-prevention layer: a user-mode Windows Filtering Platform policy
// owned by urnetworkd. This closes R6 (DNS leaks to other adapters' resolvers)
// and is what the kill-switch toggle actually drives. A dual-stack tunnel
// (WfpConfig::tunnel_ipv6) gets the same shape for both families: a floor, the
// tun lifted through it, the bypass ranges, and the tunnel's own resolvers. A
// v4-only tunnel keeps the IPv6 floor too, so no IPv6 leaves around it.
//
// The user's split rules are lifted through the floor in every state, the
// kill switch's included (owner decisions, 2026-12-21): an excluded app, and
// a host the user routes locally, go out directly; in Include mode only the
// included apps are held to the tunnel and every other app goes out directly.
// The floor holds only the traffic that is meant for the VPN.
//
// Spec: docs/superpowers/research/2026-08-08-windows-leak-prevention-wfp.md
//
// ---------------------------------------------------------------------------
// WHY WFP AND NOT setRouteLocal
//
// Device::setRouteLocal is a branch inside the SDK's DeviceLocal.sendPacket. It
// only ever sees packets the OS ALREADY ROUTED INTO THE TUN, so it structurally
// cannot cover IPv6 (no v6 route on the tun), LAN (deliberately excluded from
// the capture set), another adapter's resolver, a split-tunnel exclusion, or —
// the case a kill switch exists for — a dead urnetworkd, where there is no code
// of ours left running to drop anything. The SDK default is DefaultRouteLocal =
// true, i.e. leak. The toggle and its persistence are unchanged; what it drives
// moved here.
//
// ---------------------------------------------------------------------------
// WHY THIS NEEDS NO DRIVER
//
// FwpmEngineOpen0 / FwpmFilterAdd0 / FwpmTransaction* are fwpuclnt.dll, user
// mode. The ALE layers are kernel LAYERS but they are MANAGED from user mode;
// WireGuard-for-Windows' entire firewall and Mullvad's boot-time/persistent
// filters are both added from a user-mode daemon. Only per-app socket
// REDIRECTION (split tunnelling) needs a callout driver, and that is already
// SplitTunnel.sys, already gated on attestation signing, and out of scope here.
// Nothing in this file is blocked by app/SIGNING.md.
//
// ---------------------------------------------------------------------------
// TWO LAYERS: THE LIVE POLICY AND, WITH THE KILL SWITCH ON, A PERSISTENT FLOOR
//
// The live policy is registered on an engine opened with
// FWPM_SESSION_FLAG_DYNAMIC: BFE destroys its provider, both sublayers and
// every filter when this process dies, for ANY reason — orderly exit,
// std::terminate, a Go panic inside the SDK, TerminateProcess, a bugcheck.
// That is the SAME structural guarantee the wintun adapter gives the route
// table (NetworkConfig.h), and with the kill switch OFF it is still the whole
// story: when urnetworkd dies the machine fails open.
//
// WITH THE KILL SWITCH ON THE BLOCK SURVIVES THE SERVICE (owner decision,
// 2026-12-16, third round: "a crash, kill or upgrade of urnetworkd never
// leaks"). This replaces the decision recorded here before it: "the correct
// behaviour when urnetworkd dies is FAIL OPEN … a kill switch that survives its
// own enforcement process is not more secure, only harder to undo". So beside
// the live policy the service keeps a PERSISTENT FLOOR (ApplyPersistentFloor):
// the live policy's shape — Armed, or Connected with the tun lifted through it
// while connected, never Connecting's machine-wide DNS permit, and always with
// the IPv6 floor — on a persistent provider, in two persistent sublayers of its
// own, with FWPM_FILTER_FLAG_PERSISTENT. BFE keeps it across the process dying
// and across a reboot. The tun permit names an adapter that dies with the
// process, so after a crash what is left is the armed floor: our two images,
// loopback, the LAN, DHCP, NDP and local discovery, and nothing else.
//
// Nobody is stuck offline with no way back. Every exit is a path that runs
// without the dead process:
//   * the user turns the kill switch off (TunnelController::SetKillSwitch
//     removes the floor), or connects (the floor follows the live policy);
//   * the service starting again reconciles: kill switch on keeps the floor
//     and arms the live policy beside it, kill switch off purges it
//     (TunnelController::RestoreKillSwitchFloor, SweepOrphanedObjects);
//   * an elevated `urnetworkd revert`, and `urnetworkd purge-firewall`, which
//     the MSI runs on uninstall and on repair (not on an upgrade: the floor is
//     meant to hold across one), remove it and turn the kept switch off;
//   * the persistent provider names the urnetworkd service (serviceName), so
//     BFE does not enable it at boot once the service is gone or not
//     auto-start: a machine whose service was deleted without the purge gets
//     its network back at the next reboot. BFE keeps the provider disabled
//     until it is registered again, so a urnetworkd started later with the
//     kill switch on re-registers it (FloorProviderActionFor); until then the
//     live policy is all that holds.
// Boot-time filters (FWPM_FILTER_FLAG_BOOTTIME) are still never used: they are
// applied before BFE consults the SCM, so the serviceName gate above may not
// hold for them, and that gate is the last way back.
//
// NetworkConfig::CrashRevert has NO WFP path, on purpose — see the note next
// to its declaration.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "NetPolicy.h"

namespace urnw {

// The four states the policy has.
//
// Connecting retains every Armed block and adds only the existing host-DNS
// compatibility path. Armed, Connecting and Connected all permit the service
// and the exact installed UI image (P20, owner 2026-12-15: an app's own API
// and connect calls are never held by the tunnel or the kill switch). Armed
// has no host-DNS exception.
// The machine-wide host-resolver exception remains bounded by the connecting
// watchdog; the selftest pins the complete difference between these policies.
enum class WfpState {
  // Nothing installed. The machine's network is exactly as WFP found it.
  Off,
  // Kill switch on, idle, NO connection attempt in flight: our service, the
  // app (URnetwork.exe, P20), loopback, LAN, DHCP and NDP only. NO SHARED DNS
  // PERMIT — the port-53 hard block is in force with nothing lifted through it
  // but our own two images' in-process queries, so no other process on this
  // machine resolves. That is not a bug and it is not the "no usable resolver"
  // stand-down; it is what the state means.
  Armed,
  // A connection attempt IS in flight. Armed plus filter 9b, so our own name
  // resolution (which leaves svchost.exe, not this process) can reach the
  // platform host. Entered when a tunnel start request arrives, kill switch on
  // or off, before any resolution is attempted (StartEntryPolicyFor), and left
  // as soon as the attempt succeeds (-> Connected) or fails (-> Armed, or Off
  // with the kill switch off).
  Connecting,
  // Tunnel up. Connecting's superset minus 9b: the tun interface and the
  // tunnel's OWN resolvers replace the host's, which is the R6 fix.
  Connected,
};

const char* ToString(WfpState s);

// Is a connection attempt made from this state?
//
// THE INVARIANT, RESTATED. It used to be "the port-53 block is installed only if
// a DNS path was emitted", which existed to keep the unrecoverable state — armed,
// blocked, unable to resolve, therefore unable to reconnect, therefore still
// armed — unreachable by construction.
//
// That form does not survive the Armed/Connecting split, because under the split
// "armed, port-53 blocked, no DNS path" is the CORRECT policy rather than the
// unrecoverable one. Read literally it would stand the block down in Armed, i.e.
// it would undo the whole change and reopen plaintext DNS machine-wide on an idle
// machine.
//
// So the invariant moves to the states it was always really about:
//
//   EVERY STATE FROM WHICH A CONNECTION ATTEMPT IS MADE MUST HAVE A DNS PATH.
//
// which is Connecting (the host's own resolvers, filter 9b) and Connected (the
// tunnel's, filter 10). The fail-safe that stands the block down when the host
// has no usable resolver at all moves with it: it applies to those two states and
// MUST NOT apply to Armed. Armed with a block and no path is the design.
//
// Declared here, next to the enum, so BuildFilterSet and the selftest ask the
// same question of the same function rather than each spelling out a list of
// states that can drift apart.
constexpr bool AttemptsConnection(WfpState s) {
  return s == WfpState::Connecting || s == WfpState::Connected;
}

struct WfpConfig {
  // NET_LUID.Value of the wintun adapter, or 0 when there is no tun. Kept as a
  // LUID and never an interface INDEX: indices are recycled, so an index-based
  // permit can end up permitting traffic out an unrelated adapter that later
  // took the number. Silent leak, and the reason NetworkConfig works in LUIDs.
  uint64_t tun_luid = 0;

  // The resolvers actually applied to the tun. Only these are permitted on
  // port 53, and only over the tun interface.
  std::vector<std::string> tunnel_resolvers_v4;
  // The v6 resolvers applied to the tun, the same way. Read in Connected only,
  // and only when tunnel_ipv6 is set.
  std::vector<std::string> tunnel_resolvers_v6;

  // The tun carries IPv6 (connect/IPV6.md C2): NetworkConfig installed a v6
  // address and the ::/0 capture set (net::kTunCaptureV6) on it. Connected then
  // KEEPS the IPv6 floor and lifts through it exactly what the v4 policy lifts —
  // the tun, the bypass ranges (net::kLocalBypassV6, the same table the v6
  // routes are derived from) and the tunnel's v6 resolvers — instead of leaving
  // host IPv6 on the physical network. False is the legacy v4-only tunnel, for
  // which Connected still omits the v6 floor. Read in Connected only; Armed and
  // Connecting are unchanged by it.
  bool tunnel_ipv6 = false;

  // The resolvers the HOST is configured with on its own adapters. READ ONLY IN
  // Connecting: there is no tun yet, so there is no tunnel resolver, and this is
  // the compatibility path for any lookup made before the SDK's physical
  // egress bind activates its in-process resolver.
  //
  // The bound SDK path now resolves in-process and matches the exact
  // urnetworkd.exe permit in the DNS sublayer. Windows/system lookup paths can
  // still leave through Dnscache in svchost.exe before that bind is installed;
  // this address-scoped filter is the bounded Connecting-only fallback for
  // that transition. See filters 9 and 9b in WfpPolicy.cpp.
  //
  // THE SAME FACT IS WHY Armed IGNORES THIS FIELD. An address-scoped permit is
  // machine-wide — it cannot be narrowed to us, because the query is not ours by
  // the time it hits the filter engine — so keeping it installed while merely
  // idle opens plaintext DNS for every process on the box. BuildFilterSet
  // therefore emits 9b for Connecting only, and Armed's filter set does not
  // depend on this field at all. That independence is load-bearing: it is what
  // lets the connecting watchdog rebuild the armed policy off-thread without
  // reading any session state (TunnelController::BaseWfpConfig).
  //
  // Populated by TunnelController from NetworkConfig::HostResolversV4 on every
  // policy application, so a roam that changes the machine's resolvers is
  // picked up at the next connection attempt rather than needing its own
  // notification path.
  std::vector<std::string> host_resolvers_v4;

  // Permit the ranges in NetPolicy.h's kLocalBypassV4 and kLocalBypassV6, in
  // every state. Must stay true while the route set excludes them, or the
  // firewall and the routing table disagree and the LAN silently stops working.
  // Present as a field so the coupling is visible, not so it can be flipped
  // casually.
  bool allow_lan = true;

  // Block IPv6 off the tunnel at the two v6 ALE layers, in every state with a
  // policy, but for the local ranges (net::kLocalBypassV6, lifted through it
  // by the LAN permit, as local IPv4 is through the v4 floor; owner decision,
  // 2026-12-05, Question 50), NDP, DHCPv6, local discovery and the split
  // rules. A dual-stack tunnel lifts the tun through it, so the tun is the
  // only v6 path. A v4-only tunnel (tunnel_ipv6 false: Wintun received no
  // IPv6 address, route or DNS server) keeps the floor too, so IPv6 cannot
  // leave around a tunnel that carries only IPv4 (owner, 2026-12-21: IPv6
  // inside the tunnel). Before, a connected v4-only tunnel left host IPv6 on
  // the physical network for every program. NOT DisabledComponents and NOT
  // Set-NetAdapterBinding: Microsoft calls unbinding an unsupported
  // configuration, it is per-adapter so a dock or hotspot leaks anyway, and it
  // is persistent machine state that survives our process dying. Route
  // blackholes (::/1 + 8000::/1) do not stop link-local or the on-link /64 from
  // an RA, and they make connections hang to TCP timeout instead of failing
  // fast — which defeats Happy Eyeballs. A WFP block fails instantly, so v4
  // fallback happens in milliseconds.
  bool block_ipv6_off_tunnel = true;

  // --- the user's split rules (owner decisions, 2026-12-21) ---------------
  //
  // The apps the per-app rules name, by full image path, and what the list
  // means. In Exclude mode (app_split_include_mode false) these apps go out
  // directly: their traffic is permitted off the tun in every state, Armed
  // included, so the kill switch never holds an app the user excluded. In
  // Include mode only these apps are meant for the VPN: they are held to the
  // tun (blocked anywhere else but the LAN, loopback and the hosts routed
  // locally) and every other program is permitted off it. Include mode with
  // an empty list is read as no rules: an empty keep-set never opens the
  // whole machine.
  //
  // The split-tunnel driver moves an excluded program's new sockets to the
  // physical interface while a tunnel is up; these permits are what let those
  // sockets out (before, the Connected floor blocked them, so an excluded app
  // was cut off rather than bypassed). With no tunnel the routes already send
  // every program to the physical interface, so the permits alone apply the
  // rules there, driver or not.
  //
  // Matched by image (FWPM_CONDITION_ALE_APP_ID), one filter per app, and
  // optional: a path that no longer resolves (the program was uninstalled)
  // leaves its filter out rather than failing the policy (WfpFilterSpec::
  // optional). The service adds the images of programs started by an excluded
  // app, as the driver excludes them (AppSplitProcesses.h).
  bool app_split_include_mode = false;
  std::vector<std::wstring> app_split_paths;

  // The hosts the user routes locally, as IPv4 or IPv6 addresses or networks
  // ("192.0.2.7", "198.51.100.0/24", "2001:db8::/32"). Permitted off the tun
  // in every state, so the kill switch does not hold them (owner decision 2).
  // While a tunnel is up the sdk routes them from inside it as well. A rule
  // by name cannot be matched here (the filtering engine sees addresses, not
  // names), so only the address rules reach the firewall. Text that does not
  // parse is skipped.
  std::vector<std::string> bypass_routes;

  // The network's own routes (NetworkRoutes.h): the addresses of the person's
  // other devices, which lie in the ranges allow_lan permits on every adapter.
  // Each is permitted on the tun and held off every other adapter in every
  // state with a policy, over the LAN permits, so a program's traffic to those
  // devices waits for the tunnel instead of reaching whoever has the address
  // on the LAN. The split rules hold here as anywhere (filters 4e). Empty
  // without Sidecar, and then no filter mentions them.
  net::NetworkRouteSet network_routes;

  // Windows' shared DNS Client (Dnscache in svchost.exe). Its queries carry
  // every program's lookups, so it cannot be split by app: it never gets an
  // excluded app's direct DNS, and in Include mode it is held to the
  // tunnel's resolver while a tunnel is up, which keeps the included apps'
  // lookups private. Empty when unknown.
  std::wstring dns_client_image_path;

  // Block LLMNR (5355), mDNS (5353) and NetBIOS name service (137/138/139),
  // all but local discovery. Port 53 is not the only way a name becomes an
  // address: a unicast query to a host's 5353 or 5355, or NetBIOS, would
  // resolve around the tunnel resolver. Local discovery stays open in every
  // state, the kill switch included (owner decision, 2026-12-05), as on iOS,
  // macOS and Android: mDNS to 224.0.0.251 and ff02::fb and LLMNR to
  // 224.0.0.252 and ff02::1:3, UDP, are lifted out of the blocks (WfpPolicy.cpp
  // filter 13a), so printers, casting and the LAN's names keep working.
  bool block_local_name_resolution = true;

  // Full path to urnetworkd.exe. The single most important exemption: without
  // it the machine is armed, blocked, and unable to reconnect.
  std::wstring service_image_path;

  // Exact installed UI image, or empty if unavailable. Armed, Connecting and
  // Connected permit its SDK control-plane sockets and in-process DNS on
  // physical egress (P20, owner 2026-12-15: the app's own API calls are never
  // held). The service derives this path from its install directory, never
  // from an RPC peer. No general application exception is introduced: one
  // exact image, never the browser or WebView2 it opens.
  std::wstring app_image_path;
};

// ---------------------------------------------------------------------------
// The describable filter set.
//
// BuildFilterSet is a PURE FUNCTION over (state, config). It touches no Windows
// API and never contacts the Base Filtering Engine, which is what makes the
// policy unit-testable on a machine where adding a real filter is impossible
// (it needs elevation). WfpPolicy::Apply is the only thing that turns these
// descriptions into FWPM_FILTER0s.
// ---------------------------------------------------------------------------

enum class WfpLayer {
  ConnectV4,      // FWPM_LAYER_ALE_AUTH_CONNECT_V4
  ConnectV6,      // FWPM_LAYER_ALE_AUTH_CONNECT_V6
  RecvAcceptV4,   // FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4
  RecvAcceptV6,   // FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6
};

// Two sublayers, and the split is load-bearing rather than tidiness. DNS has to
// be decided independently of "is this LAN": the LAN permit covers
// 192.168.0.0/16, which contains the router's resolver, so if DNS lived in the
// same sublayer the LAN permit would win on weight and the query would leave.
// Lifting port 53 to a soft permit in Baseline and hard-blocking it in Dns gets
// both — LAN works, LAN DNS does not — because across sublayers every sublayer
// is evaluated and BLOCK BEATS PERMIT.
enum class WfpSublayer {
  Baseline,
  Dns,
  // The persistent floor's two sublayers (BuildPersistentFilterSet), the
  // Baseline and Dns split again, under the persistent provider.
  Persistent,
  PersistentDns,
};

enum class WfpField {
  AppId,          // FWPM_CONDITION_ALE_APP_ID
  Flags,          // FWPM_CONDITION_FLAGS
  LocalInterface, // FWPM_CONDITION_IP_LOCAL_INTERFACE (LUID, not index)
  Protocol,       // FWPM_CONDITION_IP_PROTOCOL
  LocalPort,      // FWPM_CONDITION_IP_LOCAL_PORT   (== ICMP TYPE on ALE)
  RemotePort,     // FWPM_CONDITION_IP_REMOTE_PORT  (== ICMP CODE on ALE)
  LocalAddrV4,
  RemoteAddrV4,
  LocalAddrV6,
  RemoteAddrV6,
};

enum class WfpMatch { Equal, FlagsAllSet };

// One condition. Consecutive conditions on the SAME field are OR'd by WFP;
// different fields are AND'd. Every builder below keeps same-field conditions
// adjacent, because that OR is the only way to express "UDP or TCP" or "any of
// these LAN networks" in a single filter.
struct WfpCondition {
  WfpField field;
  WfpMatch match = WfpMatch::Equal;

  // Ports, protocol numbers, the interface LUID, the flags mask.
  // PORTS ARE IN HOST BYTE ORDER. FWP_UINT16 is not network order; passing
  // htons(53) yields a filter matching port 13568 and a leak that reads clean.
  uint64_t number = 0;

  uint32_t v4_addr = 0;   // host byte order
  uint8_t v4_prefix = 32;

  uint8_t v6_addr[16] = {};
  uint8_t v6_prefix = 128;

  std::wstring app_path;  // AppId only; resolved to a byte blob at Apply time
};

struct WfpFilterSpec {
  // Stable and greppable: this is the name that shows up in
  // `netsh wfp show filters`, and it is how a support report saying "the VPN
  // broke my printer" gets attributed to one line of this file.
  std::string name;
  WfpLayer layer;
  WfpSublayer sublayer;
  bool block = false;
  // libwfp weight CLASS, 0..15, not a raw 64-bit weight. BFE assigns the real
  // weight inside the band; raw weights collide unpredictably with other
  // providers. 15 = Max, 7 = Medium, 0 = Min.
  uint8_t weight = 0;
  std::vector<WfpCondition> conditions;
  // A filter for a program the user chose (WfpConfig::app_split_paths): when
  // its application id cannot be resolved, because the program was
  // uninstalled or moved, Apply leaves this one filter out and installs the
  // rest. Every other filter's failure still fails the whole policy. Only a
  // filter that names one program the user chose: an excluded app's permits,
  // or an included app's holds. A filter is left out whole, never installed
  // without the condition that failed, which would apply it to every program.
  bool optional = false;
};

// The policy for one state. Deterministic and side-effect free.
std::vector<WfpFilterSpec> BuildFilterSet(WfpState state, const WfpConfig& cfg);

// ---------------------------------------------------------------------------
// Two questions about a spec, answered from its STRUCTURE.
//
// Apply() has to log both facts, and it used to answer them by comparing
// spec.name against string literals ("urnetwork-block-dns-v4",
// "urnetwork-permit-dns-host-resolver"). That is the wrong axis twice over: a
// rename makes the log silently stop reporting the DNS window without failing
// anything, and — worse — a NEW filter with the same shape and a different name
// would open the window without the log ever mentioning it. The log line is the
// only evidence outside the filter engine that machine-wide plaintext DNS was
// open, so it has to key off what the filter DOES.
//
// Declared here rather than kept private so the selftest asks these questions of
// the same functions Apply() does.
// ---------------------------------------------------------------------------

// A port-53 PERMIT in the DNS sublayer that a query from ANY process on this
// machine can match, and that is scoped to NO interface: address-scoped, not
// narrowed by app id, not narrowed by the loopback flag, not pinned to the tun.
//
// That is exactly what makes filter 9b machine-wide — the query our own name
// resolution produces is issued by Dnscache inside svchost.exe, so identity
// cannot narrow it, and 9b carries no interface condition either. Filter 10 (the
// tunnel's resolvers) is the same shape PLUS an IP_LOCAL_INTERFACE condition, so
// it is deliberately NOT machine-wide and this returns false for it.
bool IsMachineWideDnsPermit(const WfpFilterSpec& f);

// The DNS sublayer's hard block on remote port 53 (filter 12), at either ALE
// connect layer. Keyed on "blocks, in the DNS sublayer, on remote port 53", so
// the LLMNR/mDNS/NetBIOS blocks — same sublayer, same action, different ports —
// do not count.
bool IsDnsPort53Block(const WfpFilterSpec& f);

// The persistent floor for the live policy in `state` (see the note at the
// top of this file). Pure, like BuildFilterSet, and built FROM it so the two
// cannot drift: Connected's shape while connected (the tun and the tunnel's
// resolvers lifted through it, on the tun's LUID), Armed's for Armed and
// Connecting (never Connecting's machine-wide host-DNS permit, filter 9b:
// that window is the live policy's alone, bounded by the connecting
// watchdog, and a dead process has no watchdog), and the IPv6 floor always,
// even for a v4-only tunnel. Every filter is renamed urnetwork-persistent-*
// and moved to the persistent sublayers. Empty for Off.
std::vector<WfpFilterSpec> BuildPersistentFilterSet(WfpState state, const WfpConfig& cfg);

// What ApplyPersistentFloor does with the floor's persistent provider as BFE
// holds it now: `flags` is the provider's FWPM_PROVIDER0::flags as
// FwpmProviderGetByKey0 reads them, nullopt when there is none.
//
// BFE disables a provider when BFE starts if the service the provider names is
// not auto-start at that moment (FWPM_PROVIDER_FLAG_DISABLED). That is the
// floor's last way back (the note at the top of this file): a boot with
// urnetworkd disabled or manual comes up open. The flag is BFE's verdict from
// its own start, not a property of the objects, and it stays until the
// provider is registered again: the floor's filters are still in the engine
// and block nothing. So when urnetworkd runs with the kill switch on and finds
// its provider disabled (it was not auto-start at boot and has been started
// since), it removes the floor and adds it again, enabled, and the floor holds
// if urnetworkd then dies. A boot with the service not auto-start is
// unchanged: nothing runs to re-register it until someone starts urnetworkd.
enum class FloorProviderAction {
  Add,         // none installed: add it
  Keep,        // installed and enabled: keep it, replace its filters
  Reregister,  // installed but disabled by BFE: remove the floor, add it again
};
// FWPM_PROVIDER_FLAG_DISABLED (fwpmtypes.h), here so the decision stays pure;
// WfpPolicy.cpp static_asserts the two are the same.
inline constexpr uint32_t kFloorProviderFlagDisabled = 0x00000010;
inline constexpr FloorProviderAction FloorProviderActionFor(std::optional<uint32_t> flags) {
  if (!flags) return FloorProviderAction::Add;
  if (*flags & kFloorProviderFlagDisabled) return FloorProviderAction::Reregister;
  return FloorProviderAction::Keep;
}

// What a start puts in force before its first step (TunnelController::
// StartLocked), from whatever the teardown before it left.
//
// THE USER'S TRAFFIC IS HELD FROM THE CONNECT REQUEST (owner rule 2026-12-16,
// connect/CODESTYLE.md "Connected apps hold traffic until a provider is
// available"; the gap closed 2026-12-18, owner "fix it"). Capture goes in at
// the capture stage, after the adapter, the network space, the device and the
// rpc listener exist: a VM measured that at 0.3-0.6 s after start_tunnel, and
// from Off a connection opened in that time completed in the clear. So a
// tunnel start puts CONNECTING in force first, kill switch on or off and from
// any state: the armed floor (our service, our app, loopback, the LAN, DHCP and
// NDP) plus the host-DNS window the start's own name resolution needs. The
// capture stage hands over to Connected. A start that fails before capture
// follows FailedStart (TeardownPolicy.h): lifted with the kill switch off, so
// nothing is left behind; armed with it on. An rpc-only start touches nothing:
// its promise is that it writes nothing to this machine.
enum class StartEntryPolicy {
  Untouched,   // rpc-only: no filter is written
  Connecting,  // a tunnel start: held from the request on
};
inline constexpr StartEntryPolicy StartEntryPolicyFor(bool rpcOnly, bool /*killSwitchOn*/) {
  return rpcOnly ? StartEntryPolicy::Untouched : StartEntryPolicy::Connecting;
}

// ---------------------------------------------------------------------------

// Every public member is INTERNALLY SYNCHRONISED, and that is a requirement
// rather than a courtesy: the connecting-window watchdog has to be able to
// narrow the policy back to Armed from its own thread while the thread that
// opened the window is still inside a connect attempt. Those two can genuinely
// race — a hung attempt is exactly when the watchdog fires — and Apply() mutates
// a filter-id list and a BFE session handle, so an unsynchronised second caller
// would leak filters or delete ids twice.
//
// It cannot be the caller's lock instead: TunnelController::mutex_ is HELD for
// the whole of a connect attempt, so a watchdog that took it would be blocked by
// precisely the hang it exists to bound.
class WfpPolicy {
 public:
  WfpPolicy() = default;
  ~WfpPolicy();
  WfpPolicy(const WfpPolicy&) = delete;
  WfpPolicy& operator=(const WfpPolicy&) = delete;

  WfpState State() const;

  // Install the filter set for `state` in ONE transaction: the previous set is
  // deleted and the new one added atomically, so there is no window in which
  // either everything is blocked or everything leaks. Off tears the whole
  // session down. Returns false and leaves the PREVIOUS state in force on
  // failure; LastError() says why.
  //
  // Needs FWPM_ACTRL_ADD / ADD_LINK on the engine, i.e. LocalSystem or an
  // elevated administrator. Unelevated it fails at FwpmEngineOpen0 with
  // ERROR_ACCESS_DENIED and reports so — the same shape as step 1/8's wintun
  // failure, and the same reason rpc-only mode can never reach it.
  bool Apply(WfpState state, const WfpConfig& cfg);

  // Tear the policy down and close the session. Equivalent to Apply(Off, {}).
  // The persistent floor is not touched: RemovePersistentFloor is its own.
  void Revert();

  // THE PERSISTENT FLOOR (see the note at the top of this file): install, in
  // one transaction, BuildPersistentFilterSet(state, cfg) on the persistent
  // provider, replacing whatever floor is installed, and keep it there whatever
  // happens to this process. The provider names the urnetworkd service. One
  // BFE disabled at boot is re-registered first (FloorProviderActionFor): the
  // floor is removed and added again, which the caller's live policy covers,
  // since this runs only with the kill switch on and a live policy in force.
  // The provider is read back: one still missing or disabled protects
  // nothing, and that is reported as a failure, not believed. False, with
  // LastError, leaves the previous floor in force (after a failed
  // re-registration there is none, and the disabled one held nothing). Needs
  // the same privilege as Apply.
  bool ApplyPersistentFloor(WfpState state, const WfpConfig& cfg);
  // Remove the persistent floor: its filters, its sublayers and its provider,
  // in one transaction. True when none is left. The live policy is not
  // touched.
  bool RemovePersistentFloor();
  // A persistent floor is installed now (this process's own record, or what
  // the startup reconcile found).
  bool PersistentFloorInstalled() const;

  // By value, not by reference: the string is guarded, and handing out a
  // reference to it would hand out an unsynchronised read of guarded state.
  std::string LastError() const;

  // How many filters are in force right now (0 when Off). Reported in the log
  // and by the selftest.
  size_t FilterCount() const;

  // Startup purge by provider GUID, mirroring SweepOrphanedTunnel's contract
  // and running in the same slot. Deletes every filter, sublayer and provider
  // carrying either of our provider GUIDs, in one transaction, filters first.
  // Returns how many objects were found (whether or not they were removed).
  //
  // remove=false OBSERVES ONLY. That is what unelevated rpc-only mode uses: a
  // mode whose entire promise is "this will not touch your network" must not
  // open by rewriting the filter engine, and the deletion needs a privilege it
  // does not have anyway. Reporting an orphan it cannot clean is still worth
  // doing — it tells the owner to run `urnetworkd revert` elevated.
  //
  // With a dynamic session there should never BE anything of the live policy
  // to find. `keepPersistentFloor` is the startup reconcile with the kill
  // switch on: the persistent floor a dead process left is meant to be there
  // (it is what held while the service was gone), so it is counted, reported
  // and kept; everything else is swept. Without it the floor is purged too,
  // which is what `urnetworkd revert`, `purge-firewall` and a start with the
  // kill switch off do.
  static int SweepOrphanedObjects(bool remove, bool keepPersistentFloor = false);
  // Objects of the persistent floor present in the filter engine now, or -1
  // when the engine cannot be read (unelevated).
  static int CountPersistentFloor();

  // The provider/sublayer GUIDs as registry-style text, for logs and for the
  // owner's `netsh wfp show filters` diff.
  static std::vector<std::string> ObjectGuidsText();

 private:
  bool OpenEngine();
  void CloseEngine();
  // The bodies of Apply/Revert, with mutex_ already held. Apply(Off) is defined
  // as Revert(), so without this split the one would re-lock the other.
  bool ApplyLocked(WfpState state, const WfpConfig& cfg);
  void RevertLocked();

  mutable std::mutex mutex_;
  void* engine_ = nullptr;  // HANDLE; kept opaque so this header stays clean
  WfpState state_ = WfpState::Off;
  std::vector<uint64_t> filterIds_;
  std::string lastError_;
  // The persistent floor this process installed and has not removed.
  bool persistentFloor_ = false;
};

}  // namespace urnw
