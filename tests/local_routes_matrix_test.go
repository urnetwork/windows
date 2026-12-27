// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"net/netip"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The local destinations the tunnel leaves to the LAN, through the composed
// path the service runs (local_routes_harness_test.go): the route set
// NetworkConfig installs and the WFP policy of the state each mode runs in.
// Owner, 2026-12-05: the local network stays reachable in every mode, the
// shared address space included, and local discovery (mDNS and LLMNR to their
// groups) is allowed while NetBIOS and every resolver but the tunnel's stay
// blocked.

const (
	localRoutesTcp    uint8 = 6
	localRoutesUdp    uint8 = 17
	localRoutesIcmpV6 uint8 = 58
)

// One mode of the app, as the machine sees it: the firewall state the service
// runs in (TunnelController) and the capture routes it has installed
// (NetworkConfig::Apply: IPv4 with every tunnel, IPv6 with a dual-stack one).
type localRoutesMode struct {
	name     string
	scenario string
	routesV4 bool
	routesV6 bool
}

// Every mode. A capture session runs under the Connected policy whether the
// kill switch is on or off (the switch decides what happens when the tunnel
// drops). The split rules add no route, and lift only the programs and hosts
// they name through the policy (app_split_firewall_test.go), so an ordinary
// program sees the same policy with or without them. With no tunnel the kill
// switch holds the Armed policy, and Connecting while an attempt runs. With it
// off, while only providing, and before anyone signs in, nothing is installed
// (TestLocalRoutesNothingIsInstalledOutsideASession): Windows has no
// always-on VPN of its own, so "before sign-in" is a service with no session.
var localRoutesModes = []localRoutesMode{
	{name: "connected, kill switch off", scenario: "connected", routesV4: true, routesV6: true},
	{name: "connected, kill switch on", scenario: "connected", routesV4: true, routesV6: true},
	{name: "connected, per-app split tunnel", scenario: "connected-exclude", routesV4: true, routesV6: true},
	{name: "connected over an IPv4-only tunnel, per-app split tunnel", scenario: "connected-v4only-exclude",
		routesV4: true, routesV6: false},
	{name: "kill switch on, no tunnel, per-app split tunnel", scenario: "armed-exclude"},
	{name: "connected over an IPv4-only tunnel", scenario: "connected-v4only", routesV4: true, routesV6: false},
	{name: "kill switch on, no tunnel", scenario: "armed"},
	{name: "kill switch on, a connection attempt running", scenario: "connecting"},
	{name: "kill switch off, no tunnel", scenario: "off"},
	{name: "provide-only", scenario: "off"},
	{name: "before sign-in", scenario: "off"},
}

// One packet a test sends: a protocol, an address and its port.
type localRoutesProbe struct {
	protocol uint8
	addr     string
	port     uint16
}

// A probe in every local IPv4 range: a nas and a printer on the private
// networks, the router, the shared address space, a self-assigned peer, the
// cloud metadata address, the mdns and ssdp groups and the broadcast address.
var localRoutesLocalProbesV4 = []localRoutesProbe{
	{protocol: localRoutesTcp, addr: "10.0.0.1", port: 445},
	{protocol: localRoutesTcp, addr: "172.16.0.1", port: 445},
	{protocol: localRoutesTcp, addr: "172.31.255.254", port: 631},
	{protocol: localRoutesTcp, addr: "192.168.1.1", port: 80},
	{protocol: localRoutesTcp, addr: "100.64.0.1", port: 443},
	{protocol: localRoutesUdp, addr: "100.127.255.254", port: 443},
	{protocol: localRoutesTcp, addr: "169.254.1.1", port: 445},
	{protocol: localRoutesTcp, addr: "169.254.169.254", port: 80},
	{protocol: localRoutesUdp, addr: "224.0.0.251", port: 5353},
	{protocol: localRoutesUdp, addr: "239.255.255.250", port: 1900},
	{protocol: localRoutesUdp, addr: "255.255.255.255", port: 9},
}

// A probe in every local IPv6 range: a link-local and a unique local host, and
// the mdns and ssdp groups.
var localRoutesLocalProbesV6 = []localRoutesProbe{
	{protocol: localRoutesTcp, addr: "fe80::1", port: 445},
	{protocol: localRoutesTcp, addr: "fd00::1", port: 445},
	{protocol: localRoutesUdp, addr: "ff02::fb", port: 5353},
	{protocol: localRoutesUdp, addr: "ff02::c", port: 1900},
}

// Public destinations (documentation addresses): what the default route takes.
var localRoutesPublicProbes = []localRoutesProbe{
	{protocol: localRoutesTcp, addr: "192.0.2.1", port: 443},
	{protocol: localRoutesTcp, addr: "198.51.100.1", port: 443},
	{protocol: localRoutesUdp, addr: "203.0.113.1", port: 443},
	{protocol: localRoutesTcp, addr: "2001:db8::1", port: 443},
}

// The local discovery packets (owner decision, 2026-12-05).
var localRoutesDiscoveryProbes = []localRoutesProbe{
	{protocol: localRoutesUdp, addr: "224.0.0.251", port: 5353},
	{protocol: localRoutesUdp, addr: "224.0.0.252", port: 5355},
	{protocol: localRoutesUdp, addr: "ff02::fb", port: 5353},
	{protocol: localRoutesUdp, addr: "ff02::1:3", port: 5355},
}

// The states that install a policy.
var localRoutesFlooredScenarios = []string{"armed", "connecting", "connected", "connected-v4only"}

// An outbound packet from an ordinary program, out of the interface the route
// table picks for its destination in a mode.
func (self *localRoutesPolicy) outbound(mode localRoutesMode, probe localRoutesProbe) wfpPacket {
	addr := netip.MustParseAddr(probe.addr)
	iface := localRoutesPhysicalLuid
	if self.captured(addr, mode.routesV4, mode.routesV6) {
		iface = localRoutesTunLuid
	}
	return wfpPacket{protocol: probe.protocol, remote: addr, remotePort: probe.port, iface: iface, app: localRoutesOtherAppPath}
}

// The same packet out of the physical adapter whatever the routes say: a
// program that binds its socket there, around the tunnel.
func localRoutesPhysical(probe localRoutesProbe) wfpPacket {
	return wfpPacket{protocol: probe.protocol, remote: netip.MustParseAddr(probe.addr), remotePort: probe.port,
		iface: localRoutesPhysicalLuid, app: localRoutesOtherAppPath}
}

// The full matrix: every mode, both families, a probe in every local range,
// public destinations and the DNS. In every mode the local destinations of
// both families are off the tunnel and reachable on the LAN; while a tunnel is
// up the default route takes every public destination into it and nothing
// public leaves the physical adapter; and DNS goes to the tunnel's resolver
// over the tun and nowhere else.
func TestLocalRoutesMatrix(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, mode := range localRoutesModes {
		state := policy.states[mode.scenario]
		floored := mode.scenario != "off"
		tunnelUp := mode.routesV4
		// every policy floors IPv6, a v4-only tunnel's included (owner,
		// 2026-12-21: IPv6 inside the tunnel); before, a connected v4-only
		// tunnel left public IPv6 on the physical adapter
		floorV6 := floored

		for _, probe := range localRoutesLocalProbesV4 {
			addr := netip.MustParseAddr(probe.addr)
			if policy.captured(addr, mode.routesV4, mode.routesV6) {
				t.Errorf("%s: local %s is captured by the tun's routes", mode.name, probe.addr)
			}
			if !policy.permits(t, mode.scenario, policy.outbound(mode, probe)) {
				t.Errorf("%s (%s): local %s port %d is blocked on the LAN", mode.name, state, probe.addr, probe.port)
			}
			if !addr.IsMulticast() && addr != netip.MustParseAddr("255.255.255.255") {
				answer := wfpPacket{inbound: true, protocol: probe.protocol, remote: addr, localPort: 50000,
					remotePort: probe.port, iface: localRoutesPhysicalLuid, app: localRoutesOtherAppPath}
				if !policy.permits(t, mode.scenario, answer) {
					t.Errorf("%s (%s): a flow from local %s is blocked on the LAN", mode.name, state, probe.addr)
				}
			}
		}
		for _, probe := range localRoutesLocalProbesV6 {
			addr := netip.MustParseAddr(probe.addr)
			if policy.captured(addr, mode.routesV4, mode.routesV6) {
				t.Errorf("%s: local %s is captured by the tun's routes", mode.name, probe.addr)
			}
			if !policy.permits(t, mode.scenario, policy.outbound(mode, probe)) {
				t.Errorf("%s (%s): local %s port %d is blocked on the LAN", mode.name, state, probe.addr, probe.port)
			}
			if !addr.IsMulticast() {
				answer := wfpPacket{inbound: true, protocol: probe.protocol, remote: addr, localPort: 50000,
					remotePort: probe.port, iface: localRoutesPhysicalLuid, app: localRoutesOtherAppPath}
				if !policy.permits(t, mode.scenario, answer) {
					t.Errorf("%s (%s): a flow from local %s is blocked on the LAN", mode.name, state, probe.addr)
				}
			}
		}

		for _, probe := range localRoutesPublicProbes {
			addr := netip.MustParseAddr(probe.addr)
			routes := mode.routesV4
			if addr.Is6() {
				routes = mode.routesV6
			}
			captured := policy.captured(addr, mode.routesV4, mode.routesV6)
			if captured != routes {
				t.Errorf("%s: public %s captured = %t, want %t", mode.name, probe.addr, captured, routes)
			}
			familyFloored := floored && (addr.Is4() || floorV6)
			// into the tunnel while one is up; with no tunnel, held by the
			// kill switch or, with nothing installed, on the network as without
			// the app
			want := captured || !familyFloored
			if got := policy.permits(t, mode.scenario, policy.outbound(mode, probe)); got != want {
				t.Errorf("%s (%s): public %s permitted = %t, want %t", mode.name, state, probe.addr, got, want)
			}
			// nothing public leaves the physical adapter while a policy holds it
			if familyFloored && policy.permits(t, mode.scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s (%s): public %s leaves the physical adapter around the tunnel", mode.name, state, probe.addr)
			}
		}

		if !tunnelUp {
			continue
		}
		resolvers := []string{localRoutesTunnelResolverV4}
		if mode.routesV6 {
			resolvers = append(resolvers, localRoutesTunnelResolverV6)
		}
		for _, resolver := range resolvers {
			for _, protocol := range []uint8{localRoutesUdp, localRoutesTcp} {
				probe := localRoutesProbe{protocol: protocol, addr: resolver, port: 53}
				if !policy.captured(netip.MustParseAddr(resolver), mode.routesV4, mode.routesV6) {
					t.Errorf("%s: the tunnel resolver %s is not captured, so DNS would leave the tunnel", mode.name, resolver)
				}
				if !policy.permits(t, mode.scenario, policy.outbound(mode, probe)) {
					t.Errorf("%s (%s): DNS to the tunnel resolver %s over the tun is blocked", mode.name, state, resolver)
				}
				if policy.permits(t, mode.scenario, localRoutesPhysical(probe)) {
					t.Errorf("%s (%s): DNS to the tunnel resolver %s is permitted off the tun", mode.name, state, resolver)
				}
			}
		}
	}
}

// Link-local (169.254.0.0/16), multicast (224.0.0.0/4) and the limited
// broadcast address stay off the tunnel. Before the sdk's list the bypass table
// held only the three private networks, so the capture routes took all three:
// a self-assigned link, mdns, ssdp and broadcast went into the tun.
func TestLocalRoutesLinkLocalMulticastAndBroadcastAreNotCaptured(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, addr := range []string{
		"169.254.0.1", "169.254.1.1", "169.254.169.254", "169.254.255.255",
		"224.0.0.1", "224.0.0.251", "224.0.0.252", "239.255.255.250", "239.255.255.255",
		"255.255.255.255",
	} {
		if policy.captured(netip.MustParseAddr(addr), true, true) {
			t.Errorf("%s is captured by the tun's routes", addr)
		}
	}
}

// No capture route spans a local destination. Before, the complement of the
// private networks alone ended in one prefix, 224.0.0.0/3, which took every
// multicast group and the broadcast address into the tun with the reserved
// 240.0.0.0/4; the reserved space but the broadcast address stays captured.
func TestLocalRoutesNoCaptureRouteSpansMulticastOrBroadcast(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, local := range []string{"169.254.0.0/16", "224.0.0.0/4", "255.255.255.255/32"} {
		localPrefix := netip.MustParsePrefix(local)
		for _, prefix := range policy.captureV4 {
			if prefix.Overlaps(localPrefix) {
				t.Errorf("capture route %v spans %v", prefix, localPrefix)
			}
		}
	}
	for _, addr := range []string{"240.0.0.1", "254.255.255.255", "255.255.255.254"} {
		if !policy.captured(netip.MustParseAddr(addr), true, true) {
			t.Errorf("reserved %s is not captured", addr)
		}
	}
}

// The firewall's LAN permit is the bypass table, prefix for prefix, in every
// state that installs a policy, at both ALE layers, so it lets through exactly
// what the routes leave to the LAN. Before, the table was the three private
// networks, so the kill switch's policy blocked link-local, multicast and
// broadcast even where the routes left them to the LAN.
func TestLocalRoutesFirewallLanPermitIsTheBypassTableInEveryState(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range localRoutesFlooredScenarios {
		for _, name := range []string{"urnetwork-permit-lan-out", "urnetwork-permit-lan-in"} {
			lan := policy.filter(scenario, name)
			if lan == nil {
				t.Errorf("%s: no %s", scenario, name)
				continue
			}
			prefixes := []string{}
			for _, c := range lan.conditions {
				if c.field != "RemoteAddrV4" {
					t.Errorf("%s: %s conditions on %s", scenario, name, c.field)
					continue
				}
				prefixes = append(prefixes, c.v4.String())
			}
			if !slices.Equal(prefixes, WantLocalBypassV4) {
				t.Errorf("%s: %s permits %v, want the bypass table %v", scenario, name, prefixes, WantLocalBypassV4)
			}
		}
	}
}

// The shared address space 100.64.0.0/10 (RFC 6598) bypasses the tunnel in
// every mode: the Cure53 audit found the tunnel capturing it, and the owner
// decided on 2026-12-05 that it must bypass, as a carrier's nat and the other
// overlay vpns on the machine live there. Before, the bypass table left it
// out, so the capture routes took it and the kill switch's policy blocked it.
// Its neighbors are public and stay captured.
func TestLocalRoutesSharedAddressSpaceBypassesTheTunnel(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, addr := range []string{"100.64.0.1", "100.100.100.100", "100.127.255.254"} {
		if policy.captured(netip.MustParseAddr(addr), true, true) {
			t.Errorf("%s is captured by the tun's routes", addr)
		}
		for _, scenario := range localRoutesFlooredScenarios {
			probe := localRoutesProbe{protocol: localRoutesTcp, addr: addr, port: 443}
			if !policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: %s is blocked on the physical adapter", scenario, addr)
			}
		}
	}
	for _, addr := range []string{"100.63.255.255", "100.128.0.0"} {
		if !policy.captured(netip.MustParseAddr(addr), true, true) {
			t.Errorf("%s, beside the shared address space, is not captured", addr)
		}
	}
}

// Local discovery reaches the LAN in every state, the kill switch included,
// as on iOS, macOS and Android (owner decision, 2026-12-05: allow local
// discovery): mDNS to 224.0.0.251 and ff02::fb and LLMNR to 224.0.0.252 and
// ff02::1:3 leave the physical adapter, and the answers of the LAN's peers come
// back. Before, the DNS sublayer blocked both ports in every state, and the
// IPv6 floor blocked the IPv6 half with the kill switch on and no tunnel.
func TestLocalDiscoveryReachesTheLanInEveryState(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	modes := map[string]localRoutesMode{}
	for _, mode := range localRoutesModes {
		modes[mode.scenario] = mode
	}
	for _, scenario := range localRoutesFlooredScenarios {
		mode := modes[scenario]
		for _, probe := range localRoutesDiscoveryProbes {
			packet := policy.outbound(mode, probe)
			if packet.iface != localRoutesPhysicalLuid {
				t.Errorf("%s: discovery to %s is routed into the tun", scenario, probe.addr)
			}
			if !policy.permits(t, scenario, packet) {
				t.Errorf("%s: discovery to %s port %d is blocked on the LAN", scenario, probe.addr, probe.port)
			}
		}
		// the answers: mdns to its own port, llmnr from the responder's
		answers := []wfpPacket{
			{inbound: true, protocol: localRoutesUdp, remote: netip.MustParseAddr("192.168.1.20"), remotePort: 5353, localPort: 5353},
			{inbound: true, protocol: localRoutesUdp, remote: netip.MustParseAddr("192.168.1.20"), remotePort: 5355, localPort: 50000},
			{inbound: true, protocol: localRoutesUdp, remote: netip.MustParseAddr("fe80::20"), remotePort: 5353, localPort: 5353},
			{inbound: true, protocol: localRoutesUdp, remote: netip.MustParseAddr("fe80::20"), remotePort: 5355, localPort: 50000},
		}
		for _, answer := range answers {
			answer.iface = localRoutesPhysicalLuid
			answer.app = localRoutesOtherAppPath
			if !policy.permits(t, scenario, answer) {
				t.Errorf("%s: a discovery answer from %s port %d is blocked", scenario, answer.remote, answer.remotePort)
			}
		}
	}
}

// Ordinary DNS still goes only to the tunnel's resolver: with local discovery
// open, a query to any other resolver (the router, a public one, either
// family) and a unicast query to a host's mDNS or LLMNR port stay blocked in
// every state with a policy. The one exception is the bootstrap window: while
// a connection attempt runs, the host's own resolver is permitted for it
// (WfpPolicy.cpp filter 9b), and nothing else is. The stood-down policy of a
// host with no resolver at all is the control: there the same queries pass, so
// this test sees the block.
func TestLocalDiscoveryKeepsUnicastDnsOnTheTunnel(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	queries := []localRoutesProbe{}
	for _, resolver := range []string{localRoutesHostResolverV4, "192.168.1.53", "198.51.100.53", "fe80::1", "fd00::53", "2001:db8::53"} {
		queries = append(queries,
			localRoutesProbe{protocol: localRoutesUdp, addr: resolver, port: 53},
			localRoutesProbe{protocol: localRoutesTcp, addr: resolver, port: 53})
	}
	unicastNames := []localRoutesProbe{
		{protocol: localRoutesUdp, addr: "192.168.1.20", port: 5353},
		{protocol: localRoutesUdp, addr: "192.168.1.20", port: 5355},
		{protocol: localRoutesTcp, addr: "192.168.1.20", port: 5355},
		{protocol: localRoutesUdp, addr: "fe80::20", port: 5353},
		{protocol: localRoutesUdp, addr: "fe80::20", port: 5355},
	}
	for _, scenario := range localRoutesFlooredScenarios {
		for _, query := range append(slices.Clone(queries), unicastNames...) {
			want := scenario == "connecting" && query.addr == localRoutesHostResolverV4 && query.port == 53
			if got := policy.permits(t, scenario, localRoutesPhysical(query)); got != want {
				t.Errorf("%s: %s port %d permitted = %t, want %t", scenario, query.addr, query.port, got, want)
			}
		}
	}
	if !policy.permits(t, "connecting-stand-down", localRoutesPhysical(localRoutesProbe{protocol: localRoutesUdp, addr: "198.51.100.53", port: 53})) {
		t.Errorf("the stood-down policy blocks a query too, so this test cannot see the port-53 block")
	}
}

// NetBIOS stays blocked in every state with a policy, to a lan host and to the
// broadcast addresses, with local discovery open. The policy built without the
// name-resolution blocks is the control: there NetBIOS passes, so this test
// sees the block.
func TestLocalDiscoveryKeepsNetbiosBlocked(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	netbios := []localRoutesProbe{
		{protocol: localRoutesUdp, addr: "192.168.1.20", port: 137},
		{protocol: localRoutesUdp, addr: "192.168.1.255", port: 137},
		{protocol: localRoutesUdp, addr: "255.255.255.255", port: 138},
		{protocol: localRoutesTcp, addr: "192.168.1.20", port: 139},
		{protocol: localRoutesUdp, addr: "fe80::20", port: 137},
	}
	for _, scenario := range localRoutesFlooredScenarios {
		for _, probe := range netbios {
			if policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: NetBIOS to %s port %d is permitted", scenario, probe.addr, probe.port)
			}
		}
	}
	if !policy.permits(t, "connected-names-open", localRoutesPhysical(netbios[0])) {
		t.Errorf("the policy without name-resolution blocks blocks NetBIOS too, so this test cannot see the block")
	}
}

// With the kill switch on and no tunnel (Armed, and Connecting while an attempt
// runs) the LAN's IPv6 is reachable as its IPv4 is: a link-local or unique
// local host, the other multicast groups and their flows back (owner decision,
// 2026-12-05, Question 50: allow local IPv6 too). Before, the v6 LAN permit
// (filter 4b) existed only for a connected dual-stack tunnel, so in these
// states the IPv6 floor blocked the LAN but for neighbor discovery, DHCPv6 and
// local discovery. The internet's IPv6 stays blocked by the floor, and the DNS
// sublayer keeps blocking DNS to a LAN resolver and NetBIOS
// (TestLocalDiscoveryKeepsUnicastDnsOnTheTunnel,
// TestLocalDiscoveryKeepsNetbiosBlocked).
func TestLocalRoutesKillSwitchWithoutATunnelReachesLocalIpv6(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range []string{"armed", "connecting"} {
		// the v6 LAN permit is the v6 table, prefix for prefix, at both layers
		for _, name := range []string{"urnetwork-permit-lan-v6-out", "urnetwork-permit-lan-v6-in"} {
			lan := policy.filter(scenario, name)
			if lan == nil {
				t.Errorf("%s: no %s", scenario, name)
				continue
			}
			prefixes := []string{}
			for _, c := range lan.conditions {
				prefixes = append(prefixes, c.field+" "+c.v6.String())
			}
			want := []string{}
			for _, prefix := range WantLocalBypassV6 {
				want = append(want, "RemoteAddrV6 "+prefix)
			}
			if !slices.Equal(prefixes, want) {
				t.Errorf("%s: %s permits %v, want %v", scenario, name, prefixes, want)
			}
		}
		for _, probe := range []localRoutesProbe{
			{protocol: localRoutesTcp, addr: "fe80::1", port: 445},
			{protocol: localRoutesTcp, addr: "fd00::1", port: 445},
			{protocol: localRoutesUdp, addr: "fdff:ffff::1", port: 631},
			{protocol: localRoutesUdp, addr: "ff02::c", port: 1900},
		} {
			if !policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: local IPv6 %s port %d is blocked", scenario, probe.addr, probe.port)
			}
		}
		for _, peer := range []string{"fe80::20", "fd00::20"} {
			answer := wfpPacket{inbound: true, protocol: localRoutesTcp, remote: netip.MustParseAddr(peer), remotePort: 50000,
				localPort: 445, iface: localRoutesPhysicalLuid, app: localRoutesOtherAppPath}
			if !policy.permits(t, scenario, answer) {
				t.Errorf("%s: a flow from local IPv6 %s is blocked", scenario, peer)
			}
		}
		// the control: the internet's IPv6 stays behind the floor
		for _, probe := range []localRoutesProbe{
			{protocol: localRoutesTcp, addr: "2001:db8::1", port: 443},
			{protocol: localRoutesUdp, addr: "2001:db8:ffff::1", port: 443},
		} {
			if policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: public IPv6 %s port %d is permitted", scenario, probe.addr, probe.port)
			}
		}
		// neighbor discovery: a solicitation to a solicited-node group
		solicit := wfpPacket{protocol: localRoutesIcmpV6, remote: netip.MustParseAddr("ff02::1:ff00:1"), localPort: 135,
			iface: localRoutesPhysicalLuid}
		if !policy.permits(t, scenario, solicit) {
			t.Errorf("%s: neighbor solicitation is blocked", scenario)
		}
	}
}

// The kill switch with no tunnel (Armed, and Connecting while an attempt runs)
// resolves only for our own images, as the Linux daemon's armed floor does
// (owner, 2026-12-05, Question 49): an ordinary program's DNS to a LAN
// resolver and its NetBIOS are blocked while local discovery passes, and the
// service's own DNS (filter 9, matched by its image) and its API connections
// (filter 1) pass; the app's are TestLocalRoutesTheAppIsNeverHeld's. The same packets from an ordinary program are the control: they are
// blocked, so the permits are the service's identity and not the destination.
// Connecting's window for the host's own resolver (filter 9b) is the one
// documented exception, and only that resolver.
func TestLocalRoutesKillSwitchWithoutATunnelResolvesOnlyForTheService(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	service := func(probe localRoutesProbe) wfpPacket {
		packet := localRoutesPhysical(probe)
		packet.app = localRoutesServicePath
		return packet
	}
	for _, scenario := range []string{"armed", "connecting"} {
		for _, protocol := range []uint8{localRoutesUdp, localRoutesTcp} {
			// a resolver on the LAN that is not the host's own
			lanResolver := localRoutesProbe{protocol: protocol, addr: "192.168.1.53", port: 53}
			if policy.permits(t, scenario, localRoutesPhysical(lanResolver)) {
				t.Errorf("%s: a program's DNS to the LAN resolver %s is permitted", scenario, lanResolver.addr)
			}
			hostResolver := localRoutesProbe{protocol: protocol, addr: localRoutesHostResolverV4, port: 53}
			if got, want := policy.permits(t, scenario, localRoutesPhysical(hostResolver)), scenario == "connecting"; got != want {
				t.Errorf("%s: a program's DNS to the host's resolver permitted = %t, want %t", scenario, got, want)
			}
			for _, resolver := range []string{"198.51.100.53", "2001:db8::53"} {
				query := localRoutesProbe{protocol: protocol, addr: resolver, port: 53}
				if !policy.permits(t, scenario, service(query)) {
					t.Errorf("%s: the service's DNS to %s is blocked", scenario, resolver)
				}
				if policy.permits(t, scenario, localRoutesPhysical(query)) {
					t.Errorf("%s: a program's DNS to %s is permitted", scenario, resolver)
				}
			}
		}
		for _, platform := range []string{"192.0.2.10", "2001:db8::10"} {
			connect := localRoutesProbe{protocol: localRoutesTcp, addr: platform, port: 443}
			if !policy.permits(t, scenario, service(connect)) {
				t.Errorf("%s: the service's connection to %s is blocked", scenario, platform)
			}
			if policy.permits(t, scenario, localRoutesPhysical(connect)) {
				t.Errorf("%s: a program's connection to %s is permitted", scenario, platform)
			}
		}
		for _, probe := range []localRoutesProbe{
			{protocol: localRoutesUdp, addr: "192.168.1.20", port: 137},
			{protocol: localRoutesTcp, addr: "192.168.1.20", port: 139},
		} {
			if policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: NetBIOS to %s port %d is permitted", scenario, probe.addr, probe.port)
			}
		}
		for _, probe := range localRoutesDiscoveryProbes {
			if !policy.permits(t, scenario, localRoutesPhysical(probe)) {
				t.Errorf("%s: discovery to %s is blocked", scenario, probe.addr)
			}
		}
	}
}

// The app's own API and connect calls are never held (P20, owner 2026-12-15,
// "Permit the app's API calls"; connect/CODESTYLE.md "Operator services are
// excluded from the tunnel"): in every state with a policy, the kill switch's
// Armed included, the exact URnetwork.exe image reaches the platform on the
// physical interface and its in-process resolver's queries pass. The same
// packets from any other program are the control: held, so the permit is the
// app's identity and not the destination.
func TestLocalRoutesTheAppIsNeverHeld(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	app := func(probe localRoutesProbe) wfpPacket {
		packet := localRoutesPhysical(probe)
		packet.app = localRoutesAppPath
		return packet
	}
	for _, scenario := range []string{"armed", "connecting", "connected"} {
		for _, platform := range []string{"192.0.2.10", "2001:db8::10"} {
			connect := localRoutesProbe{protocol: localRoutesTcp, addr: platform, port: 443}
			if !policy.permits(t, scenario, app(connect)) {
				t.Errorf("%s: the app's connection to %s is blocked", scenario, platform)
			}
			if policy.permits(t, scenario, localRoutesPhysical(connect)) {
				t.Errorf("%s: a program's connection to %s is permitted", scenario, platform)
			}
		}
		for _, protocol := range []uint8{localRoutesUdp, localRoutesTcp} {
			for _, resolver := range []string{"198.51.100.53", "2001:db8::53"} {
				query := localRoutesProbe{protocol: protocol, addr: resolver, port: 53}
				if !policy.permits(t, scenario, app(query)) {
					t.Errorf("%s: the app's DNS to %s is blocked", scenario, resolver)
				}
				if policy.permits(t, scenario, localRoutesPhysical(query)) {
					t.Errorf("%s: a program's DNS to %s is permitted", scenario, resolver)
				}
			}
		}
	}
	// with no policy there is nothing to hold it: Off installs no filter
	if filters := policy.filters["off"]; len(filters) != 0 {
		t.Errorf("off: %d filters, want none", len(filters))
	}
}

// The firewall configs the harness builds are the ones the controller hands
// BuildFilterSet in each state: BaseWfpConfig everywhere, the user's split
// rules included (app_split_firewall_test.go), the host's resolvers only while
// connecting, the tun, its resolvers and its IPv6 only while connected.
// Nothing about the split tunnel reaches the route set: the routes are
// NetPolicy.h's capture sets and nothing else.
func TestLocalRoutesFirewallConfigIsTheControllers(t *testing.T) {
	source := tunnelControllerSource(t)
	base := DefinitionBody(t, "TunnelController.cpp", source, "WfpConfig TunnelController::BaseWfpConfig() const {")
	apply := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::ApplyWfpLocked(WfpState state) {")
	assignment := regexp.MustCompile(`cfg\.([a-z_0-9]+)\s*=\s*([^;]*);`)
	assigned := func(body string) []string {
		out := []string{}
		for _, match := range assignment.FindAllStringSubmatch(body, -1) {
			out = append(out, match[1]+" = "+strings.Join(strings.Fields(match[2]), " "))
		}
		return out
	}
	wantBase := []string{
		"allow_lan = true",
		"block_ipv6_off_tunnel = true",
		"service_image_path = ServiceImagePath()",
		"app_image_path = AppImagePath()",
		"app_split_include_mode = rules.include_mode",
		"app_split_paths = WidePaths(rules.app_paths)",
		"bypass_routes = rules.bypass_routes",
		"dns_client_image_path = DnsClientImagePath()",
		// the network's own routes (network_routes_test.go)
		"network_routes = HeldNetworkRoutes()",
	}
	if got := assigned(base); !slices.Equal(got, wantBase) {
		t.Errorf("BaseWfpConfig sets %v, want %v", got, wantBase)
	}
	wantApply := []string{
		"tun_luid = (state == WfpState::Connected && adapter_) ? adapter_->Luid().Value : 0",
		"tunnel_resolvers_v4 = state == WfpState::Connected ? appliedResolvers_ : std::vector<std::string>{}",
		"tunnel_ipv6 = state == WfpState::Connected && netConfig_ != nullptr && netConfig_->AppliedIpv6()",
		"tunnel_resolvers_v6 = cfg.tunnel_ipv6 ? appliedResolversV6_ : std::vector<std::string>{}",
		"host_resolvers_v4 = NetworkConfig::HostResolversV4(adapter_ ? adapter_->Luid() : NET_LUID{})",
	}
	if got := assigned(apply); !slices.Equal(got, wantApply) {
		t.Errorf("ApplyWfpLocked sets %v, want %v", got, wantApply)
	}
	if !strings.Contains(apply, "WfpConfig cfg = BaseWfpConfig();") ||
		!strings.Contains(apply, "if (state == WfpState::Connecting) {\n    cfg.host_resolvers_v4") {
		t.Errorf("ApplyWfpLocked no longer starts from BaseWfpConfig and reads the host's resolvers only while connecting")
	}
	if !strings.Contains(base, "const split::Rules rules = FirewallSplitRules();") {
		t.Errorf("BaseWfpConfig no longer reads the split rules the firewall enforces")
	}
	if strings.Contains(apply, "split") || strings.Contains(apply, "Split") {
		t.Errorf("ApplyWfpLocked reads the split rules beside BaseWfpConfig")
	}

	network := StripComments(ReadServiceSource(t, "NetworkConfig.cpp"))
	for _, want := range []string{
		"constexpr const auto& kIncludedV4Routes = net::kTunCaptureV4;",
		"constexpr const auto& kIncludedV6Routes = net::kTunCaptureV6;",
		"for (const auto& r : kIncludedV4Routes) {\n    routesOk = routesOk && AddTunRoute(tunLuid_, r.network, r.prefix);",
		"if (settings.HasIpv6()) {\n    for (const auto& r : kIncludedV6Routes) {\n      routesOk = routesOk && AddTunRoute6(tunLuid_, r);",
	} {
		if !strings.Contains(network, want) {
			t.Errorf("NetworkConfig.cpp no longer installs the capture set as %q", want)
		}
	}
	if strings.Contains(network, "plit") {
		t.Errorf("NetworkConfig.cpp reads the split tunnel")
	}
}

// A policy and the capture routes exist only around a session or the kill
// switch: the firewall is applied only from the session's paths (a start, the
// bring-up, the teardown, the kill switch toggled, the connecting watchdog, a
// self-initiated teardown's lock-free floor, a connect waiting on its balance
// read: HoldForStartGate, owner 2026-12-18) and from the kept kill switch at
// service start (lockdown, owner decision 2026-12-16), and NetworkConfig, which
// installs the routes, is built only by the bring-up. So with the kill switch
// off and no tunnel, while only providing
// (TestProvideWiringProviderTouchesNoMachineState) and before a sign-in, the
// machine's network is untouched.
func TestLocalRoutesNothingIsInstalledOutsideASession(t *testing.T) {
	source := tunnelControllerSource(t)
	definition := regexp.MustCompile(`(?m)^(?:[^\s/#][^\n;]*?)?TunnelController::(~?[A-Za-z]+)\(`)
	call := regexp.MustCompile(`ApplyWfpLocked\(WfpState::([A-Za-z]+)\)|wfp_\.Apply\(WfpState::([A-Za-z]+)`)
	definitions := definition.FindAllStringSubmatchIndex(source, -1)
	callers := map[string][]string{}
	for i, match := range definitions {
		end := len(source)
		if i+1 < len(definitions) {
			end = definitions[i+1][0]
		}
		name := source[match[2]:match[3]]
		for _, c := range call.FindAllStringSubmatch(source[match[0]:end], -1) {
			callers[name] = append(callers[name], c[1]+c[2])
		}
	}
	want := map[string][]string{
		"ArmConnectingWatchdogLocked": {"Armed"},
		"StartLocked":                 {"Connecting"},
		"BringUpTunnelLocked":         {"Connecting", "Connected"},
		"RevertMachineStateLocked":    {"Off", "Armed", "Armed", "Armed", "Armed", "Off"},
		"HoldFloorOnEscape":           {"Armed"},
		"RestoreKillSwitchFloor":      {"Armed"},
		"ReleaseOrphanedHold":         {"Armed", "Off"},
		"SetKillSwitch":               {"Off", "Armed", "Connected"},
		"HoldForStartGate":            {"Armed"},
	}
	for name, states := range callers {
		if !slices.Equal(states, want[name]) {
			t.Errorf("TunnelController::%s applies %v, want %v", name, states, want[name])
		}
	}
	for name := range want {
		if _, ok := callers[name]; !ok {
			t.Errorf("TunnelController::%s no longer applies the firewall; update this contract", name)
		}
	}
	if strings.Count(source, "std::make_unique<NetworkConfig>") != 1 ||
		!strings.Contains(DefinitionBody(t, "TunnelController.cpp", source, "CaptureResult TunnelController::BringUpTunnelLocked("),
			"std::make_unique<NetworkConfig>") {
		t.Errorf("NetworkConfig is built outside the bring-up")
	}
}
