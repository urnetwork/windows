// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The device list (App/ManageDevicesSheet.h, ManageDevicesPresentation.h; owner,
// 2026-11-08): the network's devices and hosted proxies, each removable but this
// one, from the client limit notice, Settings, and a sign-in the limit refused.
// The list, its order, the removal and the retry that adds this device again are
// the sdk's (ManageDevicesViewController, tested there); this pins how a snapshot
// reads, and the wiring the spec cannot run, read with every comment blanked.

// The presentation spells the sdk's values itself; they must be the sdk's.
// Skipped with no urnetwork_sdk.hpp that has the device list around.
func TestManageDevicesSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "ManageDevicesViewController")
	presentation := tests.ReadAppSource(t, "ManageDevicesPresentation.h")
	for _, pair := range [][2]string{
		{"ManagedDeviceKindProxy", "kKindProxy"},
		{"ManageDevicesErrorSignInRequired", "kErrorSignInRequired"},
		{"ManageDevicesErrorLoadFailed", "kErrorLoadFailed"},
		{"ManageDevicesErrorRemoveFailed", "kErrorRemoveFailed"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ManageDevicesPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ManageDevicesPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"ManageDevicesViewController openManageDevicesViewController() const;",
		"inline ManageDevicesViewController newSignInManageDevicesViewController(const Api& api, const std::string& network_by_jwt, ManageDevicesSignInRetry retry)",
		"void removeDevice(const std::string& client_id) const;", "bool getCanManage() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}
