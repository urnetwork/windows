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
	wallet := StripComments(ReadAppSource(t, "WalletPage.cpp"))
	view := DefinitionBody(t, "WalletPage.cpp", wallet, "providerstatus::View WalletPage::ProviderStatusView() const {")
	ProvideRequire(t, "WalletPage::ProviderStatusView", view,
		"urnet::providerDemandViewFor(providerStatusLoaded_, fetchFailed, providerStatus_)")
	apply := DefinitionBody(t, "WalletPage.cpp", wallet, "void WalletPage::ApplyProviderStatus() {")
	ProvideRequire(t, "WalletPage::ApplyProviderStatus", apply, "w_.WalletProviderDemandRow().Visibility(shown(plots));")
	requireNone(t, "WalletPage.cpp", wallet, "DemandArea::Hidden")

	presentation := StripComments(ReadAppSource(t, "ProviderStatusPresentation.h"))
	ProvideRequire(t, "ProviderStatusPresentation.h", presentation,
		"constexpr Sections SectionsFor(std::string_view area, bool showsWhy) {",
		"View ViewFor(const std::optional<Demand>& demand, const std::optional<Status>& status) {")
	// the app's own states table, and its hidden area
	requireNone(t, "ProviderStatusPresentation.h", presentation, "Hidden", "hasAppearances", "allZero",
		"bool loaded, bool fetchFailed, bool hasStatus")
}
