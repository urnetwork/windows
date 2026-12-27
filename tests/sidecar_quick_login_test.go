// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Find a login: what it works out for itself (App/Sidecar/Areas/Burner/QuickLoginRules.h)
// as a C++ spec, and the order of what only Windows can run: a password goes to the
// clipboard with its marks or not at all, and is typed into the one window that the person
// was in.

func TestSidecarQuickLoginRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the quick login spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-quick-login-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-quick-login-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-quick-login-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar quick login: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

func TestSidecarQuickLoginKeepsSecretsShort(t *testing.T) {
	platform := StripComments(ReadAppSource(t, sidecarBurnerDir+"QuickLoginPlatform.cpp"))
	put := DefinitionBody(t, "QuickLoginPlatform.cpp", platform, "bool QuickClipboard::Put(")
	ProvideRequireOrder(t, "QuickClipboard::Put", put, "(!secret || PutMarks()) &&", "PutBytes(CF_UNICODETEXT,")
	for _, mark := range []string{"ExcludeClipboardContentFromMonitorProcessing", "CanIncludeInClipboardHistory", "CanUploadToCloudClipboard"} {
		if !strings.Contains(platform, mark) {
			t.Errorf("a password is copied without the mark %s", mark)
		}
	}
	clear := DefinitionBody(t, "QuickLoginPlatform.cpp", platform, "bool QuickClipboard::Clear()")
	ProvideRequireOrder(t, "QuickClipboard::Clear", clear, "if (!clipboard) return false;", "if (::GetClipboardOwner() == owner_) ::EmptyClipboard();")
	// one call for the whole text: between two of them another window could come to the front
	if strings.Count(platform, "::SendInput(") != 1 {
		t.Error("a text is typed in more than one piece")
	}
	front := DefinitionBody(t, "QuickLoginPlatform.cpp", platform, "FrontWindow FrontWindow::Now()")
	ProvideRequireOrder(t, "FrontWindow::Now", front, "::GetCurrentProcessId()", "front.canType_ = theirs && ours && *theirs <= *ours;")

	window := StripComments(ReadAppSource(t, sidecarBurnerDir+"QuickLogin.cpp"))
	if strings.Count(window, "quick::TypeText(") != 1 {
		t.Error("the window types in more places than one")
	}
	typing := DefinitionBody(t, "QuickLogin.cpp", window, "void BeginTyping()")
	ProvideRequireOrder(t, "BeginTyping", typing, "!front_.CanTypeInto() || !front_.IsThere() || !quick::CanType(text_)", "front_.IsInFront(), quick::HoldsKeys()")
	ProvideRequireOrder(t, "BeginTyping", typing, "front_.IsInFront(), quick::HoldsKeys()", "quick::TypeText(text_)")
	build := DefinitionBody(t, "QuickLogin.cpp", window, "void Build()")
	if !strings.Contains(build, "std::make_unique<btkeyplatform::CaptureExclusion>(hwnd_)") {
		t.Error("the window is in pictures of the screen")
	}
	hide := DefinitionBody(t, "QuickLogin.cpp", window, "void Hide()")
	for _, gone := range []string{"holder_.Close();", "snapshot_.reset();", "logins_.clear();", "quick::Wipe(text_);", "head_.reset();", "list_.reset();"} {
		if !strings.Contains(hide, gone) {
			t.Errorf("the hidden window keeps something: no %s", gone)
		}
	}
	for _, source := range []string{platform, window} {
		for _, line := range strings.Split(source, "\n") {
			if strings.Contains(line, "Log") && (strings.Contains(line, "text") || strings.Contains(line, "query") || strings.Contains(line, "login.")) {
				t.Errorf("a log line may name what was looked for: %s", strings.TrimSpace(line))
			}
		}
	}

	// it is there only with the person's sidecar, and takes its copies along as the app ends
	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	for _, want := range []string{"quickLogin_->OnHost();", "quickLogin_->OnLocked();", "quickLogin_.reset();"} {
		if !strings.Contains(controller, want) {
			t.Errorf("AppController lacks %s", want)
		}
	}
}

// A browser starts the app's program for the extension: that is seen before anything of the
// app begins, and the app that it starts isn't the browser's.
func TestSidecarNativeHostIsFirst(t *testing.T) {
	entry := DefinitionBody(t, "main.cpp", StripComments(ReadAppSource(t, "main.cpp")), "int __stdcall wWinMain(")
	body := strings.TrimSpace(entry[strings.Index(entry, "{")+1:])
	if !strings.HasPrefix(body, "if (const std::optional<int> served = urnw::RunAsNativeHost()) return *served;") {
		t.Error("something of the app begins before the native host is looked for")
	}
	host := StripComments(ReadAppSource(t, "NativeHost.cpp"))
	open := DefinitionBody(t, "NativeHost.cpp", host, "bool OpenApp()")
	for _, want := range []string{"CREATE_BREAKAWAY_FROM_JOB", "nullptr, nullptr, FALSE, flags"} {
		if !strings.Contains(open, want) {
			t.Errorf("the app is started from the browser without %s", want)
		}
	}
	if strings.Contains(host, "Log") {
		t.Error("the native host writes into the app's log")
	}
}
