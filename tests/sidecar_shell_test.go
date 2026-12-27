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
	host := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	// the daemon this process runs takes no more work first, and ends after the last call to it
	ProvideRequireOrder(t, "SidecarHost::BeginEnd", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"urnet::drainSidecarInApp();", "gate_.SetSignIn(std::nullopt);")
	ProvideRequireOrder(t, "SidecarHost::BeginEnd", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"gate_.SetSignIn(std::nullopt);", "loops_.worker([millis = static_cast<int64_t>(budget.count())] {")
	ProvideRequireOrder(t, "SidecarHost::BeginEnd", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"),
		"loops_.worker(", "urnet::closeSidecarInApp(millis)")
	// Windows' own password prompt opens over the window, and over nothing while it is away
	ProvideRequire(t, "SidecarHost::SetForeground", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::SetForeground(bool foreground, HWND window) {"),
		"urnet::setSidecarInAppPromptWindow(foreground ? static_cast<int64_t>(reinterpret_cast<intptr_t>(window)) : 0);")
	// a service, a cloud or a plan is signed in to in the browser: each sidecar has the app's launcher before
	// anything asks whether that can begin, it opens https alone, and what went wrong names no address
	ProvideRequireOrder(t, "DesktopDaemon::getSnapshot", DefinitionBody(t, "SidecarHost.cpp", host,
		"DesktopDaemon::View DesktopDaemon::getSnapshot() const {"),
		"sidecar.setPageOpener(pageOpener_);", "std::make_shared<const Attached>")
	ProvideRequire(t, "SidecarHost::SidecarHost", host, "daemon.SetPageOpener(PageOpener(ui));")
	links := StripComments(ReadAppSource(t, "Sidecar/Shell/Links.cpp"))
	ProvideRequire(t, "PageOpener", DefinitionBody(t, "Links.cpp", links, "urnet::SidecarPageOpener PageOpener(Post ui) {"),
		"return OpenPageOn(ui, address, kPageWait, LaunchPage);")
	launch := DefinitionBody(t, "Links.cpp", links,
		"winrt::fire_and_forget LaunchPage(std::string address, std::function<void(bool opened)> done) {")
	ProvideRequire(t, "LaunchPage", launch, `if (uri.SchemeName() == L"https") opened = co_await`, "done(opened);")
	for _, told := range regexp.MustCompile(`Log\w+\([^;]*;`).FindAllString(launch, -1) {
		if strings.Contains(told, "address") || strings.Contains(told, "message()") || strings.Contains(told, "uri") {
			t.Errorf("LaunchPage: a log can hold the address of a sign-in: %s", told)
		}
	}
	// a Team that nobody had paid for is tried again as the window comes to the front, and once its plan is on;
	// no other refusal is
	ProvideRequire(t, "SidecarHost::SetForeground", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::SetForeground(bool foreground, HWND window) {"),
		"if (!foreground || now - triedUnpaidTeam_ < settings_.unpaidTeamRest) return;",
		"if (SetUpUnpaidTeam()) triedUnpaidTeam_ = now;")
	ProvideRequire(t, "SidecarHost::SetUpUnpaidTeam", DefinitionBody(t, "SidecarHost.cpp", host,
		"bool SidecarHost::SetUpUnpaidTeam() {"),
		"if (daemon().actionErrorId != kTeamUnpaid || !daemon().busyId.empty()) return false;", `Do("pair");`)
	ProvideRequire(t, "TeamPlanScreen.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamPlanScreen.cpp")),
		"if (!std::exchange(planOn_, snapshot->plan_on) && snapshot->plan_on) host().SetUpUnpaidTeam();")
	// what has not closed yet is not dropped: it goes on until the process ends
	ProvideRequire(t, "SidecarHost::AwaitEnd", DefinitionBody(t, "SidecarHost.cpp", host,
		"bool SidecarHost::AwaitEnd(std::chrono::steady_clock::time_point deadline) {"), "workers_.Settle(")

	// each of the daemon's actions with a button does something when it is pressed
	words := StripComments(ReadAppSource(t, "Sidecar/Core/StateWords.h"))
	buttons := DefinitionBody(t, "StateWords.h", words, "inline const char* DaemonActionKey(std::string_view action) {")
	do := DefinitionBody(t, "SidecarHost.cpp", host, "void SidecarHost::Do(const std::string& actionId) {")
	actions := regexp.MustCompile(`action == ("\w+")`).FindAllStringSubmatch(buttons, -1)
	if len(actions) < 4 {
		t.Errorf("DaemonActionKey: found %d actions with a button, expected 4 or more", len(actions))
	}
	for _, action := range actions {
		ProvideRequire(t, "SidecarHost::Do", do, "actionId == "+action[1])
	}

	sdkHost := SdkHostSource(t)
	for signature, open := range map[string]string{
		"urnet::SidecarShellViewController SdkHost::OpenSidecarShell(std::uint64_t epoch) {":            "openSidecarShellViewController()",
		"std::pair<urnet::SidecarDaemon, urnet::Api> SdkHost::OpenSidecarDaemon(std::uint64_t epoch) {": "openSidecarDaemon(",
		"urnet::Api SdkHost::OpenMemberApi(std::uint64_t epoch) {":                                      "networkSpace_->getApi()",
	} {
		body := DefinitionBody(t, "SdkHost.cpp", sdkHost, signature)
		ProvideRequireOrder(t, signature, body, "std::scoped_lock lock(mutex_);", "!AuthEventIsCurrent(epoch)")
		ProvideRequireOrder(t, signature, body, "!AuthEventIsCurrent(epoch)", open)
	}
	// this process runs the services: the sdk is never left to look for a ur to start
	ProvideRequireOrder(t, "OpenSidecarDaemon", DefinitionBody(t, "SdkHost.cpp", sdkHost,
		"std::pair<urnet::SidecarDaemon, urnet::Api> SdkHost::OpenSidecarDaemon(std::uint64_t epoch) {"),
		"settings.in_app = true;", "api.openSidecarDaemon(asyncLocalState_->getLocalState(), {}, settings)")
	for name, source := range appSourceFiles(t, ".cpp") {
		if name != "SdkHost.cpp" && strings.Contains(StripComments(source), "openSidecarDaemon(") {
			t.Errorf("%s opens the daemon beside SdkHost::OpenSidecarDaemon", name)
		}
	}
	// a shipping build has no switch of its own: only the network's answer opens the gate
	shell := DefinitionBody(t, "SdkHost.cpp", sdkHost,
		"urnet::SidecarShellViewController SdkHost::OpenSidecarShell(std::uint64_t epoch) {")
	debug, shipping, _ := strings.Cut(shell, "#else")
	ProvideRequire(t, "OpenSidecarShell in a debug build", debug, "#if defined(_DEBUG)", "shell.setDeveloperShell(")
	ProvideRequire(t, "OpenSidecarShell as shipped", shipping, "shell.setBuild(")
	if strings.Contains(shipping, "setDeveloperShell") || strings.Contains(shipping, "true") {
		t.Error("OpenSidecarShell lets a shipping build open the gate by itself")
	}

	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequireOrder(t, "the auth handler", controller, "sidecar_.SetSignIn(epoch);", "OnAuthState(s, e);")
	shutdown := DefinitionBody(t, "AppController.cpp", controller, "void AppController::Shutdown(")
	ProvideRequireOrder(t, "Shutdown", shutdown, "window_ = nullptr;", "sidecar_.BeginEnd(")
}

// The shipped window is what it was while the gate is closed: the shell takes the
// navigation as it opens and gives it back as it ends.
func TestSidecarShellWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	changed := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnSidecarChanged() {")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "if (!urnw::App().sidecarHost().isOpen()) {",
		"if (!sidecarShell_) return;")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "if (!sidecarShell_) return;", "OpenSidecarShell();")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "SelectDestination(tag);")
	ProvideRequireOrder(t, "OnNavSelectionChanged",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnNavSelectionChanged("),
		"if (sidecarShown_) return;", "ShowDestination(tag);")
	ProvideRequireOrder(t, "~MainWindow", DefinitionBody(t, "MainWindow.xaml.cpp", window, "MainWindow::~MainWindow() {"),
		"sidecarShell_.reset();", "connect_.reset();")
	// the survey's own item goes with the shipped navigation, so Settings has it then
	// and only then
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "settings_->ShowSurveyRow(false);")
	ProvideRequire(t, "OpenSidecarShell",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenSidecarShell() {"),
		"settings_->ShowSurveyRow(true);")
	ProvideRequire(t, "SettingsPage.h", ReadAppSource(t, "SettingsPage.h"), "bool surveyRowShown_ = false;",
		"bool startupSidecarLineShown_ = false;")
	// so does the line that says what a start at the sign-in is good for, unless the person's own ur has the sidecar
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "sidecarShell_->End()", "settings_->ShowStartupSidecarLine(false);")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "OpenSidecarShell();",
		"settings_->ShowStartupSidecarLine(urnw::App().sidecarHost().endsWithApp());")
	ProvideRequireOrder(t, "BuildGeneralSection",
		DefinitionBody(t, "SettingsPage.cpp", StripComments(ReadAppSource(t, "SettingsPage.cpp")),
			"void SettingsPage::BuildGeneralSection("),
		`Loc("launch_urnetwork_on_system_startup")`, `Supporting(startupSidecarLine_, Loc("settings_startup_sidecar_line"));`)
	ProvideRequireOrder(t, "BuildGeneralSection",
		DefinitionBody(t, "SettingsPage.cpp", StripComments(ReadAppSource(t, "SettingsPage.cpp")),
			"void SettingsPage::BuildGeneralSection("),
		"w_.OpenSurvey();", "ShowSurveyRow(surveyRowShown_);")
	// in Arabic and Persian the shell mirrors the navigation, and gives it back as it was
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	ProvideRequire(t, "SidecarShell::Build", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Build() {"),
		"frame_.nav.FlowDirection(", "frame_.destinations.FlowDirection(xaml::FlowDirection::LeftToRight);")
	ProvideRequire(t, "SidecarShell::End", DefinitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"part.ClearValue(xaml::FrameworkElement::FlowDirectionProperty());")
	// that the network needs a newer version stands over everything else, with the way to it,
	// and goes with the shell
	content := DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::BuildContent() {")
	ProvideRequire(t, "SidecarShell::BuildContent", content, `self->host_.Do("update_app");`)
	ProvideRequireOrder(t, "SidecarShell::BuildContent", content,
		"place(updateLine_->root(), kUpdateRow, 0, 2);", "place(migrationBar_->root(), kMigrationRow, 0, 2);")
	ProvideRequire(t, "SidecarShell::ShowLines", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::ShowLines() {"),
		"Snapshot().update_required", `Loc("sidecar_update_required")`)
	ProvideRequire(t, "SidecarShell::OnHost", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnHost() {"), "ShowLines();")
	ProvideRequire(t, "SidecarShell::End", DefinitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"updateLine_->root().as<xaml::UIElement>()")
	// a page's controllers stop when it has left, not where a width gives it another place
	// or the window is minimized (tools/sidecar-core-tests.cpp InSightCases)
	ProvideRequire(t, "SidecarShell::Show", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Show() {"),
		"Put(list, page);", "inSight_.Show(list, page, sight_);", "OnSecret();")
	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequireOrder(t, "ReconcileWindowPresentation", DefinitionBody(t, "AppController.cpp", controller,
		"void AppController::ReconcileWindowPresentation() {"),
		"SetSidecarSight();", "if (windowVisible_ == active) return;")
	ProvideRequire(t, "AppController::SetSidecarSight", DefinitionBody(t, "AppController.cpp", controller,
		"void AppController::SetSidecarSight() {"),
		"self->SetSidecarSight({.shown = windowShown_, .minimized = windowMinimized_, .behind = !windowFocused_});")
	presentation := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetPresentationActive(bool active) {")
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
	source := func(name string) string { return StripComments(ReadAppSource(t, name)) }
	tray := source("TrayIcon.cpp")
	ProvideRequireOrder(t, "TrayIcon::Create", DefinitionBody(t, "TrayIcon.cpp", tray, "bool TrayIcon::Create("),
		"hwnd_ = ::CreateWindowExW(", "::WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION)")
	ProvideRequireOrder(t, "TrayIcon::Destroy", DefinitionBody(t, "TrayIcon.cpp", tray, "void TrayIcon::Destroy() {"),
		"::WTSUnRegisterSessionNotification(hwnd_);", "::DestroyWindow(hwnd_);")
	ProvideRequire(t, "TrayIcon::WndProc", tray, "case WM_WTSSESSION_CHANGE:",
		"self->cb_.onSessionLock(wParam == WTS_SESSION_LOCK);")
	ProvideRequire(t, "App.vcxproj", ReadAppSource(t, "App.vcxproj"), "wtsapi32.lib;")
	ProvideRequire(t, "AppController.cpp", source("AppController.cpp"),
		"cb.onSessionLock = [this](bool locked) { SetSidecarLocked(locked); };",
		"if (windowFocused_) SetSidecarLocked(false);",
		".minimized = windowMinimized_, .behind = !windowFocused_}")
	ProvideRequireOrder(t, "Window.Activated", source("AppController.cpp"),
		"windowFocused_ = args.WindowActivationState() != WindowActivationState::Deactivated;", "SetSidecarSight();")
	ProvideRequireOrder(t, "Window.Activated", source("AppController.cpp"),
		"SetSidecarSight();", "if (windowFocused_) SetSidecarLocked(false);")

	shell := source("Sidecar/Shell/SidecarShell.cpp")
	ProvideRequireOrder(t, "SidecarShell::SetLocked", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetLocked(bool locked) {"),
		"if (locked) inSight_.HideSecrets();", "Cover();")
	setSight := DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetSight(const Sight& sight) {")
	ProvideRequireOrder(t, "SidecarShell::SetSight", setSight,
		"const bool leaves = IsAway(sight) && !IsAway(sight_);", "sight_ = sight;")
	ProvideRequireOrder(t, "SidecarShell::SetSight", setSight, "if (leaves) inSight_.HideSecrets();", "Cover();")
	// a secret that comes while the window is behind another is covered as it comes
	ProvideRequire(t, "SidecarShell::OnSecret", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnSecret() {"), "Cover();")
	ProvideRequire(t, "SidecarShell::Cover", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Cover() {"),
		"Covers(sight_, locked_, inSight_.showsSecret())", "screens_.Opacity(opacity);", "if (sheet_) sheet_.Opacity(opacity);")
	ProvideRequireOrder(t, "SidecarShell::RunDialog", DefinitionBody(t, "SidecarShell.cpp", shell, "SidecarShell::RunDialog("),
		"Cover();", "co_await dialog.ShowAsync();")
	ProvideRequireOrder(t, "SidecarShell::End", DefinitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"inSight_ = {};", "callbacks_.leaveOutOfCapture(false);")
	ProvideRequireOrder(t, "Screen::Tell", source("Sidecar/Shell/Screen.h"),
		"holder.SetDrawing(DrawsIn(sight, showsSecret));", "holder.SetShown(sight.shown);")
	// a preview's secrets are written in it, and its picture is what it is for
	ProvideRequireOrder(t, "MainWindow::LeaveOutOfCapture",
		DefinitionBody(t, "MainWindow.xaml.cpp", source("MainWindow.xaml.cpp"), "void MainWindow::LeaveOutOfCapture(bool leave) {"),
		"if (previewUi_) return;", "std::make_unique<urnw::btkeyplatform::CaptureExclusion>(hwnd);")

	category := source("Sidecar/Areas/Burner/CategoryScreen.cpp")
	ProvideRequire(t, "CategoryScreen", category, "category.hideReveal();",
		"ShowsSecret(!secret_.empty() || (!drawnPassword_.empty() && !hidesPassword_) ||")
	// not one that is still asked for: ur's unlock takes the front from this window
	ProvideRequireOrder(t, "CategoryScreen::HideSecret", category, "if (!secret_.empty()) {\n      secret_ = {};", "category.hideReveal();")
	ProvideRequire(t, "CategoryScreen", category, "hidesPassword_ = true;")
	ProvideRequireOrder(t, "NewCategoryScreen::HideSecret", source("Sidecar/Areas/Burner/NewCategoryScreen.cpp"),
		"if (password_.empty()) return;", "hidesPassword_ = true;")
	// no controller any more: a sheet with a password goes before the protection does
	ProvideRequireOrder(t, "CategoryScreen::Draw", category, "held_ = {};", "DrawSheet();\n      TellSecret();")
	ProvideRequire(t, "NewCategoryScreen", source("Sidecar/Areas/Burner/NewCategoryScreen.cpp"),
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

// The link of a public name lets in whoever has it, where the name is for those (DESIGN-UI.md
// BR6): it is for Open and Copy, Windows keeps no copy of it, and the page and the log have
// the host alone.
func TestSidecarPublicNamesLinkIsASecret(t *testing.T) {
	sidecar := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar")
	page, _, _ := strings.Cut(readFileOrFail(t, filepath.Join(sidecar, "Areas", "Account", "PublicNamesScreen.cpp")),
		"// ---- to look at with no account")
	// asked for once, then in each of the two presses, and once whether there is one
	if got := strings.Count(strings.ReplaceAll(page, "name.url_secret", ""), "name.url"); got != 4 {
		t.Errorf("PublicNamesScreen.cpp reads a name's link %d times, want 4", got)
	}
	// a new one ends the one before, so it is asked first
	if got := strings.Count(page, "newLink("); got != 1 {
		t.Errorf("PublicNamesScreen.cpp makes a new link in %d places, want the question alone", got)
	}
	if !strings.Contains(page, `Loc("publish_name_new_link_line")`) {
		t.Error("the question before a new link doesn't say what becomes of the old one")
	}
	for _, want := range []string{
		"[url = name.url] { OpenLink(url); }",
		"[this, url = name.url] { Copy(winrt::to_hstring(url), true); }",
		"[this, key = name.key] { AskAbout(key, true); }",
	} {
		if strings.Count(page, want) != 1 {
			t.Errorf("PublicNamesScreen.cpp lacks %q", want)
		}
	}
	links := readFileOrFail(t, filepath.Join(sidecar, "Shell", "Links.cpp"))
	if strings.Contains(links, "e.message()") {
		t.Error("Links.cpp logs Windows' own words of an error, which can hold the link")
	}
}

// A name that stays until the person ends it (decision 1553) is never said to have a time, nor
// a number of days: its choice is a value of the sdk's.
func TestSidecarPublicNameWithoutAnEnd(t *testing.T) {
	const name = "PublicNamesScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	ProvideRequireOrder(t, "StateWords", DefinitionBody(t, name, page, "hstring StateWords(const Name& name) {"),
		`if (name.until_ended) return Loc("publish_name_open_until_ended");`, `Say("bot_thr_until",`)
	choices := MemberBody(t, name, page, "void AddChoices(std::vector<kit::Item>& items, const Form& form, bool working) {")
	ProvideRequireOrder(t, "AddChoices", choices, "millis == urnet::SidecarPublishNameUntilEndedMillis", `Loc("publish_name_until_ended")`)
	ProvideRequireOrder(t, "AddChoices", choices, `Loc("publish_name_until_ended")`, "bot::DurationText(millis / 1000)")
}

// A name that waits after a restart says what for, or which limit of the plan is used up. It
// has no time, since it may wait for days.
func TestSidecarPublicNameThatWaits(t *testing.T) {
	const name = "PublicNamesScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	words := DefinitionBody(t, name, page, "hstring StateWords(const Name& name) {")
	ProvideRequireOrder(t, "StateWords", words, "if (IsIn(name, urnet::SidecarPublishNameStateWaiting)) {",
		"return name.limit ? LimitText(name.limit) : Loc(PublicNameWaitingKey(name.waits_id));")
}

// A name on a domain of the network's own (BR6): the person agrees to the terms and to what
// the simpler record lets URnetwork do with the words in view, sets the records from this
// page, and adds the address by a press of their own.
func TestSidecarPublicNameOnAnOwnDomain(t *testing.T) {
	const name = "PublicNamesScreen.cpp"
	page, _, _ := strings.Cut(ReadAppSource(t, "Sidecar/Areas/Account/"+name), "// ---- to look at with no account")
	page = StripComments(page)

	form := MemberBody(t, name, page, "void DrawForm() {")
	for _, order := range [][2]string{
		{".label = Loc(\"publish_name_port\")", "AddDomains(items, form, working);"},
		{"AddDomains(items, form, working);", ".label = Loc(\"publish_name_field\")"},
		{"bot::PathText(form.host), kit::WordsUse::Code", `Say("publish_name_also",`},
		{`Say("publish_name_also",`, "if (own) AddRecordWays(items, form, working);"},
		{"if (own) AddRecordWays(items, form, working);", "if (own) AddTerms(items, form);"},
		{"if (own) AddTerms(items, form);", `Loc(own ? "publish_name_own_next" : "publish_name_next")`},
		// the button waits for the end of all that, and another domain, way or terms start it again
		{`Loc(own ? "publish_name_own_next" : "publish_name_next")`, ".agrees = true}"},
		{"parts.asked =", `form.domain + " " + form.record_way_id + " " + form.terms_url`},
	} {
		ProvideRequireOrder(t, "DrawForm", form, order[0], order[1])
	}

	domains := MemberBody(t, name, page, "void AddDomains(std::vector<kit::Item>& items, const Form& form, bool working) {")
	ProvideRequireOrder(t, "AddDomains", domains, "SidecarPublishNameDomainsNone", "context().open({kTeamDomains, \"\"});")
	ProvideRequireOrder(t, "AddDomains", domains, "c.closeForm();", "context().open({kTeamDomains, \"\"});")
	ProvideRequireOrder(t, "AddDomains", domains, `Loc("publish_name_domain_unread")`, `.label = Loc("retry"), .run = [this] { Refresh(); }`)
	ProvideRequire(t, "AddDomains", domains, `Loc("publish_name_domain_role")`, "c.setDomain(domain);")
	// where this app holds no sign-in to the account, Retry would never help
	ProvideRequireOrder(t, "AddDomains", domains, "SidecarPublishNameDomainsSignIn", "if (weak.lock()) Refresh();")

	ways := MemberBody(t, name, page, "void AddRecordWays(std::vector<kit::Item>& items, const Form& form, bool working) {")
	ProvideRequire(t, "AddRecordWays", ways, "c.setRecordWay(id);",
		"if (id == urnet::SidecarPublishNameWayAlias && id == form.record_way_id) caution = std::exchange(note, hstring{});",
		`AddSaid(items, "way-caution", caution, kit::Tone::Caution);`)
	terms := MemberBody(t, name, page, "void AddTerms(std::vector<kit::Item>& items, const Form& form) {")
	ProvideRequireOrder(t, "AddTerms", terms, `Say("publish_name_own_shown",`, `Loc("publish_name_own_terms")`)
	ProvideRequireOrder(t, "AddTerms", terms, `Loc("publish_name_own_terms")`, ".supporting = bot::PathText(form.terms_version)")
	ProvideRequire(t, "AddTerms", terms, "[url = form.terms_url] { OpenLink(url); }")

	// the caution and the button that accepts it are one card
	own := MemberBody(t, name, page, "void AddOwn(std::vector<kit::Item>& items, const Name& name) {")
	ProvideRequireOrder(t, "AddOwn", own, "if (name.can_allow) {", "if (name.record_way_id == urnet::SidecarPublishNameWayAlias) {")
	ProvideRequireOrder(t, "AddOwn", own, `kit::Attention{.title = Say("publish_name_way_alias_note",`, ".actions = {std::move(allow)}")
	ProvideRequireOrder(t, "AddOwn", own, "!name.working", `Loc("publish_name_error_role")`)

	// each record's name and value whole, with Copy
	record := MemberBody(t, name, page, "void AddRecord(std::vector<kit::Item>& items, const std::string& key, const Record& record) {")
	ProvideRequire(t, "AddRecord", record, "for (const std::string& value : {record.name, record.value}) {", ".code = true",
		"[this, text] { Copy(text); }", "PublicNameRecordKey(record.use_id)")

	// each act has one place, a press
	for _, act := range []string{"c.allowHost(key);", "c.checkRecords(key);", "c.publish(digest);", "SignInToAccount({})",
		"SignInToAccount([this, weak = weak_from_this()] {"} {
		if got := strings.Count(page, act); got != 1 {
			t.Errorf("%s has %q %d times, want 1", name, act, got)
		}
		if at := strings.Index(page, act); at < 0 || !strings.Contains(page[max(0, at-200):at], ".run = [this") {
			t.Errorf("%s does %q without a press", name, act)
		}
	}
}

// The end of a person's access is asked before it is sent, with what it does and what it
// leaves as it is (owner decision 1446). What a Team still needs of somebody who deletes
// their account is told and holds nothing back.
func TestSidecarSuspendingAPersonAsksFirst(t *testing.T) {
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	people := readFileOrFail(t, filepath.Join(app, "Sidecar", "Areas", "Account", "TeamPeopleScreen.cpp"))
	_, asks, found := strings.Cut(people, "void AskSuspension(const Removal& removal) {")
	asks, _, _ = strings.Cut(asks, "\n  }\n")
	if !found || !strings.Contains(asks, "c.suspendPerson(member);") || !strings.Contains(asks, "AddSuspensionEffect(parts.items);") {
		t.Error("the question before a person's access ends doesn't say what that does")
	}
	if got := strings.Count(people, "suspendPerson("); got != 1 {
		t.Errorf("a person's access is ended in %d places, want the one that asks", got)
	}
	_, effect, _ := strings.Cut(people, "static void AddSuspensionEffect(")
	effect, _, _ = strings.Cut(effect, "\n  }\n")
	for _, want := range []string{`Loc("team_suspend_effect")`, `Loc("team_suspend_keeps")`} {
		if !strings.Contains(effect, want) {
			t.Errorf("the question before a person's access ends lacks %s", want)
		}
	}
	sheets := readFileOrFail(t, filepath.Join(app, "SettingsSheets.cpp"))
	_, gate, found := strings.Cut(sheets, "void DeleteAccountSheet::UpdateGate() {")
	gate, _, _ = strings.Cut(gate, "\n}")
	if !found || strings.Contains(strings.ToLower(gate), "team") {
		t.Error("an account's deletion waits for a Team")
	}
}

// What a removed device may have loosened is confirmed by the person alone (owner decision
// 1452): the page confirms what it shows and no other, a setting that can't be judged has no
// answer chosen for it, and a run's question shows what it asks to confirm and not `ur`'s text.
func TestSidecarSettingsToConfirmAreThePersonsToConfirm(t *testing.T) {
	areas := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas")
	page := StripComments(readFileOrFail(t, filepath.Join(areas, "Settings", "SettingsToConfirmScreen.cpp")))
	for _, want := range []string{
		"revision = snapshot->revision", "c.confirm(revision);", ".enabled = snapshot->can_confirm", ".agrees = true",
		"kit::End::Choice(row.choice == id)", "if (row.can_choose_theirs) {",
	} {
		if strings.Count(page, want) != 1 {
			t.Errorf("the page of the settings to confirm has %d of %q, want one", strings.Count(page, want), want)
		}
	}
	_, card, found := strings.Cut(StripComments(readFileOrFail(t, filepath.Join(areas, "Bot", "RunCards.cpp"))),
		"} else if (request.purpose == urnet::SidecarRunPurposeSettings) {")
	card, _, _ = strings.Cut(card, "} else {")
	if !found || !strings.Contains(card, "settings::AddSettingsToConfirm(items, key, ValuesOf(request.settings));") ||
		strings.Contains(card, "message") {
		t.Error("a run that waits for the person's settings doesn't show them, or shows its message")
	}
	parts := StripComments(readFileOrFail(t, filepath.Join(areas, "Settings", "SettingsToConfirm.cpp")))
	if !strings.Contains(parts, "if (!waiting || waiting->count() == 0) return;") {
		t.Error("a row leads to the settings to confirm where none waits")
	}
}

// Before a device is removed the person says what becomes of the notes and settings it wrote
// last (D-UI-100): neither answer is chosen for them, and the button waits for the sdk's word.
func TestSidecarRemovingADeviceAsksWhatItWrote(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/OtherDevicesScreen.cpp"))
	keep := DefinitionBody(t, "OtherDevicesScreen.cpp", page, "void AddKeep(std::vector<kit::Item>& head, const Revocation& revocation) {")
	for _, want := range []string{
		"kit::End::Choice(revocation.keep_id == id)", "c.setKeep(id);",
		"if (!revocation.keep_unread) answers.rows.push_back(answer(urnet::SidecarRevokeKeepAll,",
	} {
		if !strings.Contains(keep, want) {
			t.Errorf("the question about what a removed device wrote lacks %q", want)
		}
	}
	if strings.Count(page, "c.setKeep(") != 1 {
		t.Error("something other than the person's press answers what becomes of what a device wrote")
	}
	if !strings.Contains(page, "if (revocation.asks_keep) AddKeep(head, revocation);") ||
		!strings.Contains(page, ".enabled = revocation.can_revoke,") {
		t.Error("a device can be removed before the person said what becomes of what it wrote")
	}
}

// A server that only a removed device wrote down (decision 1452): this app does nothing to it
// but take it off the list, once, after a question that says that this deletes nothing.
func TestSidecarUncheckedServerIsOnlyForgotten(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/CloudMachinesScreen.cpp"))
	_, draw, found := strings.Cut(page, "if (machine && machine->is_unchecked) {")
	draw, _, _ = strings.Cut(draw, "return;")
	if !found || strings.Count(draw, ".run =") != 1 || !strings.Contains(draw, "AskForget();") ||
		!strings.Contains(draw, "inner().SetMenu({});") {
		t.Error("a server that nobody checked has more than its question on its page")
	}
	_, items, found := strings.Cut(page, "Items UncheckedItems(const Machine& machine) {")
	items, _, _ = strings.Cut(items, "\n  }\n")
	if !found || strings.Contains(items, "Act(") || strings.Contains(items, "ShowSheet(") ||
		strings.Count(items, ".run =") != 1 || !strings.Contains(items, "{ OpenLink(url); }") {
		t.Error("the page of a server that nobody checked acts on it")
	}
	asks := DefinitionBody(t, "CloudMachinesScreen.cpp", page, "void AskForget() {")
	if strings.Count(page, "c.forget(") != 1 || !strings.Contains(asks, "c.forget(key);") ||
		!strings.Contains(asks, `Loc("cloud_forget_means")`) {
		t.Error("a server is taken off the list without the question that says what that means")
	}
}

// Taking a lost device away can make files unreadable for good (decision 1439). The page shows
// how many before it asks, and the yes to that names the plan and the files the person read. A
// plan that loses nothing never says that it may.
func TestSidecarRemovalThatLosesFilesSaysSoFirst(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/OtherDevicesScreen.cpp"))
	plan := DefinitionBody(t, "OtherDevicesScreen.cpp", page, "void ShowPlan(const Revocation& revocation) {")
	if !strings.Contains(plan, "if (!revocation.loss_id.empty()) AddLoss(head, revocation);") {
		t.Error("the plan doesn't show the files that no longer open")
	}
	loss := DefinitionBody(t, "OtherDevicesScreen.cpp", page, "void AddLoss(std::vector<kit::Item>& head, const Revocation& revocation) {")
	for _, want := range []string{
		`Loc("other_device_files_body")`, "revocation.lost_project_count", "revocation.lost_vault_count", "revocation.lost_other_count",
		`Loc("other_device_files_foreign")`,
	} {
		if !strings.Contains(loss, want) {
			t.Errorf("the files that a removal loses are shown without %s", want)
		}
	}
	asks := DefinitionBody(t, "OtherDevicesScreen.cpp", page, "void AskRevoke(int64_t version) {")
	if strings.Count(page, "c.revokeLosing(") != 1 || !strings.Contains(asks, "c.revokeLosing(version, loss);") {
		t.Error("files are lost without the person's yes to exactly those")
	}
	approvals := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalsScreen.cpp"))
	if !strings.Contains(approvals, "bot::ArgumentOf({snapshot.outcome_alarm_id, snapshot.outcome_device_key})") {
		t.Error("an alarm whose answer loses files doesn't lead to the page that shows them")
	}
}

// Old versions are deleted by the person alone (owner decision 1451): no file and no time is
// chosen for them, the button is on where the sdk says so, and it sends once what was typed.
func TestSidecarOldVersionsAreDeletedByThePersonAlone(t *testing.T) {
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/OldVersionsScreen.cpp")),
		"constexpr int64_t kMegabyte")
	for _, want := range []string{"c.delete_(", "c.canDelete(", "c.stopDeletion(", "c.setWhen("} {
		if got := strings.Count(page, want); got != 1 {
			t.Errorf("OldVersionsScreen.cpp calls %q in %d places, want 1", want, got)
		}
	}
	for _, want := range []string{
		".enabled = known && canDelete_ && !choice->deleting", "parts.asked = check;", ".agrees = true",
		".chosenKey = choice.when_id",
	} {
		if !strings.Contains(page, want) {
			t.Errorf("the check before old versions are deleted lacks %q", want)
		}
	}
	// something stays that this app can't name: it says so, and deletes nothing
	if !strings.Contains(page, `if (!known) AddSaid(parts.foot, "stays-unknown", Loc("old_versions_stays_unknown")`) {
		t.Error("the check doesn't say why it deletes nothing where something unknown stays")
	}
	// changes that no other device has go too, and that stands by the counts (decision 1469)
	const unsent = `CountWords("old_versions_unsent", choice.unsent_count),`
	ProvideRequireOrder(t, "what goes with old versions", page, `CountWords("old_versions_files", choice.file_count)`, unsent)
	ProvideRequireOrder(t, "what goes with old versions", page, unsent, `Say("old_versions_check_dates",`)
	if got := strings.Count(page, ".exact = true"); got != 2 {
		t.Errorf("%d of the fields to confirm with are taken letter by letter, want 2", got)
	}
	// the page is where a notice may lead, with nothing chosen
	for _, path := range []string{"Sidecar/Areas/Storage/StorageScreen.cpp", "Sidecar/Shell/SidecarShell.cpp"} {
		if strings.Contains(ReadAppSource(t, path), "OldVersionsViewController") {
			t.Errorf("%s reaches into the page of old versions", path)
		}
	}
}

// A request whose run ended keeps both its buttons and says that nobody waits for it, on the
// list of approvals and in the run (PORTING-LOST-DEVICE, part G).
func TestSidecarRetiredApprovalSaysSoAndKeepsItsButtons(t *testing.T) {
	for path, wants := range map[string][]string{
		"Sidecar/Areas/Settings/ApprovalsScreen.cpp": {
			`item.retired ? Loc("approval_retired")`, `if (detail.retired) asked.said.push_back(`,
			".enabled = detail.can_approve && idle", ".enabled = detail.can_deny && idle",
		},
		"Sidecar/Areas/Bot/RunCards.cpp": {
			`if (detail.retired) AddNote(items, key + "-retired", Loc("approval_retired"))`,
			"if (detail.can_deny) actions.push_back(", "if (detail.can_approve) {",
		},
		"Sidecar/Areas/Settings/ApprovalWords.cpp": {
			`if (outcome == urnet::SidecarApprovalsOutcomeEnded) return Loc("approval_outcome_ended")`,
		},
	} {
		source := StripComments(ReadAppSource(t, path))
		for _, want := range wants {
			if !strings.Contains(source, want) {
				t.Errorf("%s lacks %q", path, want)
			}
		}
	}
}

// What an admin signs is what this app can say: a change without words is listed, and no
// Sign stands beside it (decision QD-1533).
func TestSidecarNoSignWithoutWords(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamRulesScreen.cpp"))
	shows := DefinitionBody(t, "TeamRulesScreen.cpp", page, "static bool Shows(const Waiting& change) {")
	if !strings.Contains(shows, "return SaysChange(change) && ") {
		t.Error("a change that this app has no words for can be signed")
	}
	for _, want := range []string{
		"if (!change.reason_id.empty() || !Shows(change) || unsure_.contains(change.key)) return {};",
		".enabled = step == urnet::SidecarTeamStepConfirm && change && Shows(*change),",
	} {
		if !strings.Contains(page, want) {
			t.Errorf("TeamRulesScreen.cpp lacks %q", want)
		}
	}
}

// "Copied" is said only once the clipboard has the text, by every copy button of the
// sidecar's screens and sheets: they have one copy between them.
func TestSidecarSaysCopiedOnlyWhenItIs(t *testing.T) {
	copies := DefinitionBody(t, "Kit.cpp", StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.cpp")),
		"bool Copy(const hstring& text, bool secret) {")
	screen := StripComments(ReadAppSource(t, "Sidecar/Shell/Screen.cpp"))
	says := DefinitionBody(t, "Screen.cpp", screen,
		"bool CopyAndSay(const ScreenContext& context, const kit::hstring& text, bool secret) {") + "\n" +
		DefinitionBody(t, "Screen.cpp", screen, "bool Screen::Copy(const kit::hstring& text, bool secret) {")
	run := func(says string) (string, error) {
		return RunUiWaitFixture(t, "sidecar-copy", FillFixture(sidecarCopyFixture, map[string]string{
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
		code := StripComments(source)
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
	ProvideRequire(t, "RecordsScreen.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/RecordsScreen.cpp")),
		`copiedStep_ == step.record ? Loc("burner_records_guided_done")`,
		"if (Copy(winrt::to_hstring(record), true)) copiedStep_ = record;")
}

// A page has one kind of digits: a number or a time that is shown goes through the
// kit's OwnDigits, CountText and MoneyText or Shell/Words.h, not from the shipped
// pages' functions, whose digits are Latin in every language, into a text.
func TestSidecarNumbersHaveTheLanguagesDigits(t *testing.T) {
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar")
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
		for _, use := range shown.FindAllString(StripComments(string(source)), -1) {
			t.Errorf("%s: %s...) shows Latin digits in every language", filepath.Base(path), use)
		}
		return nil
	})
	if err != nil || files < 40 {
		t.Fatalf("read %d of the sidecar's files: %v", files, err)
	}
	kit := StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.cpp"))
	ProvideRequire(t, "StaleLine", DefinitionBody(t, "Kit.cpp", kit, "hstring StaleLine(const ReadView& view) {"), "LanguageZero()")
	ProvideRequire(t, "FactsLine", DefinitionBody(t, "Words.cpp", StripComments(ReadAppSource(t, "Sidecar/Shell/Words.cpp")),
		"kit::hstring FactsLine(const std::vector<kit::hstring>& facts) {"), "LanguageZero()")
}
