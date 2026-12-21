// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The connect page's pill stack (owner, 2026-12-21: "the pill stack should
// likely have its own view controller"; mmm design/pro-quality-speed-pill.html).
// Which pills show, their words, icons and names, the mode switch's next
// window type and its toast are the sdk's (connect_pill_stack_view_controller.go),
// tested there. This pins what the app does with them: the spec of
// ConnectPillStackPresentation.h, and the wiring the spec cannot run, read with
// every comment blanked. The notices' own contracts are kill_switch_notice_test.go
// and system_stop_test.go.

// Compile and run the spec (app/tools/connect-pill-stack-tests.cpp).
func TestConnectPillStackPresentation(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the connect pill stack tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	program := filepath.Join(t.TempDir(), "connect-pill-stack-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "connect-pill-stack-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the connect pill stack tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("connect pill stack: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := readAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="ConnectPillStackPresentation.h" />`) {
		t.Error("App.vcxproj does not list ConnectPillStackPresentation.h")
	}
}

// The header spells the sdk's values itself so it needs no sdk header; they must
// be the sdk's (cgo urnetwork_sdk.hpp from the pill stack sdk on), as the page's
// static_asserts hold them where the sdk's header is. Skipped with no such
// header around.
func TestConnectPillStackSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "connectPillStackFor")
	presentation := readAppSource(t, "ConnectPillStackPresentation.h")
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	for _, pair := range [][2]string{
		{"ConnectPillKindMode", "kKindMode"},
		{"ConnectPillKindSystemStop", "kKindSystemStop"},
		{"ConnectPillKindKillSwitch", "kKindKillSwitch"},
		{"ConnectPillKindPostQuantum", "kKindPostQuantum"},
		{"ConnectPillIconNone", "kIconNone"},
		{"ConnectPillIconQuality", "kIconQuality"},
		{"ConnectPillIconSpeed", "kIconSpeed"},
		{"ConnectPillIconSwap", "kIconSwap"},
		{"ConnectPillIconPostQuantum", "kIconPostQuantum"},
		{"ConnectPillToneControl", "kToneControl"},
		{"ConnectPillToneStatus", "kToneStatus"},
		{"ConnectPillToneNotice", "kToneNotice"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ConnectPillStackPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ConnectPillStackPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
		if !strings.Contains(page, "static_assert(std::string_view(urnet::"+pair[0]+") == pillstack::"+pair[1]+");") {
			t.Errorf("ConnectPage.cpp does not hold pillstack::%s to urnet::%s", pair[1], pair[0])
		}
	}
	for _, want := range []string{
		"inline constexpr int64_t ConnectPillToastMillis = 3000;",
		"inline std::optional<ConnectPillList> connectPillStackFor(const std::optional<ConnectPillStackState>& state) {",
		"inline std::string connectPillNextWindowType(const std::string& window_type) {",
		"inline std::string connectPillToastKeyFor(const std::string& window_type) {",
		`inline constexpr const char* SplitPlatformWindows = "windows";`,
	} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}

// The keys the stack can name are the store's, tagged windows, in every locale
// the app ships, and android's system stop words are not among them: the sdk
// names those only on android.
func TestConnectPillStackKeysAreTheStores(t *testing.T) {
	root := repositoryRoot(t)
	presentation := stripComments(readAppSource(t, "ConnectPillStackPresentation.h"))
	keys := []string{}
	for _, list := range []string{"kLabelKeys", "kTagKeys", "kAccessibilityKeys", "kToastKeys"} {
		body := regexp.MustCompile(`(?s)inline constexpr const char\* ` + list + `\[\] = \{(.*?)\};`).FindStringSubmatch(presentation)
		if body == nil {
			t.Fatalf("ConnectPillStackPresentation.h no longer declares %s; update this contract", list)
		}
		for _, match := range regexp.MustCompile(`"([a-z0-9_]+)"`).FindAllStringSubmatch(body[1], -1) {
			keys = append(keys, match[1])
		}
	}
	for _, want := range []string{"connect_pill_quality", "connect_pill_speed", "window_type_auto",
		"connect_pill_auto_accessibility", "connect_pill_speed_accessibility", "connect_pill_post_quantum",
		"connect_pill_toast_speed", "connect_pill_toast_auto", "kill_switch_notice",
		"system_stop_notice_outside_app", "system_stop_notice_outside_app_accessibility"} {
		found := false
		for _, key := range keys {
			found = found || key == want
		}
		if !found {
			t.Errorf("ConnectPillStackPresentation.h does not know %s, which the sdk names on windows", want)
		}
	}
	tagged := windowsTaggedKeys(t, root)
	for _, key := range keys {
		if !tagged[key] {
			t.Errorf("Strings/windows-keys.txt does not tag %s windows", key)
		}
		if reswValue(t, root, "en", key) == "" {
			t.Errorf("en/Resources.resw has no %s", key)
		}
	}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if strings.Contains(stripComments(source), `"system_stop_notice"`) {
			t.Errorf("%s names android's system stop words", name)
		}
	}
}

// The page asks the sdk for the stack over what it shows, on each change of
// it: every render, the plan, the drawer's mode and post-quantum switch, the
// stored kill switch and the system stop (kill_switch_notice_test.go), and
// draws only what changed.
func TestConnectPillStackFollowsThePage(t *testing.T) {
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	quitRequireSequence(t, "ConnectPage::ApplyPillStack",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyPillStack() {"),
		regexp.QuoteMeta("if (!pillStack_) return;"),
		regexp.QuoteMeta("state.Platform = urnet::SplitPlatformWindows;"),
		regexp.QuoteMeta("state.Pro = w_.isPro();"),
		regexp.QuoteMeta("state.WindowType = urnw::WindowTypeFor(SelectedMode());"),
		regexp.QuoteMeta("state.PostQuantumEncryption = w_.PostQuantumToggle().IsOn();"),
		regexp.QuoteMeta("state.ConnectionStatus = RenderedConnectionStatus();"),
		regexp.QuoteMeta("urnet::connectPillStackFor(state)"),
		regexp.QuoteMeta("if (rows != pillRows_) {"),
		regexp.QuoteMeta("DrawPillStack();"),
		regexp.QuoteMeta("PlacePillStack();"))
	quitRequireSequence(t, "ConnectPage::SeedConnectControls",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::SeedConnectControls() {"),
		regexp.QuoteMeta("w_.PostQuantumToggle().IsOn(settings.postQuantum);"),
		regexp.QuoteMeta("ApplyPillStack();"))
	quitRequireSequence(t, "ConnectPage::PushPerformanceSettings",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::PushPerformanceSettings() {"),
		regexp.QuoteMeta("Sdk().SetPerformanceSettings(settings);"),
		regexp.QuoteMeta("ApplyPillStack();"))
	quitRequireSequence(t, "ConnectPage::ApplyStrings",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyStrings() {"),
		regexp.QuoteMeta("DrawPillStack();"), regexp.QuoteMeta("ApplyPillToast();"))
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	quitRequireSequence(t, "MainWindow::OnBalanceChanged",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnBalanceChanged("),
		regexp.QuoteMeta("balance_ = snapshot;"),
		regexp.QuoteMeta("if (connect_) connect_->ApplyPillStack();"))
}

// A click on the mode pill switches the mode as a choice in the drawer does:
// the sdk's next window type selected in the drawer's mode bar, and the
// drawer's own handler writes the profile, its one writer on this page. Then
// the sdk's toast, for the sdk's time, announced.
func TestModePillSwitchesThroughTheDrawer(t *testing.T) {
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	quitRequireSequence(t, "ConnectPage::OnModePillClick",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::OnModePillClick() {"),
		regexp.QuoteMeta("urnet::connectPillNextWindowType(urnw::WindowTypeFor(SelectedMode()))"),
		regexp.QuoteMeta("if (next.empty()) return;"),
		regexp.QuoteMeta("if (urnw::WindowTypeFor(mode) == next) item = modeItem;"),
		regexp.QuoteMeta("updatingControls_ = true;"),
		regexp.QuoteMeta("w_.ConnectionModeBar().SelectedItem(item);"),
		regexp.QuoteMeta("updatingControls_ = false;"),
		regexp.QuoteMeta("OnConnectionModeChanged(w_.ConnectionModeBar(), nullptr);"),
		regexp.QuoteMeta("ShowPillToast(urnet::connectPillToastKeyFor(next));"))
	if n := strings.Count(page, "SetPerformanceSettings("); n != 1 {
		t.Errorf("ConnectPage.cpp writes the profile from %d places; PushPerformanceSettings alone may", n)
	}

	makePill := definitionBody(t, "ConnectPage.cpp", page, "FrameworkElement ConnectPage::MakePill(pillstack::Row const& row) {")
	quitRequireSequence(t, "ConnectPage::MakePill's mode button", makePill,
		regexp.QuoteMeta("if (!row.tappable) {"),
		regexp.QuoteMeta("Button button;"),
		regexp.QuoteMeta("button.MinHeight(pillstack::kControlMinHeight);"),
		regexp.QuoteMeta("button.CornerRadius(CornerRadiusHelper::FromUniformRadius(0));"),
		regexp.QuoteMeta("automation::AutomationProperties::SetName(button, name);"),
		regexp.QuoteMeta("self->connect().OnModePillClick();"))
	quitRequireSequence(t, "ConnectPage::MakePill's words", makePill,
		regexp.QuoteMeta("const hstring words = Loc(row.labelKey);"),
		regexp.QuoteMeta("const hstring name = Loc(row.accessibilityKey);"))

	build := definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::BuildPillStack() {")
	quitRequireSequence(t, "ConnectPage::BuildPillStack's toast", build,
		regexp.QuoteMeta("AutomationLiveSetting::Polite"),
		regexp.QuoteMeta("pillToast_.CornerRadius(CornerRadiusHelper::FromUniformRadius(pillstack::kToastRadius));"),
		regexp.QuoteMeta("pillToastTimer_.Interval(std::chrono::milliseconds(urnet::ConnectPillToastMillis));"),
		regexp.QuoteMeta("pillToastTimer_.IsRepeating(false);"),
		regexp.QuoteMeta("if (page.pillToastWords_.End(page.pillToastId_)) page.ApplyPillToast();"))
	quitRequireSequence(t, "ConnectPage::ShowPillToast",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ShowPillToast(std::string const& toastKey) {"),
		regexp.QuoteMeta("pillToastId_ = pillToastWords_.Show(toastKey);"),
		regexp.QuoteMeta("pillToastTimer_.Stop();"),
		regexp.QuoteMeta("ApplyPillToast();"),
		regexp.QuoteMeta("pillToastTimer_.Start();"),
		regexp.QuoteMeta("AutomationEvents::LiveRegionChanged"))
	quitRequireSequence(t, "ConnectPage::ApplyPillToast",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyPillToast() {"),
		regexp.QuoteMeta("const std::string& toastKey = pillToastWords_.key();"),
		regexp.QuoteMeta("pillToast_.Visibility(Visibility::Collapsed);"),
		regexp.QuoteMeta("const hstring words = Loc(toastKey);"),
		regexp.QuoteMeta("pillToast_.Visibility(Visibility::Visible);"))
}

// The keys Strings/windows-keys.txt tags windows.
func windowsTaggedKeys(t *testing.T, root string) map[string]bool {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	return readCatalogTaggedKeys(string(data))
}
