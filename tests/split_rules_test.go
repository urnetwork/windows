// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The service's upkeep of the split rules (owner decisions, 2026-12-21) as
// C++ specs against its own headers: the decisions in Service/SplitRules.h
// (app/tools/split-rules-tests.cpp) and the flow-owner lookup's answer in
// Service/FlowOwner.h (app/tools/flow-owner-tests.cpp), with negative controls
// that rewrite a copy of a header to its old behavior.

// The controller installs the lookup only while an app is pinned (the seam's
// contract), at the session's start and whenever the pinned apps change, and
// removes it with the last pin and at every stop. Before, step 4/8 installed it
// on every session.
func TestFlowOwnerInstalledOnlyWhilePinned(t *testing.T) {
	source := tunnelControllerSource(t)
	sync := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::SyncFlowOwnerLookupLocked() {")
	ProvideRequire(t, "SyncFlowOwnerLookupLocked", sync,
		"const bool want = device_ != nullptr && flowOwner_.HasPinnedApps();",
		"device_->setFlowOwnerLookup(nullptr);", "flowOwnerInstalled_ = want;")
	// the install and the removal here, and the stop's clear
	if got := strings.Count(source, "->setFlowOwnerLookup("); got != 3 {
		t.Errorf("setFlowOwnerLookup is called %d times, want SyncFlowOwnerLookupLocked's two and the stop's clear", got)
	}
	start := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", start, "flowOwner_.SetPinnedApps(pinnedApps_);", "SyncFlowOwnerLookupLocked();")
	set := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::SetSplitTunnel(const proto::SetSplitTunnel& rules) {")
	ProvideRequireOrder(t, "SetSplitTunnel", set, "flowOwner_.SetPinnedApps(pinnedApps_);", "SyncFlowOwnerLookupLocked();")
	for name, body := range map[string]string{"StartLocked": start, "SetSplitTunnel": set} {
		if strings.Contains(body, "flowOwner_.Start();") {
			t.Errorf("%s starts the lookup's worker outside SyncFlowOwnerLookupLocked", name)
		}
	}
}

// Each host split rule reads as what it does (App/SplitRuleBadges.h), on the
// split-rules sheet and the connect page's rule rows, and the per-app rules,
// which name no host, are left to their own sheet. Before, the sheet drew
// "Local" on every rule and listed the per-app rules as empty ones.
func TestSplitRuleBadges(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("split rule badge tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "split-rule-badges-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "split-rule-badges-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build split rule badges tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("split rule badges: %v\n%s", err, output)
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SplitRuleBadges.h" />`) {
		t.Error("App.vcxproj does not list SplitRuleBadges.h")
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	publish := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishSplitRules() {")
	ProvideRequire(t, "PublishSplitRules", publish, "controller->getSnapshot()", "rule.mode = row.Mode;")
	sheets := StripComments(ReadAppSource(t, "StatsSheets.cpp"))
	render := DefinitionBody(t, "StatsSheets.cpp", sheets, "void SplitRulesSheet::RenderRules() {")
	ProvideRequire(t, "RenderRules", render, "SplitRuleBadgeFor(rule.mode)")
	if strings.Contains(render, `MakeChip(Loc("local")`) {
		t.Error("RenderRules still draws Local on every rule")
	}
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	ProvideRequire(t, "ApplySplitRulesList", DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplySplitRulesList() {"),
		"urnw::SplitRuleBadgeFor(rule.mode)")
}

// The Windows adapter names the sdk's plan in the service's terms
// (App/SplitTunnelAdapter.h): the sets are the sdk's, never the app's own.
func TestSplitTunnelAdapter(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("split tunnel adapter tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "split-tunnel-adapter-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "split-tunnel-adapter-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build split tunnel adapter tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("split tunnel adapter: %v\n%s", err, output)
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SplitTunnelAdapter.h" />`) {
		t.Error("App.vcxproj does not list SplitTunnelAdapter.h")
	}
}

// The app enforces the sdk's plan and derives no set of its own: the session's
// enforcement (OpenSplitTunnelEnforcement) gets this PC's capabilities and the
// adapter, a start migrates the stored rules and starts with their plan, a
// change with no session sends the stored rules' plan, and the driver's
// availability reaches the capabilities. Before, the app derived the sets in
// C++ (ComputeAppSplit, PushLocalOverrideAppsToDriver) and merged its offline
// app rules into the device itself.
func TestSplitTunnelAppEnforcesTheSdksPlan(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	drawer := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	ProvideRequireOrder(t, "SubscribeDrawer", drawer, "splitEnforcement_ = device_->openSplitTunnelEnforcement();",
		"splitEnforcement_->setCapabilities(SplitCapabilities());")
	ProvideRequireOrder(t, "SubscribeDrawer", drawer, "splitEnforcement_->setCapabilities(SplitCapabilities());",
		"splitEnforcement_->setAdapter(")
	ProvideRequire(t, "SubscribeDrawer", drawer, "if (plan) ApplySplitPlan(*plan);")
	for _, gone := range []string{"ComputeAppSplit", "PushLocalOverrideAppsToDriver", "getLocalOverrideAppIds",
		"addLocalOverrideAppIdsListener", "merge offline app rules", "SplitBypassRoutes", "splitBypassRoutes_"} {
		if strings.Contains(host, gone) {
			t.Errorf("SdkHost.cpp still has the app's own split derivation: %s", gone)
		}
	}
	ProvideRequireOrder(t, "SdkHost.cpp", host, "localState_->migrateSplitTunnelRules(SplitCapabilities(), std::nullopt);",
		"urnet::newSplitTunnelPlan(*ov, SplitCapabilities())")
	ProvideRequireOrder(t, "SdkHost.cpp", host, "urnet::newSplitTunnelPlan(*ov, SplitCapabilities())",
		"device_ = urnet::newDeviceRemoteWithDefaults(")
	stored := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::PushStoredSplitPlan(")
	ProvideRequire(t, "PushStoredSplitPlan", stored, "urnet::newSplitTunnelPlan(overrides, SplitCapabilities())")
	caps := DefinitionBody(t, "SdkHost.cpp", host, "urnet::SplitTunnelCapabilities SdkHost::SplitCapabilities() const {")
	ProvideRequire(t, "SplitCapabilities", caps, "urnet::newSplitTunnelCapabilities(urnet::SplitPlatformWindows, 0)",
		"caps.AppSplitAvailability = urnet::SplitAvailabilityUnavailable;", "caps.SelfAppIds")
	// app pins stay as the sdk's matrix has them (off): the owner turns them on
	// there, for every Windows install at once, not this app on its own
	if strings.Contains(caps, "AppPin") {
		t.Error("SplitCapabilities turns app pins on apart from the sdk's matrix")
	}
	apply := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ApplySplitPlan(const urnet::SplitTunnelPlan& plan) {")
	ProvideRequire(t, "ApplySplitPlan", apply, "splitadapter::RulesOf(plan);", "message.bypass_routes = rules.bypassRoutes;")
	adopt := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::AdoptAppSplit(const appsplit::State& split) {")
	ProvideRequire(t, "AdoptAppSplit", adopt, "splitEnforcement_->setCapabilities(SplitCapabilities());")
}

// The two split screens open over the stored rules with no session (sdk
// LocalState.OpenSplitRulesViewController/OpenAppSplitViewController, phase
// 1b), so the rules can be listed, edited and removed while disconnected, and
// a change sends the stored rules' plan to the service's kill switch floor at
// once. Before, the host rules needed a session: PublishSplitRules listed
// nothing with no device and PostRuleCreate wrote nothing without a session,
// so the rules screen was empty and inert until the first connect.
func TestSplitScreensOpenWithNoSession(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	open := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenStoredSplitControllersLocked() {")
	ProvideRequire(t, "OpenStoredSplitControllersLocked", open,
		"localState_->openSplitRulesViewController()", "localState_->openAppSplitViewController()",
		"OnStoredSplitRulesChanged();", "storedSplitRulesVc_ = std::move(rulesVc);",
		"storedAppSplitVc_ = std::move(appsVc);")
	if got := strings.Count(host, "OpenStoredSplitControllersLocked();"); got != 2 {
		t.Errorf("the stored rules' screens open with %d LocalStates, want both places a space's LocalState is set", got)
	}
	ProvideRequireOrder(t, "SdkHost.cpp", host, "localState_ = asyncLocalState_->getLocalState();",
		"OpenStoredSplitControllersLocked();")
	rules := DefinitionBody(t, "SdkHost.cpp", host,
		"std::shared_ptr<urnet::SplitRulesViewController> SdkHost::SplitRulesController() {")
	ProvideRequire(t, "SplitRulesController", rules, "return splitRulesVc_ ? splitRulesVc_ : storedSplitRulesVc_;")
	apps := DefinitionBody(t, "SdkHost.cpp", host,
		"std::shared_ptr<urnet::AppSplitViewController> SdkHost::AppSplitController() {")
	ProvideRequire(t, "AppSplitController", apps, "return appSplitVc_ ? appSplitVc_ : storedAppSplitVc_;")
	changed := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OnStoredSplitRulesChanged() {")
	ProvideRequire(t, "OnStoredSplitRulesChanged", changed, "if (splitEnforcement_ || !localState_) return;",
		"PushStoredSplitPlan(*list);")
	// no write or read of the rules is gated on a session or a device
	for _, signature := range []string{
		"void SdkHost::CreateHostRule(", "void SdkHost::UpdateHostRule(", "void SdkHost::RemoveSplitRule(",
		"void SdkHost::SetAppMode(", "void SdkHost::PublishSplitRules() {",
		"AppSplitSheetState SdkHost::CurrentAppSplitSheet() {",
	} {
		body := DefinitionBody(t, "SdkHost.cpp", host, signature)
		for _, gate := range []string{"HasSession()", "device_"} {
			if strings.Contains(body, gate) {
				t.Errorf("%s reads %s: the stored rules' screens work with no session", signature, gate)
			}
		}
	}
	// the session's end shows the stored rules again
	closer := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClosePresentationLocked(")
	if clear, publish := strings.LastIndex(closer, "ClearDrawer(sessionEnding);"),
		strings.LastIndex(closer, "PublishSplitRules();"); clear < 0 || publish < clear {
		t.Error("ClosePresentationLocked does not show the stored rules again after it empties the drawer")
	}
}
