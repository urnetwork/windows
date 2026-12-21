// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"
)

// How the service tells its devices that the network moved, and how the app
// follows the binding it is told, read from sources that need Windows and the
// sdk with every comment blanked so prose cannot satisfy a contract. The pure
// rules they call — what counts as the network moving (EgressChangeFilter) and
// the watchdog sampler's sleep (PlanSamplerSleep) — run in
// network-change-notify-tests.cpp (network_change_notify_test.go).

// The sdk export the app calls, when this host has an sdk header new enough to
// say (the header is git-ignored; URNETWORK_SDK_INCLUDE names a directory).
func TestSdkExportsAProcessNetworkChange(t *testing.T) {
	header := sdkHeaderWith(t, "inline void networkChanged()")
	if !strings.Contains(header, "urnet_network_changed();") {
		t.Error("urnetwork_sdk.hpp: urnet::networkChanged does not call urnet_network_changed")
	}
}
