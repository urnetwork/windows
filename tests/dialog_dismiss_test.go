// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// Every dialog closes on Escape and on a click outside it, through one helper
// (App/DialogDismiss.h; mmm/DESIGNSTYLE.md "Dialogs close with a click outside or
// Escape"). WinUI brings the Escape and not the click. The app itself needs
// Windows, so its wiring is read here.

// Compile and execute the rule of the click (App/DialogDismissPolicy.h).
func TestDialogDismissPolicy(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("dialog dismiss tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "dialog-dismiss-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "dialog-dismiss-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build dialog dismiss tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("dialog dismiss: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Every ContentDialog the app makes takes the helper in the function that makes
// it, so a new one that does not is found here.
func TestEveryContentDialogClosesOnDismiss(t *testing.T) {
	t.Parallel()
	made := 0
	for name, source := range appSourceFiles(t, ".cpp") {
		code := StripComments(source)
		for _, match := range themeDialogConstructionPattern.FindAllStringIndex(code, -1) {
			made++
			body := code[match[0]:]
			if end := definitionEnd.FindStringIndex(body); end != nil {
				body = body[:end[0]]
			}
			if !strings.Contains(body, "dismiss::CloseOnDismiss(") {
				line := strings.Count(code[:match[0]], "\n") + 1
				t.Errorf("%s:%d makes a ContentDialog that a click outside does not close (dismiss::CloseOnDismiss)", name, line)
			}
		}
	}
	if made == 0 {
		t.Fatal("no ContentDialog constructions found; update this contract")
	}
}

// The helper listens on the layer WinUI puts around the dialog, and holds Escape
// to the same rule as the click.
func TestDialogDismissHelper(t *testing.T) {
	t.Parallel()
	source := StripComments(ReadAppSource(t, "DialogDismiss.cpp"))
	ProvideRequire(t, "DialogDismiss.cpp", source,
		`constexpr const wchar_t* kSmokeLayer = L"SmokeLayerBackground";`)
	signOutRequireInOrder(t, "dismiss::CloseOnDismiss",
		DefinitionBody(t, "DialogDismiss.cpp", source, "void CloseOnDismiss(ContentDialog const& dialog, Dismissal dismissal) {"),
		regexp.QuoteMeta("dialog.Hide();"),
		regexp.QuoteMeta("dialog.Opened("),
		regexp.QuoteMeta("SmokeLayerOf(opened.XamlRoot());"),
		regexp.QuoteMeta("ListenForClick(layer, state,"),
		regexp.QuoteMeta("dialog.PreviewKeyDown("),
		regexp.QuoteMeta("if (args.KeyStatus().WasKeyDown ||"),
		regexp.QuoteMeta("|| !Allowed(state->dismissal)) {"),
		regexp.QuoteMeta("args.Handled(true);"))

	// the second half of a double click presses nothing under the closed dialog
	signOutRequireInOrder(t, "ListenForClick",
		DefinitionBody(t, "DialogDismiss.cpp", source, "void ListenForClick("),
		regexp.QuoteMeta("if (!Allowed(state->dismissal)) return;"),
		regexp.QuoteMeta("HoldClicks(root.Content());"),
		regexp.QuoteMeta("RunClose(*state);"))
	signOutRequireInOrder(t, "HoldClicks",
		DefinitionBody(t, "DialogDismiss.cpp", source, "winrt::fire_and_forget HoldClicks("),
		regexp.QuoteMeta("content.IsHitTestVisible(false);"),
		regexp.QuoteMeta("::GetDoubleClickTime()"),
		regexp.QuoteMeta("content.IsHitTestVisible(true);"))
	// a layer of the window takes the focus to its close button, never out of a
	// dialog someone types in, and a held Escape closes it once
	signOutRequireInOrder(t, "dismiss::CloseOnDismiss for a layer",
		DefinitionBody(t, "DialogDismiss.cpp", source, "void CloseOnDismiss(FrameworkElement const& layer, FrameworkElement const& card,"),
		regexp.QuoteMeta("if (!args.KeyStatus().WasKeyDown) RunClose(*state);"),
		regexp.QuoteMeta("if (SmokeLayerOf(shown.XamlRoot())) return;"),
		regexp.QuoteMeta("button.Focus(FocusState::Programmatic);"))

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "MainWindow.xaml.cpp", window,
		"urnw::dismiss::AppReturned();",
		"urnw::dismiss::CloseOnDismiss(ReferralCelebrationOverlay(), ReferralCelebrationCard(),",
		"ReferralCelebrationClose(), [weak] {")
	ProvideRequire(t, "MainWindow::ApplyAuthState",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAuthState("),
		"if (!loggedIn) urnw::dismiss::ForgetDrafts();")
}

// What is shown once stays until its button closes it, and so does the card
// page. Of the two sheets with a step to go back to, Escape takes the step and a
// click outside closes.
func TestDialogDismissHoldsWhatWouldBeLost(t *testing.T) {
	t.Parallel()
	for _, held := range []struct{ file, function, want string }{
		{"AuthSheets.cpp", "void SeedphraseDisplaySheet::Build(", "dismissal.allowed=[]{returnfalse;};"},
		{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Build(", "return!self||self->flow_.CanDismiss();"},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::Build(",
			"return!self||(!self->screen_.busy&&!self->screen_.save_now);"},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::Build(", "self->CloseNow();"},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::Build(", "returnself&&!self->screen_.busy&&self->StepBack();"},
		{"Top200ClaimSheet.cpp", "void Top200ClaimSheet::Build(", "self->CloseNow();"},
		{"Top200ClaimSheet.cpp", "void Top200ClaimSheet::Build(", "returnself&&self->StepBack();"},
		{"BalanceSheets.cpp", "void UpgradeSheet::Build(",
			"return!self||(self->page_!=Page::Checkout&&!self->paidRefund_.Unsaved()&&" +
				"!trialquestion::HoldsSheet(self->trialView_,std::chrono::steady_clock::now()-self->answeringSince_));"},
		{"Sidecar/Kit/Kit.cpp", "std::shared_ptr<Sheet> Sheet::Make(",
			"return!self||(self->canLeave_&&!self->givesOnce_);"},
		{"Sidecar/Shell/Parts.cpp", "void SheetSlot::Draw(", "sheet_->SetGivesOnce(parts.givesOnce&&!taken_);"},
	} {
		body := DefinitionBody(t, held.file, StripComments(ReadAppSource(t, held.file)), held.function)
		if !strings.Contains(sessionsCode(body), held.want) {
			t.Errorf("%s %s: missing %s", held.file, held.function, held.want)
		}
	}
}

// The sidecar's sheets that give a key, a code or a link that nothing shows again
// wait for its copy, one copy each; and a page that says so is one of them.
func TestSidecarSheetsHoldWhatTheyGiveOnce(t *testing.T) {
	t.Parallel()
	once := []string{"FileLinks.cpp", "NetworkSharesScreen.cpp", "TeamAccessScreen.cpp", "TeamAuditScreen.cpp",
		"TeamSignInScreen.cpp"}
	taken := regexp.MustCompile(`if \(Copy\([^;]*, true\)\) \w+_\.Taken\(\);`)
	var holds []string
	for name, source := range appSourceFiles(t, ".cpp") {
		code := StripComments(source)
		gives := strings.Count(code, "parts.givesOnce = ")
		if name == "Sidecar/Shell/Parts.cpp" {
			continue
		}
		if copies := len(taken.FindAllString(code, -1)); copies != gives {
			t.Errorf("%s holds %d sheets for what they give once, and lets %d go at the copy", name, gives, copies)
		}
		if gives != 0 {
			holds = append(holds, strings.TrimPrefix(name, "Sidecar/Areas/Account/"))
		} else if strings.Contains(code, `WordsItem("once", Loc("team_secret_once"))`) {
			t.Errorf("%s shows a secret once, on a sheet that a stray click closes (SheetParts.givesOnce)", name)
		}
	}
	slices.Sort(holds)
	if !slices.Equal(holds, once) {
		t.Errorf("the sheets that give something once are in %q; want %q", holds, once)
	}
}

// A draft is what the user typed, never a password, a code, a key or a card.
func TestDialogDraftsHoldNoSecret(t *testing.T) {
	t.Parallel()
	var names []string
	kept := regexp.MustCompile(`dismiss::KeepDraft\([^,]+, (?:"([a-z0-9-]+)"|(k\w+)),`)
	for _, source := range appSourceFiles(t, ".cpp") {
		for _, match := range kept.FindAllStringSubmatch(StripComments(source), -1) {
			names = append(names, match[1]+match[2])
		}
	}
	slices.Sort(names)
	want := []string{"add-sign-in", "api-key-name", "email-change", "extender-import",
		"guest-conversion", "kControlDohDraft", "kDnsDraft", "network-server-api", "network-server-connect",
		"network-server-host", "payout-address", "referral-network", "top200-binding"}
	if !slices.Equal(names, want) {
		t.Errorf("the dialogs keep the drafts %q; want %q", names, want)
	}
	// The Control DoH list lands after its sheet opened, off a read on another
	// thread: its draft is of the text that read brought, and only the first read
	// takes it back. Kept with the box alone it would be lost, or be one nobody
	// typed.
	doh := StripComments(ReadAppSource(t, "ControlDohSettings.cpp"))
	signOutRequireInOrder(t, "ControlDohBlock::ApplyLoaded",
		DefinitionBody(t, "ControlDohSettings.cpp", doh, "void ControlDohBlock::ApplyLoaded("),
		regexp.QuoteMeta("urlsBox_.Text(H(ControlDohText(*urls)));"),
		regexp.QuoteMeta("read_ = urlsBox_.Text();"),
		regexp.QuoteMeta("if (first && keepsDraft_) {"),
		regexp.QuoteMeta("dismiss::TakeDraft(kControlDohDraft);"),
		regexp.QuoteMeta("draft->read == read_"))
	ProvideRequire(t, "ControlDohBlock::KeepDraft",
		DefinitionBody(t, "ControlDohSettings.cpp", doh, "void ControlDohBlock::KeepDraft("),
		"if (!self || !self->loaded_ || self->urlsBox_.Text() == self->read_) return {};",
		"return ControlDohDraft{self->read_, self->urlsBox_.Text()};")
	signOutRequireInOrder(t, "ControlDohSheet::Create",
		DefinitionBody(t, "ControlDohSettings.cpp", doh, "std::shared_ptr<ControlDohSheet> ControlDohSheet::Create("),
		regexp.QuoteMeta("sheet->block_->KeepDraft(sheet->dialog_);"),
		regexp.QuoteMeta("sheet->block_->Load();"))
}
