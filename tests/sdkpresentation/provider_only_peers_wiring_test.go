// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The network peers while disconnected (owner report 2026-11-02: Peer
// Discovery showed no devices on Windows while an iPhone on the same account
// listed its own devices). With no session the app holds no DeviceRemote and
// so no PeerViewController, and get_provider_stats carried only the count of
// the peers the service's provider-only device discovers. It carries the peers
// now (ProviderStats::network_peers), and the app fills the lists a session's
// controller fills: the Connect page's network peers, the chooser's and the
// Network destination's. The pure parts run in provide-protocol-tests.cpp and
// peer-location-tests.cpp; these read the service and app sources, which need
// Windows and WinRT, with comments stripped so prose cannot satisfy a
// contract.

// A reply that loses the peers, on either side of the wire, leaves the lists
// empty while disconnected; an older service's silence read as "no peers
// connected" would empty lists it has no reading for.
func TestProvideProtocolRejectsDroppedNetworkPeers(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  if (auto it = j.find(\"network_peers\"); it != j.end() && it->is_array())\n    v.network_peers = *it;\n",
				"", 1)
		},
	}, "peers: the connected peers come back", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, "      {\"network_peers\", v.network_peers},\n", "", 1)
		},
	}, "peers: the connected peers come back", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  if (!stats.network_peers.is_array()) return std::nullopt;\n",
				"  if (stats.network_peers.is_null()) return PeerList{};\n", 1)
		},
	}, "peers: no list reads as none, not as no peers", extra...)
}
