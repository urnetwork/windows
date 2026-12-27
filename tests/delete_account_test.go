// SPDX-License-Identifier: MPL-2.0

package tests

import (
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

// A deletion confirmed here: the sheet sends it and closes, and does nothing else. The shared host hears the same answer,
// has this computer cleared with the sign-in still there to ask with, and asks for the sign-out
// (sidecar_ended_sign_in_test.go), whether or not the sheet still stands.
func TestDeletedAccountIsTheSharedHostsToEnd(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	submit := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Delete() {")
	ProvideRequireOrder(t, "DeleteAccountSheet::Delete", submit, "networkDelete(", "if (self) self->dialog_.Hide();")
	for _, own := range []string{"Logout()", "App()", "ForgetBittensorKey("} {
		if strings.Contains(submit, own) {
			t.Errorf("the sheet ends the account itself: %s", own)
		}
	}
	// a Team's pages and the page that leaves one the same
	for _, name := range []string{"TeamScreen.cpp", "TeamLeaveSheet.cpp"} {
		source := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
		for _, own := range []string{"Logout()", "App()"} {
			if strings.Contains(source, own) {
				t.Errorf("%s ends the sign-in itself: %s", name, own)
			}
		}
	}
}

// What earlier sign-ins left goes by the red button of its question alone (owner decision
// 1471): the sign-in page's button only asks, nothing else in the app starts the erase, and
// neither a size nor a day of it is logged.
func TestLeftDataGoesByItsQuestionAlone(t *testing.T) {
	const pane = "Sidecar/Areas/Account/LeftDataPane.cpp"
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name != "Sidecar/Host/SidecarHost.cpp" && strings.Contains(StripComments(source), "openLeftDataViewController(") {
			t.Errorf("%s opens the controller of what is left beside its page", name)
		}
	}
	source := StripComments(ReadAppSource(t, pane))
	if got := strings.Count(source, "controller.erase()"); got != 1 || !strings.Contains(source, ".erase = [this] {") {
		t.Errorf("the erase starts in %d places, want the question's button alone", got)
	}
	sheet := DefinitionBody(t, pane, source, "SheetParts LeftDataSheet(")
	for _, want := range []string{"NameOf(network)", "if (now.can_choose) {", ".enabled = now.can_erase,", ".danger = true,", ".agrees = true", "parts.asked += network.id",
		`Say("left_data_ur_too",`, "parts.canLeave = !erasing;"} {
		if !strings.Contains(sheet, want) {
			t.Errorf("the question about what is left lacks %s", want)
		}
	}
	if strings.Contains(source, "ForgetBittensorKey(") {
		t.Error("the app's own key goes with an erase whose question doesn't name it")
	}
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
