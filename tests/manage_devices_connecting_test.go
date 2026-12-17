// SPDX-License-Identifier: MPL-2.0

package tests

import "testing"

// "Connecting this device…" after a removal freed a slot is the sdk's timed
// line (owner, 2026-12-08: "Fix now, through the SDK"), read from
// ManageDevicesSheet.cpp and ManageDevicesPresentation.h with their comments
// stripped:
//   - the sheet copies the snapshot's ConnectingThisDevice, which the sdk sets
//     with each add retry and clears its time later (10 s);
//   - the presentation says the line from it, never from the add retry count.
//     The count only grows, so the line stayed up until the sheet closed,
//     where Android and Apple showed it for 10 s.
//
// tools/manage-devices-tests.cpp pins that the line goes when the sdk stops
// saying it.
func TestManageDevicesConnectingIsTheSdksTimedLine(t *testing.T) {
	sheet := stripComments(readAppSource(t, "ManageDevicesSheet.cpp"))
	plain := definitionBody(t, "ManageDevicesSheet.cpp", sheet, "managedevices::Snapshot PlainOf(")
	provideRequire(t, "PlainOf", plain, "plain.connectingThisDevice = snapshot.ConnectingThisDevice;")
	requireNone(t, "PlainOf", plain, "AddRetryCount")

	presentation := stripComments(readAppSource(t, "ManageDevicesPresentation.h"))
	status := definitionBody(t, "ManageDevicesPresentation.h", presentation, "inline Status StatusOf(")
	provideRequire(t, "StatusOf", status, "} else if (snapshot.connectingThisDevice) {")
	requireNone(t, "ManageDevicesPresentation.h", presentation, "addRetryCount")
}
