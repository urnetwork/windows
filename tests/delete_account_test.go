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
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("delete-account tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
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
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	submit := definitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Submit() {")
	provideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "if (self) self->ShowErasing();", "App().SignOutOfDeletedNetwork(deletedId,")
	if strings.Contains(submit, "Logout()") {
		t.Error("the sheet signs out itself, before the erase has answered")
	}
	app := stripComments(readAppSource(t, "AppController.cpp"))
	signOut := definitionBody(t, "AppController.cpp", app, "void AppController::SignOutOfDeletedNetwork(")
	provideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "signedOutNotice_.Deleted(notice);", "sdk_.Logout();")
	provideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "if (!CurrentSidecar()) {", "eraseDeletedNetwork(")
	provideRequireOrder(t, "SignOutOfDeletedNetwork", signOut, "eraseDeletedNetwork(", "finish(authlogout::NoticeForErase(erased, code));")
	// it may say so before the deletion's own answer comes
	provideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "App().DeletionSent();", "networkDelete(")
	provideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "ok || App().DeletionFailed()", "App().SignOutOfDeletedNetwork(deletedId,")
	for _, signature := range []string{"void AppController::OnAuthInvalid(const std::string& cause) {",
		"void AppController::OnAccountSignInRequired(const std::string& cause) {"} {
		provideRequireOrder(t, signature, definitionBody(t, "AppController.cpp", app, signature), "if (deletion_.Holds(cause,", "sdk_.Logout();")
	}
}
