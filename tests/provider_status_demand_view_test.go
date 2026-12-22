// SPDX-License-Identifier: MPL-2.0

package tests

import "testing"

// The Earnings demand area is the sdk's rule (owner, 2026-12-08: "Fix now,
// through the SDK"), read from WalletPage.cpp and ProviderStatusPresentation.h
// with their comments stripped:
//   - the page asks the sdk's demand view of its readings
//     (urnet::providerDemandViewFor), the controller's and the provider-only
//     device's alike, and maps it; the presentation keeps no states table;
//   - a poll with no status for this device is unavailable, shown with the
//     provider plots. The page hid the Demand row for it (DemandArea::Hidden),
//     as Apple hid its chart, while Android and Linux said "Provider status
//     isn't available right now".
func TestProviderStatusDemandAreaIsTheSdksRule(t *testing.T) {
	wallet := stripComments(readAppSource(t, "WalletPage.cpp"))
	view := definitionBody(t, "WalletPage.cpp", wallet, "providerstatus::View WalletPage::ProviderStatusView() const {")
	provideRequire(t, "WalletPage::ProviderStatusView", view,
		"urnet::providerDemandViewFor(providerStatusLoaded_, fetchFailed, providerStatus_)")
	apply := definitionBody(t, "WalletPage.cpp", wallet, "void WalletPage::ApplyProviderStatus() {")
	provideRequire(t, "WalletPage::ApplyProviderStatus", apply, "w_.WalletProviderDemandRow().Visibility(shown(plots));")
	requireNone(t, "WalletPage.cpp", wallet, "DemandArea::Hidden")

	presentation := stripComments(readAppSource(t, "ProviderStatusPresentation.h"))
	provideRequire(t, "ProviderStatusPresentation.h", presentation,
		"constexpr Sections SectionsFor(std::string_view area, bool showsWhy) {",
		"View ViewFor(const std::optional<Demand>& demand, const std::optional<Status>& status) {")
	// the app's own states table, and its hidden area
	requireNone(t, "ProviderStatusPresentation.h", presentation, "Hidden", "hasAppearances", "allZero",
		"bool loaded, bool fetchFailed, bool hasStatus")
}

// The presentation spells the sdk's demand areas itself; they must be the
// sdk's. Skipped with no urnetwork_sdk.hpp that has the demand view around.
func TestProviderStatusSpellsTheSdksDemandAreas(t *testing.T) {
	header := sdkHeaderWith(t, "ProviderDemandAreaLoading")
	presentation := readAppSource(t, "ProviderStatusPresentation.h")
	for _, pair := range [][2]string{
		{"ProviderDemandAreaLoading", "kAreaLoading"},
		{"ProviderDemandAreaUnavailable", "kAreaUnavailable"},
		{"ProviderDemandAreaEmpty", "kAreaEmpty"},
		{"ProviderDemandAreaBars", "kAreaBars"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ProviderStatusPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ProviderStatusPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
}
