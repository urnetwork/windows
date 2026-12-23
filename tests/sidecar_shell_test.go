// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The sidecar's screens in the app (App/Sidecar/Host and Shell), read with
// comments blanked: what the shipped app must not lose while their gate is
// closed, and what a quit must not wait for.

// The gate and the host: closed until the sdk opens it, off the UI thread, checked
// against the sign-in, and given up at the quit in bounded time.
func TestSidecarHostWiring(t *testing.T) {
	host := stripComments(readAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	provideRequireOrder(t, "SidecarHost::End", definitionBody(t, "SidecarHost.cpp", host, "bool SidecarHost::End() {"),
		"gate_.SetSignIn(std::nullopt);", "workers_.Stop(settings_.endWaitMillis)")

	sdkHost := sdkHostSource(t)
	for signature, open := range map[string]string{
		"urnet::SidecarShellViewController SdkHost::OpenSidecarShell(std::uint64_t epoch) {":            "openSidecarShellViewController()",
		"std::pair<urnet::SidecarDaemon, urnet::Api> SdkHost::OpenSidecarDaemon(std::uint64_t epoch) {": "openSidecarDaemon(",
		"urnet::Api SdkHost::OpenMemberApi(std::uint64_t epoch) {":                                      "networkSpace_->getApi()",
	} {
		body := definitionBody(t, "SdkHost.cpp", sdkHost, signature)
		provideRequireOrder(t, signature, body, "std::scoped_lock lock(mutex_);", "!AuthEventIsCurrent(epoch)")
		provideRequireOrder(t, signature, body, "!AuthEventIsCurrent(epoch)", open)
	}
	// a shipping build has no switch of its own: only the network's answer opens the gate
	shell := definitionBody(t, "SdkHost.cpp", sdkHost,
		"urnet::SidecarShellViewController SdkHost::OpenSidecarShell(std::uint64_t epoch) {")
	debug, shipping, _ := strings.Cut(shell, "#else")
	provideRequire(t, "OpenSidecarShell in a debug build", debug, "#if defined(_DEBUG)", "shell.setDeveloperShell(")
	provideRequire(t, "OpenSidecarShell as shipped", shipping, "shell.setBuild(")
	if strings.Contains(shipping, "setDeveloperShell") || strings.Contains(shipping, "true") {
		t.Error("OpenSidecarShell lets a shipping build open the gate by itself")
	}

	controller := stripComments(readAppSource(t, "AppController.cpp"))
	provideRequireOrder(t, "the auth handler", controller, "sidecar_.SetSignIn(epoch);", "OnAuthState(s, e);")
	shutdown := definitionBody(t, "AppController.cpp", controller, "void AppController::Shutdown(")
	provideRequireOrder(t, "Shutdown", shutdown, "window_ = nullptr;", "const bool sidecarEnded = sidecar_.End();")
	provideRequire(t, "Shutdown", shutdown, "if (!sidecarEnded) LeaveAppToProcessExit();")
}

// The shipped window is what it was while the gate is closed: the shell takes the
// navigation as it opens and gives it back as it ends.
func TestSidecarShellWiring(t *testing.T) {
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	changed := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnSidecarChanged() {")
	provideRequireOrder(t, "OnSidecarChanged", changed, "if (!urnw::App().sidecarHost().isOpen()) {",
		"if (!sidecarShell_) return;")
	provideRequireOrder(t, "OnSidecarChanged", changed, "if (!sidecarShell_) return;", "OpenSidecarShell();")
	provideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "SelectDestination(tag);")
	provideRequireOrder(t, "OnNavSelectionChanged",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnNavSelectionChanged("),
		"if (sidecarShown_) return;", "ShowDestination(tag);")
	provideRequireOrder(t, "~MainWindow", definitionBody(t, "MainWindow.xaml.cpp", window, "MainWindow::~MainWindow() {"),
		"sidecarShell_.reset();", "connect_.reset();")
	// the survey's own item goes with the shipped navigation, so Settings has it then
	// and only then
	provideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "settings_->ShowSurveyRow(false);")
	provideRequire(t, "OpenSidecarShell",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenSidecarShell() {"),
		"settings_->ShowSurveyRow(true);")
	provideRequire(t, "SettingsPage.h", readAppSource(t, "SettingsPage.h"), "bool surveyRowShown_ = false;")
	provideRequireOrder(t, "BuildGeneralSection",
		definitionBody(t, "SettingsPage.cpp", stripComments(readAppSource(t, "SettingsPage.cpp")),
			"void SettingsPage::BuildGeneralSection("),
		"w_.OpenSurvey();", "ShowSurveyRow(surveyRowShown_);")
	// a destination is opened by its tag, so that it opens in either navigation
	for _, direct := range []string{"HomeNav().SelectedItem(ConnectNavItem())", "HomeNav().SelectedItem(WalletNavItem())",
		"HomeNav().SelectedItem(AccountNavItem())", "HomeNav().SelectedItem(SupportNavItem())",
		"HomeNav().SelectedItem(SettingsNavItem())"} {
		if count := strings.Count(window, direct); direct == "HomeNav().SelectedItem(ConnectNavItem())" && 1 < count ||
			direct != "HomeNav().SelectedItem(ConnectNavItem())" && 0 < count {
			t.Errorf("MainWindow selects a destination past SelectDestination: %s", direct)
		}
	}
}

// The sidecar's one copy (kit::Copy and Screen::Copy) against a clipboard that takes the
// text, refuses it, or throws.
const sidecarCopyFixture = `
#include <functional>
#include <iostream>
#include <string>
#include <vector>

using hstring = std::wstring;
enum class Answer { Takes, Refuses, Throws };
Answer answer = Answer::Takes;
int asked = 0;
hstring held;
bool inHistory = true, roams = true;

namespace winrt {
struct hresult_error {
  std::wstring message() const { return L"busy"; }
};
std::string to_string(const std::wstring& text) { return std::string(text.begin(), text.end()); }
namespace Windows::ApplicationModel::DataTransfer {
struct DataPackage {
  void SetText(const hstring& value) { text = value; }
  hstring text;
};
struct ClipboardContentOptions {
  void IsAllowedInHistory(bool on) { history = on; }
  void IsRoamable(bool on) { roamable = on; }
  bool history = true, roamable = true;
};
struct Clipboard {
  static bool SetContentWithOptions(const DataPackage& package, const ClipboardContentOptions& options) {
    ++asked;
    if (answer == Answer::Throws) throw winrt::hresult_error{};
    if (answer == Answer::Refuses) return false;
    held = package.text;
    inHistory = options.history;
    roams = options.roamable;
    return true;
  }
};
}  // namespace Windows::ApplicationModel::DataTransfer
}  // namespace winrt

template <class... Values>
void LogWarn(const char*, const Values&...) {}

namespace kit {
using ::hstring;
/*copy*/
}  // namespace kit

hstring Loc(const char* key) { return hstring(key, key + std::char_traits<char>::length(key)); }

struct Screen {
  struct {
    std::function<void(hstring)> tell;
  } context_;
  bool Copy(const kit::hstring& text, bool secret);
};
/*screen*/

int main() {
  int failures = 0;
  const auto check = [&failures](bool holds, const char* what) {
    if (holds) return;
    ++failures;
    std::cout << "FAIL " << what << "\n";
  };
  std::vector<hstring> told;
  Screen screen;
  screen.context_.tell = [&told](hstring words) { told.push_back(words); };
  check(screen.Copy(L"a password", true) && held == L"a password", "a copy that was taken");
  check(told == std::vector<hstring>{L"copied"}, "and is said once");
  check(!inHistory && !roams, "a secret stays out of the history and the other devices");
  check(screen.Copy(L"an address", false) && inHistory && roams, "what is no secret may be kept");
  for (const Answer refusal : {Answer::Refuses, Answer::Throws}) {
    told.clear();
    asked = 0;
    answer = refusal;
    check(!screen.Copy(L"a code", true), "a refused copy answers false");
    check(told.empty(), "a refused copy is not said to be copied");
    check(asked == 1 && held == L"an address", "and is not tried again without the options");
  }
  return failures ? 1 : 0;
}
`

// "Copied" is said only once the clipboard has the text, by every copy button of the
// sidecar's screens: they have one copy between them.
func TestSidecarSaysCopiedOnlyWhenItIs(t *testing.T) {
	copies := definitionBody(t, "Kit.cpp", stripComments(readAppSource(t, "Sidecar/Kit/Kit.cpp")),
		"bool Copy(const hstring& text, bool secret) {")
	says := definitionBody(t, "Screen.cpp", stripComments(readAppSource(t, "Sidecar/Shell/Screen.cpp")),
		"bool Screen::Copy(const kit::hstring& text, bool secret) {")
	run := func(says string) (string, error) {
		return runUiWaitFixture(t, "sidecar-copy", fillFixture(sidecarCopyFixture, map[string]string{
			"/*copy*/": copies, "/*screen*/": says,
		}))
	}
	if output, err := run(says); err != nil {
		t.Fatalf("the sidecar's copy: %v\n%s", err, output)
	}
	// the control: words that do not wait for the clipboard's answer
	unasked := strings.Replace(says, "if (!kit::Copy(text, secret)) return false;", "kit::Copy(text, secret);", 1)
	if output, err := run(unasked); err == nil || !strings.Contains(output, "FAIL a refused copy is not said to be copied") {
		t.Errorf("a copy that is said whatever became of it was not caught: %v\n%s", err, output)
	}

	// no screen has a copy, or the word for it, of its own
	for file, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		if !strings.HasPrefix(file, "Sidecar/") {
			continue
		}
		if strings.Contains(code, "Clipboard::Set") && file != "Sidecar/Kit/Kit.cpp" {
			t.Errorf("%s sets the clipboard past kit::Copy", file)
		}
		if strings.Contains(code, "\"copied\"") && file != "Sidecar/Shell/Screen.cpp" {
			t.Errorf("%s says that something was copied past Screen::Copy", file)
		}
	}
	// the approved value's card, which has a sentence of its own for it
	provideRequire(t, "RecordsScreen.cpp", stripComments(readAppSource(t, "Sidecar/Areas/Burner/RecordsScreen.cpp")),
		`copiedStep_ == step.record ? Loc("burner_records_guided_done")`,
		"if (Copy(winrt::to_hstring(record), true)) copiedStep_ = record;")
}
