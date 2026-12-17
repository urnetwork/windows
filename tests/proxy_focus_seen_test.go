// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The join notification's mark on the Hotspot proxy sheet is the controller's
// (owner, 2026-12-08: "Fix now, through the SDK"): the sdk's
// ProxyViewController keeps the focus for the showing that showed its device
// and clears it itself. The sheet cleared the controller's focus as soon as it
// drew it and kept its own copy for the showing, one of three ways the apps
// cleared the mark. Read with comments stripped:
//   - no app source clears the controller's focus (setFocusDeviceId,
//     SdkHost::SetHotspotProxyFocusDeviceId, the sheet's FocusSeen);
//   - the sheet draws the snapshot's focus, and only a new focus brings the
//     list back from a device's pages, since the focus now stays in every
//     snapshot of the showing.
func TestHotspotProxySheetDrawsTheControllersFocus(t *testing.T) {
	for name, source := range appSourceFiles(t, ".h", ".cpp") {
		code := stripComments(source)
		for _, clear := range []string{"setFocusDeviceId(", "SetHotspotProxyFocusDeviceId(", "FocusSeen("} {
			if strings.Contains(code, clear) {
				t.Errorf("%s clears the controller's focus itself (%s)", name, clear)
			}
		}
	}
	sheet := stripComments(readAppSource(t, "HotspotProxySheet.cpp"))
	apply := definitionBody(t, "HotspotProxySheet.cpp", sheet, "void HotspotProxySheet::Apply(")
	provideRequire(t, "HotspotProxySheet::Apply", apply,
		"if (!focusDeviceId.empty() && focusDeviceId != focusDeviceId_) flow_ = hotspotproxy::Flow{};",
		"focusDeviceId_ = focusDeviceId;",
		"devices_ = hotspotproxy::DevicesFor(snapshot->status, snapshot->devices, focusDeviceId_,")
}
