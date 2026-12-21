// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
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

// Compile the spec (app/tools/product-updates-tests.cpp) against
// App/ProductUpdatesPresentation.h. `mutate`, when set, rewrites a copy of the
// header for a negative control.
func productUpdatesTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("product-updates tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "ProductUpdatesPresentation.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production ProductUpdatesPresentation.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "ProductUpdatesPresentation.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "product-updates-tests")
	// the copy first, then the app's headers (ApiErrorKind.h)
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "product-updates-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build product-updates tests: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: the line for each refusal and each confirmation state, the
// state each kind of answer rebuilds the row from, and when the field keeps
// what the user typed.
func TestProductUpdatesPresentation(t *testing.T) {
	t.Parallel()
	program := productUpdatesTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("product updates: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	// the codes of a change whose call failed are the call's kinds, one copy each
	provideRequire(t, "ProductUpdatesPresentation.h", stripComments(readAppSource(t, "ProductUpdatesPresentation.h")),
		`#include "ApiErrorKind.h"`,
		"inline constexpr const char* kErrorOutcomeUnknown = apierror::kOutcomeUnknown;",
		"inline constexpr const char* kErrorNotSent = apierror::kNotSent;",
		"inline constexpr const char* kErrorRetryShortly = apierror::kRetryShortly;")
	provideRequire(t, "SettingsPage.cpp", stripComments(readAppSource(t, "SettingsPage.cpp")),
		"static_assert(std::string_view(urnet::ProductUpdatesEmailErrorOutcomeUnknown) ==",
		"static_assert(std::string_view(urnet::ProductUpdatesEmailErrorNotSent) == productupdates::kErrorNotSent);",
		"static_assert(std::string_view(urnet::ProductUpdatesEmailErrorRetryShortly) ==")
	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{
		`<ClInclude Include="ProductUpdatesPresentation.h" />`,
		`<ClInclude Include="ProductUpdatesPromptSheet.h" />`,
		`<ClCompile Include="ProductUpdatesPromptSheet.cpp" />`,
	} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// Run the spec against a rewritten copy of the header and require that it
// fails, naming want.
func requireProductUpdatesFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := productUpdatesTestProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("negative control expects exactly one %q in ProductUpdatesPresentation.h", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// A change that never reached the server changed nothing: a toggle left where
// the user put it would claim a consent the server never recorded.
func TestProductUpdatesPresentationRejectsAToggleLeftOnAfterAFailure(t *testing.T) {
	t.Parallel()
	requireProductUpdatesFailure(t,
		"return ChangeAnswer{.rebuild = Rebuild::AsItWas,\n                        .reread = false,\n                        .errorKey = ErrorKeyFor(FailureCodeFor(failureKind)),",
		"return ChangeAnswer{.rebuild = Rebuild::Keep,\n                        .reread = false,\n                        .errorKey = ErrorKeyFor(FailureCodeFor(failureKind)),",
		"answer: the server not reached puts the toggle back")
}

// A change whose outcome is unknown may have saved: putting the toggle back
// and saying it failed showed the old state and invited a second link (the
// windows audit's WIN-10). Both rows keep what the user chose and read again.
func TestProductUpdatesPresentationRejectsAnUnknownOutcomePutBack(t *testing.T) {
	t.Parallel()
	requireProductUpdatesFailure(t,
		"return ChangeAnswer{.rebuild = Rebuild::Keep,\n                        .reread = true,\n                        .errorKey = ErrorKeyFor(kErrorOutcomeUnknown),",
		"return ChangeAnswer{.rebuild = Rebuild::AsItWas,\n                        .reread = true,\n                        .errorKey = ErrorKeyFor(kErrorOutcomeUnknown),",
		"answer: outcome_unknown keeps the row, reads it again and says it couldn't confirm the change")
	requireProductUpdatesFailure(t,
		"return TickAnswer{.snapBack = false,\n                      .reread = true,",
		"return TickAnswer{.snapBack = true,\n                      .reread = true,",
		"tick: outcome_unknown keeps the switch, reads the tick again and says it couldn't confirm")
	requireProductUpdatesFailure(t,
		`if (code == kErrorOutcomeUnknown) return "product_updates_email_outcome_unknown";`,
		"",
		"error: an unknown outcome says it couldn't confirm, never that it did not save")
}

// Too many links lately says to try later, not that nothing saved; and
// email_login's answer is the rebuilt row (the plain tick), not a failure.
func TestProductUpdatesPresentationRejectsTheWrongRefusalLine(t *testing.T) {
	t.Parallel()
	requireProductUpdatesFailure(t,
		`if (code == kErrorRateLimited) return "product_updates_email_rate_limited";`,
		`if (code == kErrorRateLimited) return "product_updates_email_failed";`,
		"error: too many links lately says to try later")
	requireProductUpdatesFailure(t,
		"if (code.empty() || code == kErrorEmailLogin) return nullptr;",
		"if (code.empty()) return nullptr;",
		"error: email_login just rebuilds the row")
}

// A re-read (Settings shown again, the window back on screen) must not take a
// half-typed address away while the tick is off.
func TestProductUpdatesPresentationRejectsARebuildOverTyping(t *testing.T) {
	t.Parallel()
	requireProductUpdatesFailure(t,
		"constexpr bool KeepsTypedEmail(bool checked, bool edited) { return !checked && edited; }",
		"constexpr bool KeepsTypedEmail(bool checked, bool edited) { return checked && edited; }",
		"field: a rebuild keeps what is typed while off")
}

// The keys the presentation names are in the neutral catalog: they reach Loc
// through a variable, where the catalog scan (catalog_lookup_test.go) does not
// follow them.
func TestProductUpdatesPresentationKeysAreInTheCatalog(t *testing.T) {
	presentation := stripComments(readAppSource(t, "ProductUpdatesPresentation.h"))
	keys := regexp.MustCompile(`return "([a-z][a-z0-9_]*)";`).FindAllStringSubmatch(presentation, -1)
	if len(keys) != 7 {
		t.Fatalf("ProductUpdatesPresentation.h names %d keys, want the 5 refusal lines and the 2 status lines", len(keys))
	}
	catalog := readAppSource(t, filepath.Join("Strings", "en", "Resources.resw"))
	for _, key := range keys {
		if !strings.Contains(catalog, `<data name="`+key[1]+`" xml:space="preserve">`) {
			t.Errorf("%q is not in Strings/en/Resources.resw", key[1])
		}
	}
}

// The header spells the sdk's codes so its spec needs no sdk header; they must
// be the sdk's (cgo urnetwork_sdk.hpp, from the product-updates email sdk on).
// SettingsPage.cpp static_asserts the same at compile time. The view, the
// functions and the prompt's C functions the app calls are checked too.
// Skipped with no such header around (URNETWORK_SDK_INCLUDE names one).
func TestProductUpdatesSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "struct ProductUpdatesView {")
	presentation := readAppSource(t, "ProductUpdatesPresentation.h")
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
	kinds := readAppSource(t, "ApiErrorKind.h")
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
	provideRequire(t, "urnetwork_sdk.hpp", header,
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

// The sdk facade: the prompt's five C functions over the re-engagement's
// handle, with nothing asked of a handle the sdk did not make.
func TestProductUpdatesPromptWrapsTheSdk(t *testing.T) {
	source := stripComments(readAppSource(t, "ReengageInApp.cpp"))
	provideRequire(t, "ReengageInApp.cpp", source,
		"return handle_ ? urnet_reengage_in_app_product_updates_prompt_due(handle_) : false;",
		"return handle_ ? urnet_reengage_in_app_should_show_product_updates_prompt(handle_, eligible)",
		"if (handle_) urnet_reengage_in_app_product_updates_prompt_shown(handle_);",
		"if (handle_) urnet_reengage_in_app_product_updates_prompt_opened(handle_);",
		"if (handle_) urnet_reengage_in_app_product_updates_prompt_dismissed(handle_);")
}

// Settings > General: the tick, its state line and the email block in one
// panel the prompt brings into view. The field is labelled, takes an email
// address with no spelling marks or suggestions, and carries the consent line
// as its description; the consent line always shows with it, wrapped and never
// cut short; the status and refusal lines are live regions.
func TestProductUpdatesSettingsRow(t *testing.T) {
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	general := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {")
	signOutRequireInOrder(t, "SettingsPage::BuildGeneralSection", general,
		regexp.QuoteMeta("productUpdatesRows_ = StackPanel();"),
		regexp.QuoteMeta("card.Children().Append(productUpdatesRows_);"),
		regexp.QuoteMeta(`productUpdates_ = ToggleRow(productUpdatesRows_, Loc("send_product_updates"), hstring{});`),
		regexp.QuoteMeta("productUpdates_.Toggled([this](auto const&, auto const&) { OnProductUpdatesToggled(); });"),
		regexp.QuoteMeta("rows::StatusLine(productUpdatesRows_, productUpdatesState_);"),
		regexp.QuoteMeta("BuildProductUpdatesEmail(productUpdatesRows_);"))
	email := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildProductUpdatesEmail(Panel const& host) {")
	signOutRequireInOrder(t, "SettingsPage::BuildProductUpdatesEmail", email,
		regexp.QuoteMeta(`caption.Text(Loc("site_app_email"));`),
		regexp.QuoteMeta("InputScopeNameValue::EmailSmtpAddress"),
		regexp.QuoteMeta("productUpdatesEmail_.InputScope(scope);"),
		regexp.QuoteMeta("productUpdatesEmail_.IsSpellCheckEnabled(false);"),
		regexp.QuoteMeta("productUpdatesEmail_.IsTextPredictionEnabled(false);"),
		regexp.QuoteMeta(`Automation::AutomationProperties::SetName(productUpdatesEmail_, Loc("site_app_email"));`),
		regexp.QuoteMeta("productUpdatesEmail_.TextChanged([this](auto const&, auto const&) { OnProductUpdatesEmailEdited(); });"),
		regexp.QuoteMeta(`consent.Text(Loc("product_updates_email_consent"));`),
		regexp.QuoteMeta("consent.TextWrapping(TextWrapping::Wrap);"),
		regexp.QuoteMeta("Automation::AutomationProperties::SetFullDescription(productUpdatesEmail_, consent.Text());"),
		regexp.QuoteMeta("Automation::Peers::AutomationLiveSetting::Polite"),
		regexp.QuoteMeta(`productUpdatesResend_.Content(winrt::box_value(Loc("product_updates_email_resend")));`),
		regexp.QuoteMeta("productUpdatesResend_.Click([this](auto const&, auto const&) { OnProductUpdatesResend(); });"),
		regexp.QuoteMeta("productUpdatesError_.Foreground(colors::DangerBrush());"),
		regexp.QuoteMeta("Automation::Peers::AutomationLiveSetting::Assertive"),
		regexp.QuoteMeta("productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);"),
		regexp.QuoteMeta("host.Children().Append(productUpdatesEmailBlock_);"))
	// the consent is the whole line, every time
	requireNone(t, "SettingsPage::BuildProductUpdatesEmail", email, "TextTrimming", "MaxLines")
}

// Each read is the sdk's view: the plain tick for a network that signs in with
// an email (and for a server or answer the sdk cannot read), else the tick
// with its address, the confirmation's status and Send the link again while it
// waits. The field keeps a half-typed address while off and is read-only while
// on or while a change is out. A read answered after a newer read, a change or
// a sign-out is dropped, and none is sent while a change is out.
func TestProductUpdatesSettingsReadsTheSdksView(t *testing.T) {
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	load := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::LoadPreferences() {")
	signOutRequireInOrder(t, "SettingsPage::LoadPreferences", load,
		regexp.QuoteMeta("if (productUpdatesChanging_) return;"),
		regexp.QuoteMeta("const uint64_t generation = ++productUpdatesGeneration_;"),
		regexp.QuoteMeta("Sdk().api().accountPreferencesGet("),
		regexp.QuoteMeta("if (generation != page.productUpdatesGeneration_) return;"),
		regexp.QuoteMeta("ApplyFieldState(page.productUpdatesState_, FieldState::Failed);"),
		regexp.QuoteMeta("view = urnet::newProductUpdatesView(result);"),
		regexp.QuoteMeta("view->Checked = result->product_updates && *result->product_updates;"),
		regexp.QuoteMeta("if (generation != page.productUpdatesGeneration_) return;"),
		regexp.QuoteMeta("page.ApplyProductUpdatesView(view);"),
		regexp.QuoteMeta("if (page.revealProductUpdates_) page.RevealProductUpdates();"))
	apply := definitionBody(t, "SettingsPage.cpp", settings,
		"void SettingsPage::ApplyProductUpdatesView(urnet::ProductUpdatesView view) {")
	signOutRequireInOrder(t, "SettingsPage::ApplyProductUpdatesView", apply,
		regexp.QuoteMeta("productUpdatesView_ = view;"),
		regexp.QuoteMeta("applyingPreference_ = true;"),
		regexp.QuoteMeta("productUpdates_.IsOn(view.Checked);"),
		regexp.QuoteMeta("applyingPreference_ = false;"),
		regexp.QuoteMeta("if (!view.ShowsEmail) {"),
		regexp.QuoteMeta("productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("const bool edited = productUpdatesEmail_.Text() != productUpdatesEmailShown_;"),
		regexp.QuoteMeta("if (!productupdates::KeepsTypedEmail(view.Checked, edited)) {"),
		regexp.QuoteMeta("productUpdatesEmailShown_ = winrt::to_hstring(view.Email);"),
		regexp.QuoteMeta("productupdates::StatusKeyFor(view.PendingConfirmation, view.Confirmed)"),
		regexp.QuoteMeta("Format(statusKey, IsolatedAddress(view.Email))"),
		regexp.QuoteMeta("productUpdatesEmailBlock_.Visibility(Visibility::Visible);"),
		regexp.QuoteMeta("ApplyProductUpdatesControls();"),
		regexp.QuoteMeta("Announce(productUpdatesStatus_);"))
	controls := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyProductUpdatesControls() {")
	provideRequire(t, "SettingsPage::ApplyProductUpdatesControls", controls,
		"productUpdates_.IsEnabled(preferencesLoaded_ && !productUpdatesChanging_);",
		"productUpdatesEmail_.IsReadOnly(!productupdates::EmailEditable(view.Checked, productUpdatesChanging_));",
		"view.ShowsEmail && view.PendingConfirmation ? Visibility::Visible",
		"productUpdatesResend_.IsEnabled(!productUpdatesChanging_);",
		`view.ShowsEmail ? Loc("product_updates_email_consent") : hstring{}`)
	// an address inside a right-to-left line stays whole: first strong isolate
	// to pop directional isolate, written as escapes, never as invisible bytes
	isolate := definitionBody(t, "SettingsPage.cpp", settings, "std::wstring IsolatedAddress(std::string const& email) {")
	provideRequire(t, "IsolatedAddress", isolate, `return L"\u2068" + Widen(email) + L"\u2069";`)
}

// Turning the tick on checks the typed address with the sdk first and leaves
// the tick off with the reason; a valid one goes with the consent the sdk
// builds, which records the platform, the version and language the client
// events carry, and where it was turned on. Off goes with no address. The
// answer rebuilds the row (productupdates::AnswerFor) unless a sign-out came
// first. Send the link again turns the waiting address on again. The plain tick
// keeps its own path.
func TestProductUpdatesSettingsSendsTheConsent(t *testing.T) {
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	toggled := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnProductUpdatesToggled() {")
	signOutRequireInOrder(t, "SettingsPage::OnProductUpdatesToggled", toggled,
		regexp.QuoteMeta("if (applyingPreference_ || !preferencesLoaded_) return;"),
		regexp.QuoteMeta("if (productUpdatesView_.ShowsEmail) {"),
		regexp.QuoteMeta("OnProductUpdatesEmailToggled(productUpdates_.IsOn());"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("args.product_updates = allow;"),
		regexp.QuoteMeta("const apierror::ApiFailure failure = apierror::FailureOf(err);"),
		regexp.QuoteMeta("productupdates::TickAnswerFor(ok, failure.kind);"),
		regexp.QuoteMeta("if (answer.reread) {"),
		regexp.QuoteMeta("page.productUpdatesUnconfirmed_ = allow;"),
		regexp.QuoteMeta("page.LoadPreferences();"),
		regexp.QuoteMeta("if (answer.snapBack) {"),
		regexp.QuoteMeta("page.productUpdates_.IsOn(!allow);"),
		regexp.QuoteMeta("page.settingsSnackbar().Show(Loc(answer.lineKey), InfoBarSeverity::Error);"))
	on := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnProductUpdatesEmailToggled(bool on) {")
	signOutRequireInOrder(t, "SettingsPage::OnProductUpdatesEmailToggled", on,
		regexp.QuoteMeta("if (!on) {"),
		regexp.QuoteMeta("SendProductUpdatesEmail(false, std::string());"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("const std::string email = Narrow(productUpdatesEmail_.Text());"),
		regexp.QuoteMeta("const std::string problem = urnet::productUpdatesEmailProblem(email);"),
		regexp.QuoteMeta("if (!problem.empty()) {"),
		regexp.QuoteMeta("productUpdates_.IsOn(false);"),
		regexp.QuoteMeta("ShowProductUpdatesError(OptionalLine(productupdates::ErrorKeyFor(problem)));"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("SendProductUpdatesEmail(true, email);"))
	send := definitionBody(t, "SettingsPage.cpp", settings,
		"void SettingsPage::SendProductUpdatesEmail(bool checked, std::string const& email) {")
	signOutRequireInOrder(t, "SettingsPage::SendProductUpdatesEmail", send,
		regexp.QuoteMeta("urnet::newProductUpdatesSetArgs(checked, email, productUpdatesSurface_,"),
		regexp.QuoteMeta("urnet::EventPlatformWindows, Sdk().appVersion(),"),
		regexp.QuoteMeta("ClientEventLocale());"),
		regexp.QuoteMeta("if (!args) {"),
		regexp.QuoteMeta("ApplyProductUpdatesView(productUpdatesView_);"),
		regexp.QuoteMeta("productUpdatesChanging_ = true;"),
		regexp.QuoteMeta("const uint64_t generation = ++productUpdatesGeneration_;"),
		regexp.QuoteMeta("Sdk().api().accountPreferencesUpdate("),
		regexp.QuoteMeta("const bool reached = !err && result.has_value();"),
		regexp.QuoteMeta("const apierror::ApiFailure failure = apierror::FailureOf(err);"),
		regexp.QuoteMeta("code = urnet::productUpdatesSetResultError(result);"),
		regexp.QuoteMeta("if (result->preferences) view = urnet::newProductUpdatesView(result->preferences);"),
		regexp.QuoteMeta("productupdates::AnswerFor(reached, view.has_value(), code, failure.kind);"),
		regexp.QuoteMeta("if (generation != page.productUpdatesGeneration_) return;"),
		regexp.QuoteMeta("page.productUpdatesChanging_ = false;"),
		regexp.QuoteMeta("case productupdates::Rebuild::FromAnswer:"),
		regexp.QuoteMeta("page.ApplyProductUpdatesView(*view);"),
		regexp.QuoteMeta("case productupdates::Rebuild::AsItWas:"),
		regexp.QuoteMeta("page.ApplyProductUpdatesView(page.productUpdatesView_);"),
		regexp.QuoteMeta("case productupdates::Rebuild::Keep:"),
		regexp.QuoteMeta("page.ShowProductUpdatesError(OptionalLine(answer.errorKey));"),
		regexp.QuoteMeta("if (answer.unconfirmed) page.productUpdatesUnconfirmed_ = checked;"),
		regexp.QuoteMeta("if (answer.reread) page.LoadPreferences();"))
	// the read after an unknown outcome settles it: the email row's line goes
	// when the read shows the change, the plain tick's snackbar says it
	// couldn't confirm when it does not, and a sign-out forgets it
	settle := definitionBody(t, "SettingsPage.cpp", settings,
		"void SettingsPage::SettleUnconfirmedProductUpdates(std::optional<bool> rereadChecked) {")
	signOutRequireInOrder(t, "SettingsPage::SettleUnconfirmedProductUpdates", settle,
		regexp.QuoteMeta("if (!productUpdatesUnconfirmed_) return;"),
		regexp.QuoteMeta("productUpdatesUnconfirmed_.reset();"),
		regexp.QuoteMeta("productupdates::UnconfirmedAfterReread(requested, rereadChecked);"),
		regexp.QuoteMeta("if (productUpdatesView_.ShowsEmail) {"),
		regexp.QuoteMeta("if (!unconfirmed) ShowProductUpdatesError(hstring{});"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("productupdates::ErrorKeyFor(productupdates::kErrorOutcomeUnknown)"))
	load := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::LoadPreferences() {")
	signOutRequireInOrder(t, "SettingsPage::LoadPreferences", load,
		regexp.QuoteMeta("ApplyFieldState(page.productUpdatesState_, FieldState::Failed);"),
		regexp.QuoteMeta("page.SettleUnconfirmedProductUpdates(std::nullopt);"),
		regexp.QuoteMeta("page.ApplyProductUpdatesView(view);"),
		regexp.QuoteMeta("page.SettleUnconfirmedProductUpdates(view.Checked);"))
	provideRequire(t, "SettingsPage::ResetForSignOut",
		definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ResetForSignOut() {"),
		"productUpdatesUnconfirmed_.reset();")
	resend := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnProductUpdatesResend() {")
	signOutRequireInOrder(t, "SettingsPage::OnProductUpdatesResend", resend,
		regexp.QuoteMeta("if (productUpdatesChanging_ || !productUpdatesView_.PendingConfirmation) return;"),
		regexp.QuoteMeta("SendProductUpdatesEmail(true, productUpdatesView_.Email);"))
	edited := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnProductUpdatesEmailEdited() {")
	provideRequire(t, "SettingsPage::OnProductUpdatesEmailEdited", edited,
		"if (productUpdatesEmail_.Text() != productUpdatesEmailShown_) ShowProductUpdatesError(hstring{});")
	shown := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ShowProductUpdatesError(hstring const& text) {")
	provideRequire(t, "SettingsPage::ShowProductUpdatesError", shown,
		"productUpdatesError_.Text(text);", "if (!text.empty()) Announce(productUpdatesError_);")

	// the consent's version and language are the ones the client events carry
	host := sdkHostSource(t)
	if count := len(regexp.MustCompile(`events_ = std::make_unique<ClientEventQueue>\(networkSpace_->handle\(\), appVersion_,\s*ClientEventLocale\(\)\);`).
		FindAllString(host, -1)); count != 2 {
		t.Errorf("SdkHost.cpp makes %d event queues with appVersion_ and ClientEventLocale(), want the 2 the consent's context matches", count)
	}
	provideRequire(t, "SdkHost.h", stripComments(readAppSource(t, "SdkHost.h")),
		"std::string appVersion() const { return appVersion_; }")
	provideRequire(t, "ClientEvents.cpp", stripComments(readAppSource(t, "ClientEvents.cpp")),
		`urnet_new_client_event_queue(networkSpace, "windows", appVersion.c_str(),`)
}

// The prompt's visit to Settings: a tick turned on records the prompt as where
// it was turned on, and once the preferences are read the row comes into view
// with the field focused when it takes an address; leaving Settings or signing
// out ends the visit. Back in the foreground with Settings showing, the row is
// read again (the confirmation lands outside the app). A sign-out drops the
// answers still out and takes the address out of the field.
func TestProductUpdatesSettingsVisitAndForeground(t *testing.T) {
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	provideRequire(t, "SettingsPage::BeginProductUpdatesPromptVisit",
		definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BeginProductUpdatesPromptVisit() {"),
		"productUpdatesSurface_ = urnet::ProductUpdatesSurfacePrompt;", "revealProductUpdates_ = true;")
	provideRequire(t, "SettingsPage::EndProductUpdatesPromptVisit",
		definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::EndProductUpdatesPromptVisit() {"),
		"productUpdatesSurface_ = urnet::ProductUpdatesSurfaceSettings;", "revealProductUpdates_ = false;")
	reveal := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::RevealProductUpdates() {")
	signOutRequireInOrder(t, "SettingsPage::RevealProductUpdates", reveal,
		regexp.QuoteMeta("revealProductUpdates_ = false;"),
		regexp.QuoteMeta("productupdates::EmailEditable(productUpdatesView_.Checked,"),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("rows.StartBringIntoView();"),
		regexp.QuoteMeta("if (focusEmail) email.Focus(FocusState::Programmatic);"))
	// a fresh read is the row now: an earlier change's refusal line goes (a
	// change's own re-read calls LoadPreferences and keeps its line)
	signOutRequireInOrder(t, "SettingsPage::RefreshProductUpdates",
		definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::RefreshProductUpdates() {"),
		regexp.QuoteMeta("if (!built_ || !Sdk().IsLoggedIn()) return;"),
		regexp.QuoteMeta("ShowProductUpdatesError(hstring{});"),
		regexp.QuoteMeta("LoadPreferences();"))
	signOutRequireInOrder(t, "SettingsPage::LoadSettings",
		definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::LoadSettings() {"),
		regexp.QuoteMeta("ShowProductUpdatesError(hstring{});"),
		regexp.QuoteMeta("LoadPreferences();"))
	reset := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ResetForSignOut() {")
	provideRequire(t, "SettingsPage::ResetForSignOut", reset,
		"++productUpdatesGeneration_;", "productUpdatesChanging_ = false;",
		"productUpdatesView_ = urnet::ProductUpdatesView{};", "EndProductUpdatesPromptVisit();",
		"productUpdatesEmail_.Text(hstring{});", "productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);")

	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	provideRequire(t, "MainWindow::OnNavSelectionChanged",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnNavSelectionChanged("),
		`if (previousTag == L"settings" && tag != L"settings") settings_->EndProductUpdatesPromptVisit();`)
	provideRequire(t, "MainWindow::SetPresentationActive",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetPresentationActive(bool active) {"),
		`if (active && currentTag_ == L"settings" && !previewUi_) settings_->RefreshProductUpdates();`)
}

// The prompt: offered at a start the welcome back did not take and at each
// later return to the foreground; due from this device first, the preferences
// read only then, shown when the sdk says so for the network's eligibility,
// never in a start (a presentation of the window) the welcome back showed in,
// nor over another sheet. The
// sheet tells the sdk it showed from its Opened event and what its close meant
// once ShowAsync returned; Open Settings is Settings at the row, with the
// prompt's visit begun. Nothing here connects or disconnects.
func TestProductUpdatesPromptWiring(t *testing.T) {
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	welcome := definitionBody(t, "MainWindow.xaml.cpp", window, "bool MainWindow::OfferWelcomeBack() {")
	signOutRequireInOrder(t, "MainWindow::OfferWelcomeBack", welcome,
		regexp.QuoteMeta("if (sheetOpen_) {"),
		regexp.QuoteMeta("return true;"),
		regexp.QuoteMeta("if (welcomeBack) ShowWelcomeBackSheet(*welcomeBack);"),
		regexp.QuoteMeta("if (!welcomeBack) OfferProductUpdatesPrompt();"),
		regexp.QuoteMeta("return true;"))
	welcomeSheet := definitionBody(t, "MainWindow.xaml.cpp", window,
		"winrt::fire_and_forget MainWindow::ShowWelcomeBackSheet(urnet::ReengageWelcomeBack welcomeBack) {")
	// set as the sheet goes up: a hide to the tray resets it before the close
	// it causes is settled
	signOutRequireInOrder(t, "MainWindow::ShowWelcomeBackSheet", welcomeSheet,
		regexp.QuoteMeta("self->sheetOpen_ = true;"),
		regexp.QuoteMeta("self->welcomeBackShown_ = true;"),
		regexp.QuoteMeta("co_await self->welcomeBackSheet_->Dialog().ShowAsync();"))
	// a start is a presentation: the next one may show the prompt
	provideRequire(t, "MainWindow::SetPresentationActive",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetPresentationActive(bool active) {"),
		"if (!active) welcomeBackShown_ = false;")
	offer := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferProductUpdatesPrompt() {")
	signOutRequireInOrder(t, "MainWindow::OfferProductUpdatesPrompt", offer,
		regexp.QuoteMeta("if (previewUi_ || !Sdk().IsLoggedIn()) return;"),
		regexp.QuoteMeta("if (welcomeBackShown_ || sheetOpen_ || productUpdatesPromptAsking_) return;"),
		regexp.QuoteMeta("if (!reengage || !reengage->ProductUpdatesPromptDue()) return;"),
		regexp.QuoteMeta("productUpdatesPromptAsking_ = true;"),
		regexp.QuoteMeta("Sdk().api().accountPreferencesGet("),
		regexp.QuoteMeta("view = urnet::newProductUpdatesView(result);"),
		regexp.QuoteMeta("self->productUpdatesPromptAsking_ = false;"),
		regexp.QuoteMeta("if (!view || !Sdk().IsLoggedIn()) return;"),
		regexp.QuoteMeta("if (!reengage || !reengage->ShouldShowProductUpdatesPrompt(view->PromptEligible)) return;"),
		regexp.QuoteMeta("if (self->sheetOpen_ || self->welcomeBackShown_) {"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("self->ShowProductUpdatesPrompt();"))
	show := definitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowProductUpdatesPrompt() {")
	signOutRequireInOrder(t, "MainWindow::ShowProductUpdatesPrompt", show,
		regexp.QuoteMeta("if (sheetOpen_) co_return;"),
		regexp.QuoteMeta("self->sheetOpen_ = true;"),
		regexp.QuoteMeta("urnw::ProductUpdatesPromptSheet::Create(Content().XamlRoot(), Sdk().Reengage());"),
		regexp.QuoteMeta("co_await self->productUpdatesPromptSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("outcome = self->productUpdatesPromptSheet_->Settle(result);"),
		regexp.QuoteMeta("self->sheetOpen_ = false;"),
		regexp.QuoteMeta("if (outcome == urnw::ProductUpdatesPromptSheet::Outcome::OpenSettings) {"),
		regexp.QuoteMeta("self->OpenProductUpdatesSettings();"))
	open := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenProductUpdatesSettings() {")
	signOutRequireInOrder(t, "MainWindow::OpenProductUpdatesSettings", open,
		regexp.QuoteMeta("settings_->BeginProductUpdatesPromptVisit();"),
		regexp.QuoteMeta(`if (currentTag_ != L"settings") {`),
		regexp.QuoteMeta("HomeNav().SelectedItem(SettingsNavItem());"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("settings_->RefreshProductUpdates();"))
	for name, body := range map[string]string{
		"OfferProductUpdatesPrompt": offer, "ShowProductUpdatesPrompt": show, "OpenProductUpdatesSettings": open,
	} {
		requireNone(t, "MainWindow::"+name, body, "Disconnect", "StopServiceTunnel", "ConnectSelected", "ConnectBestAvailable")
	}

	sheet := stripComments(readAppSource(t, "ProductUpdatesPromptSheet.cpp"))
	build := definitionBody(t, "ProductUpdatesPromptSheet.cpp", sheet, "void ProductUpdatesPromptSheet::Build(XamlRoot const& root) {")
	signOutRequireInOrder(t, "ProductUpdatesPromptSheet::Build", build,
		regexp.QuoteMeta(`dialog_.Title(winrt::box_value(Loc("product_updates_prompt_title")));`),
		regexp.QuoteMeta(`dialog_.PrimaryButtonText(Loc("product_updates_prompt_open"));`),
		regexp.QuoteMeta(`dialog_.CloseButtonText(Loc("not_now"));`),
		regexp.QuoteMeta("dialog_.Opened("),
		regexp.QuoteMeta(`body.Text(Loc("product_updates_prompt_body"));`),
		regexp.QuoteMeta("body.TextWrapping(TextWrapping::Wrap);"))
	provideRequire(t, "ProductUpdatesPromptSheet::OnOpened",
		definitionBody(t, "ProductUpdatesPromptSheet.cpp", sheet, "void ProductUpdatesPromptSheet::OnOpened() {"),
		"if (shown_) return;", "shown_ = true;", "reengage_->ProductUpdatesPromptShown();")
	settle := definitionBody(t, "ProductUpdatesPromptSheet.cpp", sheet,
		"ProductUpdatesPromptSheet::Outcome ProductUpdatesPromptSheet::Settle(ContentDialogResult result) {")
	signOutRequireInOrder(t, "ProductUpdatesPromptSheet::Settle", settle,
		regexp.QuoteMeta("if (!shown_) return Outcome::None;"),
		regexp.QuoteMeta("if (result == ContentDialogResult::Primary) {"),
		regexp.QuoteMeta("reengage_->ProductUpdatesPromptOpened();"),
		regexp.QuoteMeta("return Outcome::OpenSettings;"),
		regexp.QuoteMeta("reengage_->ProductUpdatesPromptDismissed();"),
		regexp.QuoteMeta("return Outcome::Dismissed;"))
	// it collects nothing itself: the address is typed in Settings
	requireNone(t, "ProductUpdatesPromptSheet.cpp", sheet, "TextBox", "accountPreferencesUpdate", "Disconnect")

	controller := appControllerSource(t)
	present := definitionBody(t, "AppController.cpp", controller, "void AppController::ReconcileWindowPresentation() {")
	provideRequireOrder(t, "AppController::ReconcileWindowPresentation", present,
		"ObserveWelcomeBack();", "ObserveProductUpdatesPrompt();")
	observe := definitionBody(t, "AppController.cpp", controller, "void AppController::ObserveProductUpdatesPrompt() {")
	signOutRequireInOrder(t, "AppController::ObserveProductUpdatesPrompt", observe,
		regexp.QuoteMeta("if (!welcomeBackAsked_ || !windowVisible_ || !window_) return;"),
		regexp.QuoteMeta("if (authState_ != AuthState::LoggedIn || !sdk_.IsLoggedIn()) return;"),
		regexp.QuoteMeta("OnUi([this] {"),
		regexp.QuoteMeta("self->OfferProductUpdatesPrompt();"))
	requireNone(t, "AppController::ObserveProductUpdatesPrompt", observe,
		"Disconnect", "StopServiceTunnel", "ConnectSelected", "ConnectBestAvailable")
}
