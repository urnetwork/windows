// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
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

	// each of the daemon's actions with a button does something when it is pressed
	words := stripComments(readAppSource(t, "Sidecar/Core/StateWords.h"))
	buttons := definitionBody(t, "StateWords.h", words, "inline const char* DaemonActionKey(std::string_view action) {")
	do := definitionBody(t, "SidecarHost.cpp", host, "void SidecarHost::Do(const std::string& actionId) {")
	actions := regexp.MustCompile(`action == ("\w+")`).FindAllStringSubmatch(buttons, -1)
	if len(actions) < 5 {
		t.Errorf("DaemonActionKey: found %d actions with a button, expected 5 or more", len(actions))
	}
	for _, action := range actions {
		provideRequire(t, "SidecarHost::Do", do, "actionId == "+action[1])
	}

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
	// in Arabic and Persian the shell mirrors the navigation, and gives it back as it was
	shell := stripComments(readAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	provideRequire(t, "SidecarShell::Build", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Build() {"),
		"frame_.nav.FlowDirection(", "frame_.destinations.FlowDirection(xaml::FlowDirection::LeftToRight);")
	provideRequire(t, "SidecarShell::End", definitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"part.ClearValue(xaml::FrameworkElement::FlowDirectionProperty());")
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

// A page has one kind of digits: a number or a time that is shown goes through the
// kit's OwnDigits, CountText and MoneyText or Shell/Words.h, not from the shipped
// pages' functions, whose digits are Latin in every language, into a text.
func TestSidecarNumbersHaveTheLanguagesDigits(t *testing.T) {
	root := filepath.Join(repositoryRoot(t), "app", "src", "App", "Sidecar")
	shown := regexp.MustCompile(`(?:to_hstring|Widen|InSentence)\((?:urnw::)?(?:FormatLocal\w+|RelativeTime|Format\w*Compact)\(`)
	if !shown.MatchString("winrt::to_hstring(FormatLocalCount(count))") || shown.MatchString("OwnDigits(FormatLocalCount(count))") {
		t.Fatal("the pattern does not tell a shown number from one in the language's digits")
	}
	files := 0
	err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h" {
			return err
		}
		files++
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for _, use := range shown.FindAllString(stripComments(string(source)), -1) {
			t.Errorf("%s: %s...) shows Latin digits in every language", filepath.Base(path), use)
		}
		return nil
	})
	if err != nil || files < 40 {
		t.Fatalf("read %d of the sidecar's files: %v", files, err)
	}
	kit := stripComments(readAppSource(t, "Sidecar/Kit/Kit.cpp"))
	provideRequire(t, "StaleLine", definitionBody(t, "Kit.cpp", kit, "hstring StaleLine(const ReadView& view) {"), "LanguageZero()")
	provideRequire(t, "FactsLine", definitionBody(t, "Words.cpp", stripComments(readAppSource(t, "Sidecar/Shell/Words.cpp")),
		"kit::hstring FactsLine(const std::vector<kit::hstring>& facts) {"), "LanguageZero()")
}
