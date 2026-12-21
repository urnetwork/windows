// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The product-updates email opt-in on Windows (owner, 2026-11-30): the
// account Settings tick gains an email field for a network with no email
// login, and a one-time prompt after the first good week points to it. Every
// rule is the sdk's (product_updates_email.go, ReengageInApp's prompt) and is
// tested there; this pins what the app does with it: the spec of
// App/ProductUpdatesPresentation.h (the words for the sdk's codes and the state
// a change's answer rebuilds the row from), run with negative controls, the
// sdk's codes it spells, and the wiring the spec cannot run, read with every
// comment blanked.

// The header spells the sdk's codes so its spec needs no sdk header; they must
// be the sdk's (cgo urnetwork_sdk.hpp, from the product-updates email sdk on).
// SettingsPage.cpp static_asserts the same at compile time. The view, the
// functions and the prompt's C functions the app calls are checked too.
// Skipped with no such header around (URNETWORK_SDK_INCLUDE names one).
func TestProductUpdatesSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "struct ProductUpdatesView {")
	presentation := tests.ReadAppSource(t, "ProductUpdatesPresentation.h")
	for _, pair := range [][2]string{
		{"ProductUpdatesEmailErrorEmpty", "kErrorEmpty"},
		{"ProductUpdatesEmailErrorInvalid", "kErrorInvalid"},
		{"ProductUpdatesEmailErrorRateLimited", "kErrorRateLimited"},
		{"ProductUpdatesEmailErrorEmailLogin", "kErrorEmailLogin"},
		{"ProductUpdatesEmailErrorFailed", "kErrorFailed"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ProductUpdatesPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ProductUpdatesPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	// a change whose call failed: the codes are the call's kinds (ApiErrorKind.h)
	kinds := tests.ReadAppSource(t, "ApiErrorKind.h")
	for _, pair := range [][2]string{
		{"ProductUpdatesEmailErrorOutcomeUnknown", "kOutcomeUnknown"},
		{"ProductUpdatesEmailErrorNotSent", "kNotSent"},
		{"ProductUpdatesEmailErrorRetryShortly", "kRetryShortly"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ApiErrorKind.h", kinds, pair[1])
		if sdkValue != appValue {
			t.Errorf("ApiErrorKind.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	tests.ProvideRequire(t, "urnetwork_sdk.hpp", header,
		"bool Checked{};", "bool ShowsEmail{};", "std::string Email{};", "bool PendingConfirmation{};",
		"bool Confirmed{};", "bool PromptEligible{};",
		"std::optional<AccountPreferencesGetResult> preferences;",
		"inline std::optional<ProductUpdatesView> newProductUpdatesView(const std::optional<AccountPreferencesGetResult>& preferences) {",
		"inline std::optional<AccountPreferencesSetArgs> newProductUpdatesSetArgs(bool checked, const std::string& email, "+
			"const std::string& surface, const std::string& platform, const std::string& app_version, const std::string& locale) {",
		"inline std::string productUpdatesEmailProblem(const std::string& email) {",
		"inline std::string productUpdatesSetResultError(const std::optional<AccountPreferencesSetResult>& result) {",
		`inline constexpr const char* ProductUpdatesSurfacePrompt = "prompt";`,
		`inline constexpr const char* ProductUpdatesSurfaceSettings = "settings";`,
		`inline constexpr const char* EventPlatformWindows = "windows";`)
	cHeader := sdkCHeaderWith(t, "urnet_reengage_in_app_product_updates_prompt_due")
	if cHeader == "" {
		t.Log("no urnetwork_sdk.h with the product-updates prompt beside the hpp: the C signatures are not checked")
		return
	}
	for _, want := range []string{
		"bool urnet_reengage_in_app_product_updates_prompt_due(uint64_t self);",
		"bool urnet_reengage_in_app_should_show_product_updates_prompt(uint64_t self, bool eligible);",
		"void urnet_reengage_in_app_product_updates_prompt_shown(uint64_t self);",
		"void urnet_reengage_in_app_product_updates_prompt_opened(uint64_t self);",
		"void urnet_reengage_in_app_product_updates_prompt_dismissed(uint64_t self);",
	} {
		if !strings.Contains(cHeader, want) {
			t.Errorf("urnetwork_sdk.h: missing %s", want)
		}
	}
}
