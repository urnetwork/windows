// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the delete-account outcome (Common/DeleteAccountOutcome.h):
// a deletion the server refuses keeps the user signed in and shows why.
func TestDeleteAccountOutcome(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("delete-account tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "delete-account-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "Common"),
		filepath.Join(root, "app", "tools", "delete-account-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build delete-account tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("delete account: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A deletion confirmed here (AppController::SignOutOfDeletedNetwork): the sidecar erases
// what this computer kept of the account with the sign-in still there to ask with, and the
// app signs out after its answer, whether or not the sheet still stands. The server's own
// report of the deletion doesn't sign out under it.
func TestDeletedAccountIsErasedBeforeTheSignOut(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	submit := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Submit() {")
	ProvideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "if (self) self->ShowErasing();", "App().SignOutOfDeletedNetwork(signIn, deletedId,")
	if strings.Contains(submit, "Logout()") {
		t.Error("the sheet signs out itself, before the erase has answered")
	}
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	signOut := DefinitionBody(t, "AppController.cpp", app, "void AppController::SignOutOfDeletedNetwork(")
	ProvideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "signedOutNotice_.Deleted(notice);", "sdk_.Logout();")
	ProvideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "if (!CurrentSidecar()) {", "eraseDeletedNetwork(")
	ProvideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "eraseDeletedNetwork(", "finish(authlogout::NoticeForErase(erased, errorId));")
	// it may say so before the deletion's own answer comes
	ProvideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "App().DeletionSent();", "networkDelete(")
	ProvideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "ok || App().DeletionFailed()", "App().SignOutOfDeletedNetwork(signIn, deletedId,")
	// somebody else signed in meanwhile: their sign-in erases nothing and doesn't end
	ProvideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "const auto signIn = App().DeletionSent();", "networkDelete(")
	ProvideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "if (signIn && !sdk_.AuthEventIsCurrent(*signIn)) {", "eraseDeletedNetwork(")
	if strings.Contains(signOut, "sidecar_.signIn()") {
		t.Error("the sign-out asks for the sign-in of now, not for the one that sent the deletion")
	}
	// somebody signed in to a Team deletes their personal network: that one is kept, without
	// the Team's name
	ProvideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "KeepDeletedNetwork(networkId);", "sdk_.Logout();")
	keep := DefinitionBody(t, "AppController.cpp", app, "void AppController::KeepDeletedNetwork(")
	ProvideRequireOrder(t, "KeepDeletedNetwork", keep, "value_or(std::string()) == networkId;", "{.id = networkId, .name = its ? jwt->NetworkName : std::string()}")
	for _, signature := range []string{"void AppController::OnAuthInvalid(const std::string& cause) {",
		"void AppController::OnAccountSignInRequired(const std::string& cause) {"} {
		ProvideRequireOrder(t, signature, DefinitionBody(t, "AppController.cpp", app, signature), "if (deletion_.Holds(cause,", "sdk_.Logout();")
	}
}

// What earlier sign-ins left goes by the red button of its question alone (owner decision
// 1471): the sign-in page's button only asks, nothing else in the app starts the erase, and
// neither a size nor a day of it is logged.
func TestLeftDataGoesByItsQuestionAlone(t *testing.T) {
	const pane = "Sidecar/Areas/Account/LeftDataPane.cpp"
	calls := 0
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	if err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || (filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h") {
			return err
		}
		name, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		found := strings.Count(StripComments(ReadAppSource(t, filepath.ToSlash(name))), "eraseLeftData(")
		if found != 0 && filepath.ToSlash(name) != pane {
			t.Errorf("%s erases what earlier sign-ins left", name)
		}
		calls += found
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	if calls != 1 {
		t.Errorf("the erase is called in %d places, want 1", calls)
	}

	source := StripComments(ReadAppSource(t, pane))
	erase := DefinitionBody(t, pane, source, "void LeftDataPane::Erase()")
	ProvideRequireOrder(t, "LeftDataPane::Erase", erase, "if (step_ != LeftDataStep::Asks && step_ != LeftDataStep::Failed) return;", "eraseLeftData(")
	// the rows that the person left chosen, and an erase of none is none
	ProvideRequireOrder(t, "LeftDataPane::Erase", erase, "if (asked_.chosen.empty()) return;", "urnet::StringList(asked_.chosen.begin(), asked_.chosen.end())")
	if got := strings.Count(source, "Erase();"); got != 1 || !strings.Contains(source, ".erase = [this] { Erase(); }") {
		t.Errorf("the erase starts in %d places, want the question's button alone", got)
	}
	ask := DefinitionBody(t, pane, source, "void LeftDataPane::Ask()")
	ProvideRequireOrder(t, "LeftDataPane::Ask", ask, "if (!signedOut_ || !left_.some || step_ != LeftDataStep::Closed) return;", "SetStep(LeftDataStep::Asks);")
	sheet := DefinitionBody(t, pane, source, "SheetParts LeftDataSheet(")
	for _, want := range []string{"NameOf(network)", "if (1 < networks.size()) {", ".enabled = !asked.chosen.empty(),", `Say("left_data_ur_too",`} {
		if !strings.Contains(sheet, want) {
			t.Errorf("the question about what is left lacks %s", want)
		}
	}
	// what the app keeps beside the sdk goes as after the erase of a deleted network
	erased := DefinitionBody(t, pane, source, "void LeftDataPane::Erased(")
	ProvideRequireOrder(t, "LeftDataPane::Erased", erased, "if (!failed && result && result->ok) {", "if (!stays) ForgetDeletedNetwork();")
	ProvideRequireOrder(t, "LeftDataPane::Erased", erased, "SetStep(LeftDataStep::Erased);", "SidecarLeftDataInUse")
	if strings.Count(source, "LogWarn(") != 1 || strings.Contains(source, "LogInfo(") {
		t.Error("the page logs more than that its question did not show")
	}
	if window := ReadAppSource(t, "MainWindow.xaml.cpp"); strings.Count(window, "leftData_->Ask()") != 1 {
		t.Error("the question about what is left opens from more than its button")
	}

	// below everything else of the first step, and hidden until something is left
	markup := ReadAppSource(t, "MainWindow.xaml")
	link := strings.Index(markup, `x:Name="LeftDataLink"`)
	if link < 0 {
		t.Fatal("the sign-in page has no way to erase what is left")
	}
	rest := markup[link:]
	end := strings.Index(rest, "/>")
	if !strings.Contains(rest[:end], `Visibility="Collapsed"`) || !strings.HasPrefix(strings.TrimSpace(rest[end+2:]), "</StackPanel>") {
		t.Error("the erase isn't the last thing on the sign-in page, or shows before anything was found")
	}
}
