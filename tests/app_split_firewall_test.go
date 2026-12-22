// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"net/netip"
	"slices"
	"strings"
	"testing"
)

// The firewall follows the user's split rules (owner decisions, 2026-12-21):
// an excluded app and a host the user routes locally go out directly in every
// state, the kill switch's included; in Include mode only the included apps
// are held to the tunnel and every other program goes out directly; a bypassed
// app's own DNS is native while a tunneled app's stays on the tunnel. Before,
// the Connected policy the service installs on every connect, kill switch on
// or off, blocked everything off the tun but the LAN and our own two images:
// the split-tunnel driver moved an excluded app's sockets to the physical
// interface and the floor then blocked them, so an excluded app was cut off
// rather than bypassed, Include mode blocked every program it was meant to let
// out, and with the kill switch on and no tunnel an excluded app was held like
// any other.
//
// Decided through the composed path: BuildFilterSet compiled from
// WfpPolicy.cpp in the configs the controller builds
// (local_routes_harness_test.go), and WFP's arbitration over the result.

// A first packet from `app`, out of `iface` (or into it when inbound), to
// `addr` port `port`.
func appSplitPacket(app string, iface uint64, protocol uint8, addr string, port uint16) wfpPacket {
	return wfpPacket{protocol: protocol, remote: netip.MustParseAddr(addr), remotePort: port, iface: iface, app: app}
}

// The answer to a flow `app` accepts from `addr` on the physical interface.
func appSplitInbound(app string, addr string) wfpPacket {
	return wfpPacket{inbound: true, protocol: localRoutesTcp, remote: netip.MustParseAddr(addr), remotePort: 50000,
		localPort: 443, iface: localRoutesPhysicalLuid, app: app}
}

// Public destinations of both families that no split rule names.
var appSplitPublic = []string{"192.0.2.1", "198.51.100.1", "2001:db8::1"}

// An excluded app goes out directly in every state with a policy, both
// families and both directions, while a program the rules do not name is held
// exactly as before. The excluded app's packet out of the physical interface is
// what the split-tunnel driver sends while a tunnel is up, and what the routes
// send with none.
func TestAppSplitFirewallExcludedAppGoesOutDirectlyInEveryState(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range []string{"armed-exclude", "connecting-exclude", "connected-exclude",
		"connected-v4only-exclude", "persistent-armed-exclude"} {
		for _, addr := range appSplitPublic {
			for _, protocol := range []uint8{localRoutesTcp, localRoutesUdp} {
				excluded := appSplitPacket(localRoutesExcludedAppPath, localRoutesPhysicalLuid, protocol, addr, 443)
				if !policy.permits(t, scenario, excluded) {
					t.Errorf("%s: the excluded app's packet to %s is blocked on the physical interface", scenario, addr)
				}
				unnamed := appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, protocol, addr, 443)
				if policy.permits(t, scenario, unnamed) {
					t.Errorf("%s: a program the rules do not name reaches %s on the physical interface", scenario, addr)
				}
			}
			if !policy.permits(t, scenario, appSplitInbound(localRoutesExcludedAppPath, addr)) {
				t.Errorf("%s: a flow the excluded app accepts from %s is blocked", scenario, addr)
			}
			if policy.permits(t, scenario, appSplitInbound(localRoutesUnnamedAppPath, addr)) {
				t.Errorf("%s: a flow a program the rules do not name accepts from %s is permitted", scenario, addr)
			}
		}
	}
	// the control: without the rule the excluded app is held like any program,
	// which is what the policy did to it before
	for _, scenario := range []string{"armed", "connecting", "connected"} {
		packet := appSplitPacket(localRoutesExcludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.1", 443)
		if policy.permits(t, scenario, packet) {
			t.Errorf("%s: an app no rule names reaches 192.0.2.1 on the physical interface", scenario)
		}
	}
}

// In Include mode only the included app is held to the tunnel: off the tun it
// is blocked in every state, while every other program goes out directly, our
// own images still pass, and the included app keeps the tun, the LAN and the
// hosts the user routes locally.
func TestAppSplitFirewallIncludeModeHoldsOnlyTheIncludedApps(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range []string{"armed-include", "connecting-include", "connected-include", "persistent-armed-include"} {
		for _, addr := range appSplitPublic {
			included := appSplitPacket(localRoutesIncludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, addr, 443)
			if policy.permits(t, scenario, included) {
				t.Errorf("%s: the included app reaches %s around the tunnel", scenario, addr)
			}
			if policy.permits(t, scenario, appSplitInbound(localRoutesIncludedAppPath, addr)) {
				t.Errorf("%s: the included app accepts a flow from %s around the tunnel", scenario, addr)
			}
			for _, app := range []string{localRoutesUnnamedAppPath, localRoutesDnsClientPath} {
				for _, protocol := range []uint8{localRoutesTcp, localRoutesUdp} {
					direct := appSplitPacket(app, localRoutesPhysicalLuid, protocol, addr, 443)
					if !policy.permits(t, scenario, direct) {
						t.Errorf("%s: %s, not included, is blocked from %s", scenario, app, addr)
					}
				}
				if !policy.permits(t, scenario, appSplitInbound(app, addr)) {
					t.Errorf("%s: a flow %s, not included, accepts from %s is blocked", scenario, app, addr)
				}
			}
			for _, app := range []string{localRoutesServicePath, localRoutesAppPath} {
				if !policy.permits(t, scenario, appSplitPacket(app, localRoutesPhysicalLuid, localRoutesTcp, addr, 443)) {
					t.Errorf("%s: our own %s is blocked from %s", scenario, app, addr)
				}
			}
		}
		for _, lan := range []string{"192.168.1.20", "fe80::20"} {
			if !policy.permits(t, scenario, appSplitPacket(localRoutesIncludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, lan, 445)) {
				t.Errorf("%s: the included app cannot reach the LAN's %s", scenario, lan)
			}
		}
		for _, host := range []string{"192.0.2.77", "203.0.113.140", "2001:db8:5::7"} {
			if !policy.permits(t, scenario, appSplitPacket(localRoutesIncludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, host, 443)) {
				t.Errorf("%s: the included app cannot reach %s, which the user routes locally", scenario, host)
			}
		}
	}
	for _, addr := range appSplitPublic {
		onTun := appSplitPacket(localRoutesIncludedAppPath, localRoutesTunLuid, localRoutesTcp, addr, 443)
		if !policy.permits(t, "connected-include", onTun) {
			t.Errorf("connected-include: the included app's packet to %s over the tun is blocked", addr)
		}
	}
}

// Include mode with no included app is no rule at all: the policy is the plain
// connected one, so an empty keep-set never opens the machine.
func TestAppSplitFirewallIncludeModeWithNoAppIsNoRule(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	names := func(scenario string) []string {
		out := []string{}
		for _, f := range policy.filters[scenario] {
			out = append(out, f.name)
		}
		return out
	}
	if got, want := names("connected-include-empty"), names("connected"); !slices.Equal(got, want) {
		t.Errorf("Include mode with no app installs %v, want the connected policy %v", got, want)
	}
	packet := appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.1", 443)
	if policy.permits(t, "connected-include-empty", packet) {
		t.Errorf("Include mode with no app lets a program out around the tunnel")
	}
}

// The hosts the user routes locally go out directly in every state, the kill
// switch's included, for any program, at the addresses and networks the rules
// give (a network's host bits cleared); a name rule and text that does not
// parse add nothing, and the neighbors of a routed network stay held.
func TestAppSplitFirewallBypassHostsGoOutDirectly(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	routed := []string{"192.0.2.77", "203.0.113.136", "203.0.113.143", "2001:db8:5::1", "2001:db8:5:ffff::1"}
	held := []string{"192.0.2.76", "203.0.113.135", "203.0.113.144", "2001:db8:6::1", "198.51.100.7"}
	for _, scenario := range []string{"armed-exclude", "connecting-exclude", "connected-exclude",
		"connected-v4only-exclude", "armed-include", "connected-include", "persistent-armed-exclude"} {
		for _, addr := range routed {
			for _, app := range []string{localRoutesUnnamedAppPath, localRoutesOtherAppPath} {
				if !policy.permits(t, scenario, appSplitPacket(app, localRoutesPhysicalLuid, localRoutesTcp, addr, 443)) {
					t.Errorf("%s: %s, which the user routes locally, is blocked for %s", scenario, addr, app)
				}
			}
			if !policy.permits(t, scenario, appSplitInbound(localRoutesUnnamedAppPath, addr)) {
				t.Errorf("%s: a flow from %s, which the user routes locally, is blocked", scenario, addr)
			}
		}
		if strings.HasSuffix(scenario, "include") {
			continue
		}
		for _, addr := range held {
			if policy.permits(t, scenario, appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesTcp, addr, 443)) {
				t.Errorf("%s: %s, which no rule routes locally, leaves the physical interface", scenario, addr)
			}
		}
		// port 53 to a host routed locally is still the DNS sublayer's
		query := appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesUdp, "192.0.2.77", 53)
		if policy.permits(t, scenario, query) {
			t.Errorf("%s: DNS to 192.0.2.77 is permitted because the host is routed locally", scenario)
		}
	}
	// exactly the address rules, the network's host bits cleared: the name and
	// the prefix length out of range add nothing
	for name, want := range map[string][]string{
		"urnetwork-permit-bypass-hosts-v4-out": {"RemoteAddrV4 203.0.113.136/29", "RemoteAddrV4 192.0.2.77/32"},
		"urnetwork-permit-bypass-hosts-v4-in":  {"RemoteAddrV4 203.0.113.136/29", "RemoteAddrV4 192.0.2.77/32"},
		"urnetwork-permit-bypass-hosts-v6-out": {"RemoteAddrV6 2001:db8:5::/48"},
		"urnetwork-permit-bypass-hosts-v6-in":  {"RemoteAddrV6 2001:db8:5::/48"},
	} {
		f := policy.filter("connected-exclude", name)
		if f == nil {
			t.Errorf("connected-exclude: no %s", name)
			continue
		}
		got := []string{}
		for _, c := range f.conditions {
			prefix := c.v4
			if c.field == "RemoteAddrV6" {
				prefix = c.v6
			}
			got = append(got, c.field+" "+prefix.String())
		}
		if !slices.Equal(got, want) {
			t.Errorf("connected-exclude: %s permits %v, want %v", name, got, want)
		}
	}
	// the control: without rules the same hosts are held
	if policy.permits(t, "connected", appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.77", 443)) {
		t.Errorf("connected: 192.0.2.77 leaves the physical interface with no rule")
	}
}

// A bypassed app resolves natively and a tunneled one through the tunnel
// (owner decision 1, 2026-12-21), for the queries an app makes itself: in
// Exclude mode the excluded app's own queries reach any resolver; in Include
// mode every program's but the included app's do, and the included app's
// reach only the tunnel's resolver over the tun. Windows' shared DNS Client
// (svchost.exe) resolves for every program, so it never gets an excluded
// app's direct DNS, even when the user excludes its image, and in Include mode
// it is held to the tunnel's resolver while the tunnel is up and resolves
// natively with none.
func TestAppSplitFirewallDnsFollowsTheRules(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	resolvers := []string{"192.168.1.53", "198.51.100.53", "2001:db8::53"}
	query := func(app string, iface uint64, protocol uint8, resolver string) wfpPacket {
		return appSplitPacket(app, iface, protocol, resolver, 53)
	}
	for _, scenario := range []string{"armed-exclude", "connecting-exclude", "connected-exclude", "connected-v4only-exclude"} {
		for _, resolver := range resolvers {
			for _, protocol := range []uint8{localRoutesUdp, localRoutesTcp} {
				if !policy.permits(t, scenario, query(localRoutesExcludedAppPath, localRoutesPhysicalLuid, protocol, resolver)) {
					t.Errorf("%s: the excluded app's own DNS to %s is blocked", scenario, resolver)
				}
				for _, app := range []string{localRoutesUnnamedAppPath, localRoutesDnsClientPath} {
					if policy.permits(t, scenario, query(app, localRoutesPhysicalLuid, protocol, resolver)) {
						t.Errorf("%s: %s's DNS to %s is permitted around the tunnel", scenario, app, resolver)
					}
				}
			}
		}
	}
	for _, resolver := range resolvers {
		if policy.permits(t, "connected-exclude-dns-client", query(localRoutesDnsClientPath, localRoutesPhysicalLuid, localRoutesUdp, resolver)) {
			t.Errorf("connected-exclude-dns-client: the shared DNS Client, excluded, resolves at %s around the tunnel", resolver)
		}
	}
	for _, scenario := range []string{"armed-include", "connecting-include", "connected-include"} {
		for _, resolver := range resolvers {
			for _, protocol := range []uint8{localRoutesUdp, localRoutesTcp} {
				if !policy.permits(t, scenario, query(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, protocol, resolver)) {
					t.Errorf("%s: a program's own DNS to %s, not included, is blocked", scenario, resolver)
				}
				if policy.permits(t, scenario, query(localRoutesIncludedAppPath, localRoutesPhysicalLuid, protocol, resolver)) {
					t.Errorf("%s: the included app's own DNS to %s leaves around the tunnel", scenario, resolver)
				}
				dnsClient := policy.permits(t, scenario, query(localRoutesDnsClientPath, localRoutesPhysicalLuid, protocol, resolver))
				if want := scenario != "connected-include"; dnsClient != want {
					t.Errorf("%s: the shared DNS Client's query to %s permitted = %t, want %t", scenario, resolver, dnsClient, want)
				}
			}
		}
	}
	for _, app := range []string{localRoutesIncludedAppPath, localRoutesDnsClientPath} {
		for _, resolver := range []string{localRoutesTunnelResolverV4, localRoutesTunnelResolverV6} {
			if !policy.permits(t, "connected-include", query(app, localRoutesTunLuid, localRoutesUdp, resolver)) {
				t.Errorf("connected-include: %s's DNS to the tunnel's resolver %s over the tun is blocked", app, resolver)
			}
		}
		loopback := wfpPacket{protocol: localRoutesUdp, remote: netip.MustParseAddr("127.0.0.1"), remotePort: 53,
			iface: localRoutesPhysicalLuid, app: app, loopback: true}
		if !policy.permits(t, "connected-include", loopback) {
			t.Errorf("connected-include: %s's DNS to a local stub is blocked", app)
		}
	}
}

// IPv6 cannot leave around a tunnel that carries only IPv4 (owner,
// 2026-12-21): with a connected v4-only tunnel an ordinary program's public
// IPv6 is blocked off the tun, the LAN's IPv6 and neighbor discovery still
// pass, and an excluded app keeps its native IPv6, as it does on the other
// platforms. Before, a connected v4-only tunnel installed no IPv6 floor, so
// every program's IPv6 went out the physical interface around the tunnel.
func TestLocalRoutesV4OnlyTunnelKeepsIpv6Inside(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range []string{"connected-v4only", "connected-v4only-exclude"} {
		for _, addr := range []string{"2001:db8::1", "2001:db8:ffff::1"} {
			for _, protocol := range []uint8{localRoutesTcp, localRoutesUdp} {
				for _, app := range []string{localRoutesOtherAppPath, localRoutesUnnamedAppPath} {
					if policy.permits(t, scenario, appSplitPacket(app, localRoutesPhysicalLuid, protocol, addr, 443)) {
						t.Errorf("%s: %s's IPv6 to %s leaves around the IPv4-only tunnel", scenario, app, addr)
					}
				}
			}
		}
		for _, lan := range []string{"fe80::1", "fd00::1"} {
			if !policy.permits(t, scenario, appSplitPacket(localRoutesOtherAppPath, localRoutesPhysicalLuid, localRoutesTcp, lan, 445)) {
				t.Errorf("%s: the LAN's IPv6 %s is blocked", scenario, lan)
			}
		}
		solicit := wfpPacket{protocol: localRoutesIcmpV6, remote: netip.MustParseAddr("ff02::1:ff00:1"), localPort: 135,
			iface: localRoutesPhysicalLuid}
		if !policy.permits(t, scenario, solicit) {
			t.Errorf("%s: neighbor solicitation is blocked", scenario)
		}
	}
	if !policy.permits(t, "connected-v4only-exclude",
		appSplitPacket(localRoutesExcludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "2001:db8::1", 443)) {
		t.Errorf("connected-v4only-exclude: the excluded app's IPv6 is blocked")
	}
}

// Every filter that names a program the user chose is optional, so a program
// uninstalled since the rule was made costs only its own filters, and no other
// filter is: our own images, the shared DNS Client's hold and every
// unconditioned filter stay required, since leaving one of them out would
// change what the policy holds for every program.
func TestAppSplitFirewallOnlyTheUsersProgramsAreOptional(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	userApps := []string{localRoutesExcludedAppPath, localRoutesIncludedAppPath}
	for _, scenario := range []string{"armed-exclude", "connected-exclude", "connected-exclude-dns-client",
		"armed-include", "connected-include", "persistent-armed-exclude", "persistent-armed-include"} {
		optional := 0
		for _, f := range policy.filters[scenario] {
			names := []string{}
			for _, c := range f.conditions {
				if c.field == "AppId" {
					names = append(names, c.app)
				}
			}
			namesUserApp := len(names) == 1 && (slices.Contains(userApps, names[0]) ||
				scenario == "connected-exclude-dns-client" && names[0] == localRoutesDnsClientPath &&
					!strings.Contains(f.name, "dns-client"))
			if f.optional != namesUserApp {
				t.Errorf("%s: %s optional = %t, names %v", scenario, f.name, f.optional, names)
			}
			if f.optional {
				optional++
			}
		}
		if optional == 0 {
			t.Errorf("%s: no filter names the user's program", scenario)
		}
	}
}

// The rules reach the firewall in every state, from the controller's paths:
// BaseWfpConfig, which every state's policy starts from (the connecting
// watchdog's Armed and the persistent floor's included), reads the rules the
// service keeps; a start stores the rules it carries; a change from the app
// stores them and applies the policy in force again (Armed and Connected) and
// resets the connections it moves; the service reads its kept copy before
// anything arms; and a sign-out wipes them. Before, no split rule reached the
// firewall config at all.
func TestAppSplitFirewallRulesReachEveryState(t *testing.T) {
	source := tunnelControllerSource(t)
	base := DefinitionBody(t, "TunnelController.cpp", source, "WfpConfig TunnelController::BaseWfpConfig() const {")
	ProvideRequireOrder(t, "BaseWfpConfig", base, "const split::Rules rules = FirewallSplitRules();",
		"cfg.app_split_include_mode = rules.include_mode;")
	firewallRules := DefinitionBody(t, "TunnelController.cpp", source,
		"split::Rules TunnelController::FirewallSplitRules() const {")
	ProvideRequire(t, "FirewallSplitRules", firewallRules,
		"std::scoped_lock lock(splitRulesMutex_);",
		"return split::WithDescendants(splitRules_, splitDescendants_);")

	set := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::SetSplitTunnel(const proto::SetSplitTunnel& rules) {")
	ProvideRequireOrder(t, "SetSplitTunnel", set, "const split::Rules before = FirewallSplitRules();",
		"if (StoreSplitRules(next)) ApplySplitRulesLocked(before);")
	ProvideRequire(t, "SetSplitTunnel", set, "next.bypass_routes = rules.bypass_routes;",
		"next.include_mode = rules.allowlist_mode;", "next.app_paths = rules.excluded_app_paths;")

	applyRules := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::ApplySplitRulesLocked(const split::Rules& before) {")
	ProvideRequireOrder(t, "ApplySplitRulesLocked", applyRules,
		"(state == WfpState::Armed || state == WfpState::Connected) && !ApplyWfpLocked(state)",
		"split::ConnectionsToReset(")
	ProvideRequireOrder(t, "ApplySplitRulesLocked", applyRules,
		"split::ConnectionsToReset(", "split::ResetConnections(connections, moved)")

	start := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequire(t, "StartLocked", start, "rules.bypass_routes = config.bypass_routes;", "StoreSplitRules(rules);")

	constructor := DefinitionBody(t, "TunnelController.cpp", source, "TunnelController::TunnelController()")
	ProvideRequire(t, "TunnelController", constructor, "LoadSplitRules();")

	logout := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::Logout(")
	ProvideRequireOrder(t, "Logout", logout, "StopLocked(", "StoreSplitRules(split::Rules{});")

	control := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	if !strings.Contains(control, "reply.ok = tunnel_.SetSplitTunnel(request.get<proto::SetSplitTunnel>());") {
		t.Errorf("ControlServer.cpp no longer hands the whole set_split_tunnel request to the controller")
	}
}

// The negative controls: the policy as it was, built from WfpPolicy.cpp with
// the split rules' filters taken out (4c, 4d and 11b) and the IPv6 floor left
// off a connected v4-only tunnel. The tests above see each defect there: the
// excluded app and the hosts routed locally are blocked off the tun in every
// state, Include mode blocks every program it should let out, and every
// program's IPv6 leaves around the v4-only tunnel.
func TestAppSplitFirewallControlsSeeTheOldPolicy(t *testing.T) {
	t.Parallel()
	old, failed := buildLocalRoutesPolicyWith(RepositoryRoot(t), func(source string) string {
		source = strings.Replace(source, "for (const auto& route : cfg.bypass_routes) {",
			"for (const auto& route : std::vector<std::string>{}) {", 1)
		source = strings.Replace(source, "  for (const auto& path : cfg.app_split_paths) {\n    if (path.empty()) continue;\n    const char* name4",
			"  for (const auto& path : std::vector<std::wstring>{}) {\n    if (path.empty()) continue;\n    const char* name4", 1)
		source = strings.Replace(source, "  if (includeMode) {\n    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {",
			"  if (false) {\n    for (WfpLayer l : {WfpLayer::ConnectV4, WfpLayer::RecvAcceptV4}) {", 1)
		return strings.Replace(source, "const bool blockV6 = cfg.block_ipv6_off_tunnel || tunnelV6;",
			"const bool blockV6 = (cfg.block_ipv6_off_tunnel && !connected) || tunnelV6;", 1)
	})
	if old == nil {
		t.Fatal(failed)
	}
	for _, scenario := range []string{"armed-exclude", "connecting-exclude", "connected-exclude"} {
		if old.permits(t, scenario, appSplitPacket(localRoutesExcludedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.1", 443)) {
			t.Errorf("control %s: the old policy lets the excluded app out, so the tests cannot see the defect", scenario)
		}
		if old.permits(t, scenario, appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.77", 443)) {
			t.Errorf("control %s: the old policy lets a host routed locally out", scenario)
		}
	}
	if old.permits(t, "connected-include", appSplitPacket(localRoutesUnnamedAppPath, localRoutesPhysicalLuid, localRoutesTcp, "192.0.2.1", 443)) {
		t.Errorf("control connected-include: the old policy lets a program Include mode does not name out")
	}
	if !old.permits(t, "connected-v4only", appSplitPacket(localRoutesOtherAppPath, localRoutesPhysicalLuid, localRoutesTcp, "2001:db8::1", 443)) {
		t.Errorf("control connected-v4only: the old policy holds IPv6 too, so the test cannot see the leak")
	}
}
