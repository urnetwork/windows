// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"net/netip"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// kLocalBypassV4 and kLocalBypassV6 are the sdk's one list of local
// destinations (tunnelExcludedRoutesIpv4/Ipv6 in tunnel_local_routes.go, which
// Android and Apple read at run time), in the sdk's order, and the capture sets
// NetPolicy.h derives from them are the exact complements the sdk exports
// (GetTunnelCaptureRoutesIpv4/Ipv6), computed here from the sdk's list. Read
// from the sdk beside this repository (URNETWORK_SDK_SOURCE); skipped without
// one.
func TestLocalBypassAgreesWithTheSdk(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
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

	tables := tests.ReadNetPolicyTables(t)
	sdkV4 := sdkPrefixes("tunnelExcludedRoutesIpv4")
	sdkV6 := sdkPrefixes("tunnelExcludedRoutesIpv6")
	if want := texts(sdkV4); !slices.Equal(tables.LocalBypassV4, want) {
		t.Errorf("NetPolicy.h kLocalBypassV4 %v is not the sdk's tunnelExcludedRoutesIpv4 %v, in order", tables.LocalBypassV4, want)
	}
	if want := texts(sdkV6); !slices.Equal(tables.LocalBypassV6, want) {
		t.Errorf("NetPolicy.h kLocalBypassV6 %v is not the sdk's tunnelExcludedRoutesIpv6 %v, in order", tables.LocalBypassV6, want)
	}
	if want := texts(localRoutesComplement(netip.MustParsePrefix("0.0.0.0/0"), sdkV4)); !slices.Equal(tables.TunCaptureV4, want) {
		t.Errorf("kTunCaptureV4 %v is not the complement of the sdk's list %v", tables.TunCaptureV4, want)
	}
	if want := texts(localRoutesComplement(netip.MustParsePrefix("::/0"), sdkV6)); !slices.Equal(tables.TunCaptureV6, want) {
		t.Errorf("kTunCaptureV6 %v is not the complement of the sdk's list %v", tables.TunCaptureV6, want)
	}
	// the fixtures this file pins the tables to are the sdk's too
	if want := texts(sdkV4); !slices.Equal(tests.WantLocalBypassV4, want) {
		t.Errorf("WantLocalBypassV4 %v is not the sdk's list %v", tests.WantLocalBypassV4, want)
	}
	if want := texts(sdkV6); !slices.Equal(tests.WantLocalBypassV6, want) {
		t.Errorf("WantLocalBypassV6 %v is not the sdk's list %v", tests.WantLocalBypassV6, want)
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
