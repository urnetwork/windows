// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"net/netip"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

// The network's own routes: the addresses of a person's other devices, which lie in the ranges the tunnel leaves out.
// The C++ spec decides which prefixes are taken and what a changed list does; the firewall's half is asked of the real
// BuildFilterSet through the local routes harness; the wiring is held in the sources.

// Compiles and runs app/tools/network-routes-tests.cpp, against a copy of NetworkRoutes.h that mutate rewrote when it is
// set: a negative control.
func runNetworkRoutesSpec(t *testing.T, mutate func(string) string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the network routes tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	serviceDir := filepath.Join(root, "app", "src", "Service")
	dir := t.TempDir()
	includes := []string{"-I" + serviceDir}
	if mutate != nil {
		source := ReadServiceSource(t, "NetworkRoutes.h")
		changed := mutate(source)
		if changed == source {
			t.Fatal("the negative control did not change NetworkRoutes.h")
		}
		if err := os.WriteFile(filepath.Join(dir, "NetworkRoutes.h"), []byte(changed), 0600); err != nil {
			t.Fatal(err)
		}
		includes = append([]string{"-I" + dir}, includes...)
	}
	program := filepath.Join(dir, "network-routes-tests")
	args := append([]string{"-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror"}, includes...)
	args = append(args, filepath.Join(root, "app", "tools", "network-routes-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build the network routes spec: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	return string(output), err
}

func TestNetworkRoutesSpec(t *testing.T) {
	t.Parallel()
	if output, err := runNetworkRoutesSpec(t, nil); err != nil {
		t.Fatalf("network routes: %v\n%s", err, output)
	}
}

func TestNetworkRoutesSpecNoticesALostRefusal(t *testing.T) {
	t.Parallel()
	for name, change := range map[string][2]string{
		"the tun's own address": {"if (Contains(p, address)) return RouteRefusal::CoversTunnel;", "(void)address;"},
		"a default route":       {"if (p.prefix == 0) return RouteRefusal::Default;", ""},
		"a capture route":       {"== kTunCaptureV4.end()) out.v4.push_back(p);", "!= nullptr) out.v4.push_back(p);"},
	} {
		t.Run(name, func(t *testing.T) {
			output, err := runNetworkRoutesSpec(t, func(source string) string { return strings.Replace(source, change[0], change[1], 1) })
			if err == nil || !strings.Contains(output, "FAIL") {
				t.Errorf("the spec passes without the check: %s", output)
			}
		})
	}
}

// Addresses in the harness's routes, one in each, and beside them ones that are not.
var networkRoutesInside = []string{"10.77.1.5", "100.96.1.2", "198.51.100.7", "fd12:3456:789a::5"}

// The states with a policy in force and the network's routes, the persistent floor's included.
var networkRoutesScenarios = []string{"armed-network", "connecting-network", "connected-network",
	"connected-v4only-network", "persistent-armed-network", "persistent-connected-network"}

func networkRoutesPacket(address string, iface uint64, app string, inbound bool) wfpPacket {
	packet := wfpPacket{protocol: localRoutesTcp, remote: netip.MustParseAddr(address), remotePort: 445, localPort: 50000,
		iface: iface, app: app, inbound: inbound}
	if inbound {
		packet.localPort, packet.remotePort = 445, 50000
	}
	return packet
}

// Without routes no filter is there for them, and with them every filter there was before stands unchanged beside
// theirs: a network without Sidecar keeps its policy.
func TestNetworkRoutesOnlyAddFilters(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	ofRoutes := func(f wfpFilter) bool { return strings.Contains(f.name, "-network") }
	for scenario, filters := range policy.filters {
		if !strings.Contains(scenario, "-network") && slices.ContainsFunc(filters, ofRoutes) {
			t.Errorf("%s has a filter for the network's routes, and no routes", scenario)
		}
	}
	for _, scenario := range []string{"off", "armed", "connecting", "connected", "connected-v4only"} {
		rest := slices.DeleteFunc(slices.Clone(policy.filters[scenario+"-network"]), ofRoutes)
		if scenario == "off" && len(policy.filters["off-network"]) != 0 {
			t.Errorf("off: the routes keep %d filters with no policy in force", len(policy.filters["off-network"]))
		}
		if !slices.EqualFunc(rest, policy.filters[scenario], func(a, b wfpFilter) bool {
			return a.name == b.name && a.layer == b.layer && a.sublayer == b.sublayer && a.block == b.block &&
				a.weight == b.weight && a.optional == b.optional && slices.Equal(a.conditions, b.conditions)
		}) {
			t.Errorf("%s: the routes change a filter that is not theirs", scenario)
		}
	}
}

// The guarantee: an address of the network leaves on the tun and on no other adapter, in every state with a policy,
// in both directions, whatever the routing table says and with the LAN open beside it.
func TestNetworkRoutesLeaveOnTheTunAlone(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, scenario := range networkRoutesScenarios {
		connected := strings.Contains(scenario, "connected")
		for _, inbound := range []bool{false, true} {
			for _, address := range networkRoutesInside {
				if policy.permits(t, scenario, networkRoutesPacket(address, localRoutesPhysicalLuid, localRoutesOtherAppPath, inbound)) {
					t.Errorf("%s: %s passes on the physical adapter (inbound=%v)", scenario, address, inbound)
				}
				onTun := connected && (netip.MustParseAddr(address).Is4() || !strings.Contains(scenario, "v4only"))
				if got := policy.permits(t, scenario, networkRoutesPacket(address, localRoutesTunLuid, localRoutesOtherAppPath, inbound)); got != onTun {
					t.Errorf("%s: %s on the tun is permitted=%v, want %v (inbound=%v)", scenario, address, got, onTun, inbound)
				}
				// the tunnel itself: a device on the same LAN is reached directly by the service
				for _, app := range []string{localRoutesServicePath, localRoutesAppPath} {
					if !policy.permits(t, scenario, networkRoutesPacket(address, localRoutesPhysicalLuid, app, inbound)) {
						t.Errorf("%s: %s is held for %s", scenario, address, app)
					}
				}
				loopback := networkRoutesPacket(address, localRoutesPhysicalLuid, localRoutesOtherAppPath, inbound)
				loopback.loopback = true
				if !policy.permits(t, scenario, loopback) {
					t.Errorf("%s: loopback to %s is held", scenario, address)
				}
			}
			for _, address := range []string{"192.168.1.20", "10.78.1.5", "100.96.1.3", "fd12:3456:789b::5", "fe80::5"} {
				if !policy.permits(t, scenario, networkRoutesPacket(address, localRoutesPhysicalLuid, localRoutesOtherAppPath, inbound)) {
					t.Errorf("%s: %s on the LAN is held (inbound=%v)", scenario, address, inbound)
				}
			}
		}
	}
}

// A lease is kept when its server's address lies in a route; no other port of that server passes, and nothing is sent
// to it but the broadcast.
func TestNetworkRoutesKeepALease(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	server := netip.MustParseAddr("10.77.0.2")
	for _, scenario := range networkRoutesScenarios {
		answer := wfpPacket{inbound: true, protocol: localRoutesUdp, remote: server, remotePort: 67, localPort: 68,
			iface: localRoutesPhysicalLuid, app: localRoutesOtherAppPath}
		if !policy.permits(t, scenario, answer) {
			t.Errorf("%s: the server's answer is held", scenario)
		}
		other := answer
		other.remotePort = 69
		if policy.permits(t, scenario, other) {
			t.Errorf("%s: another port of the server passes", scenario)
		}
		request := answer
		request.inbound = false
		if policy.permits(t, scenario, request) {
			t.Errorf("%s: a unicast request leaves on the physical adapter", scenario)
		}
	}
}

// Names keep their one way out: a resolver in a route is asked over the LAN only while an attempt resolves and only
// where it is the host's own, and otherwise by no program.
func TestNetworkRoutesOpenNoResolver(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	query := func(address string, iface uint64) wfpPacket {
		return wfpPacket{protocol: localRoutesUdp, remote: netip.MustParseAddr(address), remotePort: 53, localPort: 50000,
			iface: iface, app: localRoutesOtherAppPath}
	}
	if !policy.permits(t, "connecting-network-resolver-inside", query("10.77.0.53", localRoutesPhysicalLuid)) {
		t.Error("connecting: the host's resolver is held, so an attempt that needs it could not reconnect")
	}
	if policy.permits(t, "connecting-network-resolver-inside", query("10.77.0.54", localRoutesPhysicalLuid)) {
		t.Error("connecting: a neighbour of the host's resolver passes")
	}
	file := query("10.77.0.53", localRoutesPhysicalLuid)
	file.remotePort = 445
	if policy.permits(t, "connecting-network-resolver-inside", file) {
		t.Error("connecting: more than names reaches the host's resolver")
	}
	if policy.permits(t, "armed-network-resolver-inside", query("10.77.0.53", localRoutesPhysicalLuid)) {
		t.Error("armed: the host's resolver passes")
	}
	for _, scenario := range networkRoutesScenarios {
		for _, iface := range []uint64{localRoutesPhysicalLuid, localRoutesTunLuid} {
			if policy.permits(t, scenario, query("10.77.0.53", iface)) {
				t.Errorf("%s: a query to a route's resolver passes on %#x", scenario, iface)
			}
		}
	}
}

// The split rules hold for the routes as for other traffic: an excluded app and a host routed locally go around the
// tunnel, an included app is held to it, and in Include mode every other program goes out directly.
func TestNetworkRoutesFollowTheSplitRules(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, state := range []string{"armed", "connected"} {
		for _, inbound := range []bool{false, true} {
			permits := func(scenario string, address string, iface uint64, app string) bool {
				return policy.permits(t, scenario, networkRoutesPacket(address, iface, app, inbound))
			}
			exclude, include := state+"-network-exclude", state+"-network-include"
			for _, address := range networkRoutesInside {
				if !permits(exclude, address, localRoutesPhysicalLuid, localRoutesExcludedAppPath) {
					t.Errorf("%s: the excluded app is held from %s", exclude, address)
				}
				if permits(include, address, localRoutesPhysicalLuid, localRoutesIncludedAppPath) && address != "198.51.100.7" {
					t.Errorf("%s: the included app reaches %s around the tunnel", include, address)
				}
				if !permits(include, address, localRoutesPhysicalLuid, localRoutesUnnamedAppPath) {
					t.Errorf("%s: a program that isn't included is held from %s", include, address)
				}
				if state == "connected" && !permits(include, address, localRoutesTunLuid, localRoutesIncludedAppPath) {
					t.Errorf("%s: the included app can't reach %s in the tunnel", include, address)
				}
			}
			for _, address := range []string{"10.77.1.5", "100.96.1.2", "fd12:3456:789a::5"} {
				if permits(exclude, address, localRoutesPhysicalLuid, localRoutesUnnamedAppPath) {
					t.Errorf("%s: a program that isn't excluded reaches %s around the tunnel", exclude, address)
				}
			}
			// the user's local hosts: a network in a route, one around a route, an IPv6 one
			for _, address := range []string{"10.77.9.5", "198.51.100.7", "fd12:3456:789a:9::5"} {
				for scenario, app := range map[string]string{exclude: localRoutesUnnamedAppPath, include: localRoutesIncludedAppPath} {
					if !permits(scenario, address, localRoutesPhysicalLuid, app) {
						t.Errorf("%s: the host %s the user routes locally is held", scenario, address)
					}
				}
			}
		}
	}
}

// A long list takes more filters and holds its last address too.
func TestNetworkRoutesLongList(t *testing.T) {
	t.Parallel()
	policy := localRoutes(t)
	for _, address := range []string{"10.77.0.0", "10.77.0.255", "10.77.1.0", "10.77.2.87"} {
		if policy.permits(t, "connected-network-many", networkRoutesPacket(address, localRoutesPhysicalLuid, localRoutesOtherAppPath, false)) ||
			!policy.permits(t, "connected-network-many", networkRoutesPacket(address, localRoutesTunLuid, localRoutesOtherAppPath, false)) {
			t.Errorf("%s doesn't leave on the tun alone", address)
		}
	}
	for _, f := range policy.filters["connected-network-many"] {
		if 260 < len(f.conditions) {
			t.Errorf("%s has %d conditions", f.name, len(f.conditions))
		}
	}
}

// Negative control: without the hold, the LAN permits let the routes' addresses out.
func TestNetworkRoutesNoticeALostHold(t *testing.T) {
	t.Parallel()
	policy, failed := buildLocalRoutesPolicyWith(RepositoryRoot(t), func(source string) string {
		return strings.Replace(source, "if (!includeMode)\n        PushNetworkSpecs(", "if (false)\n        PushNetworkSpecs(", 1)
	})
	if policy == nil {
		t.Fatal(failed)
	}
	if !policy.permits(t, "connected-network", networkRoutesPacket("10.77.1.5", localRoutesPhysicalLuid, localRoutesOtherAppPath, false)) {
		t.Error("the LAN is closed to a route's address without the hold, so these tests would not notice its loss")
	}
}

// From the sdk's list to the machine: the order of each step, and who takes the routes away.
func TestNetworkRoutesWiring(t *testing.T) {
	t.Parallel()
	routes := StripComments(ReadServiceSource(t, "TunnelNetworkRoutes.cpp"))
	controller := tunnelControllerSource(t)

	start := DefinitionBody(t, "TunnelNetworkRoutes.cpp", routes, "void TunnelController::StartNetworkRoutesLocked(const TunnelNetworkSettings& settings) {")
	// the addresses first, so the routes asked for leave them out; the listener before the list, so no change is lost
	requireInOrder(t, "StartNetworkRoutesLocked", start, "ReadLocalPath(adapter_->Luid())",
		"device_->setBridgeLocalAddresses(*addresses);", "networkRoutesFeed_->Begin()",
		"device_->addBridgeRoutesChangeListener(", "device_->getBridgeRoutes()", "HoldNetworkRoutes(prefixes);")
	if strings.Contains(start[strings.Index(start, "addBridgeRoutesChangeListener("):strings.Index(start, "device_->getBridgeRoutes()")], "this") {
		t.Error("the sdk's listener reaches the controller, which it can outlive")
	}
	if strings.Contains(routes, "setBridgeLocalAddresses(std::nullopt)") || strings.Count(routes, "setBridgeLocalAddresses(") != 1 {
		t.Error("the sdk is told of addresses that are not known")
	}

	apply := DefinitionBody(t, "TunnelNetworkRoutes.cpp", routes, "bool TunnelController::ApplyNetworkRoutesLocked(const std::vector<std::string>& prefixes) {")
	requireInOrder(t, "ApplyNetworkRoutesLocked", apply, "HoldNetworkRoutes(prefixes)", "ApplyWfpLocked(state)", "netConfig_->SetNetworkRoutes(")

	bringUp := DefinitionBody(t, "TunnelController.cpp", controller, "CaptureResult TunnelController::BringUpTunnelLocked(CaptureReadiness& readiness,")
	requireInOrder(t, "BringUpTunnelLocked", bringUp, "StartNetworkRoutesLocked(settings);", "ApplyWfpLocked(WfpState::Connecting)",
		"netConfig_->Apply(settings)", "InstallNetworkRoutesLocked();", "ApplyWfpLocked(WfpState::Connected)")

	stop := DefinitionBody(t, "TunnelController.cpp", controller, "void TunnelController::StopLocked(bool finalDisarm, bool disconnect, bool selfInitiated) {")
	requireInOrder(t, "StopLocked", stop, "networkRoutesFeed_->End();", "RevertMachineStateLocked(", "TearDownSessionLocked(")
	tearDown := DefinitionBody(t, "TunnelController.cpp", controller, "bool TunnelController::TearDownSessionLocked(bool keepDevice, KeptSessionDevice* kept) {")
	requireInOrder(t, "TearDownSessionLocked", tearDown, "egress_->SetOnObserved(nullptr);", "std::move(networkRoutesSub_)",
		"networkRoutes = urnet::Sub{};", "device->close();")
	ProvideRequire(t, "Logout", DefinitionBody(t, "TunnelController.cpp", controller, "bool TunnelController::Logout(const std::string& networkSpaceJson) {"),
		"ApplyNetworkRoutesLocked({});")
	ProvideRequire(t, "StartLocked", controller, "if (!rpcOnly) egress_->SetOnObserved(")

	network := StripComments(ReadServiceSource(t, "NetworkConfig.cpp"))
	set := DefinitionBody(t, "NetworkConfig.cpp", network, "bool NetworkConfig::SetNetworkRoutes(const net::NetworkRouteSet& routes) {")
	requireInOrder(t, "SetNetworkRoutes", set, "net::TunRoutesFor(routes, applied_ipv6_)", "g_networkRoutes.Add(p);",
		"AddTunRoute(tunLuid_, p.network, p.prefix)", "DeleteTunRoute(tunLuid_, p.network, p.prefix);")
	ProvideRequire(t, "DeleteTunnelRoutes", DefinitionBody(t, "NetworkConfig.cpp", network, "int NetworkConfig::DeleteTunnelRoutes(NET_LUID tunLuid) {"),
		"g_networkRoutes.ForEach(")
	requireInOrder(t, "Revert", DefinitionBody(t, "NetworkConfig.cpp", network, "void NetworkConfig::Revert() {"),
		"DeleteTunnelRoutes(tunLuid_)", "networkRoutes_ = {};", "g_networkRoutes.Clear();")
	ProvideRequire(t, "SweepOrphanedTunnel", network, "DeleteTunnelRoutes(luid) + DeleteAddedRoutes(luid)")

	// the change of a path: read on the monitor's thread, told to the sdk on the sampler's
	watchdog := StripComments(ReadServiceSource(t, "TunnelWatchdog.cpp"))
	requireInOrder(t, "TellLocalAddresses", DefinitionBody(t, "TunnelWatchdog.cpp", watchdog, "bool TellLocalAddresses(WatchdogChannel& channel, urnet::DeviceLocal& device) {"),
		"std::exchange(channel.localAddresses, std::nullopt)", "if (!addresses) return false;", "device.setBridgeLocalAddresses(*addresses);")
	requireInOrder(t, "RunSampler", DefinitionBody(t, "TunnelWatchdog.cpp", watchdog, "void TunnelWatchdog::RunSampler(std::shared_ptr<WatchdogChannel> channel) {"),
		"TellLocalAddresses(*channel, *device)", "device->networkChanged();")
}
