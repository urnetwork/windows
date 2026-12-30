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
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the advanced tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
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
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="AdvancedSheet.cpp" />`, `<ClInclude Include="AdvancedSheet.h" />`,
		`<ClInclude Include="AdvancedPresentation.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj is missing %s", item)
		}
	}
	// the kinds and statuses it reads are the sdk's names, checked where the
	// sdk's header is: the page's static_asserts
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	for _, name := range []string{"AdvancedSummaryKindProviders", "AdvancedSummaryKindResidentialOnly",
		"AdvancedSummaryKindUniqueIp", "AdvancedSummaryKindCarrier", "AdvancedSummaryKindExcludedLocations",
		"AdvancedSummaryKindFixedIpBackup", "AdvancedSummaryKindNearbyLocationsOff", "AdvancedSummaryKindPostQuantumOff",
		"ExitFilterStatusNone", "ExitFilterStatusUpgradeRequired",
		"ExitFilterStatusNoResidentialSupply", "ExitFilterStatusNoLocationSupply", "ExitFilterStatusCarrierUnsupported",
		"ExitFilterStatusNoUniqueSupply", "ExitFilterStatusUniqueRateLimited",
		"ProviderSpeedStateWaiting", "ProviderSpeedStateTestingLatency", "ProviderSpeedStateTestingSpeed",
		"ProviderSpeedStateDone", "ProviderSpeedStateNoAnswer",
		"ProviderSpeedIndicatorNone", "ProviderSpeedIndicatorRing", "ProviderSpeedIndicatorSpinner",
		"ProviderSpeedIndicatorDash", "ProviderSpeedToneNormal", "ProviderSpeedToneFaint", "ProviderSpeedToneWarning",
		"ProviderSpeedButtonTest", "ProviderSpeedButtonStop", "ProviderSpeedButtonDisabled",
		"AdvancedRowReasonNone", "AdvancedRowReasonUniqueIp", "AdvancedRowReasonFixedIpOff",
		"AdvancedNewAddressNoteNone", "AdvancedNewAddressNoteNotConnected", "AdvancedNewAddressNoteChanging",
		"AdvancedNewAddressNoteChanged", "AdvancedNewAddressNoteRateLimited", "AdvancedNewAddressNoteNoSupply",
		"AdvancedNewAddressNoteUnconfirmed", "AdvancedNewAddressNoteFailed"} {
		if !regexp.MustCompile(`static_assert\(std::string_view\(urnet::` + name + `\) == advanced::k\w+\);`).MatchString(page) {
			t.Errorf("ConnectPage.cpp does not hold advanced:: to urnet::%s", name)
		}
	}
}

// New address under Unique IP: a hosted proxy's exit could be changed on ur.io
// and a device's own could not. It shows only while Unique IP is on, is pressed
// only when the controller says so, and the line under it, which says what the
// last press came to, keeps its room so that no answer moves the rows below.
func TestAdvancedNewAddress(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	build := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildExitType() {")
	signOutRequireInOrder(t, "AdvancedSheet::BuildExitType", build,
		regexp.QuoteMeta(`uniqueIp_ = SwitchRow(`),
		regexp.QuoteMeta(`newAddress_.Content(box_value(Loc("advanced_new_address")));`),
		regexp.QuoteMeta("ApplySpeedTestStyle(newAddress_, "),
		regexp.QuoteMeta("vc.requestNewAddress();"),
		regexp.QuoteMeta("newAddressNote_.MinHeight(kNewAddressNoteHeight);"),
		regexp.QuoteMeta("newAddressBox_.Visibility(Visibility::Collapsed);"),
		regexp.QuoteMeta("section.Children().Append(newAddressBox_);"),
		regexp.QuoteMeta("statusText_ = Text("))
	render := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {")
	signOutRequireInOrder(t, "AdvancedSheet::Render", render,
		regexp.QuoteMeta("uniqueIp_.IsOn(snapshot.UniqueIp);"),
		regexp.QuoteMeta("advanced::NewAddressLineFor(snapshot.NewAddressNote);"),
		regexp.QuoteMeta("newAddressBox_.Visibility(read && uniqueIp_.IsOn() ? Visibility::Visible : Visibility::Collapsed);"),
		regexp.QuoteMeta("newAddress_.IsEnabled(read && snapshot.NewAddressEnabled);"))
	quitForbid(t, "AdvancedSheet::Render", render, "the line keeps its room with nothing to say",
		"newAddressNote_.Visibility(")
}

// The settings live in the sdk's local state. The connect pane's Advanced row
// and the editor read them through the Advanced settings view controller kept
// open with the connect screen (TestAdvancedRowAndEditor, TestAdvancedSheet
// ReadsOnlyTheController); the host reads no summary of its own. The sdk's
// listener builds the performance profile, which carries the settings, again
// on each change.
func TestAdvancedSettingsAreTheSdks(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	watch := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::WatchAdvancedLocked() {")
	quitRequireSequence(t, "SdkHost::WatchAdvancedLocked", watch,
		regexp.QuoteMeta("localState_->addAdvancedProviderSettingsChangeListener("),
		regexp.QuoteMeta("RebuildPerformanceProfile();"))
	hostHeader := StripComments(ReadAppSource(t, "SdkHost.h"))
	for name, source := range map[string]string{"SdkHost.cpp": host, "SdkHost.h": hostHeader} {
		quitForbid(t, name, source, "the row's chips are the controller's (its snapshot's Chips)",
			"getAdvancedSummary", "advancedReader_", "StoredAdvancedSettings", "ReadAdvancedSettings")
	}
	// set on the state of every network space, as the appearance's listener is
	if got := strings.Count(host, "WatchAppearanceLocked();\n    WatchAdvancedLocked();") +
		strings.Count(host, "WatchAppearanceLocked();\n      WatchAdvancedLocked();"); got != 2 {
		t.Errorf("SdkHost.cpp calls WatchAdvancedLocked() after WatchAppearanceLocked() %d times, want 2 "+
			"(Initialize and ApplyNetworkServer)", got)
	}

	// the profile is the sdk's: its window, Auto's most, residential only, the
	// carrier and the backup come from the Advanced settings it keeps
	profile := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::WritePerformanceProfileLocked(const PerformanceSettings& settings) {")
	quitRequireSequence(t, "SdkHost::WritePerformanceProfileLocked", profile,
		regexp.QuoteMeta("localState_->saveConnectOptionsPerformanceProfile(windowType, settings.fixedIp,"),
		regexp.QuoteMeta("device_->setPerformanceProfile(profile);"),
		regexp.QuoteMeta("ReadStoredSettings();"))
	quitForbid(t, "SdkHost::WritePerformanceProfileLocked", profile,
		"the window's sizes are the sdk's (LocalState.BuildPerformanceProfile)", "window_size_min", "window_size_max")
	rebuild := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::RebuildPerformanceProfile() {")
	quitRequireSequence(t, "SdkHost::RebuildPerformanceProfile", rebuild,
		regexp.QuoteMeta("PostWrite("),
		regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("localState_->getPerformanceProfile();"),
		regexp.QuoteMeta("WritePerformanceProfileLocked(PerformanceSettingsFrom(stored));"),
		// the no-device location list follows post-quantum encryption
		regexp.QuoteMeta("locationsOpener_.Request();"))
	from := DefinitionBody(t, "SdkHost.cpp", host, "PerformanceSettings PerformanceSettingsFrom(")
	ProvideRequire(t, "PerformanceSettingsFrom", from, "s.fixedIp = urnet::isFixedIpPerformanceProfile(profile);")
}

// The exit filter status belongs to a session: read once off the pass when it
// starts (the getter is an rpc), kept by the device's listener, dropped from a
// session that ended, and "" with none. The editor's controller is open on the
// session's device while the editor shows, and closes with the session.
func TestAdvancedStatusAndSpeedCheckFollowTheSession(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	bootstrap := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {")
	signOutRequireInOrder(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("device_ = urnet::newDeviceRemoteWithDefaults("),
		regexp.QuoteMeta("BeginExitFilterStatus(generation, device_->handle());"),
		regexp.QuoteMeta("device_->addExitFilterStatusChangeListener([this, generation](std::string status) {"),
		regexp.QuoteMeta("NoteExitFilterStatus(generation, std::move(status));"))
	teardown := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel, bool hold) {")
	signOutRequireInOrder(t, "SdkHost::TeardownSessionLocked", teardown,
		regexp.QuoteMeta("EndClientLimit();"),
		regexp.QuoteMeta("EndExitFilterStatus();"))
	note := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::NoteExitFilterStatus(std::uint64_t generation, std::string status) {")
	ProvideRequire(t, "SdkHost::NoteExitFilterStatus", note,
		"if (generation == 0 || generation != exitFilterGeneration_) return;")
	reader := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadExitFilterStatusOnWorker() {")
	quitRequireSequence(t, "SdkHost::ReadExitFilterStatusOnWorker", reader,
		regexp.QuoteMeta("urnet_device_get_exit_filter_status(device);"),
		regexp.QuoteMeta("urnet_free_string(status);"),
		regexp.QuoteMeta("NoteExitFilterStatus(generation, std::move(read));"))
	quitForbid(t, "SdkHost::ReadExitFilterStatusOnWorker", reader, "a pass holds mutex_ through a whole bring-up",
		"lock(mutex_)")

	// the panel's controller: opened on the session's device by the drawer's
	// bring-up and kept open with the connect screen, its loaded snapshot
	// handed on at once and then each change its listener hears; closed with
	// the presentation, the page told when the session ends. With no session
	// it is over the space's saved settings
	// (TestAdvancedSettingsOpenWithNoSession)
	open := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenAdvancedSettingsLocked() {")
	signOutRequireInOrder(t, "SdkHost::OpenAdvancedSettingsLocked", open,
		regexp.QuoteMeta("CloseAdvancedSettingsLocked();"),
		regexp.QuoteMeta("generation = ++advancedVcGeneration_;"),
		regexp.QuoteMeta("advancedVcHeard_ = false;"),
		// none to open: the page hears an empty snapshot
		regexp.QuoteMeta("if (!device_ && (!api_ || !localState_)) {"),
		`PushAdvancedSettings\(generation, \{\},\s*false\);`,
		regexp.QuoteMeta("device_->openAdvancedSettingsViewController()"),
		regexp.QuoteMeta("advancedVc_ = vc;"),
		regexp.QuoteMeta("sub = vc->addListener("),
		// heard: the listener's
		`PushAdvancedSettings\(generation, std::move\(\*snapshot\),\s*true\);`,
		regexp.QuoteMeta("if (!vc) {"),
		`PushAdvancedSettings\(generation, \{\},\s*false\);`,
		regexp.QuoteMeta("vc->getSnapshot()"),
		// not heard: the open's read
		`PushAdvancedSettings\(generation, std::move\(\*snapshot\),\s*false\);`)
	closeLocked := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::CloseAdvancedSettingsLocked() {")
	quitRequireSequence(t, "SdkHost::CloseAdvancedSettingsLocked", closeLocked,
		regexp.QuoteMeta("++advancedVcGeneration_;"),
		regexp.QuoteMeta("vc.swap(advancedVc_);"),
		regexp.QuoteMeta("sub.swap(advancedVcSub_);"),
		regexp.QuoteMeta("sub.reset();"),
		regexp.QuoteMeta("vc->close();"))
	// the page keeps what it shows between two controllers: an open that
	// follows a close draws no empty editor in between
	quitForbid(t, "SdkHost::CloseAdvancedSettingsLocked", closeLocked,
		"the open tells the page when there is no controller", "advancedSnapshot_", "handler")
	// a push is of the open controller, in order, and the snapshot read at the
	// open never lands after one the listener handed on
	push := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::PushAdvancedSettings(std::uint64_t generation, urnet::AdvancedSettingsSnapshot snapshot, bool heard) {")
	quitRequireSequence(t, "SdkHost::PushAdvancedSettings", push,
		regexp.QuoteMeta("std::scoped_lock publishLock(advancedVcPublishMutex_);"),
		regexp.QuoteMeta("if (generation != advancedVcGeneration_) return;"),
		regexp.QuoteMeta("advancedVcHeard_ = true;"),
		regexp.QuoteMeta("} else if (advancedVcHeard_) {"),
		regexp.QuoteMeta("advancedSnapshot_ = snapshot;"),
		regexp.QuoteMeta("if (handler) handler(std::move(snapshot));"))
	ProvideRequire(t, "SdkHost::AdvancedSnapshot", DefinitionBody(t, "SdkHost.cpp", host,
		"urnet::AdvancedSettingsSnapshot SdkHost::AdvancedSnapshot() {"),
		"std::scoped_lock publishLock(advancedVcPublishMutex_);", "return advancedSnapshot_;")
	presentation := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClosePresentationLocked(bool sessionEnding) {")
	quitRequireSequence(t, "SdkHost::ClosePresentationLocked", presentation,
		regexp.QuoteMeta("CloseProxyDevicesLocked("),
		regexp.QuoteMeta("if (device_) CloseAdvancedSettingsLocked();"))
	action := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::PostAdvancedAction(const char* what,")
	quitRequireSequence(t, "SdkHost::PostAdvancedAction", action,
		regexp.QuoteMeta("PostWrite(what,"),
		regexp.QuoteMeta("const auto vc = AdvancedController();"),
		regexp.QuoteMeta("action(*vc);"))
	quitForbid(t, "SdkHost::PostAdvancedAction", action, "an action only queues on the controller's goroutine",
		"lock(mutex_)")
	// the session's end closes the presentation, and the panel's controller
	// with it (the comments are blanked: sessionEnding true)
	signOutRequireInOrder(t, "SdkHost::TeardownSessionLocked", teardown, `ClosePresentationLocked\(\s*true\);`)
	drawer := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	quitRequireSequence(t, "SdkHost::SubscribeDrawer", drawer,
		regexp.QuoteMeta("if (proxyDevicesShown_.load()) OpenProxyDevicesLocked();"),
		regexp.QuoteMeta("OpenAdvancedSettingsLocked();"))
	// the reader stops with the host and at quit, its listener first
	for _, reader := range []string{"exitFilterReader_.Stop();"} {
		if got := strings.Count(host, reader); got != 2 {
			t.Errorf("SdkHost.cpp has %s %d times, want 2 (the destructor and the quit)", reader, got)
		}
	}
	// the panel's listener goes with the host after the workers whose last job
	// can end a session, which opens the saved settings' controller
	quitRequireSequence(t, "SdkHost::~SdkHost", DefinitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost() {"),
		regexp.QuoteMeta("writer_.Stop();"),
		regexp.QuoteMeta("signOutWorker_.Stop();"),
		regexp.QuoteMeta("StopSyncWatchdog();"),
		regexp.QuoteMeta("panel.swap(advancedVcSub_);"))
}

// With no session the row and the editor are the space's saved settings': the
// controller opens on the Api as a space is read or changed, and again once a
// session's device is gone, so a setting can be changed before a connect. A
// session's own opens with its drawer and closes with its presentation; the
// saved settings' stays open through a hide.
func TestAdvancedSettingsOpenWithNoSession(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::OpenAdvancedSettingsLocked",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenAdvancedSettingsLocked() {"),
		regexp.QuoteMeta("device_ ? device_->openAdvancedSettingsViewController()"),
		regexp.QuoteMeta(": api_->openAdvancedSettingsViewController(*localState_)"))
	if got := len(regexp.MustCompile(`OpenStoredSplitControllersLocked\(\);\s*OpenAdvancedSettingsLocked\(\);`).FindAllString(host, -1)); got != 2 {
		t.Errorf("SdkHost.cpp opens the Advanced settings as it reads a space %d times, want 2 "+
			"(Initialize and ApplyNetworkServer)", got)
	}
	signOutRequireInOrder(t, "SdkHost::TeardownSessionLocked",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel, bool hold) {"),
		`ClosePresentationLocked\(\s*true\);`,
		regexp.QuoteMeta("device_.reset();"),
		regexp.QuoteMeta("OpenAdvancedSettingsLocked();"))
}

// The row under the provider controls: the sdk's summary as chips, the exit
// filter status's line, and the editor. The editor's every change is an sdk
// call; a Pro setting on a network that is not Pro opens the existing upgrade
// flow; the excluded locations are the Settings sheet's; the carriers and the
// places Fixed IP may fall back to are the sdk's answers.
func TestAdvancedRowAndEditor(t *testing.T) {
	xaml := ReadAppSource(t, filepath.Join("MainWindow.xaml"))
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
	// under the provider controls: after Strong Anonymization, before the blocker
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="StrongAnonToggle"`, `x:Name="AdvancedRow"`)
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="AdvancedRow"`, `x:Name="BlockerLabel"`)

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "MainWindow.xaml.cpp", window,
		"connect_->OnAdvancedRowClick(s, e);", "connect_->OnAdvancedGetPro(s, e);")
	header := StripComments(ReadAppSource(t, "MainWindow.xaml.h"))
	ProvideRequire(t, "MainWindow::OpenProFeatureUpgrade", header,
		"OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, std::move(feature));",
		"bool isPro() const { return balance_.isPro; }")

	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	build := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::BuildAdvancedRow() {")
	// the handlers first, so a change between them and the reads is not missed
	quitRequireSequence(t, "ConnectPage::BuildAdvancedRow", build,
		regexp.QuoteMeta("Sdk().SetAdvancedSettingsHandler("),
		regexp.QuoteMeta("Sdk().SetExitFilterStatusHandler("),
		regexp.QuoteMeta("advanced_ = Sdk().AdvancedSnapshot();"),
		regexp.QuoteMeta("exitFilterStatus_ = Sdk().ExitFilterStatus();"))
	// each snapshot draws the row and, while it shows, the editor
	handler := handlerSource(t, "ConnectPage.cpp", build, "Sdk().SetAdvancedSettingsHandler(")
	quitRequireSequence(t, "the Advanced settings handler", handler,
		regexp.QuoteMeta("page.advanced_ = std::move(snapshot);"),
		regexp.QuoteMeta("page.ApplyAdvancedRow();"),
		regexp.QuoteMeta("if (page.advancedSheet_) page.advancedSheet_->ApplySnapshot(page.advanced_);"))
	apply := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyAdvancedRow() {")
	ProvideRequire(t, "ConnectPage::ApplyAdvancedRow", apply,
		"for (urnet::AdvancedSummaryItem const& item : advanced_.Chips ? *advanced_.Chips : kNoChips) {",
		"advanced::ChipFor(summary);",
		"advanced::StatusLineFor(exitFilterStatus_);")
	show := DefinitionBody(t, "ConnectPage.cpp", page, "winrt::fire_and_forget ConnectPage::ShowAdvancedSheet() {")
	quitRequireSequence(t, "ConnectPage::ShowAdvancedSheet", show,
		regexp.QuoteMeta("if (w_.sheetOpen()) co_return;"),
		regexp.QuoteMeta("urnw::AdvancedSheet::Create("),
		regexp.QuoteMeta("advancedSheet_->ApplySnapshot(advanced_);"),
		regexp.QuoteMeta("co_await advancedSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("w_.SetSheetOpen(false);"),
		regexp.QuoteMeta("ShowExcludedFromAdvanced();"),
		regexp.QuoteMeta("w_.OpenProFeatureUpgrade(std::move(feature));"))
	excluded := DefinitionBody(t, "ConnectPage.cpp", page, "winrt::fire_and_forget ConnectPage::ShowExcludedFromAdvanced() {")
	quitRequireSequence(t, "ConnectPage::ShowExcludedFromAdvanced", excluded,
		regexp.QuoteMeta("urnw::ExcludedExitLocationsSheet::Create("),
		regexp.QuoteMeta("w_.SetSheetOpen(false);"),
		regexp.QuoteMeta("ShowAdvancedSheet();"))

	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	ProvideRequire(t, "AdvancedSheet.cpp", sheet,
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
		// each row picks as the sdk says, its note by the sdk's reason
		"carrierRow_.IsEnabled(read && snapshot.CarrierEnabled);",
		"const auto carrierReason = advanced::RowReasonKey(snapshot.CarrierReason);",
		"carrierReason_.Visibility(carrierReason ? Visibility::Visible : Visibility::Collapsed);")
	pro := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::OnProSetting(bool on, bool residential) {")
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

// Nearby locations is the editor's switch in every mode, before post-quantum
// encryption, with its note: the snapshot's value, on by default in the sdk, and
// the controller's action. Off, the line under it says when the chosen place has
// no provider, and the exit type's line leaves that status out. The host keeps
// no value of its own.
func TestAdvancedNearbyLocationsIsTheEditorsSwitch(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	quitRequireSequence(t, "AdvancedSheet::BuildEditor",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildEditor() {"),
		regexp.QuoteMeta("content.Children().Append(BuildBackup());"),
		regexp.QuoteMeta("content.Children().Append(BuildNearbyLocations());"),
		regexp.QuoteMeta("content.Children().Append(BuildPostQuantum());"))
	quitRequireSequence(t, "AdvancedSheet::BuildNearbyLocations",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildNearbyLocations() {"),
		regexp.QuoteMeta(`Loc("use_nearby_locations"), Loc("use_nearby_locations_note")`),
		regexp.QuoteMeta("if (!self || self->applying_) return;"),
		regexp.QuoteMeta("vc.setUseNearbyLocations(on);"),
		regexp.QuoteMeta("section.Children().Append(nearbyStatus_);"))
	quitRequireSequence(t, "AdvancedSheet::Render",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {"),
		regexp.QuoteMeta("applying_ = true;"),
		regexp.QuoteMeta("nearbyLocations_.IsEnabled(read);"),
		regexp.QuoteMeta("nearbyLocations_.IsOn(snapshot.UseNearbyLocations);"),
		regexp.QuoteMeta("applying_ = false;"),
		regexp.QuoteMeta("const bool placeStatus = snapshot.ExitFilterStatus == advanced::kStatusNoLocationSupply;"),
		regexp.QuoteMeta("carrierStatus || placeStatus ? std::nullopt : advanced::StatusLineFor(snapshot.ExitFilterStatus);"),
		regexp.QuoteMeta("nearbyStatus_.Text(placeLine ? Loc(placeLine->key) : hstring{});"))
	for _, name := range []string{"SdkHost.cpp", "SdkHost.h", "ConnectPage.cpp"} {
		quitForbid(t, name, StripComments(ReadAppSource(t, name)), "the switch is the controller's",
			"UseNearbyLocations", "strict_location")
	}
}

// Post-quantum encryption is the editor's last row, a switch of the sdk's
// controller wherever its snapshot has the row, and no longer one of the
// drawer's: the profile the page writes leaves it to the sdk's build. The
// notice's "Turn off post-quantum" writes the same setting, and the pill's
// readout follows each snapshot.
func TestAdvancedPostQuantumIsTheEditorsSwitch(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	quitRequireSequence(t, "AdvancedSheet::BuildEditor",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildEditor() {"),
		regexp.QuoteMeta("content.Children().Append(BuildBackup());"),
		regexp.QuoteMeta("content.Children().Append(BuildPostQuantum());"))
	quitRequireSequence(t, "AdvancedSheet::BuildPostQuantum",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildPostQuantum() {"),
		regexp.QuoteMeta(`Loc("post_quantum_encryption")`),
		regexp.QuoteMeta("if (!self || self->applying_) return;"),
		regexp.QuoteMeta("vc.setPostQuantumEncryption(on);"))
	quitRequireSequence(t, "AdvancedSheet::Render",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {"),
		regexp.QuoteMeta("applying_ = true;"),
		regexp.QuoteMeta("postQuantumSection_.Visibility(snapshot.PostQuantumEncryptionAvailable ? Visibility::Visible"),
		regexp.QuoteMeta("postQuantum_.IsOn(snapshot.PostQuantumEncryption);"),
		regexp.QuoteMeta("applying_ = false;"))

	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	quitForbid(t, "ConnectPage.cpp", page, "the switch is the Advanced editor's",
		"PostQuantumToggle", `Loc("post_quantum_encryption")`, "settings.postQuantum =")
	quitForbid(t, "MainWindow.xaml", ReadAppSource(t, "MainWindow.xaml"), "the switch is the Advanced editor's",
		"PostQuantumToggle", "PostQuantumLabel")
	ProvideRequire(t, "ConnectPage::OnPostQuantumNoticeTurnOff",
		DefinitionBody(t, "ConnectPage.cpp", page,
			"void ConnectPage::OnPostQuantumNoticeTurnOff(IInspectable const&, RoutedEventArgs const&) {"),
		"Sdk().TurnOffPostQuantum();")
	handler := handlerSource(t, "ConnectPage.cpp",
		DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::BuildAdvancedRow() {"),
		"Sdk().SetAdvancedSettingsHandler(")
	quitRequireSequence(t, "the Advanced settings handler", handler,
		regexp.QuoteMeta("if (page.advanced_.Loaded) {"),
		regexp.QuoteMeta("page.postQuantumEncryption_ = page.advanced_.PostQuantumEncryption;"),
		regexp.QuoteMeta("page.ApplyPillStack();"))

	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::TurnOffPostQuantum",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::TurnOffPostQuantum() {"),
		regexp.QuoteMeta("PostWrite("),
		regexp.QuoteMeta("localState_->setPostQuantumEncryption(false);"))
	quitForbid(t, "SdkHost.cpp", host, "the sdk's build reads the switch as stored",
		"localState_->buildPerformanceProfile(", "localState_->setPerformanceProfile(", "settings.postQuantum")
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
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	build := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildSpeedCheck() {")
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
	render := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderSpeedCheck() {")
	quitRequireSequence(t, "AdvancedSheet::RenderSpeedCheck", render,
		regexp.QuoteMeta("const advanced::SpeedTestButton button = advanced::SpeedTestButtonFor(snapshot_.SpeedButton);"),
		regexp.QuoteMeta("testLabel_.Opacity(button.stops ? 0 : 1);"),
		regexp.QuoteMeta("stopLabel_.Opacity(button.stops ? 1 : 0);"),
		regexp.QuoteMeta("AutomationProperties::SetName(testButton_, Loc(button.key));"),
		regexp.QuoteMeta("ApplySpeedTestStyle(testButton_, button.stops);"),
		regexp.QuoteMeta("testButton_.IsEnabled(button.enabled);"))
	style := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void ApplySpeedTestStyle(Button const& button, bool secondary) {")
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
// not only when Fixed IP is on). Its row picks as the sdk says
// (FixedIpBackupEnabled), greyed while Fixed IP is off or Unique IP on, and
// still shows the backup or None; the one note under it is the one the sdk's
// reason names (advanced::BackupNoteKey, run by TestAdvancedWords): "Works
// with Fixed IP on." or Unique IP's, and while it picks the section's note.
// The app keeps no Fixed IP or Unique IP rule of its own.
func TestFixedIpBackupShowsInEveryMode(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	editor := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildEditor() {")
	ProvideRequire(t, "AdvancedSheet::BuildEditor", editor, "content.Children().Append(BuildBackup());")
	backup := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "FrameworkElement AdvancedSheet::BuildBackup() {")
	ProvideRequire(t, "AdvancedSheet::BuildBackup", backup,
		"section.Children().Append(backupRow_);",
		"backupNote_ = Note(Loc(advanced::BackupNoteKey(advanced::kReasonNone)));",
		"section.Children().Append(backupNote_);")
	// nothing hides the section or its note
	quitForbid(t, "AdvancedSheet::BuildBackup", backup, "the section shows in every mode", "Visibility(")
	render := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {")
	quitRequireSequence(t, "AdvancedSheet::Render", render,
		regexp.QuoteMeta("backupRow_.IsEnabled(read && snapshot.FixedIpBackupEnabled);"),
		regexp.QuoteMeta("backupNote_.Text(Loc(advanced::BackupNoteKey(snapshot.FixedIpBackupReason)));"),
		regexp.QuoteMeta(`backupValue_.Text(snapshot.FixedIpBackup ? PlaceName(*snapshot.FixedIpBackup) : Loc("none"));`))
	header := StripComments(ReadAppSource(t, "AdvancedSheet.h"))
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "AdvancedSheet.h": header,
		"ConnectPage.cpp": page} {
		quitForbid(t, name, source, "whether the backup row picks is the controller's (FixedIpBackupEnabled)",
			"isFixedIp", "BackupRowEnabled", "FixedIpBackupAvailable")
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
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	render := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderSpeedCheck() {")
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
	update := DefinitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result) {")
	ProvideRequire(t, "AdvancedSheet::UpdateSpeedRow", update,
		`const hstring place = result.Place.empty() ? Loc("provider_location_unknown") : H(result.Place);`,
		`urnw::Format("dns_lookup_latency", result.LatencyMillis)`,
		`urnw::Format("provide_share_speed_mbps", result.SpeedMbps)`,
		// a test that could measure no more: the provider may be faster
		`result.SpeedAtLeast ? urnw::Format("advanced_speed_at_least", result.SpeedMbps)`,
		"row.remove.IsEnabled(result.Removable && !row.clientId.empty());")
	row := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
	ProvideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		`AutomationProperties::SetName(row.remove, Loc("advanced_remove_provider"));`,
		`ToolTipService::SetToolTip(row.remove, box_value(Loc("advanced_remove_provider")));`,
		"vc.removeProvider(clientId);")
	quitForbid(t, "AdvancedSheet::MakeSpeedRow", row, "the remove button is a tab stop", "IsTabStop(false)")
	// Remove slow providers stays
	ProvideRequire(t, "AdvancedSheet.cpp", sheet, "vc.removeSlowProviders();")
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
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	ProvideRequire(t, "AdvancedSheet.cpp", sheet, "constexpr double kSpeedRingBox = 20;")

	row := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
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
	ProvideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		"winrt::Microsoft::UI::Xaml::Documents::Typography::SetNumeralAlignment(")
	// one line each, trimmed with an ellipsis (the sheet's Text without wrap)
	text := DefinitionBody(t, "AdvancedSheet.cpp", sheet,
		"TextBlock Text(hstring const& text, double size, Media::Brush const& brush, bool wrap = false) {")
	ProvideRequire(t, "Text", text, "block.TextWrapping(wrap ? TextWrapping::Wrap : TextWrapping::NoWrap);",
		"if (!wrap) block.TextTrimming(TextTrimming::CharacterEllipsis);")

	ring := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "ProgressRing MakeSpeedRing() {")
	ProvideRequire(t, "MakeSpeedRing", ring,
		"ring.Width(kSpeedRingBox);", "ring.Height(kSpeedRingBox);",
		"ring.VerticalAlignment(VerticalAlignment::Center);",
		"ring.Foreground(colors::MakeBrush(colors::kToggleAccent));",
		"ring.Background(colors::MakeBrush(colors::kBorder));",
		"ring.Maximum(100);",
		"ring.Visibility(Visibility::Collapsed);")
	apply := DefinitionBody(t, "AdvancedSheet.cpp", sheet,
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
	tone := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "Media::Brush SpeedToneBrush(advanced::SpeedTone tone) {")
	inOrder("SpeedToneBrush", tone,
		"case advanced::SpeedTone::Faint:", "return colors::FaintBrush();",
		"case advanced::SpeedTone::Warning:", "return colors::MakeBrush(colors::kUrAmber);",
		"return colors::MutedBrush();")

	update := DefinitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result) {")
	inOrder("AdvancedSheet::UpdateSpeedRow", update,
		"row.place.Text(place);",
		"advanced::SpeedRowLineFor(result.State, result.HasLatency, result.HasSpeed,",
		"result.Slow, result.Legacy, result.Tone);",
		"const std::wstring dash{advanced::kNotMeasured};",
		`line.latencyPending ? urnw::Format("dns_lookup_latency", dash)`,
		`urnw::Format("dns_lookup_latency", result.LatencyMillis);`,
		"line.speedKey ? std::wstring{Loc(*line.speedKey)}",
		`line.speedPending ? urnw::Format("provide_share_speed_mbps", dash)`,
		`result.SpeedAtLeast ? urnw::Format("advanced_speed_at_least", result.SpeedMbps)`,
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
	header := StripComments(ReadAppSource(t, "AdvancedSheet.h"))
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
	presentation := StripComments(ReadAppSource(t, "AdvancedPresentation.h"))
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
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	sheetHeader := StripComments(ReadAppSource(t, "AdvancedSheet.h"))
	// the host calls the sheet makes
	allowed := map[string]bool{"PostAdvancedAction": true, "SetAdvancedCarriersWanted": true,
		"ExcludedExitLocations": true, "api": true}
	calls := map[string]int{}
	for _, match := range regexp.MustCompile(`\bsdk_\.(\w+)\(`).FindAllStringSubmatch(sheet, -1) {
		calls[match[1]]++
		if !allowed[match[1]] {
			t.Errorf("AdvancedSheet.cpp asks the host's %s: the editor reads the Advanced settings view controller", match[1])
		}
	}
	if calls["PostAdvancedAction"] < 13 {
		t.Errorf("AdvancedSheet.cpp calls %d of the controller's actions, want its 13", calls["PostAdvancedAction"])
	}
	for _, action := range []string{"vc.stepMinProviders(by);", "vc.stepMaxProviders(by);", "vc.setResidentialOnly(on);",
		"vc.setUniqueIp(on);", "vc.requestNewAddress();", "vc.setCarrier(id, name);", "vc.setFixedIpBackup(place);", "vc.resetToDefaults();",
		"vc.testConnectedProviders();", "vc.stopTest();", "vc.removeProvider(clientId);", "vc.removeSlowProviders();",
		"vc.reloadCarriers();"} {
		if !strings.Contains(sheet, action) {
			t.Errorf("AdvancedSheet.cpp does not call the controller's %s", action)
		}
	}
	// its one source: the snapshot, applied whole
	ProvideRequire(t, "AdvancedSheet.h", sheetHeader, "urnet::AdvancedSettingsSnapshot snapshot_;",
		"void ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot);")
	apply := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot) {")
	quitRequireSequence(t, "AdvancedSheet::ApplySnapshot", apply,
		regexp.QuoteMeta("snapshot_ = std::move(snapshot);"),
		regexp.QuoteMeta("Render();"),
		regexp.QuoteMeta("if (carrierRows_) RenderCarriers();"),
		regexp.QuoteMeta("if (backupRows_) RenderBackups();"))
	// the carriers as the controller asked for them: its list, loading, or
	// failed with Try again, which asks again
	carriers := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderCarriers() {")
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
	presentation := StripComments(ReadAppSource(t, "AdvancedPresentation.h"))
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
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	hostHeader := StripComments(ReadAppSource(t, "SdkHost.h"))
	for name, source := range map[string]string{"SdkHost.cpp": host, "SdkHost.h": hostHeader} {
		quitForbid(t, name, source, "the editor's settings, carriers and speed check are the controller's",
			"FindProviderCarriers", "SetMinProviders", "SetMaxProviders", "SetResidentialOnly", "SetUniqueIp",
			"SetCarrier(", "SetFixedIpBackup", "ResetAdvancedToDefaults", "OpenSpeedCheck", "CloseSpeedCheck",
			"ProviderSpeedCheckViewController", "speedCheck", "SpeedCheck", "getMinProviders", "getMaxProviders",
			"TestConnectedProviders", "RemoveSlowProviders", "void StopTest", "void RemoveProvider")
	}
	ProvideRequire(t, "SdkHost.h", hostHeader,
		"void SetAdvancedSettingsHandler(std::function<void(urnet::AdvancedSettingsSnapshot)> handler);",
		"urnet::AdvancedSettingsSnapshot AdvancedSnapshot();",
		"std::shared_ptr<urnet::AdvancedSettingsViewController> advancedVc_;")
}

// The rows and the chips follow the controller (sdk 654649d9): the carrier and
// the Fixed IP backup rows pick as the sdk says (CarrierEnabled,
// FixedIpBackupEnabled), the note under each by the sdk's reason, and the app
// keeps no Unique IP rule of its own (the snapshot's UniqueIp is the switch's
// state, nothing else); "fixed_ip_off" reads "Works with Fixed IP on." The
// controller asks for carriers only while the picker shows (SetCarriersWanted:
// true as it opens, false as it goes back or the editor closes, kept by the
// host for a controller opened again under the picker). The connect pane's
// Advanced row draws the controller's chips:
// the controller stays open with the connect screen, asking the api nothing,
// and its first snapshot is loaded.
func TestAdvancedRowsAndChipsFollowTheController(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "AdvancedSheet.cpp"))
	if n := strings.Count(sheet, "snapshot.UniqueIp") + strings.Count(sheet, "snapshot_.UniqueIp"); n != 1 {
		t.Errorf("AdvancedSheet.cpp reads the snapshot's UniqueIp %d times; only the switch shows it, the rows' state is the sdk's", n)
	}
	render := DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::Render() {")
	quitRequireSequence(t, "AdvancedSheet::Render", render,
		regexp.QuoteMeta("carrierRow_.IsEnabled(read && snapshot.CarrierEnabled);"),
		regexp.QuoteMeta("backupRow_.IsEnabled(read && snapshot.FixedIpBackupEnabled);"),
		regexp.QuoteMeta("const auto carrierReason = advanced::RowReasonKey(snapshot.CarrierReason);"),
		regexp.QuoteMeta("carrierReason_.Text(carrierReason ? Loc(*carrierReason) : hstring{});"),
		regexp.QuoteMeta("backupNote_.Text(Loc(advanced::BackupNoteKey(snapshot.FixedIpBackupReason)));"))
	// the picker wants carriers while it shows: the host keeps it, posts each
	// change, and tells a controller opened under the picker
	signOutRequireInOrder(t, "AdvancedSheet::ShowCarriers",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::ShowCarriers() {"),
		regexp.QuoteMeta("sdk_.SetAdvancedCarriersWanted(true);"), regexp.QuoteMeta("RenderCarriers();"))
	signOutRequireInOrder(t, "AdvancedSheet::ShowEditor",
		DefinitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::ShowEditor() {"),
		regexp.QuoteMeta("sdk_.SetAdvancedCarriersWanted(false);"), regexp.QuoteMeta("host_.Children().Clear();"))
	ProvideRequire(t, "AdvancedSheet::Build", DefinitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::Build(XamlRoot const& root) {"),
		"dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {",
		"self->sdk_.SetAdvancedCarriersWanted(false);")
	ProvideRequire(t, "AdvancedSheet.cpp", sheet,
		"AdvancedSheet::~AdvancedSheet() { sdk_.SetAdvancedCarriersWanted(false); }")
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::SetAdvancedCarriersWanted",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetAdvancedCarriersWanted(bool wanted) {"),
		regexp.QuoteMeta("if (advancedCarriersWanted_.exchange(wanted) == wanted) return;"),
		regexp.QuoteMeta("PostAdvancedAction("),
		regexp.QuoteMeta("vc.setCarriersWanted(wanted);"))
	// the row's chips: the controller's snapshot, kept with the page
	pageHeader := StripComments(ReadAppSource(t, "ConnectPage.h"))
	ProvideRequire(t, "ConnectPage.h", pageHeader, "urnet::AdvancedSettingsSnapshot advanced_;")
	quitForbid(t, "ConnectPage.h", pageHeader, "the row's chips are the controller's", "SdkHost::AdvancedSettings")
	// the controller stays open with the connect screen, whatever shows; an
	// open under the picker wants carriers before its first snapshot is read
	open := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenAdvancedSettingsLocked() {")
	quitRequireSequence(t, "SdkHost::OpenAdvancedSettingsLocked", open,
		regexp.QuoteMeta("advancedVc_ = vc;"),
		regexp.QuoteMeta("vc->start();"),
		regexp.QuoteMeta("if (advancedCarriersWanted_.load()) vc->setCarriersWanted(true);"),
		regexp.QuoteMeta("vc->getSnapshot()"))
	quitForbid(t, "SdkHost::OpenAdvancedSettingsLocked", open, "the controller is open with the connect screen, not with the editor",
		"advancedVcHandler_")
	quitForbid(t, "SdkHost.cpp", host, "the controller is open with the connect screen, not with the editor",
		"advancedShown", "void SdkHost::OpenAdvancedSettings(", "void SdkHost::CloseAdvancedSettings(")
}
