// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The connect drawer's always use extenders switch (sdk EXTENDER-ALWAYS.md,
// owner 2026-12-04): the switch in the extender panel, its first value the
// device's answer when the drawer seeds or a session subscribes, then the
// extender status, a tap written through SdkHost off the UI thread, and the
// "No extender reachable" line. It is always available: with no session it
// reads and writes the account's saved setting (LocalState), which the next
// session's DeviceRemote queues for its device. The switch's rules are pure
// and run in extender-tests.cpp (TestExtenderPresentation); these read the
// WinRT and SDK halves, which need Windows, with comments stripped so prose
// cannot satisfy a contract.

func TestAlwaysUseExtendersSdkHostWiring(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))

	// the status view carries both fields, so a change of either is pushed
	mapping := DefinitionBody(t, "SdkHost.cpp", host,
		"ExtenderStatusView MapExtenderStatus(std::optional<urnet::ExtenderStatus> const& status)")
	ProvideRequire(t, "MapExtenderStatus", mapping,
		"view.alwaysUseExtenders = status->AlwaysUseExtenders;",
		"view.noExtenderReachable = status->NoExtenderReachable;")

	// a tap is a write on the write worker under mutex_, which a session's
	// bootstrap holds: to the session's device, or with no session to the
	// account's saved setting, which the next session's DeviceRemote queues
	write := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetAlwaysUseExtenders(bool on)")
	ProvideRequireOrder(t, "SetAlwaysUseExtenders", write, "PostWrite(", "std::scoped_lock lock(mutex_);")
	ProvideRequireOrder(t, "SetAlwaysUseExtenders", write, "if (device_) {",
		"device_->setAlwaysUseExtenders(on);")
	ProvideRequireOrder(t, "SetAlwaysUseExtenders", write, "} else if (localState_) {",
		"localState_->setAlwaysUseExtenders(on);")

	// the device's answer, else the saved setting, which is read with no rpc
	current := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::CurrentAlwaysUseExtenders()")
	ProvideRequireOrder(t, "CurrentAlwaysUseExtenders", current, "if (!device_) return StoredAlwaysUseExtenders();",
		"return device_->getAlwaysUseExtenders();")
	stored := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::StoredAlwaysUseExtenders()")
	ProvideRequire(t, "StoredAlwaysUseExtenders", stored, "return localState_->getAlwaysUseExtenders();")
	if strings.Contains(stored, "device_") || strings.Contains(stored, "mutex_") {
		t.Errorf("StoredAlwaysUseExtenders must read only the local state, with no rpc and no lock:\n%s", stored)
	}

	// the drawer seed reads it off the UI thread
	seed := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReadDrawerSeedOnWorker()")
	ProvideRequireOrder(t, "ReadDrawerSeedOnWorker", seed,
		"seed.alwaysUseExtenders = CurrentAlwaysUseExtenders();", "onDrawerSeed_(std::move(seed))")

	// a session's drawer seeds the switch before that session's first status
	subscribe := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	ProvideRequireOrder(t, "SubscribeDrawer", subscribe,
		"onAlwaysUseExtenders_(CurrentAlwaysUseExtenders());", "PublishExtenderStatus(ReadSdkList(")

	// the saved setting reaches the next session's device: the local state the
	// switch writes is the network space's, and the session's DeviceRemote is
	// built on that space, so it queues the saved setting for its device
	// (sdk device_remote_saved_settings.go)
	ProvideRequireOrder(t, "SdkHost.cpp", host, "asyncLocalState_ = networkSpace_->getAsyncLocalState();",
		"localState_ = asyncLocalState_->getLocalState();")
	ProvideRequire(t, "SdkHost.cpp", host,
		"device_ = urnet::newDeviceRemoteWithDefaults(*networkSpace_, clientJwt, instanceId);")

	// the session's end shows the saved setting, which the switch writes
	// until the next session
	clear := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClearDrawer(bool sessionEnding)")
	ProvideRequire(t, "ClearDrawer", clear,
		"if (sessionEnding && onAlwaysUseExtenders_) onAlwaysUseExtenders_(StoredAlwaysUseExtenders());")
}

func TestAlwaysUseExtendersPageWiring(t *testing.T) {
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))

	// a tap goes to SdkHost
	ProvideRequire(t, "ConnectPage.cpp", page,
		"extenderPanel_->SetAlwaysUseExtendersHandler([](bool on) { Sdk().SetAlwaysUseExtenders(on); });")

	// the device's answer and the statuses are ordered as the drawer's other
	// device-only settings are (SeedOrder.h)
	status := handlerSource(t, "ConnectPage.cpp", page, "sdk.SetExtenderStatusHandler(")
	ProvideRequireOrder(t, "the extender status handler", status,
		"page.alwaysUseExtendersOrder_.Pushed();", "page.extenderPanel_->SetStatus(status);")
	seeded := handlerSource(t, "ConnectPage.cpp", page, "sdk.SetAlwaysUseExtendersHandler(")
	ProvideRequireOrder(t, "the always use extenders handler", seeded,
		"page.alwaysUseExtendersOrder_.Pushed();", "page.extenderPanel_->SeedAlwaysUseExtenders(on);")
	drawerSeed := handlerSource(t, "ConnectPage.cpp", page, "sdk.SetDrawerSeedHandler(")
	ProvideRequireOrder(t, "the drawer seed handler", drawerSeed,
		"page.alwaysUseExtendersOrder_.Admits()",
		"page.extenderPanel_->SeedAlwaysUseExtenders(seed.alwaysUseExtenders);")
	resync := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ResyncDrawer()")
	ProvideRequireOrder(t, "ResyncDrawer", resync, "alwaysUseExtendersOrder_.Asked();", "sdk.RequestDrawerSeed();")
}

func TestAlwaysUseExtendersPanelWiring(t *testing.T) {
	panel := StripComments(ReadAppSource(t, "ExtenderPanel.cpp"))

	// the three strings, by their store keys, and the switch named for a
	// screen reader (its UrSwitchToggleStyle On/Off content is empty)
	applyStrings := DefinitionBody(t, "ExtenderPanel.cpp", panel, "void ExtenderPanel::ApplyStrings()")
	ProvideRequire(t, "ApplyStrings", applyStrings,
		`alwaysLabel_.Text(pages::Loc("always_use_extenders"));`,
		`alwaysHelp_.Text(pages::Loc("always_use_extenders_help"));`,
		`AutomationProperties::SetName(alwaysToggle_, pages::Loc("always_use_extenders"));`,
		`unreachableText_.Text(pages::Loc("no_extender_reachable"));`)

	// every status reaches the switch before the rows drop an unchanged one
	setStatus := DefinitionBody(t, "ExtenderPanel.cpp", panel,
		"void ExtenderPanel::SetStatus(ExtenderStatusView const& status)")
	ProvideRequireOrder(t, "SetStatus", setStatus,
		"alwaysUseExtenders_.WithStatus(status.alwaysUseExtenders)", "if (model == model_)")

	// only the user's own change is a write, shown at once and then handed on
	toggled := DefinitionBody(t, "ExtenderPanel.cpp", panel, "void ExtenderPanel::OnAlwaysUseExtendersToggled()")
	ProvideRequireOrder(t, "OnAlwaysUseExtendersToggled", toggled,
		"if (applyingAlwaysUseExtenders_) return;", "alwaysUseExtenders_.Tapped(on)")
	ProvideRequireOrder(t, "OnAlwaysUseExtendersToggled", toggled,
		"alwaysUseExtenders_.Tapped(on)", "onAlwaysUseExtenders_(on)")

	// the switch draws the model: its position under the echo guard, and the
	// line only with the switch on. It is never disabled: with no session it
	// writes the saved setting
	apply := DefinitionBody(t, "ExtenderPanel.cpp", panel, "void ExtenderPanel::ApplyAlwaysUseExtenders()")
	ProvideRequireOrder(t, "ApplyAlwaysUseExtenders", apply,
		"applyingAlwaysUseExtenders_ = true;", "alwaysToggle_.IsOn(alwaysUseExtenders_.on);")
	ProvideRequire(t, "ApplyAlwaysUseExtenders", apply,
		"alwaysUseExtenders_.NoExtenderReachableShown(model_.noExtenderReachable)")
	if strings.Contains(panel, "alwaysToggle_.IsEnabled(") {
		t.Errorf("ExtenderPanel.cpp disables the always use extenders switch; it is always available")
	}
}
