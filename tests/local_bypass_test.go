// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"math/big"
	"net/netip"
	"slices"
	"testing"
)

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

// The route set and the WFP LAN permit are both built from kLocalBypassV4, so
// it must name every local destination: the private networks, the shared
// address space, link-local, multicast and the limited broadcast address.
// Everything else, the tunnel's own DNS stand-in included, stays captured, and
// the capture set is the exact complement the sdk pins.
func TestLocalBypassKeepsLocalDestinationsOffTheTunnel(t *testing.T) {
	t.Parallel()
	tables := ReadNetPolicyTables(t)
	if !slices.Equal(tables.LocalBypassV4, WantLocalBypassV4) {
		t.Errorf("kLocalBypassV4 = %v, want %v", tables.LocalBypassV4, WantLocalBypassV4)
	}
	if !slices.Equal(tables.LocalBypassV6, WantLocalBypassV6) {
		t.Errorf("kLocalBypassV6 = %v, want %v", tables.LocalBypassV6, WantLocalBypassV6)
	}
	for _, probe := range localBypassV4Probes {
		bypass, ok := tables.probeBypassV4[probe.addr]
		if !ok {
			t.Errorf("IsLocalBypassV4(%s) was not answered", probe.addr)
		} else if bypass != probe.bypass {
			t.Errorf("IsLocalBypassV4(%s) = %t, want %t", probe.addr, bypass, probe.bypass)
		}
	}
	if !slices.Equal(tables.TunCaptureV4, wantTunCaptureV4) {
		t.Errorf("kTunCaptureV4 (%d prefixes) = %v, want the sdk's %d: %v",
			len(tables.TunCaptureV4), tables.TunCaptureV4, len(wantTunCaptureV4), wantTunCaptureV4)
	}

	// capture and bypass cover 0.0.0.0/0 exactly once
	prefixes := []netip.Prefix{}
	for _, text := range append(slices.Clone(tables.TunCaptureV4), tables.LocalBypassV4...) {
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
