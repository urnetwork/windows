// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"encoding/hex"
	"fmt"
	"net/netip"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

// Helpers from local_bypass_test.go, shared with sdkpresentation.

// The local destinations the tunnel never captures, in the sdk's order
// (sdk/tunnel_local_routes.go, owner requests 2026-12-05). Before, the table
// held only the three private networks, so link-local, multicast and the
// limited broadcast address were routed into the tun, and local discovery and
// self-assigned links stopped working while connected. The shared address
// space joined them the same day, on a finding of the Cure53 audit.
var WantLocalBypassV4 = []string{
	"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "100.64.0.0/10",
	"169.254.0.0/16", "224.0.0.0/4", "255.255.255.255/32",
}

// The IPv6 local destinations, in the sdk's order.
var WantLocalBypassV6 = []string{"fe80::/10", "fc00::/7", "ff00::/8"}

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
	LocalBypassV4 []string
	LocalBypassV6 []string
	TunCaptureV4  []string
	TunCaptureV6  []string
	probeBypassV4 map[string]bool
}

// Compiles and runs a dump of NetPolicy.h against the repository's header.
func ReadNetPolicyTables(t *testing.T) netPolicyTables {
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
		"-I"+filepath.Join(RepositoryRoot(t), "app", "src", "Service"), source, "-o", binary)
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
			tables.LocalBypassV4 = append(tables.LocalBypassV4, prefix)
		case "bypass6":
			tables.LocalBypassV6 = append(tables.LocalBypassV6, prefix)
		case "capture4":
			tables.TunCaptureV4 = append(tables.TunCaptureV4, prefix)
		case "capture6":
			tables.TunCaptureV6 = append(tables.TunCaptureV6, prefix)
		default:
			t.Fatalf("unexpected dump line %q", line)
		}
	}
	return tables
}
