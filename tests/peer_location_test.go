// SPDX-License-Identifier: MPL-2.0

package tests

import "testing"

// The network peer location (App/PeerLocation.h) as a C++ spec, alone and
// against the generated sdk header.

// Compile and execute the network peer location spec (App/PeerLocation.h): a
// tap on one of the user's own devices in the chooser sheet or on the Network
// page connects to the peer's client id with network_peer set (the Network
// provide mode, as on android and apple), named like the row; SdkHost's
// re-select no-op does not swallow the tap on a device that was picked as a
// public exit; and both rows and SdkHost::ConnectFromRow use the header.
func TestPeerLocation(t *testing.T) {
	t.Parallel()
	RunPeerLocationTests(t, BuildPeerLocationTests(t))
}
