// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// What the sidecar's pages of Settings work out for themselves
// (App/Sidecar/Areas/Settings/PrivateInputRules.h) as a C++ spec.
func TestSidecarSettingsRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar settings spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-settings-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-settings-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-settings-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar settings: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// The dialog for a private input follows those rules: each way that ends a request empties
// the fields before anything is drawn again, and no secret goes through the kit's Field,
// which tells its text at each letter.
func TestSidecarPrivateInputWiring(t *testing.T) {
	const file = "Sidecar/Areas/Settings/PrivateInput.cpp"
	dialog := StripComments(ReadAppSource(t, file))
	for signature, order := range map[string][2]string{
		"void PrivateInput::OnHost() {":               {"if (rules_.OnHost()) Forget();", "Draw();"},
		"void PrivateInput::SetLocked(bool locked) {": {"if (rules_.SetLocked(locked)) Forget();", "Draw();"},
		"void PrivateInput::Take(const Asked* now) {": {"if (rules_.OnSnapshot(", "Draw();"},
		"void PrivateInput::Draw() {":                 {"slot_.Close();", "SetOpen(!dialog.empty());"},
		"void PrivateInput::Give(std::function<void(const PrivateInputController&, int64_t requestVersion)> act) {": {
			"if (rules_.OnAnswered()) Forget();", "Draw();\n}"},
	} {
		ProvideRequireOrder(t, signature, DefinitionBody(t, file, dialog, signature)+"}", order[0], order[1])
	}
	for _, not := range []string{"kit::Field", "Clipboard", "e.what()"} {
		if strings.Contains(dialog, not) {
			t.Errorf("%s has %s", file, not)
		}
	}
	field := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/SecretField.cpp"))
	ProvideRequire(t, "SecretField.cpp", field, "PasswordRevealMode::Hidden", "::SecureZeroMemory(bytes_.data(), bytes_.size());")

	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	ProvideRequireOrder(t, "SidecarShell::End", DefinitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"privateInput_.reset();", "callbacks_.leaveOutOfCapture(false);")
	ProvideRequireOrder(t, "SidecarShell::SetLocked", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetLocked(bool locked) {"),
		"privateInput_->SetLocked(locked);", "Cover();")
	ProvideRequire(t, "SidecarShell::OnHost", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnHost() {"),
		"privateInput_->OnHost();")
	ProvideRequire(t, "SidecarShell::OnSecret", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnSecret() {"),
		"privateInput_->isOpen()")
}
