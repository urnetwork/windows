// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The tray menu's network rows (App/NetworkMenuPresentation.h; owner,
// 2026-12-01: "can the desktop menu bar apps show the peer clients and active
// listeners on the network in the menu, similar to the tailscale menu bar
// apps?"): this device, the Devices submenu and the Listeners submenu. What is
// listed, its order, what a row copies and when the devices are read are the
// sdk's (NetworkMenuViewController, tested there); this pins how a snapshot
// reads, and the wiring the spec cannot run, read with comments blanked.

// The presentation spells the sdk's values itself; they must be the sdk's.
// Skipped with no urnetwork_sdk.hpp that has the network menu around.
func TestNetworkMenuSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "NetworkMenuViewController")
	presentation := tests.ReadAppSource(t, "NetworkMenuPresentation.h")
	for _, pair := range [][2]string{
		{"NetworkMenuErrorSignInRequired", "kErrorSignInRequired"},
		{"NetworkMenuListenersUnavailable", "kListenersUnavailable"},
		{"NetworkMenuListenersLoading", "kListenersLoading"},
		{"NetworkMenuListenersReviewInApp", "kListenersReviewInApp"},
		{"NetworkMenuListenersShown", "kListenersShown"},
		{"NetworkMenuListenersFailed", "kListenersFailed"},
		{"NetworkMenuBadgeBlocked", "kBadgeBlocked"},
		{"NetworkMenuBadgeSharedPort", "kBadgeSharedPort"},
		{"NetworkMenuBadgeNotFromHere", "kBadgeNotFromHere"},
		{"NetworkMenuBadgeNoAddress", "kBadgeNoAddress"},
		{"NetworkMenuBadgeWaiting", "kBadgeWaiting"},
		{"NetworkMenuBadgeOffline", "kBadgeOffline"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "NetworkMenuPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("NetworkMenuPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"NetworkMenuViewController openNetworkMenuViewController() const;",
		"NetworkMenuViewController openNetworkMenuViewControllerWithSidecar(const Sidecar& sidecar_instance) const;",
		"void menuOpened() const;", "void menuClosed() const;",
		"std::optional<NetworkMenuSnapshot> getSnapshot() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}
