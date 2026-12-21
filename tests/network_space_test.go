// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"strings"
	"testing"
)

func TestNetworkSpaceStartup(t *testing.T) {
	t.Parallel()
	program := NetworkSpaceTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("network space startup: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The operator stays bringyour.com: the move to *.ur.network was cancelled, and
// a build that bundles the official space under ur.network again derives
// api.ur.network, a dead host. That has to fail the suite, not just a review.
func TestNetworkSpaceRejectsLegacyHost(t *testing.T) {
	t.Parallel()
	program := NetworkSpaceTestProgram(t, func(source string) string {
		return strings.Replace(source, `kNetworkSpaceHostName[] = "bringyour.com"`,
			`kNetworkSpaceHostName[] = "ur.network"`, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "legacy ur.network key") {
		t.Fatalf("ur.network bundled host was not detected: %v\n%s", err, output)
	}
}

// SdkHost's two whole-values writers cannot be built off Windows, so what they
// must keep doing is checked on their source: each writes the values it owns
// over what the space stores under the key it writes (the space's own json,
// read by StoredSpaceValuesLocked), never a fresh set, which is what dropped the
// space's extender settings, private extender and bootstrap DoH servers on
// every launch.
func TestNetworkSpaceWritersStartFromTheStoredValues(t *testing.T) {
	host := stripLineComments(ReadAppSource(t, "SdkHost.cpp"))
	for name, writer := range map[string]string{
		"urnet::NetworkSpace SdkHost::BuildNetworkSpace(": "netspace::BundledSpaceValuesOver(",
		"bool SdkHost::ApplyNetworkServer(":               "netspace::ServerSpaceValuesOver(",
	} {
		body := functionBody(host, name)
		over := strings.Index(body, writer)
		stored := strings.Index(body, "StoredSpaceValuesLocked(key).value_or(urnet::NetworkSpaceValues{})")
		written := strings.Index(body, "updateNetworkSpaceValues(key, values)")
		if over < 0 || stored < over || written < 0 || written < stored {
			t.Errorf("%s does not write %s over the space's stored values before updateNetworkSpaceValues", name, writer)
		}
		if strings.Contains(body, "urnet::NetworkSpaceValues values;") || strings.Contains(body, "values.link_host_name =") {
			t.Errorf("%s builds the space's values from nothing; they replace the stored set whole", name)
		}
	}
}
