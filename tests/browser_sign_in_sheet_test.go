// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The "Sign in with browser" sheet (App/BrowserSignInSheet.cpp) is the paste flow and
// nothing else: "Open ur.io" opens the site to sign in at, and the one-time auth code the
// person pastes is signed in with by the page that hosts the sheet, once it has closed
// (auth_link_wiring_test.go pins that half). The browser approval that shared the sheet was
// removed (owner, 2026-12-09; browser_approval_removed_test.go). The sheet needs WinRT, so
// these read its source with every comment blanked.

func browserSignInSheetSource(t *testing.T) string {
	t.Helper()
	path := filepath.Join(repositoryRoot(t), "app", "src", "App", "BrowserSignInSheet.cpp")
	if _, err := os.Stat(path); err != nil {
		t.Fatal("BrowserSignInSheet.cpp is missing: the browser sign-in sheet has its own file")
	}
	return stripComments(lf(readFileOrFail(t, path)))
}

// The sheet opens the site to sign in at, observes the launcher, and holds the code in a
// password box until Sign in closes it on the code; it signs no one in, opens no other page
// and closes only through its own dialog (a hide to the tray sweeps every sheet).
func TestBrowserSignInSheetIsThePasteFlow(t *testing.T) {
	sheet := browserSignInSheetSource(t)
	for _, forbidden := range []string{
		"Dialog().Hide()", "CloseButtonClick(", "mutex_", "SignInWithAuthCode(", "LoginWithCode(", "Sdk()",
		"urnetwork://", "Clipboard", "TextBox ", "BeginApproval", "ApprovalOffered", "RedeemApprovedCode",
	} {
		if strings.Contains(sheet, forbidden) {
			t.Errorf("BrowserSignInSheet.cpp uses %q: the sheet is the paste flow, and the page that hosts it signs in", forbidden)
		}
	}
	// the one page it opens, and every launch of the browser is awaited
	provideRequire(t, "BrowserSignInSheet.cpp", sheet, `constexpr const wchar_t* kManualSignInUrl = L"https://ur.io";`,
		"co_await LaunchInBrowser(hstring{kManualSignInUrl});")
	if count := strings.Count(sheet, "LaunchInBrowser("); count != 3 { // the declaration, the call and the definition
		t.Errorf("BrowserSignInSheet.cpp names LaunchInBrowser %d times; the button's coroutine alone launches the browser", count)
	}
	for _, launch := range regexp.MustCompile(`(co_await\s+)?winrt::Windows::System::Launcher::LaunchUriAsync\(`).FindAllStringSubmatch(sheet, -1) {
		if launch[1] == "" {
			t.Error("BrowserSignInSheet.cpp discards a LaunchUriAsync result: the sheet observes the launcher's verdict")
		}
	}
	// the field holds a credential: a password box, emptied when it is submitted and when the sheet closes
	provideRequire(t, "BrowserSignInSheet.cpp", sheet,
		"pasteBox_ = PasswordBox();", "pasteBox_.PasswordRevealMode(PasswordRevealMode::Hidden);")
	signOutRequireInOrder(t, "BrowserSignInSheet::SubmitPastedCode",
		definitionBody(t, "BrowserSignInSheet.cpp", sheet, "void BrowserSignInSheet::SubmitPastedCode() {"),
		regexp.QuoteMeta("pasted_ = Narrow(pasteBox_.Password().c_str());"), regexp.QuoteMeta(`pasteBox_.Password(L"");`))
	provideRequire(t, "BrowserSignInSheet::OnClosed",
		definitionBody(t, "BrowserSignInSheet.cpp", sheet, "void BrowserSignInSheet::OnClosed() {"),
		"closed_ = true;", `pasteBox_.Password(L"");`)
	// Sign in closes the sheet on the code, Enter in the field is Sign in, and the sheet opens on its field
	build := definitionBody(t, "BrowserSignInSheet.cpp", sheet, "void BrowserSignInSheet::Build(XamlRoot const& root) {")
	provideRequire(t, "BrowserSignInSheet::Build", build,
		"theme::Track(dialog_);", `dialog_.SecondaryButtonText(Loc("sign_in"));`, `dialog_.CloseButtonText(Loc("cancel"));`,
		"dialog_.DefaultButton(ContentDialogButton::Secondary);", "if (auto self = weak.lock()) self->SubmitPastedCode();",
		"if (auto self = weak.lock()) self->pasteBox_.Focus(FocusState::Programmatic);",
		"if (auto self = weak.lock()) self->OpenManualSignIn();")
	if strings.Contains(build, "PrimaryButtonText(") {
		t.Error("the sheet has a primary button: its bar is Sign in and Cancel, and Open ur.io is in the sheet")
	}
	// it lives in its own file, so the seedphrase sheet's Closing handler is still the first in AuthSheets.cpp
	if strings.Contains(stripComments(lf(readAppSource(t, "AuthSheets.cpp"))), "BrowserSignInSheet") {
		t.Error("AuthSheets.cpp holds the browser sign-in sheet: build_contract_test.go finds the seedphrase sheet's Closing handler first in that file")
	}
}

// The coroutine nobody awaits keeps every call that can throw on the sheet inside a try:
// an exception that leaves a fire-and-forget coroutine ends the app.
func TestBrowserSignInSheetCoroutineLetsNoExceptionOut(t *testing.T) {
	sheet := browserSignInSheetSource(t)
	signOutRequireInOrder(t, "BrowserSignInSheet::OpenManualSignIn",
		definitionBody(t, "BrowserSignInSheet.cpp", sheet, "winrt::fire_and_forget BrowserSignInSheet::OpenManualSignIn() {"),
		regexp.QuoteMeta("starting_ = true;"), regexp.QuoteMeta("try {"), regexp.QuoteMeta("co_await LaunchInBrowser("),
		regexp.QuoteMeta("} catch (...) {"), regexp.QuoteMeta("starting_ = false;"))
	signOutRequireInOrder(t, "LaunchInBrowser",
		definitionBody(t, "BrowserSignInSheet.cpp", sheet, "winrt::Windows::Foundation::IAsyncOperation<bool> LaunchInBrowser(hstring url) {"),
		regexp.QuoteMeta("try {"), regexp.QuoteMeta("co_await winrt::Windows::System::Launcher::LaunchUriAsync("),
		regexp.QuoteMeta("} catch (...) {"), regexp.QuoteMeta("launched = false;"), regexp.QuoteMeta("co_return launched;"))
}

// The sheet looks up only its own strings, each a key the localization store tags windows,
// so it adds nothing to the store's backlog.
func TestBrowserSignInSheetUsesOnlyItsStrings(t *testing.T) {
	sheet := browserSignInSheetSource(t)
	allowed := map[string]bool{
		"adv_browser_sign_in_title": true, "adv_browser_sign_in_body": true, "adv_open_ur_io": true,
		"sso_browser_open_failed": true, "auth_code": true, "sign_in": true, "cancel": true,
	}
	tagged := map[string]bool{}
	for _, line := range strings.Split(lf(readAppSource(t, filepath.Join("Strings", "windows-keys.txt"))), "\n") {
		tagged[strings.TrimSpace(line)] = true
	}
	used := 0
	for _, match := range regexp.MustCompile(`\b(?:Loc|LocBox|Adv|AdvW)\(\s*"([a-z0-9_]+)"`).FindAllStringSubmatch(sheet, -1) {
		used++
		switch key := match[1]; {
		case !allowed[key]:
			t.Errorf("the sheet looks up %q, which is not one of its strings", key)
		case !tagged[key]:
			t.Errorf("the sheet looks up %q, which the store does not tag windows", key)
		}
	}
	if used == 0 {
		t.Fatal("no string lookups found in BrowserSignInSheet.cpp; update this contract")
	}
	provideRequire(t, "BrowserSignInSheet.cpp", sheet, `Adv("adv_open_ur_io", L"Open ur.io")`, `Loc("sso_browser_open_failed")`)
}
