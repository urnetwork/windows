// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// What the pages over Storage work out for themselves (App/Sidecar/Core/KeptChangesWords.h) as
// a C++ spec.
func TestSidecarStorageRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar storage spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-storage-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-storage-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-storage-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar storage: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// What was written here and isn't in the storage goes only by the person's choice (decision
// 1480): one press sends it, for the versions that stood there, what can't be taken back asks
// first, and a question over versions that changed goes away.
func TestSidecarKeptChangesAreThePersonsToDecide(t *testing.T) {
	const name = "Sidecar/Areas/Storage/StorageConflictsScreen.cpp"
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, name)), "constexpr int64_t kSampleTime")
	for _, want := range []string{"c.settleConflict(key, versionKey, take)", "c.saveVersions(", "c.compareConflict(", "c.clearConflictDone("} {
		if got := strings.Count(page, want); got != 1 {
			t.Errorf("%s calls %q in %d places, want 1", name, want, got)
		}
	}
	take := memberBody(t, page, "void Take(const Conflict& conflict, const Choice& choice) {")
	ProvideRequireOrder(t, name, take, "QuestionOf(conflict, choice)", "if (!question) {")
	ProvideRequireOrder(t, name, take, "question->action.run = settle;", "question_ = Ask(")
	drop := memberBody(t, page, "void DropQuestion(const std::vector<Conflict>& rows) {")
	if !strings.Contains(drop, "row.version_key == askedVersion_") || !strings.Contains(drop, "question.Hide();") {
		t.Error("a question over versions that changed stays open")
	}
	// all are in view and alike: none is the filled button, and none is chosen ahead
	if !strings.Contains(page, "kit::Actions pair{.equal = true};") || strings.Contains(page, ".primary = true") {
		t.Error("one of the choices is pushed on the person")
	}
	// the text of a file is text
	if !strings.Contains(page, ".title = winrt::to_hstring(version.text), .code = true") {
		t.Error("a version's text isn't drawn as it is")
	}
	// signing out and erasing count them
	for path, wants := range map[string][]string{
		"Sidecar/Areas/Account/SignOutQuestion.cpp": {
			`CountOf("sign_out_unsaved_changes", now.unsaved_change_count)`,
			`now.changes_unread ? Loc("sign_out_unsaved_changes_unknown")`,
		},
		"Sidecar/Areas/Account/DeletedNetworkScreen.cpp": {
			`"deleted_network_unsaved_changes", now.unsaved_change_count`,
			`if (now.changes_unread) lines.push_back(Loc("deleted_network_unsaved_changes_unknown"));`,
		},
		"Sidecar/Areas/Storage/StorageScreen.cpp": {`if (0 < storage.conflict_count) {`, "urnet::SidecarStorageWaitsFull"},
	} {
		source := StripComments(ReadAppSource(t, path))
		for _, want := range wants {
			if !strings.Contains(source, want) {
				t.Errorf("%s lacks %q", path, want)
			}
		}
	}
}
