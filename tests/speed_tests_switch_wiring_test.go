// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The lag.dev speed tests switch (lag.dev/PLAN.md C4, decision 18): under the
// Connect page's Extender switch, whether the extender role serves lag.dev's
// measurement API, on by default. It is the Extender switch's twin: read beside
// the role's status, written through a session's device, and with no session
// through the service (set_measurements_enabled) when its get_provider_stats
// said it takes it. The pure parts run in extender-tests.cpp and
// provide-protocol-tests.cpp; these read the service and app sources, which
// need Windows and WinRT, with comments stripped so prose cannot satisfy a
// contract.

// The service answers the verb on the one control pipe, under the session lock
// in budget, writes where the Extender switch's rule says, and reports the
// setting beside the role, never without it.
func TestSpeedTestsSwitchServiceWiring(t *testing.T) {
	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	handle := DefinitionBody(t, "ControlServer.cpp", server, "nlohmann::json ControlServer::Handle(")
	branch := sourceBetween(t, "ControlServer::Handle", handle,
		"type == proto::msg::kSetMeasurementsEnabled", "} else if")
	ProvideRequireOrder(t, "the set_measurements_enabled branch", branch,
		"request.get<proto::SetMeasurementsEnabled>()",
		"reply.ok = tunnel_.SetMeasurementsEnabled(req.measurements_enabled, error);")
	ProvideRequire(t, "the set_measurements_enabled branch", branch, "reply.error = error;")

	source := tunnelControllerSource(t)
	write := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::SetMeasurementsEnabled(bool on, std::string& error)")
	// a wedged bring-up refuses it in budget rather than holding the pipe
	ProvideRequireOrder(t, "SetMeasurementsEnabled", write,
		"lock.try_lock_for(kStopLockBudget)", "provide::ExtenderSettingTargetFor(")
	ProvideRequire(t, "SetMeasurementsEnabled", write,
		"providerDevice_ != nullptr, device_ != nullptr, spaceManager_ && lastSpaceKey_)",
		"device_->setMeasurementsEnabled(on);",
		"spaceManager_->getNetworkSpace(lastSpaceKey_)",
		".getAsyncLocalState().getLocalState().setMeasurementsEnabled(on);")
	// the provider-only device's next answer carries the write
	ProvideRequireOrder(t, "SetMeasurementsEnabled", write,
		"providerDevice_->setMeasurementsEnabled(on);", "RefreshProviderMeasurementsLocked();")
	refused := sourceBetween(t, "SetMeasurementsEnabled", write,
		"case provide::ExtenderSettingTarget::None:", "")
	ProvideRequireOrder(t, "the refused target", refused, "error = ", "return false;")
	// it writes its own setting and nothing else
	requireNone(t, "SetMeasurementsEnabled", write, "setProvideExtender(")

	refresh := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::RefreshProviderMeasurementsLocked()")
	// the device is read before the statistics lock, never under it
	ProvideRequireOrder(t, "RefreshProviderMeasurementsLocked", refresh,
		"providerDevice_->getMeasurementsEnabled()", "std::scoped_lock lock(providerStatsMutex_);")
	locked := sourceBetween(t, "RefreshProviderMeasurementsLocked", refresh,
		"std::scoped_lock lock(providerStatsMutex_);", "")
	ProvideRequireOrder(t, "RefreshProviderMeasurementsLocked", locked,
		"if (!providerExtender_) return;", "providerMeasurementsSetting_ = setting;")
	requireNone(t, "RefreshProviderMeasurementsLocked under its lock", locked, "providerDevice_")

	// read with the role when the statistics open, so a reading that fails
	// reports neither
	open := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::OpenProviderStatsLocked()")
	ProvideRequire(t, "OpenProviderStatsLocked", open,
		"measurementsSetting = providerDevice_->getMeasurementsEnabled();",
		"providerMeasurementsSetting_ = measurementsSetting;")
	ProvideRequireOrder(t, "OpenProviderStatsLocked", open,
		"extenderSetting = providerDevice_->getProvideExtender();",
		"measurementsSetting = providerDevice_->getMeasurementsEnabled();")

	stats := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::ProviderStats TunnelController::ProviderStats()")
	beside := sourceBetween(t, "ProviderStats", stats, "if (providerExtender_) {", "return stats;")
	ProvideRequire(t, "ProviderStats beside the role", beside,
		"stats.measurements_enabled = providerMeasurementsSetting_;",
		"stats.measurements_enabled_writable = true;")
}

// The app reads the setting where it reads the Extender switch's, writes it by
// the switch's own route, and draws the row hidden, never disabled, and never
// writes it while hidden.
func TestSpeedTestsSwitchAppWiring(t *testing.T) {
	source := SdkHostSource(t)
	// beside the role's status: from the device with a session...
	publish := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::PublishExtenderProvideStatus(std::optional<urnet::ExtenderProvideStatus> status)")
	ProvideRequire(t, "PublishExtenderProvideStatus", publish,
		"device_->getMeasurementsEnabled()",
		"return lastExtenderProvideStatus_.measurementsEnabled;",
		"ExtenderProvideStatusViewOf(status, readSetting, readMeasurements, readPortMapping)")
	// ...and with none from the service's answer, with its say on the write
	show := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::ShowProviderOnlyStatsLocked(const proto::ProviderStats& stats)")
	ProvideRequire(t, "ShowProviderOnlyStatsLocked", show,
		"return stats.measurements_enabled;",
		"extender.measurementsServiceWritable = stats.measurements_enabled_writable;")
	ProvideRequireOrder(t, "ShowProviderOnlyStatsLocked", show,
		"extender.measurementsServiceWritable = stats.measurements_enabled_writable;",
		"PublishExtenderProvideView(std::move(extender));")

	// the device, or the service off the UI thread, by the switch's own route
	set := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::SetMeasurementsEnabled(bool on)")
	ProvideRequire(t, "SdkHost::SetMeasurementsEnabled", set,
		"SpeedTestsWriteRouteFor(device_.has_value(), shown)",
		"QueueProviderOnlyMeasurementsWrite(on);",
		"device_->setMeasurementsEnabled(on);",
		"extenderProvideRepublish_ = true;")
	requireNone(t, "SdkHost::SetMeasurementsEnabled", set,
		"service_.SetMeasurementsEnabled(", "ExtenderProvideWriteRouteFor(")
	written := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::WriteProviderOnlyMeasurements(bool on)")
	ProvideRequireOrder(t, "WriteProviderOnlyMeasurements", written,
		"service_.SetMeasurementsEnabled(on, &error)", "extenderProvideRepublish_ = true;")
	loop := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::ProviderOnlyStatsLoop()")
	ProvideRequire(t, "ProviderOnlyStatsLoop", loop,
		"measurementsWrite = std::exchange(providerOnlyMeasurementsWrite_, std::nullopt);")
	// sent before this pass reads, so its answer carries the write
	ProvideRequireOrder(t, "ProviderOnlyStatsLoop", loop,
		"if (measurementsWrite) WriteProviderOnlyMeasurements(*measurementsWrite);",
		"service_.GetProviderStats(stats)")

	// the Connect page
	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	row := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ApplySpeedTestsRow()")
	ProvideRequire(t, "ConnectPage::ApplySpeedTestsRow", row,
		"urnw::SpeedTestsRowModelFor(extenderProvideView_)",
		"w_.SpeedTestsRow().Visibility(model.visible ? Visibility::Visible : Visibility::Collapsed);",
		"updatingControls_ = true;")
	requireNone(t, "ConnectPage::ApplySpeedTestsRow", row, "IsEnabled(", "SetMeasurementsEnabled(")
	extenderRow := DefinitionBody(t, "ConnectPage.cpp", connect,
		"void ConnectPage::ApplyExtenderProvideRow()")
	ProvideRequire(t, "ConnectPage::ApplyExtenderProvideRow", extenderRow, "ApplySpeedTestsRow();")
	toggled := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::OnSpeedTestsToggled(")
	ProvideRequireOrder(t, "ConnectPage::OnSpeedTestsToggled", toggled,
		"if (updatingControls_) return;",
		"if (!urnw::SpeedTestsRowModelFor(extenderProvideView_).visible) return;")
	ProvideRequireOrder(t, "ConnectPage::OnSpeedTestsToggled", toggled,
		"if (!urnw::SpeedTestsRowModelFor(extenderProvideView_).visible) return;",
		"Sdk().SetMeasurementsEnabled(on);")
	applyStrings := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ApplyStrings()")
	ProvideRequire(t, "ConnectPage::ApplyStrings", applyStrings,
		`w_.SpeedTestsLabel().Text(Loc("extender_speed_tests"));`,
		`w_.SpeedTestsDescription().Text(Loc("extender_speed_tests_description"));`)

	// the markup: the row under the Extender description, its title naming
	// the switch, and its handler
	xaml := ReadAppSource(t, "MainWindow.xaml")
	ProvideRequire(t, "MainWindow.xaml", xaml,
		`x:Name="SpeedTestsRow" Visibility="Collapsed"`,
		`x:Name="SpeedTestsLabel"`,
		`AutomationProperties.LabeledBy="{Binding ElementName=SpeedTestsLabel}"`,
		`Toggled="OnSpeedTestsToggled"`)
	ProvideRequireOrder(t, "MainWindow.xaml", xaml,
		`x:Name="ExtenderDescriptionRow"`, `x:Name="SpeedTestsRow"`)
	window := ReadAppSource(t, "MainWindow.xaml.cpp")
	ProvideRequire(t, "MainWindow.xaml.cpp", window, "connect_->OnSpeedTestsToggled(s, e);")
}

// The spec catches each way the switch could show where its write has no
// taker, write wider than it shows, or lose its position: a speed tests switch
// over a service that takes only the Extender switch's write would be dead
// (N1).
func TestExtenderPresentationRejectsABrokenSpeedTestsSwitch(t *testing.T) {
	t.Parallel()
	requireExtenderPresentationFailure(t, "ExtenderPresentation.cpp", func(source string) string {
		return strings.Replace(source,
			"(!view.providerOnly || view.measurementsServiceWritable);", "true;", 1)
	}, "a service that takes only the Extender switch's write: hidden")
	requireExtenderPresentationFailure(t, "ExtenderPresentation.cpp", func(source string) string {
		return strings.Replace(source,
			"  if (shown.supported && shown.providerOnly && shown.serviceWritable &&\n"+
				"      shown.measurementsServiceWritable) {",
			"  if (shown.supported && shown.providerOnly && shown.serviceWritable) {", 1)
	}, "a service that takes only the Extender switch's write is not")
	requireExtenderPresentationFailure(t, "ExtenderPresentation.cpp", func(source string) string {
		return strings.Replace(source,
			"  guess.measurementsEnabled = current.measurementsEnabled;\n", "", 1)
	}, "flipping the Extender switch leaves the speed tests switch where it was")
	requireExtenderPresentationFailure(t, "ExtenderPresentation.h", func(source string) string {
		return strings.Replace(source, "  view.measurementsEnabled = readMeasurements();\n", "", 1)
	}, "which the speed tests switch shows")
}
