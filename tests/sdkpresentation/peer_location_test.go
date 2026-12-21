// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"path/filepath"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The network peer location (App/PeerLocation.h) as a C++ spec, alone and
// against the generated sdk header.

// The same spec built against the generated SDK header, so the templates are
// instantiated with urnet::NetworkPeer and urnet::ConnectLocation and the
// location is checked as the json the SDK receives. Any header new enough for
// the VLESS API has ConnectLocation.network_peer, so this finds it the way
// TestVlessPresentationAgainstSdkHeader does, and skips the same way.
func TestPeerLocationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := vlessSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no current urnetwork_sdk.hpp (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_PEER_LOCATION_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunPeerLocationTests(t, tests.BuildPeerLocationTests(t, extra...))
}
