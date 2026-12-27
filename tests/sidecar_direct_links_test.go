// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// "Direct connections" under Bridge's devices (BR1): one switch by the sdk's controller, there only once it was read,
// asked nothing first and followed by no notice.
func TestSidecarDirectLinksRow(t *testing.T) {
	part := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/DirectLinks.cpp"))
	row := DefinitionBody(t, "DirectLinks.cpp", part, "void AddDirectLinks(")
	// no row, no space and no spinner before it was read
	requireInOrder(t, "AddDirectLinks", row, "if (!links || !links->read || links->read->state != urnet::SidecarReadContent) return;", "items.push_back(")
	ProvideRequire(t, "AddDirectLinks", row, `.title = Loc("direct_links_title")`, `links->on ? Loc("direct_links_on") : Loc("direct_links_off")`,
		// what is wrong stands in the place of who may change it
		`if (links->is_fixed && error.empty())`, ".describes = true", ".end = kit::End::Switch(links->on, std::move(setOn))",
		".enabled = links->can_change && !links->saving", `AddSaid(items, "direct-links-error", error, kit::Tone::Danger);`)
	words := DefinitionBody(t, "DirectLinks.cpp", part, "hstring ErrorWords(")
	ProvideRequire(t, "ErrorWords", words, `urnet::SidecarDirectLinksErrorOffline) return Loc("direct_links_error_offline")`,
		`urnet::SidecarDirectLinksErrorRole) return Loc("direct_links_admin")`, `return Loc("direct_links_error_failed")`)

	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeScreen.cpp"))
	ProvideRequire(t, "BridgeScreen.cpp", page, "sidecar.openDirectLinksViewController(api)", "c.setOn(on);")
	// on the page of the devices, under the rest that stands there
	requireInOrder(t, "BridgeScreen.cpp", page, "void ShowNew(", "kNetworkShares", "AddDirectLinks(items,", "body_.SetFoot(new_->root());")
	if got := strings.Count(page, "AddDirectLinks("); got != 1 {
		t.Errorf("the switch is drawn at %d places, want the devices' page alone", got)
	}

	// a screen reader: the title is its name, the line its description
	kit := StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.cpp"))
	ProvideRequire(t, "Kit.cpp", kit, "row_.describes ? hstring{} : row_.supporting, row_.ifRoom, end});",
		"AutomationProperties::SetHelpText(touch_, row_.describes ? row_.supporting : hstring{});")
}

// A calendar at a private name is added like any other: no error says that it can't be.
func TestSidecarPrivateCalendarHasNoErrorOfItsOwn(t *testing.T) {
	words := StripComments(ReadAppSource(t, "Sidecar/Core/CalendarWords.h"))
	if strings.Contains(words, "private_name") {
		t.Error("the add form still refuses a private name")
	}
	ProvideRequire(t, "CalendarWords.h", words, `if (error == "unanswered") return "calendar_add_error_unanswered";`)
}
