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

// What a push of an unchanged or barely changed feed costs, and that a change
// is never lost (owner, 2026-12-18). The surfaces need WinRT, so their own
// methods are taken out of the source and compiled over stand-ins.

// The specs' placeholder for the methods under test.
const changeStormsMethods = "// @ACTUAL_METHODS@"

// Compile the spec app/tools/<spec>, with the definitions that start at the
// signatures taken out of App/<source> in its placeholder's place, and run it.
// No source: the spec compiles the headers it includes.
func runChangeStormsSpec(t *testing.T, spec, source string, signatures ...string) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the change storm specs require a C++20 compiler: ", err)
	}
	appDir := filepath.Join(repositoryRoot(t), "app")
	path := filepath.Join(appDir, "tools", spec)
	if source != "" {
		fixture, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		if strings.Count(string(fixture), changeStormsMethods+"\n") != 1 {
			t.Fatalf("%s has no one place for the methods", spec)
		}
		code := readAppSource(t, source)
		var methods strings.Builder
		for _, signature := range signatures {
			methods.WriteString(definitionBody(t, source, code, signature) + "\n")
		}
		path = filepath.Join(t.TempDir(), spec)
		built := strings.Replace(string(fixture), changeStormsMethods, methods.String(), 1)
		if err := os.WriteFile(path, []byte(built), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(t.TempDir(), "spec")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(appDir, "src", "App"), path, "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", spec, err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	t.Logf("%s", output)
	if err != nil {
		t.Fatalf("%s: %v", spec, err)
	}
}

// The contract, session and peer rows live as long as what they show: a minute
// of pushes builds none again, and an id selected in Advanced stays selected.
func TestConnectRowsStayBetweenPushes(t *testing.T) {
	t.Parallel()
	runChangeStormsSpec(t, "connect-rows-tests.cpp", "ConnectPage.cpp",
		"void ConnectPage::ApplySessionRows()",
		"void ConnectPage::AddAdvancedSessionFigures(",
		"void ConnectPage::ApplyContractsList()",
		"ConnectPage::ContractRowEntry ConnectPage::BuildContractRow(",
		"void ConnectPage::UpdateContractRow(",
		"void ConnectPage::ApplyPeersList()")
}

// The rows that stay were named as they were built: a language switch has the
// next push build them again.
func TestContractRowsFollowALanguageSwitch(t *testing.T) {
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	provideRequire(t, "ApplyStrings",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyStrings() {"),
		"contractRowEntries_.clear();")
	provideRequire(t, "ApplyContractsList",
		definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyContractsList()"),
		"if (contractRows_.empty() || contractRowEntries_.empty() ||")
}

// A change of the per-app rules sends the split-tunnel driver the sets with the
// change in them, and a session's first push the sets it started with.
func TestAppSplitPushSendsTheSetsAsTheyAre(t *testing.T) {
	t.Parallel()
	runChangeStormsSpec(t, "app-split-push-tests.cpp", "SdkHost.cpp",
		"void SdkHost::PushLocalOverrideAppsToDriver()")
}

// The sets a tunnel starts with are the ones the sdk derives from the same rules.
func TestAppSplitStartsWithTheSdksSets(t *testing.T) {
	t.Parallel()
	runChangeStormsSpec(t, "app-split-start-tests.cpp", "SdkHost.cpp",
		"static void ComputeAppSplit(")
}

// The push answers the controller's word that a set changed: it compares the
// sets whatever their order, and derives them before it tells. A change of a
// rule over hosts sends the driver nothing.
func TestAppSplitPushFollowsTheController(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	drawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	provideRequireOrder(t, "SubscribeDrawer", drawer, "blockVc_->addLocalOverrideAppIdsListener(",
		"[this] { PushLocalOverrideAppsToDriver(); }));")
	provideRequire(t, "SubscribeDrawer", drawer,
		"[this](std::optional<urnet::BlockActionOverrideList>) { PublishSplitRules(); }));")
	// the controller is open before anything asks it, the first push included
	provideRequireOrder(t, "SubscribeDrawer", drawer, "blockVc_ = device_->openBlockActionViewController();",
		"PushLocalOverrideAppsToDriver();")
}

// The identities are a set: any order of the same ones is the same reading.
func TestProviderIdentitiesAreASet(t *testing.T) {
	t.Parallel()
	runChangeStormsSpec(t, "provider-identity-tests.cpp", "")
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="ProviderIdentityRow.h" />`) {
		t.Error("App.vcxproj does not list ProviderIdentityRow.h")
	}
	// the open identity sheet redraws its providers for a change of them alone
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	apply := definitionBody(t, "SettingsSheets.cpp", sheets, "void PostQuantumIdentitySheet::ApplyIdentity(")
	provideRequireOrder(t, "PostQuantumIdentitySheet::ApplyIdentity", apply,
		"if (drawnProviders_ && SameProviderIdentityRows(providers, *drawnProviders_)) return;",
		"providerPanel_.Children().Clear();")
}

// The provider locations sheet opens on the providers connected now, also when
// none came or went since the window showed: the host publishes them once as the
// drawer subscribes, after its listener, and the sheet opens on what it last
// published. A hide empties the page's list, and the sdk tells changes only.
func TestProviderLocationsShowWithNothingChanging(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	drawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	provideRequireOrder(t, "SubscribeDrawer", drawer,
		"[this] { PublishProviderLocations(); }));", "  PublishProviderLocations();\n")
	clear := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClearDrawer(bool sessionEnding)")
	provideRequire(t, "ClearDrawer", clear, "lastProviderLocations_.clear();",
		"if (onProviderLocations_) onProviderLocations_({});")
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	sheet := definitionBody(t, "ConnectPage.cpp", page,
		"winrt::fire_and_forget ConnectPage::ShowProviderLocationsSheet() {")
	provideRequireOrder(t, "ShowProviderLocationsSheet", sheet,
		"providerLocations_ = Sdk().CurrentProviderLocations();",
		"providerLocationsSheet_->Update(providerLocations_, peerLine_.remoteConnected);")
}

// A DeviceRemote answers no limits before its first sync, which reads as the
// owner's No limit: the pickers show only once the session has synced.
func TestShareLimitsAreKnownBeforeTheyAreWritten(t *testing.T) {
	t.Parallel()
	runChangeStormsSpec(t, "share-limits-known-tests.cpp", "")
}

// The host takes every status through that gate, and the first sync opens it.
func TestShareLimitsWaitForTheSync(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "BootstrapSession", host,
		regexp.QuoteMeta("BeginProvideShare(generation);"),
		regexp.QuoteMeta("NoteProvideShareRemote(generation, remoteConnected);"),
		regexp.QuoteMeta("device_->setRpcServer(clientPem, serverCertPem, hostPort);"),
		regexp.QuoteMeta("remoteChanged(device_->getRemoteConnected());"))
	drawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer()")
	if strings.Contains(drawer, "onProvideShareStatus_(") {
		t.Fatal("SubscribeDrawer hands the page a sharing status past the gate")
	}
	write := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetProvideShareLimits(")
	if strings.Contains(write, "setProvideShareLimits(") || strings.Contains(write, "getProvideShareLimits(") {
		t.Fatal("a choice of one sharing limit writes the other, as it was last read")
	}
}
