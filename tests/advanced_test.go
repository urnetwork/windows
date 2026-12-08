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
		"ProviderSpeedStateDone", "ProviderSpeedStateNoAnswer"} {
		if !regexp.MustCompile(`static_assert\(std::string_view\(urnet::` + name + `\) == advanced::k\w+\);`).MatchString(page) {
			t.Errorf("ConnectPage.cpp does not hold advanced:: to urnet::%s", name)
		}
	}
}

// The settings live in the sdk's local state. Its getters and setters take
// its auth state lock, which a sign-in's write holds through its sync to disk:
// the reads run on a reader and publish, the writes run on the file worker,
// and neither waits on mutex_, which a pass holds through a whole bring-up.
// The sdk's listener reads them again and builds the performance profile,
// which carries them, again; the page hears each read with what it read, so
// it never asks a read from inside the handler.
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
		regexp.QuoteMeta("localState->getMinProviders();"),
		regexp.QuoteMeta("localState->getMinProvidersLowerBound();"),
		regexp.QuoteMeta("localState->getMaxProvidersUpperBound();"),
		regexp.QuoteMeta("localState->getResidentialOnly();"),
		regexp.QuoteMeta("localState->getUniqueIp();"),
		regexp.QuoteMeta("localState->getCarrierId();"),
		regexp.QuoteMeta("localState->getFixedIpBackup();"),
		regexp.QuoteMeta("localState->getAdvancedSummary()"),
		regexp.QuoteMeta("handler = advancedHandler_;"),
		regexp.QuoteMeta("handler(std::move(read));"))
	quitForbid(t, "SdkHost::ReadAdvancedSettings", read, pass, "lock(mutex_)")

	for signature, call := range map[string]string{
		"void SdkHost::SetMinProviders(int64_t minProviders) {":                            "localState->setMinProviders(minProviders);",
		"void SdkHost::SetMaxProviders(int64_t maxProviders) {":                            "localState->setMaxProviders(maxProviders);",
		"void SdkHost::SetResidentialOnly(bool on) {":                                      "localState->setResidentialOnly(on);",
		"void SdkHost::SetUniqueIp(bool on) {":                                             "localState->setUniqueIp(on);",
		"void SdkHost::SetCarrier(std::string carrierId, std::string carrierName) {":       "localState->setCarrier(",
		"void SdkHost::SetFixedIpBackup(std::optional<urnet::ConnectLocation> location) {": "localState->setFixedIpBackup(",
		"void SdkHost::ResetAdvancedToDefaults() {":                                        "localState->resetAdvancedToDefaults();",
	} {
		write := definitionBody(t, "SdkHost.cpp", host, signature)
		quitRequireSequence(t, signature, write,
			regexp.QuoteMeta("PostFileWork("),
			regexp.QuoteMeta("LocalStateForRead();"),
			regexp.QuoteMeta(call))
		quitForbid(t, signature, write, pass, "lock(mutex_)")
	}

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
// session that ended, and "" with none. The speed check is open on the
// session's device while the editor is, and closes with the session.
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
		regexp.QuoteMeta("EndExitFilterStatus();"),
		regexp.QuoteMeta("CloseSpeedCheckLocked();"))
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

	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenSpeedCheckLocked() {")
	quitRequireSequence(t, "SdkHost::OpenSpeedCheckLocked", open,
		regexp.QuoteMeta("CloseSpeedCheckLocked();"),
		regexp.QuoteMeta("device_->openProviderSpeedCheckViewController()"),
		regexp.QuoteMeta("vc->addListener([this] { speedCheckReader_.Request(); });"),
		regexp.QuoteMeta("speedCheckReader_.Request();"))
	closeLocked := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::CloseSpeedCheckLocked() {")
	quitRequireSequence(t, "SdkHost::CloseSpeedCheckLocked", closeLocked,
		regexp.QuoteMeta("vc.swap(speedCheckVc_);"),
		regexp.QuoteMeta("vc->close();"))
	snapshot := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadSpeedCheck() {")
	provideRequire(t, "SdkHost::ReadSpeedCheck", snapshot,
		"check.running = vc->getRunning();", "check.tested = vc->getTested();",
		"check.hasSlowProviders = vc->getHasSlowProviders();", "vc->getResults()", "handler(std::move(check));")
	for signature, call := range map[string]string{
		"void SdkHost::OpenSpeedCheck(std::function<void(SpeedCheck)> changed) {":        "OpenSpeedCheckLocked();",
		"void SdkHost::CloseSpeedCheck() {":                                              "CloseSpeedCheckLocked();",
		"void SdkHost::TestConnectedProviders() {":                                       "vc->testConnectedProviders();",
		"void SdkHost::RemoveSlowProviders(std::function<void(int64_t removed)> done) {": "vc->removeSlowProviders();",
	} {
		body := definitionBody(t, "SdkHost.cpp", host, signature)
		quitRequireSequence(t, signature, body, regexp.QuoteMeta("PostWrite("), regexp.QuoteMeta(call))
	}
	// the readers stop with the host and at quit, their listeners first
	for _, reader := range []string{"advancedReader_.Stop();", "exitFilterReader_.Stop();", "speedCheckReader_.Stop();"} {
		if got := strings.Count(host, reader); got != 2 {
			t.Errorf("SdkHost.cpp has %s %d times, want 2 (the destructor and the quit)", reader, got)
		}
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
		regexp.QuoteMeta("Sdk().OpenSpeedCheck("),
		regexp.QuoteMeta("co_await advancedSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("Sdk().CloseSpeedCheck();"),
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
		"self->sdk_.SetMinProviders(",
		"self->sdk_.SetMaxProviders(",
		"sdk_.SetResidentialOnly(on);",
		"sdk_.SetUniqueIp(on);",
		"sdk_.SetCarrier(",
		"sdk_.SetFixedIpBackup(",
		"self->sdk_.ResetAdvancedToDefaults();",
		"self->sdk_.TestConnectedProviders();",
		"self->sdk_.RemoveSlowProviders(",
		"sdk_.FindProviderCarriers(sdk_.SelectedLocation(),",
		"urnet::canBeFixedIpBackup(place)",
		"CloseFor(Next::ExcludedLocations);",
		// the sdk sets the carrier and the backup aside while Unique IP is on
		"carrierRow_.IsEnabled(read && !settings_.uniqueIp);",
		"backupRow_.IsEnabled(read && !settings_.uniqueIp);",
		"carrierUnused_ = Note(Loc(\"advanced_unused_with_unique_ip\"));",
		"backupUnused_ = Note(Loc(\"advanced_unused_with_unique_ip\"));",
		"carrierUnused_.Visibility(unused);",
		"backupUnused_.Visibility(unused);")
	pro := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::OnProSetting(bool on, bool residential) {")
	quitRequireSequence(t, "AdvancedSheet::OnProSetting", pro,
		regexp.QuoteMeta("if (on && !pro) {"),
		regexp.QuoteMeta("CloseFor(Next::GetPro, residential ? std::string() : std::string(URNET_PAYWALL_FEATURE_UNIQUE_EXIT));"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("sdk_.SetResidentialOnly(on);"))
	// the editor is a sheet: rows::MakeSheet gives it the theme
	// (theme_test.go TestEveryContentDialogTakesTheTheme)
	// nothing here keeps or decides a setting: no local state, no profile
	for name, source := range map[string]string{"AdvancedSheet.cpp": sheet, "ConnectPage.cpp Advanced": build + apply + show} {
		quitForbid(t, name, source, "the settings and the profile are the sdk's, through SdkHost",
			"LocalState", "localState", "PerformanceProfile")
	}
}

// The speed check's list is live (owner, 2026-12-07: "we need to see a list of
// all the providers, and status updates in real time as the checks are
// running. there should be a remove icon next to each result to remove that
// provider"): a row for every connected provider from the sdk's results the
// moment the editor opens, each kept by its provider so it updates in place
// and never moves, its state's words while its test runs
// (advanced::SpeedStatusFor, run by TestAdvancedWords), its figures as they
// are measured, named as the provider list names a provider, and a remove
// button, a tab stop with its accessible name, that drops the provider by its
// ClientId through the sdk. Not connected, the list's place says to connect
// (advanced_speed_connect_first); connected with no providers yet, that they
// are being found (conn_finding_providers); Test is off in both.
func TestSpeedCheckListIsLive(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	remove := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::RemoveProvider(std::string clientId) {")
	quitRequireSequence(t, "SdkHost::RemoveProvider", remove,
		regexp.QuoteMeta("PostWrite("),
		regexp.QuoteMeta("vc = speedCheckVc_;"),
		regexp.QuoteMeta("vc->removeProvider(clientId);"),
		regexp.QuoteMeta("speedCheckReader_.Request();"))

	provideRequire(t, "SdkHost::ReadSpeedCheck", definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadSpeedCheck() {"),
		"check.connected = vc->getConnected();")

	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	render := definitionBody(t, "AdvancedSheet.cpp", sheet, "void AdvancedSheet::RenderSpeedCheck() {")
	quitRequireSequence(t, "AdvancedSheet::RenderSpeedCheck", render,
		regexp.QuoteMeta("const bool connected = speedCheck_.open && speedCheck_.connected;"),
		regexp.QuoteMeta("const bool listed = connected && !speedCheck_.results.empty();"),
		regexp.QuoteMeta("testButton_.IsEnabled(listed && !speedCheck_.running);"),
		regexp.QuoteMeta(`speedEmpty_.Text(Loc(connected ? "conn_finding_providers" : "advanced_speed_connect_first"));`),
		regexp.QuoteMeta("for (urnet::ProviderSpeedResult const& result : speedCheck_.results) {"),
		regexp.QuoteMeta("row.clientId == clientId;"),
		regexp.QuoteMeta("SpeedRow row = kept != speedRowList_.end() ? *kept : MakeSpeedRow(clientId);"),
		regexp.QuoteMeta("UpdateSpeedRow(row, result, speedCheck_.running);"),
		regexp.QuoteMeta("if (!sameRows) {"),
		regexp.QuoteMeta("speedRowList_ = std::move(rows);"))
	// rows are rebuilt only when the set of rows changes, never on a read
	if strings.Index(render, "speedRows_.Children().Clear();") < strings.Index(render, "if (!sameRows) {") {
		t.Error("AdvancedSheet::RenderSpeedCheck clears the rows on every read: a row updates in place")
	}
	update := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::ProviderSpeedResult const& result, bool running) {")
	provideRequire(t, "AdvancedSheet::UpdateSpeedRow", update,
		"ResultPlace(result);",
		"advanced::SpeedLineFor(result.State, result.Slow);",
		"result.HasLatency",
		"advanced::LatencyMillis(result.LatencyMillis)",
		"result.HasSpeed",
		"advanced::SpeedMbps(result.SpeedBytesPerSecond)")
	place := definitionBody(t, "AdvancedSheet.cpp", sheet, "hstring ResultPlace(urnet::ProviderSpeedResult const& result) {")
	provideRequire(t, "ResultPlace", place, "PlaceLabel(row);", `Loc("provider_location_unknown")`)
	row := definitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
	provideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		`AutomationProperties::SetName(row.remove, Loc("advanced_remove_provider"));`,
		`ToolTipService::SetToolTip(row.remove, box_value(Loc("advanced_remove_provider")));`,
		"self->sdk_.RemoveProvider(clientId);")
	quitForbid(t, "AdvancedSheet::MakeSpeedRow", row, "the remove button is a tab stop", "IsTabStop(false)")
	// Remove slow providers stays
	provideRequire(t, "AdvancedSheet.cpp", sheet, "self->sdk_.RemoveSlowProviders(nullptr);")
}

// The speed check rows' slots are an app store's download indicators (owner,
// 2026-12-07: "a progress spinner next to latency and speed to show progress
// of the test ... the same idea as app download indicators in the app
// stores"): each of latency and speed shows an indeterminate ring while the
// running test has not reached it, a ring filling with the sdk's progress
// while it is measured, its figure once measured, and a dash when it never was
// and no test runs (advanced::MetricSlot, run by TestAdvancedWords). The ring
// is about the text's height, the action blue on a secondary track; it reads
// the waiting or the testing words, its value the percentage.
func TestSpeedCheckSlotsShowTheirProgress(t *testing.T) {
	sheet := stripComments(readAppSource(t, "AdvancedSheet.cpp"))
	update := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::ProviderSpeedResult const& result, bool running) {")
	provideRequire(t, "AdvancedSheet::UpdateSpeedRow", update,
		"advanced::LatencySlotFor(result.State, result.HasLatency, running)",
		"advanced::LatencyProgressOf(result)",
		"advanced::SpeedSlotFor(result.State, result.HasSpeed, running)",
		"advanced::SpeedProgressOf(result)",
		"ApplySlot(row.latency, row.latencyRing,",
		"ApplySlot(row.speed, row.speedRing,")
	ring := definitionBody(t, "AdvancedSheet.cpp", sheet, "ProgressRing MakeSlotRing() {")
	provideRequire(t, "MakeSlotRing", ring,
		"ring.Width(14);", "ring.Height(14);",
		"ring.Foreground(colors::MakeBrush(colors::kToggleAccent));",
		"ring.Background(colors::MakeBrush(colors::kBorderStrong));",
		"ring.Maximum(100);")
	apply := definitionBody(t, "AdvancedSheet.cpp", sheet,
		"void ApplySlot(TextBlock const& text, ProgressRing const& ring, bool latency, advanced::MetricSlot slot,")
	provideRequire(t, "ApplySlot", apply,
		"text.Text(H(std::string(advanced::kNotMeasured)));",
		"ring.IsIndeterminate(slot == advanced::MetricSlot::Queued);",
		"ring.Value(advanced::ProgressPercent(progress));",
		"advanced::SlotNameKey(slot, latency)",
		"AutomationProperties::SetName(ring, Loc(*name));")
	row := definitionBody(t, "AdvancedSheet.cpp", sheet, "AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {")
	provideRequire(t, "AdvancedSheet::MakeSpeedRow", row,
		"slot(row.latency, row.latencyRing, 1);", "slot(row.speed, row.speedRing, 2);")
	// the waiting and testing words are the rings' names now, not a line
	presentation := stripComments(readAppSource(t, "AdvancedPresentation.h"))
	provideRequire(t, "AdvancedPresentation.h", presentation,
		"if constexpr (requires(Result const& r) { r.LatencyProgress; }) {",
		"if constexpr (requires(Result const& r) { r.SpeedProgress; }) {")
}
