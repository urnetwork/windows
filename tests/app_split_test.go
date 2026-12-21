// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Per-app split tunneling's availability (windows#28). The split-tunnel driver
// is not Microsoft-signed yet, so Windows refuses it: StartService fails with
// 577 and Code Integrity logs 3004. The service failed open, as a split tunnel
// must, but kept the answer to its log, and the App split rules sheet went on
// offering and drawing per-app rules that nothing applied. The pure parts run
// here against the production headers: the service's reading of a load and the
// status fields that carry it (app/tools/app-split-tests.cpp,
// app-split-protocol-tests.cpp), and the sheet's model
// (app-split-presentation-tests.cpp). The service, SdkHost and the sheet need
// Windows (and the app WinRT), so what they must keep doing is read off their
// sources, with comments stripped so prose cannot satisfy a contract.

// The service reports what each load said: the client answers a load with the
// state's mapping, the start's failure carries its step and Windows error, the
// controller keeps the answer of every load and of the image before any, and
// every status it composes or serves carries it.
func TestAppSplitServiceReportsTheLoad(t *testing.T) {
	client := StripComments(ReadServiceSource(t, "SplitTunnelClient.cpp"))
	start := DefinitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::LoadOutcome StartDriverService() {")
	ProvideRequire(t, "StartDriverService", start,
		"return {appsplit::LoadStep::Image, appsplit::kErrorFileNotFound};",
		"return {appsplit::LoadStep::CreateService, e};",
		"if (e != ERROR_SERVICE_ALREADY_RUNNING) outcome = {appsplit::LoadStep::StartService, e};")
	open := DefinitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::State SplitTunnelClient::Open() {")
	ProvideRequire(t, "SplitTunnelClient::Open", open,
		"if (IsAvailable()) return appsplit::StateAfterLoad({});",
		"appsplit::LoadOutcome outcome = StartDriverService();",
		"outcome = {appsplit::LoadStep::OpenDevice, ::GetLastError()};",
		"const appsplit::State state = appsplit::StateAfterLoad(outcome);")
	installed := DefinitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::State SplitTunnelClient::InstalledState() {")
	ProvideRequire(t, "SplitTunnelClient::InstalledState", installed,
		"return appsplit::StateBeforeLoad(DriverImageInstalled(DriverImagePath()));")

	controller := tunnelControllerSource(t)
	if count := strings.Count(controller, "splitTunnel_.Open()"); count != 1 {
		t.Errorf("TunnelController.cpp loads the driver %d times; want one load, whose answer is kept", count)
	}
	ProvideRequire(t, "TunnelController.cpp", controller, "appSplit_.store(splitTunnel_.Open());")
	constructor := DefinitionBody(t, "TunnelController.cpp", controller,
		"TunnelController::TunnelController()")
	ProvideRequire(t, "TunnelController::TunnelController", constructor,
		"const appsplit::State appSplit = SplitTunnelClient::InstalledState();",
		"appSplit_.store(appSplit);")
	compose := DefinitionBody(t, "TunnelController.cpp", controller,
		"proto::TunnelStatus TunnelController::ComposeStatusLocked() {")
	ProvideRequire(t, "TunnelController::ComposeStatusLocked", compose,
		"appsplit::ReportInto(s, appSplit_.load());")
	status := DefinitionBody(t, "TunnelController.cpp", controller,
		"proto::TunnelStatus TunnelController::Status() {")
	ProvideRequire(t, "TunnelController::Status", status, "appsplit::ReportInto(s, appSplit_.load());")
	header := StripComments(ReadServiceSource(t, "TunnelController.h"))
	ProvideRequire(t, "TunnelController.h", header, "std::atomic<appsplit::State> appSplit_{};")

	if !strings.Contains(readCommonSource(t, "Common.vcxproj"), `<ClInclude Include="AppSplit.h" />`) {
		t.Error("Common.vcxproj does not list AppSplit.h")
	}
}

// The app holds what the service reported and the sheet draws it: SdkHost
// adopts the state from a status the service sent (never from a failed call's
// default) and forgets it with the service; the Settings page follows each
// change on the UI thread; the sheet gates the summary, every row's combo and
// chip by the model, and writes no choice the model refuses.
func TestAppSplitTheSheetDrawsIt(t *testing.T) {
	host := SdkHostSource(t)
	adopt := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::AdoptServiceFacts(const proto::TunnelStatus& st) {")
	ProvideRequire(t, "SdkHost::AdoptServiceFacts", adopt,
		"if (0 < st.protocol_version) AdoptAppSplit(appsplit::FromStatus(st));")
	adoptSplit := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::AdoptAppSplit(const appsplit::State& split) {")
	ProvideRequire(t, "SdkHost::AdoptAppSplit", adoptSplit,
		"if (serviceAppSplit_.exchange(split) == split) return;",
		"tell = onAppSplit_;",
		"if (tell) tell();")
	dropped := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OnServiceDisconnected() {")
	ProvideRequire(t, "SdkHost::OnServiceDisconnected", dropped, "AdoptAppSplit({});")
	ProvideRequire(t, "SdkHost.h", StripComments(ReadAppSource(t, "SdkHost.h")),
		"appsplit::State CurrentAppSplit() const { return serviceAppSplit_.load(); }")

	// the sheet draws the sdk's reading (AppSplitViewController while a
	// session runs; SdkHost::CurrentAppSplitSheet), its notice the service's
	sheets := StripComments(ReadAppSource(t, "StatsSheets.cpp"))
	refresh := DefinitionBody(t, "StatsSheets.cpp", sheets, "void AppRulesSheet::RefreshRuleState() {")
	ProvideRequire(t, "AppRulesSheet::RefreshRuleState", refresh,
		"state_ = sdk_.CurrentAppSplitSheet();",
		"const appsplit::Notice notice = appsplit::NoticeFor(sdk_.CurrentAppSplit());",
		"statusText_.Text(Loc(notice.titleKey));",
		"unavailableNote_.Text(Loc(notice.noteKey));",
		"row.modeItems[i].IsEnabled(offered);",
		"rule->active ?")
	row := DefinitionBody(t, "StatsSheets.cpp", sheets, "Grid AppRulesSheet::BuildRow(const InstalledApp& app) {")
	ProvideRequireOrder(t, "AppRulesSheet::BuildRow", row,
		"if (!mode.empty() && !self->Offers(path, mode)) {", "self->sdk_.SetAppMode(path, mode);")
	// every rule the sheet writes goes through that check
	if count := strings.Count(sheets, "sdk_.SetAppMode("); count != 1 {
		t.Errorf("StatsSheets.cpp calls sdk_.SetAppMode( %d times; every rule write goes through BuildRow's check", count)
	}
	sheetState := DefinitionBody(t, "SdkHost.cpp", host, "AppSplitSheetState SdkHost::CurrentAppSplitSheet() {")
	ProvideRequire(t, "SdkHost::CurrentAppSplitSheet", sheetState, "const auto controller = AppSplitController();",
		"controller->getSnapshot()")
	ProvideRequire(t, "AppRulesSheet::ApplyAvailability", sheets,
		"void AppRulesSheet::ApplyAvailability() { RefreshRuleState(); }")

	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	ProvideRequire(t, "SettingsPage.cpp", settings, "Sdk().SetAppSplitHandler(",
		"if (auto self = weak.get()) self->settings().ApplyAppSplit();",
		"appSplitNote_ = Supporting(appSplitNoteHost_, hstring{});")
	apply := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyAppSplit() {")
	ProvideRequire(t, "SettingsPage::ApplyAppSplit", apply,
		"const urnw::appsplit::Notice notice = urnw::appsplit::NoticeFor(Sdk().CurrentAppSplit());",
		"if (notice.shown) appSplitNote_.Text(Loc(notice.titleKey));",
		"if (appRulesSheet_) appRulesSheet_->ApplyAvailability();")

	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="AppSplitPresentation.h" />`) {
		t.Error("App.vcxproj does not list AppSplitPresentation.h")
	}
}
