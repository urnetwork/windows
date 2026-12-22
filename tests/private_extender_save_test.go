// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The private extender is saved and read through the sdk's
// ExtenderViewController (owner, 2026-12-08: "Fix now, through the SDK"),
// read from AccountPage.cpp and SdkHost with their comments stripped:
//   - Save calls the controller's SetPrivateExtender, the sdk's one save: in
//     place on the device's space, nothing written for an unchanged value, and
//     a blank address clearing the whole value. SdkHost::SetNetExtender handed
//     every Save to updateNetworkSpaceValues, and the manager makes a new space
//     generation for any value set, so a Save with nothing changed rebuilt the
//     space under the session's DeviceRemote and its controllers.
//   - the form reads the controller's GetPrivateExtender, and shows what the
//     space holds after a save.
//   - SdkHost keeps no writer or reader of its own for the value.

func TestPrivateExtenderSavesThroughTheSdkController(t *testing.T) {
	page := stripComments(readAppSource(t, "AccountPage.cpp"))
	save := definitionBody(t, "AccountPage.cpp", page, "winrt::fire_and_forget AccountPage::SavePrivateExtender()")
	provideRequireOrder(t, "SavePrivateExtender", save, "const auto controller = Sdk().ExtenderController();",
		"if (!controller) co_return;")
	provideRequireOrder(t, "SavePrivateExtender", save, "co_await winrt::resume_background();",
		"controller->setPrivateExtender(ip, secret);")
	// the boxes show what the space holds once the sdk saved, read back
	// through the controller off the UI thread
	provideRequireOrder(t, "SavePrivateExtender", save, "controller->setPrivateExtender(ip, secret);",
		"controller->getPrivateExtender()")
	provideRequireOrder(t, "SavePrivateExtender", save, "queue.TryEnqueue(", "page.privateIpBox_.Text(H(savedIp));")
	provideRequireOrder(t, "SavePrivateExtender", save, "queue.TryEnqueue(",
		"page.privateSecretBox_.Text(H(savedSecret));")
	// the app's own write: the value built here and handed to the host
	requireNone(t, "SavePrivateExtender", save, "SetNetExtender(", "urnet::NetExtender",
		"updateNetworkSpaceValues(", "value = netExtender;")
}

func TestPrivateExtenderFormReadsTheSdkController(t *testing.T) {
	page := stripComments(readAppSource(t, "AccountPage.cpp"))
	read := definitionBody(t, "AccountPage.cpp", page, "ExtenderFormReading ReadExtenderForm(")
	provideRequire(t, "ReadExtenderForm", read, "controller.getPrivateExtender()")
	requireNone(t, "ReadExtenderForm", read, "CurrentNetExtender(", "getNetExtender(")
}

func TestSdkHostKeepsNoPrivateExtenderWriter(t *testing.T) {
	for _, name := range []string{"SdkHost.cpp", "SdkHost.h"} {
		source := stripComments(readAppSource(t, name))
		for _, copy := range []string{"SetNetExtender(", "CurrentNetExtender(", "net_extender =", "getNetExtender("} {
			if strings.Contains(source, copy) {
				t.Errorf("%s keeps its own private extender read or write (%s)", name, copy)
			}
		}
	}
}
