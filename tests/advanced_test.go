// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The Advanced row and its editor (owner, 2026-12-07: "All the mocks look
// good. Go ahead and fully implement on all apps"; Drawer.dc.html and
// AdvancedEditor.dc.html). Every setting, its bounds, the summary the chips
// show, the exit filter status, the carriers and the speed check are the
// sdk's: the app reads them, shows them and hands each change straight back.

// The chips' and the lines' store keys, and the speed check's figures,
// compiled and run (tools/advanced-tests.cpp).
func TestAdvancedWords(t *testing.T) {
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the advanced tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	program := filepath.Join(t.TempDir(), "advanced-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "advanced-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the advanced tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("advanced: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="AdvancedSheet.cpp" />`, `<ClInclude Include="AdvancedSheet.h" />`,
		`<ClInclude Include="AdvancedPresentation.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj is missing %s", item)
		}
	}
	// the kinds and statuses it reads are the sdk's names, checked where the
	// sdk's header is: the page's static_asserts
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	for _, name := range []string{"AdvancedSummaryKindProviders", "AdvancedSummaryKindResidentialOnly",
		"AdvancedSummaryKindUniqueIp", "AdvancedSummaryKindCarrier", "AdvancedSummaryKindExcludedLocations",
		"AdvancedSummaryKindFixedIpBackup", "ExitFilterStatusNone", "ExitFilterStatusUpgradeRequired",
		"ExitFilterStatusNoResidentialSupply", "ExitFilterStatusCarrierUnsupported",
		"ExitFilterStatusNoUniqueSupply", "ExitFilterStatusUniqueRateLimited",
		"ProviderSpeedStateWaiting", "ProviderSpeedStateTestingLatency", "ProviderSpeedStateTestingSpeed",
		"ProviderSpeedStateDone", "ProviderSpeedStateNoAnswer",
		"ProviderSpeedIndicatorNone", "ProviderSpeedIndicatorRing", "ProviderSpeedIndicatorSpinner",
		"ProviderSpeedIndicatorDash", "ProviderSpeedToneNormal", "ProviderSpeedToneFaint", "ProviderSpeedToneWarning",
		"ProviderSpeedButtonTest", "ProviderSpeedButtonStop", "ProviderSpeedButtonDisabled"} {
		if !regexp.MustCompile(`static_assert\(std::string_view\(urnet::` + name + `\) == advanced::k\w+\);`).MatchString(page) {
			t.Errorf("ConnectPage.cpp does not hold advanced:: to urnet::%s", name)
		}
	}
}

// The settings live in the sdk's local state; the editor reads and writes them
// through the Advanced settings view controller (TestAdvancedSheetReadsOnly
// TheController). The connect pane's Advanced row reads only their summary,
// for its chips: off the UI thread, because the getter takes the sdk's auth
// state lock, which a sign-in's write holds through its sync to disk, and
// never waiting on mutex_, which a pass holds through a whole bring-up. The
// sdk's listener reads it again and builds the performance profile, which
// carries the settings, again; the page hears each read with what it read,
// so it never asks a read from inside the handler.
func TestAdvancedSettingsAreTheSdks(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	const pass = "a pass holds mutex_ through a whole bring-up"

	stored := definitionBody(t, "SdkHost.cpp", host, "SdkHost::AdvancedSettings SdkHost::StoredAdvancedSettings() {")
	quitRequireSequence(t, "SdkHost::StoredAdvancedSettings", stored,
		regexp.QuoteMeta("advancedReader_.Request();"),
		regexp.QuoteMeta("std::scoped_lock lock(advancedSettingsMutex_);"),
		regexp.QuoteMeta("return advanced_;"))
	quitForbid(t, "SdkHost::StoredAdvancedSettings", stored, pass, "lock(mutex_)")

	read := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadAdvancedSettings() {")
	quitRequireSequence(t, "SdkHost::ReadAdvancedSettings", read,
		regexp.QuoteMeta("LocalStateForRead();"),
		regexp.QuoteMeta("localState->getAdvancedSummary()"),
		regexp.QuoteMeta("handler = advancedHandler_;"),
		regexp.QuoteMeta("handler(std::move(read));"))
	quitForbid(t, "SdkHost::ReadAdvancedSettings", read, pass, "lock(mutex_)")
	// the row reads only the summary: the settings and their bounds are the
	// controller's
	quitForbid(t, "SdkHost::ReadAdvancedSettings", read, "the editor's settings and bounds are the controller's",
		"getMinProviders", "getMaxProviders", "LowerBound", "UpperBound", "getResidentialOnly", "getUniqueIp",
		"getCarrierId", "getFixedIpBackup")

	watch := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::WatchAdvancedLocked() {")
	quitRequireSequence(t, "SdkHost::WatchAdvancedLocked", watch,
		regexp.QuoteMeta("localState_->addAdvancedProviderSettingsChangeListener("),
		regexp.QuoteMeta("advancedReader_.Request();"),
		regexp.QuoteMeta("RebuildPerformanceProfile();"))
	// set on the state of every network space, as the appearance's listener is
	if got := strings.Count(host, "WatchAppearanceLocked();\n    WatchAdvancedLocked();") +
		strings.Count(host, "WatchAppearanceLocked();\n      WatchAdvancedLocked();"); got != 2 {
		t.Errorf("SdkHost.cpp calls WatchAdvancedLocked() after WatchAppearanceLocked() %d times, want 2 "+
			"(Initialize and ApplyNetworkServer)", got)
	}

	// the profile is the sdk's: its window, Auto's most, residential only, the
	// carrier and the backup come from the Advanced settings it keeps
	profile := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::WritePerformanceProfileLocked(const PerformanceSettings& settings) {")
	quitRequireSequence(t, "SdkHost::WritePerformanceProfileLocked", profile,
		regexp.QuoteMeta("localState_->buildPerformanceProfile("),
		regexp.QuoteMeta("localState_->setPerformanceProfile(profile);"),
		regexp.QuoteMeta("device_->setPerformanceProfile(profile);"),
		regexp.QuoteMeta("ReadStoredSettings();"))
	quitForbid(t, "SdkHost::WritePerformanceProfileLocked", profile,
		"the window's sizes are the sdk's (LocalState.BuildPerformanceProfile)", "window_size_min", "window_size_max")
	rebuild := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::RebuildPerformanceProfile() {")
	quitRequireSequence(t, "SdkHost::RebuildPerformanceProfile", rebuild,
		regexp.QuoteMeta("PostWrite("),
		regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("localState_->getPerformanceProfile();"),
		regexp.QuoteMeta("WritePerformanceProfileLocked(PerformanceSettingsFrom(stored));"))
	from := definitionBody(t, "SdkHost.cpp", host, "PerformanceSettings PerformanceSettingsFrom(")
	provideRequire(t, "PerformanceSettingsFrom", from, "s.fixedIp = urnet::isFixedIpPerformanceProfile(profile);")
}

// The exit filter status belongs to a session: read once off the pass when it
// starts (the getter is an rpc), kept by the device's listener, dropped from a
// session that ended, and "" with none. The editor's controller is open on the
// session's device while the editor shows, and closes with the session.
func TestAdvancedStatusAndSpeedCheckFollowTheSession(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	bootstrap := definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {")
	signOutRequireInOrder(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("device_ = urnet::newDeviceRemoteWithDefaults("),
		regexp.QuoteMeta("BeginExitFilterStatus(generation, device_->handle());"),
		regexp.QuoteMeta("device_->addExitFilterStatusChangeListener([this, generation](std::string status) {"),
		regexp.QuoteMeta("NoteExitFilterStatus(generation, std::move(status));"))
	teardown := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel) {")
	signOutRequireInOrder(t, "SdkHost::TeardownSessionLocked", teardown,
		regexp.QuoteMeta("EndClientLimit();"),
		regexp.QuoteMeta("EndExitFilterStatus();"))
	note := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::NoteExitFilterStatus(std::uint64_t generation, std::string status) {")
	provideRequire(t, "SdkHost::NoteExitFilterStatus", note,
		"if (generation == 0 || generation != exitFilterGeneration_) return;")
	reader := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadExitFilterStatusOnWorker() {")
	quitRequireSequence(t, "SdkHost::ReadExitFilterStatusOnWorker", reader,
		regexp.QuoteMeta("urnet_device_get_exit_filter_status(device);"),
		regexp.QuoteMeta("urnet_free_string(status);"),
		regexp.QuoteMeta("NoteExitFilterStatus(generation, std::move(read));"))
	quitForbid(t, "SdkHost::ReadExitFilterStatusOnWorker", reader, "a pass holds mutex_ through a whole bring-up",
		"lock(mutex_)")

	// the editor's controller: opened on the session's device on the write
	// worker while the editor shows, its snapshot handed on at once and then
	// each change its listener hears, closed with the editor and with the
	// session, and opened again by the drawer's bring-up while the editor shows
	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenAdvancedSettingsLocked() {")
	quitRequireSequence(t, "SdkHost::OpenAdvancedSettingsLocked", open,
		// the comments are blanked: tellEditor false
		`CloseAdvancedSettingsLocked\(\s*false\);`,
		regexp.QuoteMeta("if (!advancedVcHandler_) return;"),
		regexp.QuoteMeta("if (!device_) return;"),
		regexp.QuoteMeta("generation = ++advancedVcGeneration_;"),
		regexp.QuoteMeta("advancedVcHeard_ = false;"),
		regexp.QuoteMeta("device_->openAdvancedSettingsViewController()"),
		regexp.QuoteMeta("advancedVc_ = vc;"),
		regexp.QuoteMeta("sub = vc->addListener("),
		// heard: the listener's
		`PushAdvancedSettings\(generation, std::move\(\*snapshot\),\s*true\);`,
		regexp.QuoteMeta("vc->getSnapshot()"),
		// not heard: the open's read
		`PushAdvancedSettings\(generation, std::move\(\*snapshot\),\s*false\);`)
	closeLocked := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::CloseAdvancedSettingsLocked(bool tellEditor) {")
	quitRequireSequence(t, "SdkHost::CloseAdvancedSettingsLocked", closeLocked,
		regexp.QuoteMeta("++advancedVcGeneration_;"),
		regexp.QuoteMeta("vc.swap(advancedVc_);"),
		regexp.QuoteMeta("sub.swap(advancedVcSub_);"),
		regexp.QuoteMeta("sub.reset();"),
		regexp.QuoteMeta("vc->close();"),
		regexp.QuoteMeta("if (tellEditor && handler) handler(urnet::AdvancedSettingsSnapshot{});"))
	// a push is of the open controller, in order, and the snapshot read at the
	// open never lands after one the listener handed on
	push := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::PushAdvancedSettings(std::uint64_t generation, urnet::AdvancedSettingsSnapshot snapshot, bool heard) {")
	quitRequireSequence(t, "SdkHost::PushAdvancedSettings", push,
		regexp.QuoteMeta("std::scoped_lock publishLock(advancedVcPublishMutex_);"),
		regexp.QuoteMeta("if (generation != advancedVcGeneration_) return;"),
		regexp.QuoteMeta("advancedVcHeard_ = true;"),
		regexp.QuoteMeta("} else if (advancedVcHeard_) {"),
		regexp.QuoteMeta("if (handler) handler(std::move(snapshot));"))
	for signature, call := range map[string]string{
		"void SdkHost::OpenAdvancedSettings(std::function<void(urnet::AdvancedSettingsSnapshot)> changed) {": regexp.QuoteMeta("OpenAdvancedSettingsLocked();"),
		"void SdkHost::CloseAdvancedSettings() {":                                                            `CloseAdvancedSettingsLocked\(\s*true\);`,
	} {
		body := definitionBody(t, "SdkHost.cpp", host, signature)
		quitRequireSequence(t, signature, body, regexp.QuoteMeta("PostWrite("),
			regexp.QuoteMeta("std::scoped_lock lock(mutex_);"), call)
	}
	action := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PostAdvancedAction(const char* what,")
	quitRequireSequence(t, "SdkHost::PostAdvancedAction", action,
		regexp.QuoteMeta("PostWrite(what,"),
		regexp.QuoteMeta("const auto vc = AdvancedController();"),
		regexp.QuoteMeta("action(*vc);"))
	quitForbid(t, "SdkHost::PostAdvancedAction", action, "an action only queues on the controller's goroutine",
		"lock(mutex_)")
	signOutRequireInOrder(t, "SdkHost::TeardownSessionLocked", teardown,
		regexp.QuoteMeta("EndExitFilterStatus();"),
		`CloseAdvancedSettingsLocked\(\s*true\);`)
	drawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	quitRequireSequence(t, "SdkHost::SubscribeDrawer", drawer,
		regexp.QuoteMeta("advancedShown = static_cast<bool>(advancedVcHandler_) && !advancedVc_;"),
		regexp.QuoteMeta("if (advancedShown) OpenAdvancedSettingsLocked();"))
	// the readers stop with the host and at quit, their listeners first
	for _, reader := range []string{"advancedReader_.Stop();", "exitFilterReader_.Stop();"} {
		if got := strings.Count(host, reader); got != 2 {
			t.Errorf("SdkHost.cpp has %s %d times, want 2 (the destructor and the quit)", reader, got)
		}
	}
	if !strings.Contains(host, "editor.swap(advancedVcSub_);") {
		t.Error("SdkHost.cpp's destructor does not drop the editor controller's listener before its workers stop")
	}
}

// The row under the provider controls: the sdk's summary as chips, the exit
// filter status's line, and the editor. The editor's every change is an sdk
// call; a Pro setting on a network that is not Pro opens the existing upgrade
// flow; the excluded locations are the Settings sheet's; the carriers and the
// places Fixed IP may fall back to are the sdk's answers.
func TestAdvancedRowAndEditor(t *testing.T) {
	xaml := readAppSource(t, filepath.Join("MainWindow.xaml"))
	for _, needle := range []string{
		`<Button x:Name="AdvancedRow"`,
		`AutomationProperties.AutomationId="acceptance.connect.advanced"`,
		`Click="OnAdvancedRowClick"`,
		`<RichTextBlock x:Name="AdvancedChips"`,
		`<Border x:Name="AdvancedStatusRow"`,
		`<HyperlinkButton x:Name="AdvancedGetProButton"`,
		`Click="OnAdvancedGetPro"`,
	} {
		if !strings.Contains(xaml, needle) {
			t.Errorf("MainWindow.xaml is missing %s", needle)
		}
	}
	// under the provider controls: after Post Quantum, before the blocker
	provideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="PostQuantumToggle"`, `x:Name="AdvancedRow"`)
	provideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="AdvancedRow"`, `x:Name="BlockerLabel"`)

	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	provideRequire(t, "MainWindow.xaml.cpp", window,
		"connect_->OnAdvancedRowClick(s, e);", "connect_->OnAdvancedGetPro(s, e);")
	header := stripComments(readAppSource(t, "MainWindow.xaml.h"))
	provideRequire(t, "MainWindow::OpenProFeatureUpgrade", header,
		"OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, std::move(feature));",
		"bool isPro() const { return balance_.isPro; }")

	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	build := definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::BuildAdvancedRow() {")
	// the handlers first, so a change between them and the reads is not missed
	quitRequireSequence(t, "ConnectPage::BuildAdvancedRow", build,
		regexp.QuoteMeta("Sdk().SetAdvancedSettingsHandler("),
		regexp.QuoteMeta("Sdk().SetExitFilterStatusHandler("),
		regexp.QuoteMeta("advanced_ = Sdk().StoredAdvancedSettings();"),
		regexp.QuoteMeta("exitFilterStatus_ = Sdk().ExitFilterStatus();"))
	// a read's handler must not ask a read: StoredAdvancedSettings asks one
	handler := handlerSource(t, "ConnectPage.cpp", build, "Sdk().SetAdvancedSettingsHandler(")
	quitForbid(t, "the Advanced settings handler", handler, "its read would tell the handler again",
		"StoredAdvancedSettings")
	apply := definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyAdvancedRow() {")
	provideRequire(t, "ConnectPage::ApplyAdvancedRow", apply,
		"for (urnet::AdvancedSummaryItem const& item : advanced_.summary) {",
		"advanced::ChipFor(summary);",
		"advanced::StatusLineFor(exitFilterStatus_);")
	show := definitionBody(t, "ConnectPage.cpp", page, "winrt::fire_and_forget ConnectPage::ShowAdvancedSheet() {")
	quitRequireSequence(t, "ConnectPage::ShowAdvancedSheet", show,
		regexp.QuoteMeta("if (w_.sheetOpen()) co_return;"),
		regexp.QuoteMeta("urnw::AdvancedSheet::Create("),
		regexp.QuoteMeta("Sdk().OpenAdvancedSettings("),
		regexp.QuoteMeta("page.advancedSheet_->ApplySnapshot(std::move(snapshot));"),
		regexp.QuoteMeta("co_await advancedSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("Sdk().CloseAdvancedSettings();"),
		regexp.QuoteMeta("w_.SetSheetOpen(false);"),
		regexp.QuoteMeta("ShowExcludedFromAdvanced();"),
		regexp.QuoteMeta("w_.OpenProFeatureUpgrade(std::move(feature));"))
	excluded := definitionBody(t, "ConnectPage.cpp", page, "winrt::fire_and_forget ConnectPage::ShowExcludedFromAdvanced() {")
	quitRequireSequence(t, "ConnectPage::ShowExcludedFromAdvanced", excluded,
		regexp.QuoteMeta("urnw::ExcludedExitLocationsSheet::Create("),
		regexp.QuoteMeta("w_.SetSheetOpen(false);"),
		regexp.QuoteMeta("ShowAdvancedSheet();"))

	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	provideRequire(t, "AdvancedSheet.cpp", sheet,
		"dialog_ = rows::MakeSheet(root, Loc(\"advanced\"));",
		"dialog_.CloseButtonText(Loc(\"done\"));",
		"vc.stepMinProviders(by);",
		"vc.stepMaxProviders(by);",
		"vc.setResidentialOnly(on);",
		"vc.setUniqueIp(on);",
		"vc.setCarrier(id, name);",
		"vc.setFixedIpBackup(place);",
		"vc.resetToDefaults();",
		"vc.testConnectedProviders();",
		"vc.removeSlowProviders();",
		"vc.reloadCarriers();",
		"urnet::canBeFixedIpBackup(place)",
		"CloseFor(Next::ExcludedLocations);",
		// the sdk sets the carrier and the backup aside while Unique IP is on;
		// until it names each row's own state
		"carrierRow_.IsEnabled(read && !snapshot.UniqueIp);",
		"carrierUnused_ = Note(Loc(\"advanced_unused_with_unique_ip\"));",
		"backupUnused_ = Note(Loc(\"advanced_unused_with_unique_ip\"));",
		"carrierUnused_.Visibility(unused);",
		"backupUnused_.Visibility(unused);")
	pro := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::OnProSetting(bool on, bool residential) {")
	quitRequireSequence(t, "AdvancedSheet::OnProSetting", pro,
		regexp.QuoteMeta("if (on && !pro) {"),
		regexp.QuoteMeta("CloseFor(Next::GetPro, residential ? std::string() : std::string(URNET_PAYWALL_FEATURE_UNIQUE_EXIT));"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("vc.setResidentialOnly(on);"))
	// the editor is a sheet: rows::MakeSheet gives it the theme
	// (theme_test.go TestEveryContentDialogTakesTheTheme)
	// nothing here keeps or decides a setting: no local state, no profile
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "ConnectPage.cpp Advanced": build + apply + show} {
		quitForbid(t, name, source, "the settings and the profile are the sdk's, through SdkHost",
			"LocalState", "localState", "PerformanceProfile")
	}
}

// The speed check's button stops a running test (owner, 2026-12-08: ""speed
// check" testing button needs to turn into a "stop testing" when testing is
// running. There needs to be a way to stop testing."): while a test runs it
// reads Stop testing (advanced_speed_stop), stays on, takes the secondary
// style (no fill, the control's outline, as Disconnect is to Connect) and
// calls the sdk's ProviderSpeedCheckViewController.StopTest on the write
// worker; idle it is the usual Test button, off as before with nothing to
// test (advanced::SpeedTestButtonFor, run by TestAdvancedWords). Both labels
// sit in one cell, the one not shown clear, so the button keeps its size and
// place; it is named with the shown one. "Testing…" is gone.
func TestSpeedCheckStopsWhileTesting(t *testing.T) {
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	build := definitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildSpeedCheck() {")
	quitRequireSequence(t, "AdvancedSheet::BuildSpeedCheck", build,
		regexp.QuoteMeta("testButton_ = Button();"),
		regexp.QuoteMeta("Grid labels;"),
		regexp.QuoteMeta(`testLabel_.Text(Loc("advanced_test_providers"));`),
		regexp.QuoteMeta(`stopLabel_.Text(Loc("advanced_speed_stop"));`),
		regexp.QuoteMeta("stopLabel_.Opacity(0);"),
		regexp.QuoteMeta("for (TextBlock const& label : {testLabel_, stopLabel_}) {"),
		regexp.QuoteMeta("AutomationProperties::SetAccessibilityView(label, Automation::Peers::AccessibilityView::Raw);"),
		regexp.QuoteMeta("labels.Children().Append(label);"),
		regexp.QuoteMeta("testButton_.Content(labels);"),
		regexp.QuoteMeta("if (advanced::SpeedTestButtonFor(self->snapshot_.SpeedButton).stops) {"),
		regexp.QuoteMeta("vc.stopTest();"),
		regexp.QuoteMeta("} else {"),
		regexp.QuoteMeta("vc.testConnectedProviders();"))
	render := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderSpeedCheck() {")
	quitRequireSequence(t, "AdvancedSheet::RenderSpeedCheck", render,
		regexp.QuoteMeta("const advanced::SpeedTestButton button = advanced::SpeedTestButtonFor(snapshot_.SpeedButton);"),
		regexp.QuoteMeta("testLabel_.Opacity(button.stops ? 0 : 1);"),
		regexp.QuoteMeta("stopLabel_.Opacity(button.stops ? 1 : 0);"),
		regexp.QuoteMeta("AutomationProperties::SetName(testButton_, Loc(button.key));"),
		regexp.QuoteMeta("ApplySpeedTestStyle(testButton_, button.stops);"),
		regexp.QuoteMeta("testButton_.IsEnabled(button.enabled);"))
	style := definitionBody(t, "AdvancedSheet.cpp", sheet, "void ApplySpeedTestStyle(Button const& button, bool secondary) {")
	quitRequireSequence(t, "ApplySpeedTestStyle", style,
		regexp.QuoteMeta("if (secondary) {"),
		regexp.QuoteMeta("button.Background(colors::MakeBrush(kTransparent));"),
		regexp.QuoteMeta("button.BorderBrush(colors::MakeBrush(colors::kControlOutline));"),
		regexp.QuoteMeta("} else {"),
		regexp.QuoteMeta("button.ClearValue(Control::BackgroundProperty());"),
		regexp.QuoteMeta("button.ClearValue(Control::BorderBrushProperty());"))
	// the button's size never follows its words: no width or padding set
	// between the two states, and no content swapped in
	quitForbid(t, "AdvancedSheet::RenderSpeedCheck", render, "the button keeps its size and place",
		"testButton_.Content(", "testButton_.Width(", "testButton_.Padding(", "testButton_.Style(")
	quitForbid(t, "AdvancedSheet.cpp", sheet, "while a test runs the button reads Stop testing", "advanced_testing_providers")
}

// The Fixed IP backup section shows in every mode (owner, 2026-12-08: always,
// not only when Fixed IP is on). Its row is off where Fixed IP does not apply,
// as the controller's snapshot says (FixedIpBackupAvailable), as well as while
// Unique IP is on (advanced::BackupRowEnabled, run by TestAdvancedWords); it
// still shows the backup or None, with the section's note ("Works with Fixed
// IP on.") and, under Unique IP, its own note. The app keeps no Fixed IP rule
// of its own.
func TestFixedIpBackupShowsInEveryMode(t *testing.T) {
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	editor := definitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildEditor() {")
	provideRequire(t, "AdvancedSheet::BuildEditor", editor, "content.Children().Append(BuildBackup());")
	backup := definitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildBackup() {")
	provideRequire(t, "AdvancedSheet::BuildBackup", backup,
		"section.Children().Append(backupRow_);",
		`backupUnused_ = Note(Loc("advanced_unused_with_unique_ip"));`,
		`section.Children().Append(Note(Loc("advanced_fixed_ip_backup_note")));`)
	// nothing hides the section or its note
	quitForbid(t, "AdvancedSheet::BuildBackup", backup, "the section shows in every mode", "Visibility(")
	render := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {")
	quitRequireSequence(t, "AdvancedSheet::Render", render,
		regexp.QuoteMeta("backupRow_.IsEnabled(advanced::BackupRowEnabled(read, snapshot.FixedIpBackupAvailable, snapshot.UniqueIp));"),
		regexp.QuoteMeta("backupUnused_.Visibility(unused);"),
		regexp.QuoteMeta(`backupValue_.Text(snapshot.FixedIpBackup ? PlaceName(*snapshot.FixedIpBackup) : Loc("none"));`))
	header := stripComments(readAppSource(t, "AdvancedSheet.h"))
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "AdvancedSheet.h": header,
		"ConnectPage.cpp": page} {
		quitForbid(t, name, source, "whether Fixed IP applies is the controller's (FixedIpBackupAvailable)", "isFixedIp")
	}
}

// The speed check's list is live (owner, 2026-12-07: "we need to see a list of
// all the providers, and status updates in real time as the checks are
// running. there should be a remove icon next to each result to remove that
// provider"): a row for every connected provider from the sdk's results the
// moment the editor opens, each kept by its provider so it updates in place
// and never moves, its figures as they are measured (TestSpeedCheckRowIsOne
// Component has the row), named as the provider list names a provider, and a
// remove button, a tab stop with its accessible name, that drops the provider
// by its ClientId through the sdk. Not connected, the list's place says to connect
// (advanced_speed_connect_first); connected with no providers yet, that they
// are being found (conn_finding_providers); Test is off in both.
func TestSpeedCheckListIsLive(t *testing.T) {
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	render := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderSpeedCheck() {")
	quitRequireSequence(t, "AdvancedSheet::RenderSpeedCheck", render,
		regexp.QuoteMeta("snapshot_.SpeedRows ? *snapshot_.SpeedRows : kNoRows;"),
		regexp.QuoteMeta("const bool connected = snapshot_.Loaded && snapshot_.SpeedConnected;"),
		regexp.QuoteMeta("const bool listed = connected && !results.empty();"),
		regexp.QuoteMeta("advanced::SpeedTestButtonFor(snapshot_.SpeedButton);"),
		regexp.QuoteMeta("testButton_.IsEnabled(button.enabled);"),
		regexp.QuoteMeta("removeSlow_.IsEnabled(listed && snapshot_.SpeedHasSlowProviders);"),
		regexp.QuoteMeta(`speedEmpty_.Text(Loc(connected ? "conn_finding_providers" : "advanced_speed_connect_first"));`),
		regexp.QuoteMeta("for (urnet::AdvancedSpeedRow const& result : results) {"),
		regexp.QuoteMeta("row.clientId == clientId;"),
		regexp.QuoteMeta("SpeedRow row = kept != speedRowList_.end() ? *kept : MakeSpeedRow(clientId);"),
		regexp.QuoteMeta("UpdateSpeedRow(row, result);"),
		regexp.QuoteMeta("if (!sameRows) {"),
		regexp.QuoteMeta("speedRowList_ = std::move(rows);"))
	// rows are rebuilt only when the set of rows changes, never on a snapshot
	if strings.Index(render, "speedRows_.Children().Clear();") < strings.Index(render, "if (!sameRows) {") {
		t.Error("AdvancedSheet::RenderSpeedCheck clears the rows on every snapshot: a row updates in place")
	}
	update := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result) {")
	provideRequire(t, "AdvancedSheet::UpdateSpeedRow", update,
		`const hstring place = result.Place.empty() ? Loc("provider_location_unknown") : H(result.Place);`,
		`urnw::Format("dns_lookup_latency", result.LatencyMillis)`,
		`urnw::Format("provide_share_speed_mbps", result.SpeedMbps)`,
		"row.remove.IsEnabled(result.Removable && !row.clientId.empty());")
	row := definitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
	provideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		`AutomationProperties::SetName(row.remove, Loc("advanced_remove_provider"));`,
		`ToolTipService::SetToolTip(row.remove, box_value(Loc("advanced_remove_provider")));`,
		"vc.removeProvider(clientId);")
	quitForbid(t, "AdvancedSheet::MakeSpeedRow", row, "the remove button is a tab stop", "IsTabStop(false)")
	// Remove slow providers stays
	provideRequire(t, "AdvancedSheet.cpp", sheet, "vc.removeSlowProviders();")
}

// A speed check row is one component (owner, 2026-12-08: "the latency and
// speed should be combined into a single component with a single progress
// spinner. when any meausrement is in progress, show the spinner for that
// measurement. when there is no active measurement and a pending value, show
// the indefinite spinner. the spinner should be aligned to the right side of
// the row. i want a clean and thoughtful complete layout for both values"):
// the place on one line in the primary text; under it one metrics line in the
// secondary text with tabular figures, "42 ms · 24 Mbps" in the store's
// formats, a pending value's figure "—" with its unit kept, " · Slow" after a
// slow one's values once its test is done and "No answer" in their place, in
// the text role of the sdk's tone; at the right edge one indicator in a 20 DIP
// box kept when it is empty, as the sdk's says: the ring, the action blue on
// a faint track, filling with the sdk's progress or spinning, or the dash;
// then the remove button, trailing-most, where the sdk says it applies. The
// row reads its place, then its values or its state. Each state's line,
// indicator and reading are run by TestAdvancedWords (advanced::SpeedRowLineFor,
// SpeedIndicatorFor, SpeedLineText, SpeedRowName). The per-slot rings and the
// table's column headings are gone.
func TestSpeedCheckRowIsOneComponent(t *testing.T) {
	// each needle after the one before it
	inOrder := func(where, text string, needles ...string) {
		t.Helper()
		patterns := make([]string, len(needles))
		for i, needle := range needles {
			patterns[i] = regexp.QuoteMeta(needle)
		}
		signOutRequireInOrder(t, where, text, patterns...)
	}
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	provideRequire(t, "AdvancedSheet.cpp", sheet, "constexpr double kSpeedRingBox = 20;")

	row := definitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
	// the words, the ring's kept box, the remove button
	inOrder("AdvancedSheet::MakeSpeedRow", row,
		"row.root.ColumnDefinitions().Append(ColumnDefinition());",
		"box.Width(GridLength{kSpeedRingBox, GridUnitType::Pixel});",
		"row.root.ColumnDefinitions().Append(box);",
		"button.Width(GridLength{28, GridUnitType::Pixel});",
		"row.root.ColumnDefinitions().Append(button);",
		"row.place = Text(hstring{}, 14, colors::TextBrush());",
		"row.metrics = Text(hstring{}, 12, colors::MutedBrush());",
		"winrt::Microsoft::UI::Xaml::FontNumeralAlignment::Tabular);",
		"words.Children().Append(row.place);",
		"words.Children().Append(row.metrics);",
		"row.ring = MakeSpeedRing();",
		"Grid::SetColumn(row.ring, 1);",
		"Grid::SetColumn(row.remove, 2);")
	provideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		"winrt::Microsoft::UI::Xaml::Documents::Typography::SetNumeralAlignment(")
	// one line each, trimmed with an ellipsis (the sheet's Text without wrap)
	text := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"TextBlock Text(hstring const& text, double size, Media::Brush const& brush, bool wrap = false) {")
	provideRequire(t, "Text", text, "block.TextWrapping(wrap ? TextWrapping::Wrap : TextWrapping::NoWrap);",
		"if (!wrap) block.TextTrimming(TextTrimming::CharacterEllipsis);")

	ring := definitionBody(t, "AdvancedSheet.cpp", sheet, "ProgressRing MakeSpeedRing() {")
	provideRequire(t, "MakeSpeedRing", ring,
		"ring.Width(kSpeedRingBox);", "ring.Height(kSpeedRingBox);",
		"ring.VerticalAlignment(VerticalAlignment::Center);",
		"ring.Foreground(colors::MakeBrush(colors::kToggleAccent));",
		"ring.Background(colors::MakeBrush(colors::kBorder));",
		"ring.Maximum(100);",
		"ring.Visibility(Visibility::Collapsed);")
	apply := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void ApplySpeedIndicator(ProgressRing const& ring, TextBlock const& dash, advanced::SpeedIndicator indicator,")
	inOrder("ApplySpeedIndicator", apply,
		"const bool ringed = indicator == advanced::SpeedIndicator::Ring || indicator == advanced::SpeedIndicator::Spinner;",
		"dash.Visibility(indicator == advanced::SpeedIndicator::Dash ? Visibility::Visible : Visibility::Collapsed);",
		"ring.Visibility(ringed ? Visibility::Visible : Visibility::Collapsed);",
		"ring.IsActive(ringed);",
		"if (!ringed) return;",
		"ring.IsIndeterminate(indicator == advanced::SpeedIndicator::Spinner);",
		"ring.Value(percent);",
		"AutomationProperties::SetName(ring, hstring{words});")
	tone := definitionBody(t, "AdvancedSheet.cpp", sheet, "Media::Brush SpeedToneBrush(advanced::SpeedTone tone) {")
	inOrder("SpeedToneBrush", tone,
		"case advanced::SpeedTone::Faint:", "return colors::FaintBrush();",
		"case advanced::SpeedTone::Warning:", "return colors::MakeBrush(colors::kUrAmber);",
		"return colors::MutedBrush();")

	update := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result) {")
	inOrder("AdvancedSheet::UpdateSpeedRow", update,
		"row.place.Text(place);",
		"advanced::SpeedRowLineFor(result.State, result.HasLatency, result.HasSpeed, result.Slow, result.Tone);",
		"const std::wstring dash{advanced::kNotMeasured};",
		`line.latencyPending ? urnw::Format("dns_lookup_latency", dash)`,
		`urnw::Format("dns_lookup_latency", result.LatencyMillis);`,
		`line.speedPending ? urnw::Format("provide_share_speed_mbps", dash)`,
		`urnw::Format("provide_share_speed_mbps", result.SpeedMbps);`,
		"const std::wstring word = line.wordKey ? std::wstring{Loc(*line.wordKey)} : std::wstring{};",
		"row.metrics.Text(hstring{advanced::SpeedLineText(line, latency, speed, word)});",
		"row.metrics.Foreground(SpeedToneBrush(line.tone));",
		"const advanced::SpeedIndicator indicator = advanced::SpeedIndicatorFor(result.Indicator);",
		"const auto ringKey = advanced::SpeedIndicatorKey(indicator, result.State);",
		"ApplySpeedIndicator(row.ring, row.dash, indicator, advanced::ProgressPercent(result.IndicatorProgress), ringWords);",
		"const hstring name{advanced::SpeedRowName(place, line, latency, speed, word, ringWords)};",
		"AutomationProperties::SetName(row.root, name);",
		"AutomationProperties::SetHelpText(row.remove, name);")

	// one ring a row, and no table: the per-slot rings and the column headings
	// are gone
	header := stripComments(readAppSource(t, "AdvancedSheet.h"))
	start := strings.Index(header, "struct SpeedRow {")
	if start < 0 {
		t.Fatal("AdvancedSheet.h no longer declares struct SpeedRow; update this contract")
	}
	end := strings.Index(header[start:], "\n  };")
	if end < 0 {
		t.Fatal("cannot find the end of AdvancedSheet::SpeedRow")
	}
	if n := strings.Count(header[start:start+end], "ProgressRing "); n != 1 {
		t.Errorf("AdvancedSheet::SpeedRow holds %d rings, not one", n)
	}
	presentation := stripComments(readAppSource(t, "AdvancedPresentation.h"))
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "AdvancedSheet.h": header,
		"AdvancedPresentation.h": presentation} {
		quitForbid(t, name, source, "a speed check row has one ring and one metrics line, under no column headings",
			"MakeSlotRing", "ApplySlot", "latencyRing", "speedRing", "MetricSlot", "SlotNameKey", "SpeedColumns",
			"speedHeader_", "SpeedLineFor", "SpeedStatusFor", "row.status", "row.latency", "row.speed")
	}
}

// The editor reads one thing, the sdk's AdvancedSettingsViewController (owner,
// 2026-12-08: "Yes, one view controller"; sdk 9f44b02a), and keeps no copy of
// its rules: the sheet draws the controller's snapshot and calls its actions,
// and asks the host for nothing else but the Settings list's count and the
// backup page's place search. The host's own copies are gone: the editor's
// separate sources (the settings and their bounds read from the local state,
// the speed check's controller, the exit filter status handed to the sheet),
// the carrier fetch and the writes; the presentation's indicator, tone,
// button and conversion rules; the sheet's bounds and its Fixed IP rule.
func TestAdvancedSheetReadsOnlyTheController(t *testing.T) {
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	sheetHeader := stripComments(readAppSource(t, "AdvancedSheet.h"))
	// the host calls the sheet makes
	allowed := map[string]bool{"PostAdvancedAction": true, "ExcludedExitLocations": true, "api": true}
	calls := map[string]int{}
	for _, match := range regexp.MustCompile(`\bsdk_\.(\w+)\(`).FindAllStringSubmatch(sheet, -1) {
		calls[match[1]]++
		if !allowed[match[1]] {
			t.Errorf("AdvancedSheet.cpp asks the host's %s: the editor reads the Advanced settings view controller", match[1])
		}
	}
	if calls["PostAdvancedAction"] < 12 {
		t.Errorf("AdvancedSheet.cpp calls %d of the controller's actions, want its 12", calls["PostAdvancedAction"])
	}
	for _, action := range []string{"vc.stepMinProviders(by);", "vc.stepMaxProviders(by);", "vc.setResidentialOnly(on);",
		"vc.setUniqueIp(on);", "vc.setCarrier(id, name);", "vc.setFixedIpBackup(place);", "vc.resetToDefaults();",
		"vc.testConnectedProviders();", "vc.stopTest();", "vc.removeProvider(clientId);", "vc.removeSlowProviders();",
		"vc.reloadCarriers();"} {
		if !strings.Contains(sheet, action) {
			t.Errorf("AdvancedSheet.cpp does not call the controller's %s", action)
		}
	}
	// its one source: the snapshot, applied whole
	provideRequire(t, "AdvancedSheet.h", sheetHeader, "urnet::AdvancedSettingsSnapshot snapshot_;",
		"void ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot);")
	apply := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot) {")
	quitRequireSequence(t, "AdvancedSheet::ApplySnapshot", apply,
		regexp.QuoteMeta("snapshot_ = std::move(snapshot);"),
		regexp.QuoteMeta("Render();"),
		regexp.QuoteMeta("if (carrierRows_) RenderCarriers();"),
		regexp.QuoteMeta("if (backupRows_) RenderBackups();"))
	// the carriers as the controller asked for them: its list, loading, or
	// failed with Try again, which asks again
	carriers := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderCarriers() {")
	quitRequireSequence(t, "AdvancedSheet::RenderCarriers", carriers,
		regexp.QuoteMeta("snapshot_.CarrierId.empty()"),
		regexp.QuoteMeta("for (urnet::AdvancedCarrier const& carrier : *snapshot_.Carriers) {"),
		regexp.QuoteMeta("carrier.Selected"),
		regexp.QuoteMeta("if (snapshot_.CarriersLoading) {"),
		regexp.QuoteMeta("} else if (snapshot_.CarriersFailed) {"),
		regexp.QuoteMeta(`Note(Loc("load_failed"))`),
		regexp.QuoteMeta(`retry.Content(box_value(Loc("try_again")));`),
		regexp.QuoteMeta("vc.reloadCarriers();"))
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "AdvancedSheet.h": sheetHeader} {
		quitForbid(t, name, source, "the editor reads only the Advanced settings view controller",
			"StoredAdvancedSettings", "ExitFilterStatus()", "FindProviderCarriers", "SelectedLocation", "SpeedCheck ",
			"ProviderSpeedResult", "ProviderCarrier", "settings_", "speedCheck_", "exitFilterStatus_", "carriers_",
			"carriersLoading_", "isFixedIp", "std::clamp", "PlaceLabel")
	}
	// the presentation draws the sdk's values and decides nothing
	presentation := stripComments(readAppSource(t, "AdvancedPresentation.h"))
	quitForbid(t, "AdvancedPresentation.h", presentation, "the indicator, the tone, the button and the figures are the sdk's",
		"bool running", "toCome", "LatencyMillis(", "SpeedMbps(", "SpeedIndicatorPercent", "bool listed",
		"bytesPerSecond", "LatencyProgress", "SpeedProgress")
	for _, want := range []string{"inline SpeedTone SpeedToneFor(std::string_view tone) {",
		"inline SpeedIndicator SpeedIndicatorFor(std::string_view indicator) {",
		"inline SpeedTestButton SpeedTestButtonFor(std::string_view button) {"} {
		if !strings.Contains(presentation, want) {
			t.Errorf("AdvancedPresentation.h is missing %s", want)
		}
	}
	// the host's own copies are gone
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	hostHeader := stripComments(readAppSource(t, "SdkHost.h"))
	for name, source := range map[string]string{"SdkHost.cpp": host, "SdkHost.h": hostHeader} {
		quitForbid(t, name, source, "the editor's settings, carriers and speed check are the controller's",
			"FindProviderCarriers", "SetMinProviders", "SetMaxProviders", "SetResidentialOnly", "SetUniqueIp",
			"SetCarrier(", "SetFixedIpBackup", "ResetAdvancedToDefaults", "OpenSpeedCheck", "CloseSpeedCheck",
			"ProviderSpeedCheckViewController", "speedCheck", "SpeedCheck", "getMinProviders", "getMaxProviders",
			"TestConnectedProviders", "RemoveSlowProviders", "void StopTest", "void RemoveProvider")
	}
	provideRequire(t, "SdkHost.h", hostHeader,
		"void OpenAdvancedSettings(std::function<void(urnet::AdvancedSettingsSnapshot)> changed);",
		"void CloseAdvancedSettings();",
		"std::shared_ptr<urnet::AdvancedSettingsViewController> advancedVc_;")
}
