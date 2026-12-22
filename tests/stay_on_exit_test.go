// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// "Stay on this exit" pins the row's extender (connect EXTENDER.md K10, the
// user's decision of 2026-10-22). The sheet built the stay's location itself
// and never set ConnectLocation.ExtenderIp, so a stay through an extender was
// not held to it. The decision is the sdk's now
// (ProviderLocationsViewController's GetStayOnExit, GetStayOnExitLocation and
// GetStayingExtenderIp; sdk provider_locations_stay_test.go; owner
// 2026-12-08: "Fix now, through the SDK"). Read with every comment blanked.

func TestStayOnExitIsTheSdks(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::StayOnExitOf", functionBody(host, "SdkHost::StayOnExitView SdkHost::StayOnExitOf("),
		regexp.QuoteMeta("providerLocations->getStayOnExit(clientId)"))
	quitRequireSequence(t, "SdkHost::StayOnExitLocation", functionBody(host, "std::optional<urnet::ConnectLocation> SdkHost::StayOnExitLocation("),
		regexp.QuoteMeta("return providerLocations->getStayOnExitLocation(clientId);"))
	quitRequireSequence(t, "SdkHost::StayingExtenderIp", functionBody(host, "std::string SdkHost::StayingExtenderIp("),
		regexp.QuoteMeta("return providerLocations->getStayingExtenderIp();"))

	sheet := StripComments(ReadAppSource(t, "ProviderLocationsSheet.cpp"))
	row := functionBody(sheet, "Button ProviderLocationsSheet::MakeProviderRow(")
	quitRequireSequence(t, "ProviderLocationsSheet::MakeProviderRow", row,
		regexp.QuoteMeta("sdk_.StayOnExitOf(row.clientId)"),
		regexp.QuoteMeta("stay.state == urnet::StayOnExitOffer"),
		regexp.QuoteMeta(`Loc("stay_on_this_exit_extender_note")`),
		regexp.QuoteMeta("stay.state == urnet::StayOnExitStaying"),
		regexp.QuoteMeta(`Format("staying_on_this_exit_through_extender", IsolatedAddress(stay.extenderIp))`))
	stay := functionBody(sheet, "void ProviderLocationsSheet::StayOnExit(")
	quitRequireSequence(t, "ProviderLocationsSheet::StayOnExit", stay,
		regexp.QuoteMeta("sdk_.StayOnExitLocation(clientId)"),
		regexp.QuoteMeta("sdk_.Connect(*location);"))
	render := functionBody(sheet, "void ProviderLocationsSheet::Render(")
	quitRequireSequence(t, "ProviderLocationsSheet::Render", render,
		regexp.QuoteMeta("sdk_.StayingExtenderIp()"),
		regexp.QuoteMeta(`Format("waiting_for_this_exit_through_extender",`))
	// the app's own copy of the decision and of the location is gone
	quitForbid(t, "ProviderLocationsSheet.cpp", sheet, "the stay is the sdk's",
		"StayOnExitStateFor", "MakeStayOnExitTarget", "network_peer = false")
	locations := StripComments(ReadAppSource(t, "ProviderLocations.h"))
	quitForbid(t, "ProviderLocations.h", locations, "the stay is the sdk's",
		"StayOnExitStateFor", "StayOnExitName", "ShortClientId", "StayOnExitTarget")
}
