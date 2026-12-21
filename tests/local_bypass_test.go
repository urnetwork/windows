// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"encoding/hex"
	"fmt"
	"math/big"
	"net/netip"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"testing"
)

// The local destinations the tunnel never captures, in the sdk's order
// (sdk/tunnel_local_routes.go, owner requests 2026-12-05). Before, the table
// held only the three private networks, so link-local, multicast and the
// limited broadcast address were routed into the tun, and local discovery and
// self-assigned links stopped working while connected. The shared address
// space joined them the same day, on a finding of the Cure53 audit.
var wantLocalBypassV4 = []string{
	"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "100.64.0.0/10",
	"169.254.0.0/16", "224.0.0.0/4", "255.255.255.255/32",
}

// The IPv6 local destinations, in the sdk's order.
var wantLocalBypassV6 = []string{"fe80::/10", "fc00::/7", "ff00::/8"}

// The capture set those seven leave, in address order: the complement the sdk
// pins for every platform (sdk/tunnel_local_routes_test.go).
var wantTunCaptureV4 = []string{
	"0.0.0.0/5", "8.0.0.0/7", "11.0.0.0/8", "12.0.0.0/6", "16.0.0.0/4", "32.0.0.0/3",
	"64.0.0.0/3", "96.0.0.0/6", "100.0.0.0/10", "100.128.0.0/9", "101.0.0.0/8",
	"102.0.0.0/7", "104.0.0.0/5", "112.0.0.0/4", "128.0.0.0/3", "160.0.0.0/5",
	"168.0.0.0/8", "169.0.0.0/9", "169.128.0.0/10", "169.192.0.0/11", "169.224.0.0/12",
	"169.240.0.0/13", "169.248.0.0/14", "169.252.0.0/15", "169.255.0.0/16", "170.0.0.0/7",
	"172.0.0.0/12", "172.32.0.0/11", "172.64.0.0/10", "172.128.0.0/9", "173.0.0.0/8",
	"174.0.0.0/7", "176.0.0.0/4", "192.0.0.0/9", "192.128.0.0/11", "192.160.0.0/13",
	"192.169.0.0/16", "192.170.0.0/15", "192.172.0.0/14", "192.176.0.0/12", "192.192.0.0/10",
	"193.0.0.0/8", "194.0.0.0/7", "196.0.0.0/6", "200.0.0.0/5", "208.0.0.0/4",
	"240.0.0.0/5", "248.0.0.0/6", "252.0.0.0/7", "254.0.0.0/8", "255.0.0.0/9",
	"255.128.0.0/10", "255.192.0.0/11", "255.224.0.0/12", "255.240.0.0/13", "255.248.0.0/14",
	"255.252.0.0/15", "255.254.0.0/16", "255.255.0.0/17", "255.255.128.0/18",
	"255.255.192.0/19", "255.255.224.0/20", "255.255.240.0/21", "255.255.248.0/22",
	"255.255.252.0/23", "255.255.254.0/24", "255.255.255.0/25", "255.255.255.128/26",
	"255.255.255.192/27", "255.255.255.224/28", "255.255.255.240/29",
	"255.255.255.248/30", "255.255.255.252/31", "255.255.255.254/32",
}

// What IsLocalBypassV4 answers for an address: true sends it out the physical
// adapter, false into the tun. The bypassed probes are the local ranges' own
// addresses; the captured ones are documentation addresses, the neighbors of
// each range and the sdk's DNS stand-in.
var localBypassV4Probes = []struct {
	addr   string
	bypass bool
}{
	{"10.0.0.1", true},
	{"172.16.0.1", true},
	{"172.31.255.254", true},
	{"192.168.1.1", true},
	// the shared address space (carrier nat, overlay vpns)
	{"100.64.0.1", true},
	{"100.127.255.254", true},
	{"169.254.1.1", true},
	// the cloud metadata address goes to the physical adapter like the rest
	// of link-local
	{"169.254.169.254", true},
	// the tun's own fallback address: bypassed by the table, still reached
	// through the tun's on-link /24, the longer prefix
	{"169.254.2.1", true},
	// mdns, llmnr and ssdp
	{"224.0.0.251", true},
	{"224.0.0.252", true},
	{"239.255.255.250", true},
	{"255.255.255.255", true},
	{"192.0.2.1", false},
	{"198.51.100.1", false},
	{"203.0.113.1", false},
	// the sdk's in-tunnel DNS stand-in: DNS stays in the tunnel
	{"65.49.70.65", false},
	{"9.255.255.255", false},
	{"11.0.0.0", false},
	{"100.63.255.255", false},
	{"100.128.0.0", false},
	{"172.15.255.255", false},
	{"172.32.0.0", false},
	{"169.253.255.255", false},
	{"169.255.0.0", false},
	{"192.167.255.255", false},
	{"192.169.0.0", false},
	{"223.255.255.255", false},
	{"240.0.0.1", false},
	{"255.255.255.254", false},
}

// The NetPolicy.h tables as the compiler sees them, in canonical prefix text,
// and IsLocalBypassV4's answer for each probe.
type netPolicyTables struct {
	localBypassV4 []string
	localBypassV6 []string
	tunCaptureV4  []string
	tunCaptureV6  []string
	probeBypassV4 map[string]bool
}

// Compiles and runs a dump of NetPolicy.h against the repository's header.
func readNetPolicyTables(t *testing.T) netPolicyTables {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("local bypass tests require a C++20 compiler: ", err)
	}
	probes := []string{}
	for _, probe := range localBypassV4Probes {
		addr := netip.MustParseAddr(probe.addr).As4()
		hostOrder := uint32(addr[0])<<24 | uint32(addr[1])<<16 | uint32(addr[2])<<8 | uint32(addr[3])
		probes = append(probes, fmt.Sprintf("{0x%08Xu, %q}", hostOrder, probe.addr))
	}
	program := `#include "NetPolicy.h"
#include <cstdint>
#include <cstdio>
namespace {
void PrintV4(const char* kind, const urnw::net::V4Prefix& p) {
  std::printf("%s %u.%u.%u.%u/%u\n", kind, static_cast<unsigned>((p.network >> 24) & 0xFF),
              static_cast<unsigned>((p.network >> 16) & 0xFF),
              static_cast<unsigned>((p.network >> 8) & 0xFF),
              static_cast<unsigned>(p.network & 0xFF), static_cast<unsigned>(p.prefix));
}
void PrintV6(const char* kind, const urnw::net::V6Prefix& p) {
  std::printf("%s ", kind);
  for (const auto b : p.Bytes()) std::printf("%02x", static_cast<unsigned>(b));
  std::printf("/%u\n", static_cast<unsigned>(p.prefix));
}
struct Probe {
  uint32_t addr;
  const char* text;
};
}  // namespace
int main() {
  using namespace urnw::net;
  for (const auto& p : kLocalBypassV4) PrintV4("bypass4", p);
  for (const auto& p : kLocalBypassV6) PrintV6("bypass6", p);
  for (const auto& p : kTunCaptureV4) PrintV4("capture4", p);
  for (const auto& p : kTunCaptureV6) PrintV6("capture6", p);
  const Probe probes[] = {` + strings.Join(probes, ", ") + `};
  for (const auto& probe : probes) {
    std::printf("probe4 %s %d\n", probe.text, IsLocalBypassV4(probe.addr) ? 1 : 0);
  }
  return 0;
}
`
	dir := t.TempDir()
	source := filepath.Join(dir, "net-policy-dump.cpp")
	if err := os.WriteFile(source, []byte(program), 0600); err != nil {
		t.Fatal(err)
	}
	binary := filepath.Join(dir, "net-policy-dump")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(repositoryRoot(t), "app", "src", "Service"), source, "-o", binary)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the NetPolicy.h dump: %v\n%s", err, output)
	}
	output, err := exec.Command(binary).CombinedOutput()
	if err != nil {
		t.Fatalf("run the NetPolicy.h dump: %v\n%s", err, output)
	}
	tables := netPolicyTables{probeBypassV4: map[string]bool{}}
	for _, line := range strings.Split(strings.TrimSpace(string(output)), "\n") {
		fields := strings.Fields(line)
		if len(fields) == 3 && fields[0] == "probe4" {
			tables.probeBypassV4[fields[1]] = fields[2] == "1"
			continue
		}
		if len(fields) != 2 {
			t.Fatalf("unexpected dump line %q", line)
		}
		prefix := fields[1]
		if strings.HasSuffix(fields[0], "6") {
			hexAddr, lengthText, _ := strings.Cut(fields[1], "/")
			raw, err := hex.DecodeString(hexAddr)
			if err != nil || len(raw) != 16 {
				t.Fatalf("unexpected IPv6 dump line %q", line)
			}
			length, err := strconv.Atoi(lengthText)
			if err != nil {
				t.Fatalf("unexpected IPv6 dump line %q", line)
			}
			prefix = netip.PrefixFrom(netip.AddrFrom16([16]byte(raw)), length).String()
		}
		switch fields[0] {
		case "bypass4":
			tables.localBypassV4 = append(tables.localBypassV4, prefix)
		case "bypass6":
			tables.localBypassV6 = append(tables.localBypassV6, prefix)
		case "capture4":
			tables.tunCaptureV4 = append(tables.tunCaptureV4, prefix)
		case "capture6":
			tables.tunCaptureV6 = append(tables.tunCaptureV6, prefix)
		default:
			t.Fatalf("unexpected dump line %q", line)
		}
	}
	return tables
}

// The route set and the WFP LAN permit are both built from kLocalBypassV4, so
// it must name every local destination: the private networks, the shared
// address space, link-local, multicast and the limited broadcast address.
// Everything else, the tunnel's own DNS stand-in included, stays captured, and
// the capture set is the exact complement the sdk pins.
func TestLocalBypassKeepsLocalDestinationsOffTheTunnel(t *testing.T) {
	t.Parallel()
	tables := readNetPolicyTables(t)
	if !slices.Equal(tables.localBypassV4, wantLocalBypassV4) {
		t.Errorf("kLocalBypassV4 = %v, want %v", tables.localBypassV4, wantLocalBypassV4)
	}
	if !slices.Equal(tables.localBypassV6, wantLocalBypassV6) {
		t.Errorf("kLocalBypassV6 = %v, want %v", tables.localBypassV6, wantLocalBypassV6)
	}
	for _, probe := range localBypassV4Probes {
		bypass, ok := tables.probeBypassV4[probe.addr]
		if !ok {
			t.Errorf("IsLocalBypassV4(%s) was not answered", probe.addr)
		} else if bypass != probe.bypass {
			t.Errorf("IsLocalBypassV4(%s) = %t, want %t", probe.addr, bypass, probe.bypass)
		}
	}
	if !slices.Equal(tables.tunCaptureV4, wantTunCaptureV4) {
		t.Errorf("kTunCaptureV4 (%d prefixes) = %v, want the sdk's %d: %v",
			len(tables.tunCaptureV4), tables.tunCaptureV4, len(wantTunCaptureV4), wantTunCaptureV4)
	}

	// capture and bypass cover 0.0.0.0/0 exactly once
	prefixes := []netip.Prefix{}
	for _, text := range append(slices.Clone(tables.tunCaptureV4), tables.localBypassV4...) {
		prefix, err := netip.ParsePrefix(text)
		if err != nil || prefix != prefix.Masked() {
			t.Fatalf("%q is not an aligned IPv4 prefix", text)
		}
		prefixes = append(prefixes, prefix)
	}
	covered := new(big.Int)
	for i, prefix := range prefixes {
		covered.Add(covered, new(big.Int).Lsh(big.NewInt(1), uint(32-prefix.Bits())))
		for _, other := range prefixes[i+1:] {
			if prefix.Overlaps(other) {
				t.Errorf("%v overlaps %v", prefix, other)
			}
		}
	}
	if all := new(big.Int).Lsh(big.NewInt(1), 32); covered.Cmp(all) != 0 {
		t.Errorf("capture and bypass cover %v addresses, want %v", covered, all)
	}
}

// kLocalBypassV4 and kLocalBypassV6 are the sdk's one list of local
// destinations (tunnelExcludedRoutesIpv4/Ipv6 in tunnel_local_routes.go, which
// Android and Apple read at run time), in the sdk's order, and the capture sets
// NetPolicy.h derives from them are the exact complements the sdk exports
// (GetTunnelCaptureRoutesIpv4/Ipv6), computed here from the sdk's list. Read
// from the sdk beside this repository (URNETWORK_SDK_SOURCE); skipped without
// one.
func TestLocalBypassAgreesWithTheSdk(t *testing.T) {
	t.Parallel()
	root := repositoryRoot(t)
	sdkFile := filepath.Join(filepath.Dir(root), "sdk", "tunnel_local_routes.go")
	if dir := os.Getenv("URNETWORK_SDK_SOURCE"); dir != "" {
		sdkFile = filepath.Join(dir, "tunnel_local_routes.go")
	}
	data, err := os.ReadFile(sdkFile)
	if err != nil {
		skipWithoutSdk(t, "no sdk tunnel_local_routes.go beside this repository (set URNETWORK_SDK_SOURCE): %v", err)
	}
	sdk := string(data)
	sdkPrefixes := func(name string) []netip.Prefix {
		block := regexp.MustCompile(`(?s)\nvar ` + name + ` = \[\]netip\.Prefix\{(.*?)\n\}`).FindStringSubmatch(sdk)
		if block == nil {
			t.Fatalf("%s: no %s list; update this contract", sdkFile, name)
		}
		prefixes := []netip.Prefix{}
		for _, match := range regexp.MustCompile(`netip\.MustParsePrefix\("([^"]+)"\)`).FindAllStringSubmatch(block[1], -1) {
			prefix, err := netip.ParsePrefix(match[1])
			if err != nil {
				t.Fatalf("%s: %s holds %q: %v", sdkFile, name, match[1], err)
			}
			prefixes = append(prefixes, prefix)
		}
		if len(prefixes) == 0 {
			t.Fatalf("%s: %s holds no prefixes; update this contract", sdkFile, name)
		}
		return prefixes
	}
	texts := func(prefixes []netip.Prefix) []string {
		out := []string{}
		for _, prefix := range prefixes {
			out = append(out, prefix.String())
		}
		return out
	}

	tables := readNetPolicyTables(t)
	sdkV4 := sdkPrefixes("tunnelExcludedRoutesIpv4")
	sdkV6 := sdkPrefixes("tunnelExcludedRoutesIpv6")
	if want := texts(sdkV4); !slices.Equal(tables.localBypassV4, want) {
		t.Errorf("NetPolicy.h kLocalBypassV4 %v is not the sdk's tunnelExcludedRoutesIpv4 %v, in order", tables.localBypassV4, want)
	}
	if want := texts(sdkV6); !slices.Equal(tables.localBypassV6, want) {
		t.Errorf("NetPolicy.h kLocalBypassV6 %v is not the sdk's tunnelExcludedRoutesIpv6 %v, in order", tables.localBypassV6, want)
	}
	if want := texts(localRoutesComplement(netip.MustParsePrefix("0.0.0.0/0"), sdkV4)); !slices.Equal(tables.tunCaptureV4, want) {
		t.Errorf("kTunCaptureV4 %v is not the complement of the sdk's list %v", tables.tunCaptureV4, want)
	}
	if want := texts(localRoutesComplement(netip.MustParsePrefix("::/0"), sdkV6)); !slices.Equal(tables.tunCaptureV6, want) {
		t.Errorf("kTunCaptureV6 %v is not the complement of the sdk's list %v", tables.tunCaptureV6, want)
	}
	// the fixtures this file pins the tables to are the sdk's too
	if want := texts(sdkV4); !slices.Equal(wantLocalBypassV4, want) {
		t.Errorf("wantLocalBypassV4 %v is not the sdk's list %v", wantLocalBypassV4, want)
	}
	if want := texts(sdkV6); !slices.Equal(wantLocalBypassV6, want) {
		t.Errorf("wantLocalBypassV6 %v is not the sdk's list %v", wantLocalBypassV6, want)
	}
}

// `all` minus `excluded` as the fewest aligned prefixes, in address order: a
// prefix that overlaps no exclusion is kept whole, one an exclusion covers is
// dropped, and one that strictly contains an exclusion is split in half. The
// same arithmetic as the sdk's tunnelCaptureRoutes, written again here so the
// compiled tables are checked against an independent derivation.
func localRoutesComplement(all netip.Prefix, excluded []netip.Prefix) []netip.Prefix {
	out := []netip.Prefix{}
	var split func(prefix netip.Prefix)
	split = func(prefix netip.Prefix) {
		straddles := false
		for _, exclusion := range excluded {
			if exclusion.Bits() <= prefix.Bits() && exclusion.Contains(prefix.Addr()) {
				return
			}
			if prefix.Bits() < exclusion.Bits() && prefix.Contains(exclusion.Addr()) {
				straddles = true
			}
		}
		if !straddles {
			out = append(out, prefix)
			return
		}
		high := prefix.Addr().AsSlice()
		high[prefix.Bits()/8] |= 0x80 >> (prefix.Bits() % 8)
		highAddr, _ := netip.AddrFromSlice(high)
		split(netip.PrefixFrom(prefix.Addr(), prefix.Bits()+1))
		split(netip.PrefixFrom(highAddr, prefix.Bits()+1))
	}
	split(all.Masked())
	return out
}
