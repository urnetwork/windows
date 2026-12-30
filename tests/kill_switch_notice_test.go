// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// The kill switch stays off by default (product decision 2026-10-02; owner,
// 2026-12-07: "It should never default to on"), and the connect page says
// when it is on while disconnected (owner, 2026-12-07). The sdk pins its own
// defaults and the notice's rule (sdk kill_switch_default_test.go,
// connect_view_controller_kill_switch_test.go); these read the app's and the
// service's sources, with comments blanked so prose cannot satisfy a
// contract:
//   - every default of the app and the service is off: the stored settings,
//     the read of the LocalState (kill switch == !routeLocal), the fallback
//     with no state, the service's preference and its start request, and the
//     firewall session, which dies with the service process;
//   - only the user turns it on: the Settings toggle is the one write that
//     can, the tray's lift turns it off, and the service only applies what the
//     app sends;
//   - the notice is a row of the connect page's pill stack (owner,
//     2026-12-21), which applies the sdk's rule to the stored kill switch and
//     the status the page renders, in the slow pill's frame (square, black,
//     the 35% amber outline), under the pill or in its slot, hidden with it
//     under the can't-reach banner, never a button, in every locale.

// The app reads its kill switch from the LocalState it stores, off by default.
func TestKillSwitchDefaultsOffInTheApp(t *testing.T) {
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	stored := regexp.MustCompile(`(?s)\n  struct StoredSettings \{.*?\n  \};`).FindString(header)
	if stored == "" {
		t.Fatal("SdkHost.h no longer declares struct StoredSettings; update this contract")
	}
	ProvideRequire(t, "SdkHost::StoredSettings", stored, "bool killSwitch = false;")

	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	ProvideRequire(t, "SdkHost::ReadStoredSettingsFrom",
		DefinitionBody(t, "SdkHost.cpp", host, "SdkHost::StoredSettings SdkHost::ReadStoredSettingsFrom("),
		"read.killSwitch = !localState.getRouteLocal();")
	quitRequireSequence(t, "SdkHost::CurrentKillSwitch",
		DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::CurrentKillSwitch() {"),
		regexp.QuoteMeta("if (device_) return !device_->getRouteLocal();"),
		regexp.QuoteMeta("if (localState_) return !localState_->getRouteLocal();"),
		regexp.QuoteMeta("return false;"))

	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	ProvideRequire(t, "SettingsPage.cpp", settings, "killSwitch_.IsOn(Sdk().StoredKillSwitch());")
}

// The service holds the kill switch the app asks for, off until it asks, and
// its firewall policy lives only as long as its process.
func TestKillSwitchDefaultsOffInTheService(t *testing.T) {
	controller := StripComments(ReadServiceSource(t, "TunnelController.h"))
	ProvideRequire(t, "TunnelController.h", controller, "std::atomic<bool> killSwitch_{false};")

	protocol := StripComments(readCommonSource(t, "Protocol.h"))
	start := regexp.MustCompile(`(?s)\nstruct StartTunnel \{.*?\n\};`).FindString(protocol)
	if start == "" {
		t.Fatal("Protocol.h no longer declares struct StartTunnel; update this contract")
	}
	ProvideRequire(t, "Protocol.h StartTunnel", start, "bool kill_switch = false;")

	// The live policy dies with the process. With the kill switch ON a
	// persistent floor outlives it (owner decision 2026-12-16, third round: "a
	// crash, kill or upgrade of urnetworkd never leaks"), and only then: it is
	// installed by WfpPolicy::ApplyPersistentFloor alone, reached only from
	// SyncPersistentFloorLocked behind the kill switch, so a kill switch nobody
	// turned on still blocks no boot. Boot-time filters are never used. This
	// used to forbid FWPM_FILTER_FLAG_PERSISTENT outright.
	wfp := StripComments(ReadServiceSource(t, "WfpPolicy.cpp"))
	ProvideRequire(t, "WfpPolicy.cpp", wfp, "session.flags = FWPM_SESSION_FLAG_DYNAMIC;")
	if strings.Contains(wfp, "FWPM_FILTER_FLAG_BOOTTIME") {
		t.Error("WfpPolicy.cpp installs a boot-time filter, which the provider's serviceName gate may not cover")
	}
	if n := strings.Count(wfp, "FWPM_FILTER_FLAG_PERSISTENT"); n != 1 ||
		!strings.Contains(DefinitionBody(t, "WfpPolicy.cpp", wfp,
			"bool WfpPolicy::ApplyPersistentFloor(WfpState state, const WfpConfig& cfg) {"),
			"FWPM_FILTER_FLAG_PERSISTENT") {
		t.Error("a persistent filter is installed outside WfpPolicy::ApplyPersistentFloor")
	}
	tunnelController := StripComments(ReadServiceSource(t, "TunnelController.cpp"))
	if n := strings.Count(tunnelController, "ApplyPersistentFloor("); n != 1 {
		t.Errorf("TunnelController installs the persistent floor from %d places, want SyncPersistentFloorLocked's", n)
	}
	sync := DefinitionBody(t, "TunnelController.cpp", tunnelController,
		"void TunnelController::SyncPersistentFloorLocked() {")
	ProvideRequireOrder(t, "SyncPersistentFloorLocked", sync,
		"if (!KillSwitchInForce() || state == WfpState::Off) {", "wfp_.ApplyPersistentFloor(")
}

// Only the Settings toggle turns the kill switch on: the tray's lift turns it
// off, SdkHost writes what it is asked, the start request replays the stored
// one, and the service applies what the app sends.
func TestKillSwitchTurnsOnOnlyFromTheSettingsToggle(t *testing.T) {
	app := map[string]string{}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		app["App/"+name] = StripComments(source)
	}
	for _, name := range []string{"ControlServer.cpp", "TunnelController.cpp", "TunnelController.h"} {
		app["Service/"+name] = StripComments(ReadServiceSource(t, name))
	}
	calls := regexp.MustCompile(`\bSetKillSwitch\(([^,)]*)`)
	want := map[string]string{
		"App/AppController.cpp":     "false",
		"App/SettingsPage.cpp":      "wanted",
		"App/SdkHost.cpp":           "on",
		"Service/ControlServer.cpp": "s.on",
	}
	seen := map[string]int{}
	for _, name := range sortedNames(app) {
		for _, match := range calls.FindAllStringSubmatch(app[name], -1) {
			argument := strings.TrimSpace(match[1])
			// the declarations and the definitions
			if strings.HasPrefix(argument, "bool ") {
				continue
			}
			if want[name] != argument {
				t.Errorf("%s calls SetKillSwitch(%s): only the Settings toggle turns the kill switch on", name, argument)
				continue
			}
			seen[name]++
		}
	}
	for name := range want {
		if seen[name] != 1 {
			t.Errorf("%s calls SetKillSwitch %d times, want 1", name, seen[name])
		}
	}
	settings := app["App/SettingsPage.cpp"]
	quitRequireSequence(t, "SettingsPage::OnKillSwitchToggled",
		DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnKillSwitchToggled() {"),
		regexp.QuoteMeta("const bool wanted = killSwitch_.IsOn();"),
		regexp.QuoteMeta("Sdk().SetKillSwitch(wanted,"))

	// the LocalState and the device are written in SdkHost::SetKillSwitch alone
	host := app["App/SdkHost.cpp"]
	setter := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetKillSwitch(")
	for _, write := range []string{"localState_->setRouteLocal(!on);", "device_->setRouteLocal(!on);"} {
		ProvideRequire(t, "SdkHost::SetKillSwitch", setter, write)
	}
	routeLocalWrites := 0
	for _, name := range sortedNames(app) {
		routeLocalWrites += strings.Count(app[name], "setRouteLocal(")
	}
	if routeLocalWrites != 2 {
		t.Errorf("the app writes route local %d times; SdkHost::SetKillSwitch's two writes alone may", routeLocalWrites)
	}
	if count := strings.Count(host, ".kill_switch = "); count != 1 ||
		!strings.Contains(host, "cfg.kill_switch = CurrentKillSwitch();") {
		t.Error("the start request's kill switch is not the stored one alone (cfg.kill_switch = CurrentKillSwitch())")
	}
	// The service takes the switch from the app only: the start request,
	// SetKillSwitch, and at its own start the value it kept from those two
	// (RestoreKillSwitchFloor, PersistedKillSwitch). Sign-out turns it off
	// (Logout): the account's block leaves with it (owner, 2026-12-16).
	tunnel := app["Service/TunnelController.cpp"]
	var stores []string
	for _, m := range regexp.MustCompile(`killSwitch_\.store\(([^)]*)\)`).FindAllStringSubmatch(tunnel, -1) {
		stores = append(stores, m[1])
	}
	sort.Strings(stores)
	if strings.Join(stores, ",") != "config.kill_switch,false,on,on" {
		t.Errorf("TunnelController sets its kill switch from %v; only the start request, SetKillSwitch, the kept value and sign-out's off may", stores)
	}
	restore := DefinitionBody(t, "TunnelController.cpp", tunnel, "void TunnelController::RestoreKillSwitchFloor() {")
	ProvideRequireOrder(t, "RestoreKillSwitchFloor", restore, "const bool on = PersistedKillSwitch();", "killSwitch_.store(on);")
	logout := DefinitionBody(t, "TunnelController.cpp", tunnel, "bool TunnelController::Logout(")
	ProvideRequire(t, "TunnelController::Logout", logout, "killSwitch_.store(false);")
	var persists []string
	for _, m := range regexp.MustCompile(`PersistKillSwitch\(([^)]*)\);`).FindAllStringSubmatch(tunnel, -1) {
		persists = append(persists, m[1])
	}
	sort.Strings(persists)
	if strings.Join(persists, ",") != "config.kill_switch,false,on" {
		t.Errorf("TunnelController keeps the kill switch from %v; only the start request, SetKillSwitch and sign-out's off may", persists)
	}
}

// The notice is the sdk's rule over the stored kill switch and the status the
// page renders, read again on every render, on each change of the stored kill
// switch and of the can't-reach banner. Since the pill stack (owner,
// 2026-12-21) the sdk's stack applies it (urnet::connectPillStackFor, which
// applies KillSwitchNoticeVisible and SystemStopNoticeVisible), and the page
// keeps no rule of its own. The page never asks the device: its read can wait
// on an rpc.
func TestKillSwitchNoticeAppliesTheSdkRule(t *testing.T) {
	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	quitRequireSequence(t, "ConnectPage::Initialize",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::Initialize() {"),
		regexp.QuoteMeta("BuildSlowPill();"), regexp.QuoteMeta("BuildPillStack();"))

	apply := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ApplyPillStack() {")
	quitRequireSequence(t, "ConnectPage::ApplyPillStack", apply,
		regexp.QuoteMeta("state.ConnectionStatus = RenderedConnectionStatus();"),
		regexp.QuoteMeta("state.KillSwitch = killSwitchOn_;"),
		regexp.QuoteMeta("state.SystemStopped = systemStopped_;"),
		regexp.QuoteMeta("urnet::connectPillStackFor(state)"),
		regexp.QuoteMeta("pillstack::RowsFor(pills, w_.RegionPromptBar().IsOpen())"),
		regexp.QuoteMeta("DrawPillStack();"),
		regexp.QuoteMeta("PlacePillStack();"))
	quitForbid(t, "ConnectPage.cpp", connect, "the sdk's pill stack applies the notices' rules; the page draws it",
		"urnet::killSwitchNoticeVisible(", "urnet::systemStopNoticeVisible(")

	status := DefinitionBody(t, "ConnectPage.cpp", connect, "std::string ConnectPage::RenderedConnectionStatus() const {")
	quitRequireSequence(t, "ConnectPage::RenderedConnectionStatus", status,
		regexp.QuoteMeta("const Health render = RenderHealth();"),
		regexp.QuoteMeta("if (render == Health::Disconnected || render == Health::NoService) return urnet::Disconnected;"),
		regexp.QuoteMeta("case ConnectStatus::Connected:"), regexp.QuoteMeta("return urnet::Connected;"),
		regexp.QuoteMeta("case ConnectStatus::DestinationSet:"), regexp.QuoteMeta("return urnet::DestinationSet;"),
		regexp.QuoteMeta("case ConnectStatus::Failed:"), regexp.QuoteMeta("return urnet::ConnectFailed;"),
		regexp.QuoteMeta("return urnet::Connecting;"))
	if strings.Count(status, "urnet::Disconnected") != 1 {
		t.Error("ConnectPage::RenderedConnectionStatus answers Disconnected for a state the page does not render as disconnected")
	}

	// every render reads it again, after the status it renders is settled
	quitRequireSequence(t, "ConnectPage::ApplyConnectStatus",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ApplyConnectStatus() {"),
		regexp.QuoteMeta("const Health render = RenderHealth();"),
		regexp.QuoteMeta("w_.ConnectHero().IsEnabled(control.Enabled);"),
		regexp.QuoteMeta("ApplyPillStack();"))
	// it hides with the pill under the can't-reach banner
	quitRequireSequence(t, "ConnectPage::BuildSlowPill",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::BuildSlowPill() {"),
		regexp.QuoteMeta("page.slowPill_->SetSuppressed(self->RegionPromptBar().IsOpen());"),
		regexp.QuoteMeta("page.ApplyPillStack();"))

	// the stored kill switch, its handler first so no change is missed
	build := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::BuildPillStack() {")
	quitRequireSequence(t, "ConnectPage::BuildPillStack", build,
		regexp.QuoteMeta("Sdk().SetStoredKillSwitchHandler([queue, weak = w_.get_weak()](bool killSwitch) {"),
		regexp.QuoteMeta("queue.TryEnqueue([weak, killSwitch] {"),
		regexp.QuoteMeta("page.killSwitchOn_ = killSwitch;"),
		regexp.QuoteMeta("page.ApplyPillStack();"),
		regexp.QuoteMeta("killSwitchOn_ = Sdk().StoredKillSwitch();")+`\s*ApplyPillStack\(\);`)
	quitForbid(t, "ConnectPage.cpp", connect, "the page reads the stored kill switch; the device's read can wait on an rpc",
		"CurrentKillSwitch(")

	// the host tells the page each change a read publishes, outside its lock
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::PublishStoredSettings",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishStoredSettings("),
		regexp.QuoteMeta("std::scoped_lock lock(storedSettingsMutex_);"),
		regexp.QuoteMeta("if (read.killSwitch != storedSettings_.killSwitch) {"),
		regexp.QuoteMeta("killSwitchChanged = storedSettingsKillSwitchHandler_;"),
		regexp.QuoteMeta("killSwitch = read.killSwitch;"),
		regexp.QuoteMeta("std::swap(storedSettings_, read);"),
		`\}\s*if \(changed\) changed\(\);\s*if \(killSwitchChanged\) killSwitchChanged\(killSwitch\);`)
	quitRequireSequence(t, "SdkHost::SetStoredKillSwitchHandler",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetStoredKillSwitchHandler("),
		regexp.QuoteMeta("std::scoped_lock lock(storedSettingsMutex_);"),
		regexp.QuoteMeta("storedSettingsKillSwitchHandler_ = std::move(handler);"))
}

// The pill stack the notice is a row of sits under the pill while the pill is
// up, and takes its slot while it is not when it is one readout the 40 px pane
// header holds (pillstack::InHeaderSlot, run in connect-pill-stack-tests.cpp):
// the header holds one of the two. It follows the pill between the pane
// headers, 6 under it on its right edge.
func TestKillSwitchNoticeSitsUnderThePill(t *testing.T) {
	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	quitRequireSequence(t, "ConnectPage::PlaceSlowPill",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::PlaceSlowPill() {"),
		regexp.QuoteMeta("SlowPillHost(paneCount_).Children().Append(slowPill_->Root());"),
		regexp.QuoteMeta("slowPillPanes_ = paneCount_;"),
		regexp.QuoteMeta("PlacePillStack();"))

	place := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::PlacePillStack() {")
	quitRequireSequence(t, "ConnectPage::PlacePillStack", place,
		regexp.QuoteMeta("Controls::Grid pane = 3 <= panes    ? w_.ConnectPaneC()"),
		regexp.QuoteMeta(": panes == 2 ? w_.ConnectPaneB()"),
		regexp.QuoteMeta(": w_.ConnectPaneA();"),
		regexp.QuoteMeta("const bool slowPillUp = slowPill_->Root().Visibility() == Visibility::Visible;"),
		regexp.QuoteMeta("const bool inSlot = pillstack::InHeaderSlot(pillRows_, slowPillUp);"),
		regexp.QuoteMeta("Controls::Panel host = inSlot ? SlowPillHost(panes) : Controls::Panel{pane};"),
		regexp.QuoteMeta("Rehome(homes, host, pillStack_);"),
		regexp.QuoteMeta("if (!inSlot) {"),
		regexp.QuoteMeta("Controls::Grid::SetRow(pillStack_, 1);"),
		regexp.QuoteMeta("pillStack_.VerticalAlignment(VerticalAlignment::Top);"),
		regexp.QuoteMeta("pillstack::kGap - (kKillSwitchNoticeHeaderHeight - pillHeight) / 2"),
		regexp.QuoteMeta("pillStack_.Margin(ThicknessHelper::FromLengths(0, top, kKillSwitchNoticeHeaderPadding, 0));"),
		regexp.QuoteMeta("} else {"),
		regexp.QuoteMeta("Controls::Grid::SetRow(pillStack_, 0);"),
		regexp.QuoteMeta("pillStack_.VerticalAlignment(VerticalAlignment::Center);"),
		regexp.QuoteMeta("pillStack_.Margin(ThicknessHelper::FromLengths(kKillSwitchNoticeMargin, 0, 0, 0));"))

	// one column on one right edge, the rows the stack's gap apart; it moves as
	// the pill shows and leaves
	quitRequireSequence(t, "ConnectPage::BuildPillStack",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::BuildPillStack() {"),
		regexp.QuoteMeta("pillStack_.Spacing(pillstack::kGap);"),
		regexp.QuoteMeta("pillStack_.HorizontalAlignment(HorizontalAlignment::Right);"),
		regexp.QuoteMeta("slowPill_->Root().RegisterPropertyChangedCallback("),
		regexp.QuoteMeta("UIElement::VisibilityProperty()"),
		regexp.QuoteMeta("self->connect().PlacePillStack();"))

	constants := killSwitchNoticeConstants(t, connect)
	for name, want := range map[string]string{
		"kKillSwitchNoticeHeaderHeight":  "40",
		"kKillSwitchNoticeHeaderPadding": "urnw::kit::kPaneInset",
	} {
		if constants[name] != want {
			t.Errorf("ConnectPage.cpp %s = %q, want %s", name, constants[name], want)
		}
	}
	presentation := StripComments(ReadAppSource(t, "ConnectPillStackPresentation.h"))
	ProvideRequire(t, "ConnectPillStackPresentation.h", presentation, "inline constexpr double kGap = 6;")
	// the header is the 40 px it says, with the 12 px padding (App.xaml)
	styles := ReadAppSource(t, "App.xaml")
	if !strings.Contains(styles, `<x:Double x:Key="UrPaneHeaderHeight">40</x:Double>`) {
		t.Error("App.xaml's UrPaneHeaderHeight is no longer 40: update kKillSwitchNoticeHeaderHeight")
	}
	header := regexp.MustCompile(`(?s)<Style x:Key="UrPaneHeaderStyle".*?</Style>`).FindString(styles)
	if !strings.Contains(header, `<Setter Property="Padding" Value="{StaticResource UrPaneInset}" />`) {
		t.Error("App.xaml's UrPaneHeaderStyle padding is no longer the pane's inset: update kKillSwitchNoticeHeaderPadding")
	}
}

// A notice row of the stack is a readout in the pill's frame: square corners,
// black, the 35% amber outline, 30 tall, its words in the pill label's amber.
// Never a button.
func TestKillSwitchNoticeIsASquareReadoutInThePillsFrame(t *testing.T) {
	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	makePill := DefinitionBody(t, "ConnectPage.cpp", connect, "FrameworkElement ConnectPage::MakePill(pillstack::Row const& row) {")
	start := strings.Index(makePill, "if (row.look == pillstack::Look::Notice) {")
	end := strings.Index(makePill, "return notice;")
	if start < 0 || end < start {
		t.Fatal("ConnectPage::MakePill no longer draws the notice rows in their own branch; update this contract")
	}
	notice := makePill[start : end+len("return notice;")]
	quitRequireSequence(t, "ConnectPage::MakePill's notice", notice,
		regexp.QuoteMeta("MakePillText(words, 14, FontWeights::Normal(), colors::MakeBrush(colors::kUrAmber))"),
		regexp.QuoteMeta("automation::AutomationProperties::SetName(text, name);"),
		regexp.QuoteMeta("notice.Child(text);"),
		regexp.QuoteMeta("notice.MinHeight(kKillSwitchNoticeHeight);"),
		regexp.QuoteMeta("notice.Background(colors::MakeBrush(kKillSwitchNoticeFill));"),
		regexp.QuoteMeta("colors::MakeBrush(colors::WithAlpha(colors::kUrAmber, kKillSwitchNoticeOutlineAlpha))"),
		regexp.QuoteMeta("notice.BorderThickness(ThicknessHelper::FromUniformLength(kKillSwitchNoticeOutline));"),
		regexp.QuoteMeta("notice.CornerRadius(CornerRadiusHelper::FromUniformRadius(0));"),
		regexp.QuoteMeta("notice.HorizontalAlignment(HorizontalAlignment::Right);"))
	if corners := regexp.MustCompile(`CornerRadius\([^;]*;`).FindAllString(notice, -1); len(corners) != 1 {
		t.Errorf("the notice sets its corners %d times, want the one square setting: %q", len(corners), corners)
	}
	quitForbid(t, "the kill switch notice", notice, "it is a readout, as the slow pill is: nothing opens from it",
		"Button", ".Click(", ".Tapped(", ".PointerPressed(", ".PointerReleased(", ".KeyDown(", "IsTabStop(true)")

	// the pill's frame, value for value: its height, outline, fill and outline
	// alpha, and its padding with the outline included (6 and 10 from its
	// edges beside a tunnel, 10 and 10 with none; 4 from the top and bottom)
	pill := killSwitchNoticeConstants(t, StripComments(ReadAppSource(t, "SlowInternetPill.cpp")))
	notices := killSwitchNoticeConstants(t, connect)
	for pillName, noticeName := range map[string]string{
		"kPillHeight":   "kKillSwitchNoticeHeight",
		"kOutline":      "kKillSwitchNoticeOutline",
		"kPillFill":     "kKillSwitchNoticeFill",
		"kOutlineAlpha": "kKillSwitchNoticeOutlineAlpha",
		"kPillMargin":   "kKillSwitchNoticeMargin",
	} {
		if pill[pillName] == "" || pill[pillName] != notices[noticeName] {
			t.Errorf("ConnectPage.cpp %s = %q, the pill's %s = %q", noticeName, notices[noticeName], pillName, pill[pillName])
		}
	}
	if pill["kPaddingTrailing"] != notices["kKillSwitchNoticePaddingX"] {
		t.Errorf("the notice's words sit %s from its sides, the pill's %s from its trailing edge",
			notices["kKillSwitchNoticePaddingX"], pill["kPaddingTrailing"])
	}
	pillSource := StripComments(ReadAppSource(t, "SlowInternetPill.cpp"))
	ProvideRequire(t, "SlowInternetPill.cpp", pillSource,
		"root_.Padding(ThicknessHelper::FromLengths(kPaddingLeading, 3, kPaddingTrailing, 3));")
	if notices["kKillSwitchNoticePaddingY"] != "3" {
		t.Errorf("the notice's words sit %s from its top and bottom, the pill's 3", notices["kKillSwitchNoticePaddingY"])
	}
}

// "Kill switch is on", from the store, in every locale the app ships.
func TestKillSwitchNoticeStringInEveryLocale(t *testing.T) {
	const key = "kill_switch_notice"
	root := RepositoryRoot(t)
	if english := ReswValue(t, root, "en", key); english != "Kill switch is on" {
		t.Fatalf("en/Resources.resw %s = %q, want \"Kill switch is on\"", key, english)
	}
	keys, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	if !regexp.MustCompile(`(?m)^` + key + `$`).Match(keys) {
		t.Errorf("Strings/windows-keys.txt does not tag %s windows", key)
	}
	locales, err := os.ReadDir(filepath.Join(root, "app", "src", "App", "Strings"))
	if err != nil {
		t.Fatal(err)
	}
	count := 0
	for _, locale := range locales {
		if !locale.IsDir() {
			continue
		}
		count++
		if ReswValue(t, root, locale.Name(), key) == "" {
			t.Errorf("%s/Resources.resw has no %s", locale.Name(), key)
		}
	}
	if count < 25 {
		t.Errorf("the app ships %d locales; the store has about thirty", count)
	}
}

// The `constexpr <type> <name> = <value>;` and `constexpr <type> <name>{...};`
// constants of a source, by name, their values as written.
func killSwitchNoticeConstants(t *testing.T, source string) map[string]string {
	t.Helper()
	constants := map[string]string{}
	for _, match := range regexp.MustCompile(`constexpr [\w:]+ (\w+)\s*(?:=\s*([^;]+)|(\{[^}]*\}));`).FindAllStringSubmatch(source, -1) {
		value := match[2]
		if value == "" {
			value = match[3]
		}
		constants[match[1]] = strings.TrimSpace(value)
	}
	return constants
}
