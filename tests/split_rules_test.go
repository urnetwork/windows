// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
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

// The headers the specs compile against, copied so a control can rewrite one.
var splitRulesHeaders = []string{"SplitRules.h", "FlowOwner.h"}

// Builds `harness` against a copy of the service headers, `mutate` applied to
// the one named `mutated`, and returns the program's path.
func splitRulesProgram(t *testing.T, harness string, mutated string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("split rules tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	for _, header := range splitRulesHeaders {
		source, err := os.ReadFile(filepath.Join(root, "app", "src", "Service", header))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if mutate != nil && header == mutated {
			content = mutate(content)
			if content == string(source) {
				t.Fatal("negative control did not change the production " + header)
			}
		}
		if err := os.WriteFile(filepath.Join(includeDir, header), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(includeDir, strings.TrimSuffix(harness, ".cpp"))
	// the copies first, then Common for ThreadGuard.h, which FlowOwner.h uses
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-I" + includeDir,
		"-I" + filepath.Join(root, "app", "src", "Common")}
	args = append(args, provideJsonFlags(t)...)
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

// The rules' decisions: which programs go out directly, the named apps'
// children the firewall names with them, the connections a change resets so
// they reconnect on their new path, and the service's kept copy.
func TestSplitRules(t *testing.T) {
	t.Parallel()
	project := readServiceSource(t, "Service.vcxproj")
	for _, entry := range []string{`<ClInclude Include="SplitRules.h" />`, `<ClInclude Include="SplitConnections.h" />`,
		`<ClCompile Include="SplitConnections.cpp" />`} {
		if !strings.Contains(project, entry) {
			t.Errorf("Service.vcxproj does not list %s", entry)
		}
	}
	if output, err := exec.Command(splitRulesProgram(t, "split-rules-tests.cpp", "", nil)).CombinedOutput(); err != nil {
		t.Fatalf("split rules: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A change of the rules resets the connections it moves: the control keeps
// every connection on its old path, as before, and the spec sees it.
func TestSplitRulesResetsMovedConnections(t *testing.T) {
	t.Parallel()
	program := splitRulesProgram(t, "split-rules-tests.cpp", "SplitRules.h", func(source string) string {
		return strings.Replace(source, "  if (before == after) return out;\n", "  return out;\n", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "excluding an app resets its connection through the tunnel") {
		t.Fatalf("the spec passes with no connection ever reset:\n%s", output)
	}
}

// The lookup answers only for a pinned app, with the rule's own id, and does
// nothing while none is pinned; it is right at a flow's first packet; UDP,
// dual-stack and v4-mapped sockets answer their flows; a reused pid is named
// again; and a slow read holds the packet path no longer than the max wait.
func TestFlowOwnerAnswersOnlyForPinnedApps(t *testing.T) {
	t.Parallel()
	if output, err := exec.Command(splitRulesProgram(t, "flow-owner-tests.cpp", "", nil)).CombinedOutput(); err != nil {
		t.Fatalf("flow owner: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Replaces each `from` with its `to` in a copy of a header, once each, and
// fails the test when one is not there: a control must rewrite exactly the
// code it names.
func replaceEach(t *testing.T, source string, pairs ...string) string {
	t.Helper()
	for i := 0; i+1 < len(pairs); i += 2 {
		if !strings.Contains(source, pairs[i]) {
			t.Fatalf("negative control: the header no longer has %q", pairs[i])
		}
		source = strings.Replace(source, pairs[i], pairs[i+1], 1)
	}
	return source
}

// Runs the flow-owner spec against FlowOwner.h with `pairs` replaced, and
// requires it to fail naming `want`.
func requireFlowOwnerSpecFails(t *testing.T, want string, pairs ...string) {
	t.Helper()
	program := splitRulesProgram(t, "flow-owner-tests.cpp", "FlowOwner.h", func(source string) string {
		return replaceEach(t, source, pairs...)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "FAIL "+want) {
		t.Fatalf("the spec does not fail on %q:\n%s", want, output)
	}
}

// A control: a lookup that answers with the owner of any flow it can
// attribute pins every app connect is told about, and the spec fails on it.
func TestFlowOwnerAnsweringEveryOwnerFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "with no app pinned every flow is answered with no app",
		"    if (!HasPinnedApps()) return {};\n    if (key.protocol != kFlowProtocolTcp",
		"    if (key.protocol != kFlowProtocolTcp",
		"      if (foldedId == folded) return id;\n    }\n    return {};\n",
		"      if (foldedId == folded) return id;\n    }\n    return imagePath;\n")
}

// The root cause, as a control: a lookup that answers from the newest read
// and only schedules another on a miss, as this one did (a read about once a
// second), leaves a flow opened since that read unpinned, and connect keeps
// that answer for the flow's life. The spec fails on it.
func TestFlowOwnerAnsweringFromTheLastReadFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a flow opened after the newest read is answered at its first packet",
		"readDone_.wait_for(lock, maxWait_, [&] {", "readDone_.wait_for(lock, maxWait_ * 0, [&] {")
}

// A control: matching a UDP flow only to a socket bound to its exact address
// misses the sockets bound to every address, which most UDP sockets are, and
// the spec fails on it.
func TestFlowOwnerUdpExactAddressOnlyFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a UDP socket bound to every address (0.0.0.0) answers its flows",
		"    if (key.version == FlowIpVersion::V4) {\n      if (auto pid = Get(udpAny4_, key.sourcePort)) return pid;\n    }\n    return Get(udpAny6_, key.sourcePort);\n",
		"    return std::nullopt;\n")
}

// A control: trusting a known pid's image without checking that the process
// is the same one (its creation time) takes a reused pid for the old app, and
// the spec fails on it.
func TestFlowOwnerTrustingAReusedPidFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a pid the OS gave to another process is named again",
		"it->second.process.createdTime == process.createdTime",
		"it->second.process.createdTime != 0")
}

// The controller installs the lookup only while an app is pinned (the seam's
// contract), at the session's start and whenever the pinned apps change, and
// removes it with the last pin and at every stop. Before, step 4/8 installed it
// on every session.
func TestFlowOwnerInstalledOnlyWhilePinned(t *testing.T) {
	source := tunnelControllerSource(t)
	sync := definitionBody(t, "TunnelController.cpp", source, "void TunnelController::SyncFlowOwnerLookupLocked() {")
	provideRequire(t, "SyncFlowOwnerLookupLocked", sync,
		"const bool want = device_ != nullptr && flowOwner_.HasPinnedApps();",
		"device_->setFlowOwnerLookup(nullptr);", "flowOwnerInstalled_ = want;")
	// the install and the removal here, and the stop's clear
	if got := strings.Count(source, "->setFlowOwnerLookup("); got != 3 {
		t.Errorf("setFlowOwnerLookup is called %d times, want SyncFlowOwnerLookupLocked's two and the stop's clear", got)
	}
	start := definitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	provideRequireOrder(t, "StartLocked", start, "flowOwner_.SetPinnedApps(pinnedApps_);", "SyncFlowOwnerLookupLocked();")
	set := definitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::SetSplitTunnel(const proto::SetSplitTunnel& rules) {")
	provideRequireOrder(t, "SetSplitTunnel", set, "flowOwner_.SetPinnedApps(pinnedApps_);", "SyncFlowOwnerLookupLocked();")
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
	root := repositoryRoot(t)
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
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="SplitRuleBadges.h" />`) {
		t.Error("App.vcxproj does not list SplitRuleBadges.h")
	}
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishSplitRules() {")
	provideRequire(t, "PublishSplitRules", publish, "controller->getSnapshot()", "rule.mode = row.Mode;")
	sheets := stripComments(readAppSource(t, "StatsSheets.cpp"))
	render := definitionBody(t, "StatsSheets.cpp", sheets, "void SplitRulesSheet::RenderRules() {")
	provideRequire(t, "RenderRules", render, "SplitRuleBadgeFor(rule.mode)")
	if strings.Contains(render, `MakeChip(Loc("local")`) {
		t.Error("RenderRules still draws Local on every rule")
	}
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	provideRequire(t, "ApplySplitRulesList", definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplySplitRulesList() {"),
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
	root := repositoryRoot(t)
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
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="SplitTunnelAdapter.h" />`) {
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
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	drawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	provideRequireOrder(t, "SubscribeDrawer", drawer, "splitEnforcement_ = device_->openSplitTunnelEnforcement();",
		"splitEnforcement_->setCapabilities(SplitCapabilities());")
	provideRequireOrder(t, "SubscribeDrawer", drawer, "splitEnforcement_->setCapabilities(SplitCapabilities());",
		"splitEnforcement_->setAdapter(")
	provideRequire(t, "SubscribeDrawer", drawer, "if (plan) ApplySplitPlan(*plan);")
	for _, gone := range []string{"ComputeAppSplit", "PushLocalOverrideAppsToDriver", "getLocalOverrideAppIds",
		"addLocalOverrideAppIdsListener", "merge offline app rules", "SplitBypassRoutes", "splitBypassRoutes_"} {
		if strings.Contains(host, gone) {
			t.Errorf("SdkHost.cpp still has the app's own split derivation: %s", gone)
		}
	}
	provideRequireOrder(t, "SdkHost.cpp", host, "localState_->migrateSplitTunnelRules(SplitCapabilities(), std::nullopt);",
		"urnet::newSplitTunnelPlan(*ov, SplitCapabilities())")
	provideRequireOrder(t, "SdkHost.cpp", host, "urnet::newSplitTunnelPlan(*ov, SplitCapabilities())",
		"device_ = urnet::newDeviceRemoteWithDefaults(")
	stored := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PushStoredSplitPlan(")
	provideRequire(t, "PushStoredSplitPlan", stored, "urnet::newSplitTunnelPlan(overrides, SplitCapabilities())")
	caps := definitionBody(t, "SdkHost.cpp", host, "urnet::SplitTunnelCapabilities SdkHost::SplitCapabilities() const {")
	provideRequire(t, "SplitCapabilities", caps, "urnet::newSplitTunnelCapabilities(urnet::SplitPlatformWindows, 0)",
		"caps.AppSplitAvailability = urnet::SplitAvailabilityUnavailable;", "caps.SelfAppIds")
	// app pins stay as the sdk's matrix has them (off): the owner turns them on
	// there, for every Windows install at once, not this app on its own
	if strings.Contains(caps, "AppPin") {
		t.Error("SplitCapabilities turns app pins on apart from the sdk's matrix")
	}
	apply := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ApplySplitPlan(const urnet::SplitTunnelPlan& plan) {")
	provideRequire(t, "ApplySplitPlan", apply, "splitadapter::RulesOf(plan);", "message.bypass_routes = rules.bypassRoutes;")
	adopt := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::AdoptAppSplit(const appsplit::State& split) {")
	provideRequire(t, "AdoptAppSplit", adopt, "splitEnforcement_->setCapabilities(SplitCapabilities());")
}

// The two split screens open over the stored rules with no session (sdk
// LocalState.OpenSplitRulesViewController/OpenAppSplitViewController, phase
// 1b), so the rules can be listed, edited and removed while disconnected, and
// a change sends the stored rules' plan to the service's kill switch floor at
// once. Before, the host rules needed a session: PublishSplitRules listed
// nothing with no device and PostRuleCreate wrote nothing without a session,
// so the rules screen was empty and inert until the first connect.
func TestSplitScreensOpenWithNoSession(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenStoredSplitControllersLocked() {")
	provideRequire(t, "OpenStoredSplitControllersLocked", open,
		"localState_->openSplitRulesViewController()", "localState_->openAppSplitViewController()",
		"OnStoredSplitRulesChanged();", "storedSplitRulesVc_ = std::move(rulesVc);",
		"storedAppSplitVc_ = std::move(appsVc);")
	if got := strings.Count(host, "OpenStoredSplitControllersLocked();"); got != 2 {
		t.Errorf("the stored rules' screens open with %d LocalStates, want both places a space's LocalState is set", got)
	}
	provideRequireOrder(t, "SdkHost.cpp", host, "localState_ = asyncLocalState_->getLocalState();",
		"OpenStoredSplitControllersLocked();")
	rules := definitionBody(t, "SdkHost.cpp", host,
		"std::shared_ptr<urnet::SplitRulesViewController> SdkHost::SplitRulesController() {")
	provideRequire(t, "SplitRulesController", rules, "return splitRulesVc_ ? splitRulesVc_ : storedSplitRulesVc_;")
	apps := definitionBody(t, "SdkHost.cpp", host,
		"std::shared_ptr<urnet::AppSplitViewController> SdkHost::AppSplitController() {")
	provideRequire(t, "AppSplitController", apps, "return appSplitVc_ ? appSplitVc_ : storedAppSplitVc_;")
	changed := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OnStoredSplitRulesChanged() {")
	provideRequire(t, "OnStoredSplitRulesChanged", changed, "if (splitEnforcement_ || !localState_) return;",
		"PushStoredSplitPlan(*list);")
	// no write or read of the rules is gated on a session or a device
	for _, signature := range []string{
		"void SdkHost::CreateHostRule(", "void SdkHost::UpdateHostRule(", "void SdkHost::RemoveSplitRule(",
		"void SdkHost::SetAppMode(", "void SdkHost::PublishSplitRules() {",
		"AppSplitSheetState SdkHost::CurrentAppSplitSheet() {",
	} {
		body := definitionBody(t, "SdkHost.cpp", host, signature)
		for _, gate := range []string{"HasSession()", "device_"} {
			if strings.Contains(body, gate) {
				t.Errorf("%s reads %s: the stored rules' screens work with no session", signature, gate)
			}
		}
	}
	// the session's end shows the stored rules again
	closer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClosePresentationLocked(")
	if clear, publish := strings.LastIndex(closer, "ClearDrawer(sessionEnding);"),
		strings.LastIndex(closer, "PublishSplitRules();"); clear < 0 || publish < clear {
		t.Error("ClosePresentationLocked does not show the stored rules again after it empties the drawer")
	}
}
