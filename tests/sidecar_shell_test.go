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
	// the daemon this process runs takes no more work first, and ends after the last call to it
	provideRequireOrder(t, "SidecarHost::BeginEnd", definitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"urnet::drainSidecarInApp();", "gate_.SetSignIn(std::nullopt);")
	provideRequireOrder(t, "SidecarHost::BeginEnd", definitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"gate_.SetSignIn(std::nullopt);", "loops_.worker([millis = static_cast<int64_t>(budget.count())] {")
	provideRequireOrder(t, "SidecarHost::BeginEnd", definitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"loops_.worker(", "urnet::closeSidecarInApp(millis)")
	// Windows' own password prompt opens over the window, and over nothing while it is away
	provideRequire(t, "SidecarHost::SetForeground", definitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::SetForeground(bool foreground, HWND window) {"),
		"urnet::setSidecarInAppPromptWindow(foreground ? static_cast<int64_t>(reinterpret_cast<intptr_t>(window)) : 0);")
	// a Team that nobody had paid for is tried again as the window comes to the front, and once its plan is on;
	// no other refusal is
	provideRequire(t, "SidecarHost::SetForeground", definitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::SetForeground(bool foreground, HWND window) {"),
		"if (!foreground || now - triedUnpaidTeam_ < settings_.unpaidTeamRest) return;",
		"if (SetUpUnpaidTeam()) triedUnpaidTeam_ = now;")
	provideRequire(t, "SidecarHost::SetUpUnpaidTeam", definitionBody(t, "SidecarHost.cpp", host,
		"bool SidecarHost::SetUpUnpaidTeam() {"),
		"if (daemon().actionErrorId != kTeamUnpaid || !daemon().busyId.empty()) return false;", `Do("pair");`)
	provideRequire(t, "TeamPlanScreen.cpp", stripComments(readAppSource(t, "Sidecar/Areas/Account/TeamPlanScreen.cpp")),
		"if (!std::exchange(planOn_, snapshot->plan_on) && snapshot->plan_on) host().SetUpUnpaidTeam();")
	// what has not closed yet is not dropped: it goes on until the process ends
	provideRequire(t, "SidecarHost::AwaitEnd", definitionBody(t, "SidecarHost.cpp", host,
		"bool SidecarHost::AwaitEnd(std::chrono::steady_clock::time_point deadline) {"), "workers_.Settle(")

	// each of the daemon's actions with a button does something when it is pressed
	words := stripComments(readAppSource(t, "Sidecar/Core/StateWords.h"))
	buttons := definitionBody(t, "StateWords.h", words, "inline const char* DaemonActionKey(std::string_view action) {")
	do := definitionBody(t, "SidecarHost.cpp", host, "void SidecarHost::Do(const std::string& actionId) {")
	actions := regexp.MustCompile(`action == ("\w+")`).FindAllStringSubmatch(buttons, -1)
	if len(actions) < 4 {
		t.Errorf("DaemonActionKey: found %d actions with a button, expected 4 or more", len(actions))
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
	// this process runs the services: the sdk is never left to look for a ur to start
	provideRequireOrder(t, "OpenSidecarDaemon", definitionBody(t, "SdkHost.cpp", sdkHost,
		"std::pair<urnet::SidecarDaemon, urnet::Api> SdkHost::OpenSidecarDaemon(std::uint64_t epoch) {"),
		"settings.in_app = true;", "api.openSidecarDaemon(asyncLocalState_->getLocalState(), {}, settings)")
	for name, source := range appSourceFiles(t, ".cpp") {
		if name != "SdkHost.cpp" && strings.Contains(stripComments(source), "openSidecarDaemon(") {
			t.Errorf("%s opens the daemon beside SdkHost::OpenSidecarDaemon", name)
		}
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
	provideRequireOrder(t, "Shutdown", shutdown, "window_ = nullptr;", "sidecar_.BeginEnd(")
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
	provideRequire(t, "SettingsPage.h", readAppSource(t, "SettingsPage.h"), "bool surveyRowShown_ = false;",
		"bool startupSidecarLineShown_ = false;")
	// so does the line that says what a start at the sign-in is good for, unless the person's own ur has the sidecar
	provideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "settings_->ShowStartupSidecarLine(false);")
	provideRequireOrder(t, "OnSidecarChanged", changed, "OpenSidecarShell();",
		"settings_->ShowStartupSidecarLine(urnw::App().sidecarHost().endsWithApp());")
	provideRequireOrder(t, "BuildGeneralSection",
		definitionBody(t, "SettingsPage.cpp", stripComments(readAppSource(t, "SettingsPage.cpp")),
			"void SettingsPage::BuildGeneralSection("),
		`Loc("launch_urnetwork_on_system_startup")`, `Supporting(startupSidecarLine_, Loc("settings_startup_sidecar_line"));`)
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
	// that the network needs a newer version stands over everything else, with the way to it,
	// and goes with the shell
	content := definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::BuildContent() {")
	provideRequire(t, "SidecarShell::BuildContent", content, `self->host_.Do("update_app");`)
	provideRequireOrder(t, "SidecarShell::BuildContent", content,
		"place(updateLine_->root(), kUpdateRow, 0, 2);", "place(migrationBar_->root(), kMigrationRow, 0, 2);")
	provideRequire(t, "SidecarShell::ShowLines", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::ShowLines() {"),
		"Snapshot().update_required", `Loc("sidecar_update_required")`)
	provideRequire(t, "SidecarShell::OnHost", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnHost() {"), "ShowLines();")
	provideRequire(t, "SidecarShell::End", definitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"updateLine_->root().as<xaml::UIElement>()")
	// a page's controllers stop when it has left, not where a width gives it another place
	// or the window is minimized (tools/sidecar-core-tests.cpp InSightCases)
	provideRequire(t, "SidecarShell::Show", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Show() {"),
		"Put(list, page);", "inSight_.Show(list, page, sight_);", "OnSecret();")
	controller := stripComments(readAppSource(t, "AppController.cpp"))
	provideRequireOrder(t, "ReconcileWindowPresentation", definitionBody(t, "AppController.cpp", controller,
		"void AppController::ReconcileWindowPresentation() {"),
		"SetSidecarSight();", "if (windowVisible_ == active) return;")
	provideRequire(t, "AppController::SetSidecarSight", definitionBody(t, "AppController.cpp", controller,
		"void AppController::SetSidecarSight() {"),
		"self->SetSidecarSight({.shown = windowShown_, .minimized = windowMinimized_, .behind = !windowFocused_});")
	presentation := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetPresentationActive(bool active) {")
	if strings.Contains(presentation, "sidecarShell_") {
		t.Error("a minimized window must not stop the sidecar's pages")
	}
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

// A secret on a page: at Win+L, and whenever the window goes behind another or is minimized,
// it hides behind its Show, and what can't is covered. Windows' own small pictures of the
// window, over the taskbar and at Alt+Tab, show it even where it is left out of captures,
// which it is while a secret shows. The rules are tools/sidecar-core-tests.cpp's SecretCases
// and CoverCases.
func TestSidecarSecretWiring(t *testing.T) {
	source := func(name string) string { return stripComments(readAppSource(t, name)) }
	tray := source("TrayIcon.cpp")
	provideRequireOrder(t, "TrayIcon::Create", definitionBody(t, "TrayIcon.cpp", tray, "bool TrayIcon::Create("),
		"hwnd_ = ::CreateWindowExW(", "::WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION)")
	provideRequireOrder(t, "TrayIcon::Destroy", definitionBody(t, "TrayIcon.cpp", tray, "void TrayIcon::Destroy() {"),
		"::WTSUnRegisterSessionNotification(hwnd_);", "::DestroyWindow(hwnd_);")
	provideRequire(t, "TrayIcon::WndProc", tray, "case WM_WTSSESSION_CHANGE:",
		"self->cb_.onSessionLock(wParam == WTS_SESSION_LOCK);")
	provideRequire(t, "App.vcxproj", readAppSource(t, "App.vcxproj"), "wtsapi32.lib;")
	provideRequire(t, "AppController.cpp", source("AppController.cpp"),
		"cb.onSessionLock = [this](bool locked) { SetSidecarLocked(locked); };",
		"if (windowFocused_) SetSidecarLocked(false);",
		".minimized = windowMinimized_, .behind = !windowFocused_}")
	provideRequireOrder(t, "Window.Activated", source("AppController.cpp"),
		"windowFocused_ = args.WindowActivationState() != WindowActivationState::Deactivated;", "SetSidecarSight();")
	provideRequireOrder(t, "Window.Activated", source("AppController.cpp"),
		"SetSidecarSight();", "if (windowFocused_) SetSidecarLocked(false);")

	shell := source("Sidecar/Shell/SidecarShell.cpp")
	provideRequireOrder(t, "SidecarShell::SetLocked", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetLocked(bool locked) {"),
		"if (locked) inSight_.HideSecrets();", "Cover();")
	setSight := definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetSight(const Sight& sight) {")
	provideRequireOrder(t, "SidecarShell::SetSight", setSight,
		"const bool leaves = IsAway(sight) && !IsAway(sight_);", "sight_ = sight;")
	provideRequireOrder(t, "SidecarShell::SetSight", setSight, "if (leaves) inSight_.HideSecrets();", "Cover();")
	// a secret that comes while the window is behind another is covered as it comes
	provideRequire(t, "SidecarShell::OnSecret", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnSecret() {"), "Cover();")
	provideRequire(t, "SidecarShell::Cover", definitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Cover() {"),
		"Covers(sight_, locked_, inSight_.showsSecret())", "screens_.Opacity(opacity);", "if (sheet_) sheet_.Opacity(opacity);")
	provideRequireOrder(t, "SidecarShell::RunDialog", definitionBody(t, "SidecarShell.cpp", shell, "SidecarShell::RunDialog("),
		"Cover();", "co_await dialog.ShowAsync();")
	provideRequireOrder(t, "SidecarShell::End", definitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"inSight_ = {};", "callbacks_.leaveOutOfCapture(false);")
	provideRequireOrder(t, "Screen::Tell", source("Sidecar/Shell/Screen.h"),
		"holder.SetDrawing(DrawsIn(sight, showsSecret));", "holder.SetShown(sight.shown);")
	// a preview's secrets are written in it, and its picture is what it is for
	provideRequireOrder(t, "MainWindow::LeaveOutOfCapture",
		definitionBody(t, "MainWindow.xaml.cpp", source("MainWindow.xaml.cpp"), "void MainWindow::LeaveOutOfCapture(bool leave) {"),
		"if (previewUi_) return;", "std::make_unique<urnw::btkeyplatform::CaptureExclusion>(hwnd);")

	category := source("Sidecar/Areas/Burner/CategoryScreen.cpp")
	provideRequire(t, "CategoryScreen", category, "category.hideReveal();",
		"ShowsSecret(!secret_.empty() || (!drawnPassword_.empty() && !hidesPassword_) ||")
	// not one that is still asked for: ur's unlock takes the front from this window
	provideRequireOrder(t, "CategoryScreen::HideSecret", category, "if (!secret_.empty()) {\n      secret_ = {};", "category.hideReveal();")
	provideRequire(t, "CategoryScreen", category, "hidesPassword_ = true;")
	provideRequireOrder(t, "NewCategoryScreen::HideSecret", source("Sidecar/Areas/Burner/NewCategoryScreen.cpp"),
		"if (password_.empty()) return;", "hidesPassword_ = true;")
	// no controller any more: a sheet with a password goes before the protection does
	provideRequireOrder(t, "CategoryScreen::Draw", category, "held_ = {};", "DrawSheet();\n      TellSecret();")
	provideRequire(t, "NewCategoryScreen", source("Sidecar/Areas/Burner/NewCategoryScreen.cpp"),
		"ShowsSecret(!password_.empty() && !hidesPassword_);")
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

struct ScreenContext {
  std::function<void(hstring)> tell;
};
struct Screen {
  ScreenContext context_;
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
// sidecar's screens and sheets: they have one copy between them.
func TestSidecarSaysCopiedOnlyWhenItIs(t *testing.T) {
	copies := definitionBody(t, "Kit.cpp", stripComments(readAppSource(t, "Sidecar/Kit/Kit.cpp")),
		"bool Copy(const hstring& text, bool secret) {")
	screen := stripComments(readAppSource(t, "Sidecar/Shell/Screen.cpp"))
	says := definitionBody(t, "Screen.cpp", screen,
		"bool CopyAndSay(const ScreenContext& context, const kit::hstring& text, bool secret) {") + "\n" +
		definitionBody(t, "Screen.cpp", screen, "bool Screen::Copy(const kit::hstring& text, bool secret) {")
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
			t.Errorf("%s says that something was copied past CopyAndSay", file)
		}
	}
	// the approved value's card, which has a sentence of its own for it
	provideRequire(t, "RecordsScreen.cpp", stripComments(readAppSource(t, "Sidecar/Areas/Burner/RecordsScreen.cpp")),
		`copiedStep_ == step.record ? Loc("burner_records_guided_done")`,
		"if (Copy(winrt::to_hstring(record), true)) copiedStep_ = record;")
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
