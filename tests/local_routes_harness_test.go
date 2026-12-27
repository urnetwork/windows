// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"encoding/hex"
	"fmt"
	"net/netip"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"sync"
	"testing"
)

// The composed path of the tunnel's local destinations on Windows, compiled
// from the service's own code: NetPolicy.h's tables, the route set
// NetworkConfig::Apply installs from them (kTunCaptureV4, and kTunCaptureV6 for
// a dual-stack tun), and the WFP policy WfpPolicy.cpp's BuildFilterSet builds
// for each state, for the configs TunnelController::ApplyWfpLocked hands it
// (pinned by TestLocalRoutesFirewallConfigIsTheControllers). BuildFilterSet is
// not copied: the pure half of WfpPolicy.cpp, everything above the marker
// where the file starts talking to the filtering engine, is compiled as it is
// with a shim for the few Windows names it uses. A Go evaluator then decides
// packets against the filters with WFP's arbitration, so a test can ask what
// happens to a packet to a printer, a resolver or a discovery group in each
// state instead of grepping filter names.

// Synthetic identities. The interface LUIDs and image paths are made up; the
// resolvers are the sdk's tunnel DNS stand-ins (connect's
// DefaultDnsUpgradeMaskAddress and DefaultDnsUpgradeMaskAddressIpv6) and the
// lan router as the host's own resolver, the shape a home network has.
const (
	localRoutesTunLuid          uint64 = 0x7777_0000_0000_0001
	localRoutesPhysicalLuid     uint64 = 0x2222_0000_0000_0002
	localRoutesTunnelResolverV4        = "65.49.70.65"
	localRoutesTunnelResolverV6        = "2001:db8::65:49:70:65"
	localRoutesHostResolverV4          = "192.168.1.1"
	localRoutesServicePath             = `C:\Program Files\URnetwork\urnetworkd.exe`
	localRoutesAppPath                 = `C:\Program Files\URnetwork\URnetwork.exe`
	// any other program on the machine: a browser, Dnscache in svchost
	localRoutesOtherAppPath = `C:\Windows\System32\svchost.exe`
	// the split rules' programs (app_split_firewall_test.go): an app the user
	// excluded, one the user included, and a program the rules do not name
	localRoutesExcludedAppPath = `C:\Program Files\Example Games\game.exe`
	localRoutesIncludedAppPath = `C:\Program Files\Example Browser\browser.exe`
	localRoutesUnnamedAppPath  = `C:\Program Files\Example Mail\mail.exe`
	// Windows' shared DNS Client, the split scenarios' dns_client_image_path
	localRoutesDnsClientPath = localRoutesOtherAppPath
)

// The fixed markers the pure half of WfpPolicy.cpp is cut out by.
const (
	localRoutesPolicyStartMarker = "namespace urnw {"
	localRoutesPolicyEndMarker   = "// Turning specs into filters. Everything below here talks to BFE."
)

// The Windows names the pure half of WfpPolicy.cpp uses, for a POSIX host:
// GUID for its object identities, the loopback flag's value from fwpmu.h, and
// IN_ADDR/IN6_ADDR read through inet_pton and ntohl as winsock does.
const localRoutesWindowsShim = `#include <arpa/inet.h>
#include <sys/socket.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <cwctype>
struct GUID {
  uint32_t Data1;
  uint16_t Data2;
  uint16_t Data3;
  uint8_t Data4[8];
};
inline bool IsEqualGUID(const GUID& a, const GUID& b) { return std::memcmp(&a, &b, sizeof(GUID)) == 0; }
#define FWP_CONDITION_FLAG_IS_LOOPBACK (0x00000001)
struct IN_ADDR {
  union {
    uint32_t S_addr;
  } S_un;
};
struct IN6_ADDR {
  uint8_t Byte[16];
};
// winsock's ntohl is a function; the host's is a macro that cannot be called
// as ::ntohl
#undef ntohl
static_assert(std::endian::native == std::endian::little);
inline uint32_t ntohl(uint32_t v) { return __builtin_bswap32(v); }
`

// Prints the route tables and the policy of every state, in the configs
// TunnelController::ApplyWfpLocked builds: BaseWfpConfig in every state, the
// host's resolvers while connecting, the tun and its resolvers while connected.
const localRoutesDumpProgram = `#include "WfpPolicy.h"
#include "NetPolicy.h"
#include "NetworkRoutes.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
namespace {
using namespace urnw;
const char* LayerName(WfpLayer l) {
  switch (l) {
    case WfpLayer::ConnectV4: return "ConnectV4";
    case WfpLayer::ConnectV6: return "ConnectV6";
    case WfpLayer::RecvAcceptV4: return "RecvAcceptV4";
    case WfpLayer::RecvAcceptV6: return "RecvAcceptV6";
  }
  return "?";
}
const char* SublayerName(WfpSublayer s) {
  switch (s) {
    case WfpSublayer::Baseline: return "Baseline";
    case WfpSublayer::Dns: return "Dns";
    case WfpSublayer::Persistent: return "Persistent";
    case WfpSublayer::PersistentDns: return "PersistentDns";
  }
  return "?";
}
const char* FieldName(WfpField f) {
  switch (f) {
    case WfpField::AppId: return "AppId";
    case WfpField::Flags: return "Flags";
    case WfpField::LocalInterface: return "LocalInterface";
    case WfpField::Protocol: return "Protocol";
    case WfpField::LocalPort: return "LocalPort";
    case WfpField::RemotePort: return "RemotePort";
    case WfpField::LocalAddrV4: return "LocalAddrV4";
    case WfpField::RemoteAddrV4: return "RemoteAddrV4";
    case WfpField::LocalAddrV6: return "LocalAddrV6";
    case WfpField::RemoteAddrV6: return "RemoteAddrV6";
  }
  return "?";
}
const char* MatchName(WfpMatch m) {
  switch (m) {
    case WfpMatch::Equal: return "Equal";
    case WfpMatch::FlagsAllSet: return "FlagsAllSet";
  }
  return "?";
}
std::wstring Widen(const char* s) {
  std::wstring w;
  for (; *s; ++s) w.push_back(static_cast<wchar_t>(*s));
  return w;
}
std::string Narrow(const std::wstring& w) {
  std::string s;
  for (wchar_t c : w) s.push_back(c < 0x80 ? static_cast<char>(c) : '?');
  return s;
}
void PrintV4(const char* kind, uint32_t a, unsigned prefix) {
  std::printf("%s %u.%u.%u.%u/%u\n", kind, (a >> 24) & 0xFF, (a >> 16) & 0xFF, (a >> 8) & 0xFF,
              a & 0xFF, prefix);
}
void PrintV6(const char* kind, const std::array<uint8_t, 16>& b, unsigned prefix) {
  std::printf("%s ", kind);
  for (const auto x : b) std::printf("%02x", static_cast<unsigned>(x));
  std::printf("/%u\n", prefix);
}
void PrintFilters(const char* scenario, WfpState state, const std::vector<WfpFilterSpec>& filters) {
  std::printf("scenario %s %s\n", scenario, ToString(state));
  for (const auto& f : filters) {
    std::printf("filter|%s|%s|%s|%s|%d|%u|%d|", scenario, f.name.c_str(), LayerName(f.layer),
                SublayerName(f.sublayer), f.block ? 1 : 0, static_cast<unsigned>(f.weight),
                f.optional ? 1 : 0);
    for (std::size_t i = 0; i < f.conditions.size(); ++i) {
      const auto& c = f.conditions[i];
      std::printf("%s%s#%s#%llu#%u.%u.%u.%u/%u#", i ? ";" : "", FieldName(c.field),
                  MatchName(c.match), static_cast<unsigned long long>(c.number),
                  (c.v4_addr >> 24) & 0xFF, (c.v4_addr >> 16) & 0xFF, (c.v4_addr >> 8) & 0xFF,
                  c.v4_addr & 0xFF, static_cast<unsigned>(c.v4_prefix));
      for (int b = 0; b < 16; ++b) std::printf("%02x", static_cast<unsigned>(c.v6_addr[b]));
      std::printf("/%u#%s", static_cast<unsigned>(c.v6_prefix), Narrow(c.app_path).c_str());
    }
    std::printf("\n");
  }
}
void PrintPolicy(const char* scenario, WfpState state, const WfpConfig& cfg) {
  PrintFilters(scenario, state, BuildFilterSet(state, cfg));
}
}  // namespace
int main(int argc, char** argv) {
  if (argc != 10) return 2;
  // TunnelController::BaseWfpConfig
  WfpConfig base;
  base.allow_lan = true;
  base.block_ipv6_off_tunnel = true;
  base.service_image_path = Widen(argv[5]);
  base.app_image_path = Widen(argv[6]);
  PrintPolicy("off", WfpState::Off, base);
  PrintPolicy("armed", WfpState::Armed, base);
  WfpConfig connecting = base;
  connecting.host_resolvers_v4 = {argv[4]};
  PrintPolicy("connecting", WfpState::Connecting, connecting);
  // a host with no usable resolver: the port-53 block stands down
  PrintPolicy("connecting-stand-down", WfpState::Connecting, base);
  WfpConfig connected = base;
  connected.tun_luid = std::strtoull(argv[1], nullptr, 0);
  connected.tunnel_resolvers_v4 = {argv[2]};
  connected.tunnel_ipv6 = true;
  connected.tunnel_resolvers_v6 = {argv[3]};
  PrintPolicy("connected", WfpState::Connected, connected);
  WfpConfig v4Only = connected;
  v4Only.tunnel_ipv6 = false;
  v4Only.tunnel_resolvers_v6.clear();
  PrintPolicy("connected-v4only", WfpState::Connected, v4Only);
  // the knob that removes the name-resolution blocks, a control for the tests
  WfpConfig namesOpen = connected;
  namesOpen.block_local_name_resolution = false;
  PrintPolicy("connected-names-open", WfpState::Connected, namesOpen);
  // The user's split rules (owner decisions, 2026-12-21), as the controller
  // adds them to every state's config (TunnelController::BaseWfpConfig): an
  // excluded app and the hosts routed locally in Exclude mode, an included app
  // in Include mode, and the shared DNS Client's image. The routes hold a
  // network with host bits set, a host, an IPv6 network, a name and one that
  // does not parse.
  WfpConfig split = base;
  split.dns_client_image_path = Widen(argv[9]);
  split.bypass_routes = {"203.0.113.137/29", "192.0.2.77", "2001:db8:5::/48", "example.com",
                         "198.51.100.0/33"};
  WfpConfig exclude = split;
  exclude.app_split_paths = {Widen(argv[7])};
  WfpConfig include = split;
  include.app_split_include_mode = true;
  include.app_split_paths = {Widen(argv[8])};
  const auto connectingOf = [&](WfpConfig cfg) {
    cfg.host_resolvers_v4 = connecting.host_resolvers_v4;
    return cfg;
  };
  const auto connectedOf = [&](WfpConfig cfg, bool ipv6) {
    cfg.tun_luid = connected.tun_luid;
    cfg.tunnel_resolvers_v4 = connected.tunnel_resolvers_v4;
    cfg.tunnel_ipv6 = ipv6;
    if (ipv6) cfg.tunnel_resolvers_v6 = connected.tunnel_resolvers_v6;
    return cfg;
  };
  PrintPolicy("armed-exclude", WfpState::Armed, exclude);
  PrintPolicy("connecting-exclude", WfpState::Connecting, connectingOf(exclude));
  PrintPolicy("connected-exclude", WfpState::Connected, connectedOf(exclude, true));
  PrintPolicy("connected-v4only-exclude", WfpState::Connected, connectedOf(exclude, false));
  WfpConfig excludeDnsClient = split;
  excludeDnsClient.app_split_paths = {Widen(argv[9])};
  PrintPolicy("connected-exclude-dns-client", WfpState::Connected,
              connectedOf(excludeDnsClient, true));
  PrintPolicy("armed-include", WfpState::Armed, include);
  PrintPolicy("connecting-include", WfpState::Connecting, connectingOf(include));
  PrintPolicy("connected-include", WfpState::Connected, connectedOf(include, true));
  WfpConfig includeEmpty = base;
  includeEmpty.app_split_include_mode = true;
  PrintPolicy("connected-include-empty", WfpState::Connected, connectedOf(includeEmpty, true));
  // the kill switch's persistent floor of the same rules
  PrintFilters("persistent-armed-exclude", WfpState::Armed,
               BuildPersistentFilterSet(WfpState::Armed, exclude));
  PrintFilters("persistent-armed-include", WfpState::Armed,
               BuildPersistentFilterSet(WfpState::Armed, include));
  // The network's own routes (network_routes_test.go), as BaseWfpConfig adds
  // them to every state: two of the ranges the LAN permits cover, a public one
  // and an IPv6 one. In the split rules' configs a host and a network of the
  // user's lie across them, and the host's resolver is one of their addresses.
  const net::NetworkRoutePlan plan = net::PlanNetworkRoutes(
      {"10.77.0.0/16", "100.96.1.2/32", "198.51.100.0/24", "fd12:3456:789a::/48"}, {argv[2], argv[3]});
  if (!plan.refused.empty()) return 3;
  const auto withRoutes = [&](WfpConfig cfg) {
    cfg.network_routes = plan.routes;
    return cfg;
  };
  PrintPolicy("off-network", WfpState::Off, withRoutes(base));
  PrintPolicy("armed-network", WfpState::Armed, withRoutes(base));
  PrintPolicy("connecting-network", WfpState::Connecting, withRoutes(connecting));
  PrintPolicy("connected-network", WfpState::Connected, withRoutes(connected));
  PrintPolicy("connected-v4only-network", WfpState::Connected, withRoutes(v4Only));
  WfpConfig resolverInside = withRoutes(base);
  resolverInside.host_resolvers_v4 = {"10.77.0.53"};
  PrintPolicy("connecting-network-resolver-inside", WfpState::Connecting, resolverInside);
  PrintPolicy("armed-network-resolver-inside", WfpState::Armed, resolverInside);
  const auto acrossRoutes = [&](WfpConfig cfg) {
    cfg.bypass_routes = {"10.77.9.0/24", "198.51.0.0/16", "fd12:3456:789a:9::/64", "example.com"};
    return withRoutes(cfg);
  };
  PrintPolicy("armed-network-exclude", WfpState::Armed, acrossRoutes(exclude));
  PrintPolicy("connected-network-exclude", WfpState::Connected, connectedOf(acrossRoutes(exclude), true));
  PrintPolicy("armed-network-include", WfpState::Armed, acrossRoutes(include));
  PrintPolicy("connected-network-include", WfpState::Connected, connectedOf(acrossRoutes(include), true));
  PrintFilters("persistent-armed-network", WfpState::Armed,
               BuildPersistentFilterSet(WfpState::Armed, withRoutes(base)));
  PrintFilters("persistent-connected-network", WfpState::Connected,
               BuildPersistentFilterSet(WfpState::Connected, withRoutes(connected)));
  // more addresses than one filter takes
  WfpConfig many = connected;
  for (uint32_t i = 0; i < 600; ++i) many.network_routes.v4.push_back({0x0A4D0000u + i, 32});
  PrintPolicy("connected-network-many", WfpState::Connected, many);
  for (const auto& p : net::kLocalBypassV4) PrintV4("bypass4", p.network, p.prefix);
  for (const auto& p : net::kLocalBypassV6) PrintV6("bypass6", p.Bytes(), p.prefix);
  for (const auto& p : net::kTunCaptureV4) PrintV4("capture4", p.network, p.prefix);
  for (const auto& p : net::kTunCaptureV6) PrintV6("capture6", p.Bytes(), p.prefix);
  return 0;
}
`

// One WFP filter condition. Consecutive conditions on the same field are OR'd,
// different fields AND'd.
type wfpCondition struct {
	field  string
	match  string
	number uint64
	v4     netip.Prefix
	v6     netip.Prefix
	app    string
}

// One filter BuildFilterSet emitted.
type wfpFilter struct {
	name     string
	layer    string
	sublayer string
	block    bool
	weight   int
	// left out when its program's path does not resolve (WfpFilterSpec::optional)
	optional   bool
	conditions []wfpCondition
}

// The route tables and the policy of every state, as the service builds them.
type localRoutesPolicy struct {
	states    map[string]string
	filters   map[string][]wfpFilter
	bypassV4  []netip.Prefix
	bypassV6  []netip.Prefix
	captureV4 []netip.Prefix
	captureV6 []netip.Prefix
}

var (
	localRoutesPolicyOnce   sync.Once
	localRoutesPolicyCache  *localRoutesPolicy
	localRoutesPolicyFailed string
)

// The compiled policy, built once for all the tests here.
func localRoutes(t *testing.T) *localRoutesPolicy {
	t.Helper()
	localRoutesPolicyOnce.Do(func() {
		localRoutesPolicyCache, localRoutesPolicyFailed = buildLocalRoutesPolicy(RepositoryRoot(t))
	})
	if localRoutesPolicyCache == nil {
		t.Fatal(localRoutesPolicyFailed)
	}
	return localRoutesPolicyCache
}

// Compiles WfpPolicy.cpp's pure half and the dump against the repository's
// headers, runs it and reads its output. The build directory is removed before
// returning.
func buildLocalRoutesPolicy(root string) (*localRoutesPolicy, string) {
	return buildLocalRoutesPolicyWith(root, nil)
}

// The same, with `mutate` applied to WfpPolicy.cpp first: a negative control's
// policy. A mutation that changes nothing is refused.
func buildLocalRoutesPolicyWith(root string, mutate func(string) string) (*localRoutesPolicy, string) {
	compiler, err := exec.LookPath("c++")
	if err != nil {
		return nil, "the local routes tests require a C++20 compiler: " + err.Error()
	}
	serviceDir := filepath.Join(root, "app", "src", "Service")
	source, err := os.ReadFile(filepath.Join(serviceDir, "WfpPolicy.cpp"))
	if err != nil {
		return nil, err.Error()
	}
	text := string(source)
	if mutate != nil {
		text = mutate(text)
		if text == string(source) {
			return nil, "the negative control did not change WfpPolicy.cpp"
		}
	}
	start := strings.Index(text, localRoutesPolicyStartMarker)
	end := strings.Index(text, localRoutesPolicyEndMarker)
	if start < 0 || end < start {
		return nil, "WfpPolicy.cpp no longer has the markers its pure half is cut out by; update this contract"
	}
	pure := localRoutesWindowsShim + "#include \"WfpPolicy.h\"\n#include \"NetPolicy.h\"\n#include \"NetworkRoutes.h\"\n#include <array>\n#include <format>\n" +
		text[start:end] + "\n}  // namespace urnw\n"

	dir, err := os.MkdirTemp("", "urnetwork-local-routes-")
	if err != nil {
		return nil, err.Error()
	}
	defer os.RemoveAll(dir)
	files := map[string]string{"wfp-policy-pure.cpp": pure, "local-routes-dump.cpp": localRoutesDumpProgram}
	for name, content := range files {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(content), 0600); err != nil {
			return nil, err.Error()
		}
	}
	binary := filepath.Join(dir, "local-routes-dump")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		// the pure half carries the engine's object identities, which only the
		// half that talks to the engine reads
		"-Wno-unused-function", "-Wno-unused-const-variable",
		"-I"+serviceDir, filepath.Join(dir, "wfp-policy-pure.cpp"), filepath.Join(dir, "local-routes-dump.cpp"),
		"-o", binary)
	if output, err := build.CombinedOutput(); err != nil {
		return nil, fmt.Sprintf("build the local routes dump: %v\n%s", err, output)
	}
	output, err := exec.Command(binary, fmt.Sprintf("%#x", localRoutesTunLuid), localRoutesTunnelResolverV4,
		localRoutesTunnelResolverV6, localRoutesHostResolverV4, localRoutesServicePath, localRoutesAppPath,
		localRoutesExcludedAppPath, localRoutesIncludedAppPath, localRoutesDnsClientPath).Output()
	if err != nil {
		return nil, fmt.Sprintf("run the local routes dump: %v", err)
	}

	policy := &localRoutesPolicy{states: map[string]string{}, filters: map[string][]wfpFilter{}}
	parsePrefix := func(text string) (netip.Prefix, error) {
		addrText, lengthText, ok := strings.Cut(text, "/")
		if !ok {
			return netip.Prefix{}, fmt.Errorf("no prefix length in %q", text)
		}
		length, err := strconv.Atoi(lengthText)
		if err != nil {
			return netip.Prefix{}, err
		}
		if len(addrText) == 32 && !strings.Contains(addrText, ".") {
			raw, err := hex.DecodeString(addrText)
			if err != nil {
				return netip.Prefix{}, err
			}
			return netip.PrefixFrom(netip.AddrFrom16([16]byte(raw)), length), nil
		}
		addr, err := netip.ParseAddr(addrText)
		if err != nil {
			return netip.Prefix{}, err
		}
		return netip.PrefixFrom(addr, length), nil
	}
	for _, line := range strings.Split(strings.TrimSpace(string(output)), "\n") {
		switch {
		case strings.HasPrefix(line, "scenario "):
			fields := strings.Fields(line)
			if len(fields) != 3 {
				return nil, "unexpected dump line " + line
			}
			policy.states[fields[1]] = fields[2]
			policy.filters[fields[1]] = []wfpFilter{}
		case strings.HasPrefix(line, "filter|"):
			parts := strings.Split(line, "|")
			if len(parts) != 9 {
				return nil, "unexpected dump line " + line
			}
			weight, err := strconv.Atoi(parts[6])
			if err != nil {
				return nil, "unexpected dump line " + line
			}
			filter := wfpFilter{name: parts[2], layer: parts[3], sublayer: parts[4], block: parts[5] == "1", weight: weight,
				optional: parts[7] == "1"}
			if parts[8] != "" {
				for _, conditionText := range strings.Split(parts[8], ";") {
					fields := strings.Split(conditionText, "#")
					if len(fields) != 6 {
						return nil, "unexpected condition in dump line " + line
					}
					number, err := strconv.ParseUint(fields[2], 10, 64)
					if err != nil {
						return nil, "unexpected condition in dump line " + line
					}
					v4, err := parsePrefix(fields[3])
					if err != nil {
						return nil, "unexpected condition in dump line " + line
					}
					v6, err := parsePrefix(fields[4])
					if err != nil {
						return nil, "unexpected condition in dump line " + line
					}
					filter.conditions = append(filter.conditions, wfpCondition{
						field: fields[0], match: fields[1], number: number, v4: v4.Masked(), v6: v6.Masked(), app: fields[5],
					})
				}
			}
			policy.filters[parts[1]] = append(policy.filters[parts[1]], filter)
		default:
			kind, prefixText, ok := strings.Cut(line, " ")
			prefix, err := parsePrefix(prefixText)
			if !ok || err != nil {
				return nil, "unexpected dump line " + line
			}
			switch kind {
			case "bypass4":
				policy.bypassV4 = append(policy.bypassV4, prefix)
			case "bypass6":
				policy.bypassV6 = append(policy.bypassV6, prefix)
			case "capture4":
				policy.captureV4 = append(policy.captureV4, prefix)
			case "capture6":
				policy.captureV6 = append(policy.captureV6, prefix)
			default:
				return nil, "unexpected dump line " + line
			}
		}
	}
	for _, scenario := range []string{"off", "armed", "connecting", "connecting-stand-down", "connected",
		"connected-v4only", "connected-names-open", "armed-exclude", "connecting-exclude", "connected-exclude",
		"connected-v4only-exclude", "connected-exclude-dns-client", "armed-include", "connecting-include",
		"connected-include", "connected-include-empty", "persistent-armed-exclude", "persistent-armed-include", "off-network", "armed-network",
		"connecting-network", "connected-network", "connected-v4only-network", "connecting-network-resolver-inside",
		"armed-network-resolver-inside", "armed-network-exclude", "connected-network-exclude", "armed-network-include",
		"connected-network-include", "persistent-armed-network", "persistent-connected-network", "connected-network-many"} {
		if _, ok := policy.states[scenario]; !ok {
			return nil, "the dump has no " + scenario + " policy"
		}
	}
	return policy, ""
}

// One packet as the ALE layers see it: the first packet of a flow an
// application opens (outbound) or accepts (inbound).
type wfpPacket struct {
	inbound    bool
	protocol   uint8
	remote     netip.Addr
	remotePort uint16
	localPort  uint16
	// the interface the route table sends it out of, by LUID
	iface uint64
	// the image of the application that owns the socket
	app      string
	loopback bool
}

// Whether a packet's flow is permitted. WFP's arbitration: in each sublayer
// the matching filter with the highest weight decides, a sublayer with no
// match has no opinion, and a block from any sublayer wins over every permit
// (these filters are all soft permits and hard blocks). Fails the test when
// two filters of equal weight in one sublayer disagree, which would leave the
// order to the engine.
func (self *localRoutesPolicy) permits(t *testing.T, scenario string, p wfpPacket) bool {
	t.Helper()
	filters, ok := self.filters[scenario]
	if !ok {
		t.Fatalf("no %s policy", scenario)
	}
	layer := "Connect"
	if p.inbound {
		layer = "RecvAccept"
	}
	if p.remote.Is4() {
		layer += "V4"
	} else {
		layer += "V6"
	}
	type decision struct {
		weight int
		block  bool
		name   string
	}
	decisions := map[string]*decision{}
	for _, f := range filters {
		if f.layer != layer || !wfpFilterMatches(f, p) {
			continue
		}
		current := decisions[f.sublayer]
		switch {
		case current == nil || f.weight > current.weight:
			decisions[f.sublayer] = &decision{weight: f.weight, block: f.block, name: f.name}
		case f.weight == current.weight && f.block != current.block:
			t.Fatalf("%s: %s and %s match %+v at the same weight with opposite actions", scenario, current.name, f.name, p)
		}
	}
	for _, d := range decisions {
		if d.block {
			return false
		}
	}
	return true
}

// Whether every field a filter conditions on matches the packet.
func wfpFilterMatches(f wfpFilter, p wfpPacket) bool {
	fields := []string{}
	for _, c := range f.conditions {
		if !slices.Contains(fields, c.field) {
			fields = append(fields, c.field)
		}
	}
	for _, field := range fields {
		matched := false
		for _, c := range f.conditions {
			if c.field == field && wfpConditionMatches(c, p) {
				matched = true
			}
		}
		if !matched {
			return false
		}
	}
	return true
}

// Whether one condition matches the packet. The packets here carry no local
// address, so a condition on one never matches.
func wfpConditionMatches(c wfpCondition, p wfpPacket) bool {
	switch c.field {
	case "AppId":
		return p.app == c.app
	case "Flags":
		flags := uint64(0)
		if p.loopback {
			flags = 1
		}
		return c.match == "FlagsAllSet" && flags&c.number == c.number
	case "LocalInterface":
		return p.iface == c.number
	case "Protocol":
		return uint64(p.protocol) == c.number
	case "LocalPort":
		return uint64(p.localPort) == c.number
	case "RemotePort":
		return uint64(p.remotePort) == c.number
	case "RemoteAddrV4":
		return p.remote.Is4() && c.v4.Contains(p.remote)
	case "RemoteAddrV6":
		return p.remote.Is6() && c.v6.Contains(p.remote)
	}
	return false
}

// Whether the route table sends a destination into the tun: some capture route
// holds it. The physical adapter's own routes take the rest.
func (self *localRoutesPolicy) captured(addr netip.Addr, routesV4 bool, routesV6 bool) bool {
	if addr.Is4() && routesV4 {
		return slices.ContainsFunc(self.captureV4, func(prefix netip.Prefix) bool { return prefix.Contains(addr) })
	}
	if addr.Is6() && routesV6 {
		return slices.ContainsFunc(self.captureV6, func(prefix netip.Prefix) bool { return prefix.Contains(addr) })
	}
	return false
}

// The filter named `name` in a state's policy, or nil.
func (self *localRoutesPolicy) filter(scenario string, name string) *wfpFilter {
	for i, f := range self.filters[scenario] {
		if f.name == name {
			return &self.filters[scenario][i]
		}
	}
	return nil
}
