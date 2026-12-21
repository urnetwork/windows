// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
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

// The headers the harnesses include, by their directory under app/src. They
// are copied into a fixture tree of the same shape, so `mutate`, keyed by file
// name, can rewrite one for a negative control.
var appSplitHeaderDirs = map[string]string{
	"AppSplit.h":             "Common",
	"Protocol.h":             "Common",
	"ProvideLifecycle.h":     "Common",
	"AppSplitPresentation.h": "App",
}

const appSplitProtocolHarness = "app-split-protocol-tests.cpp"

// Builds `harness` against a fixture copy of the headers, `mutate` applied, and
// returns the program's path.
func appSplitTestProgram(t *testing.T, harness string, mutate map[string]func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("app split tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	fixture := t.TempDir()
	for name, dir := range appSplitHeaderDirs {
		source, err := os.ReadFile(filepath.Join(root, "app", "src", dir, name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if change := mutate[name]; change != nil {
			content = change(content)
			if content == string(source) {
				t.Fatalf("negative control did not change the production %s", name)
			}
		}
		if err := os.MkdirAll(filepath.Join(fixture, dir), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(fixture, dir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(fixture, strings.TrimSuffix(harness, ".cpp"))
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(fixture, "Common"), "-I" + filepath.Join(fixture, "App")}
	if harness == appSplitProtocolHarness {
		args = append(args, provideJsonFlags(t)...)
	}
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

// Builds and runs `harness` against the production headers; it must pass.
func runAppSplitHarness(t *testing.T, harness string) {
	t.Helper()
	program := appSplitTestProgram(t, harness, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("%s: %v\n%s", harness, err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Runs `harness` against rewritten headers: it must fail, saying `want`.
func requireAppSplitFailure(t *testing.T, name, harness string, mutate map[string]func(string) string, want string) {
	t.Helper()
	program := appSplitTestProgram(t, harness, mutate)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil {
		t.Errorf("negative control %q: %s passed\n%s", name, harness, output)
		return
	}
	if !strings.Contains(string(output), want) {
		t.Errorf("negative control %q: %s failed without %q\n%s", name, harness, want, output)
	}
}

// Execute the state spec: a load Windows refuses for its signature (577, the
// report), a code integrity policy, a missing image, any other failure, a load
// that worked, the state before any load, and the status fields.
func TestAppSplitState(t *testing.T) {
	t.Parallel()
	runAppSplitHarness(t, "app-split-tests.cpp")
}

// Execute the wire spec: the status fields through the pipe's JSON, and an
// older service's silence.
func TestAppSplitProtocol(t *testing.T) {
	t.Parallel()
	runAppSplitHarness(t, appSplitProtocolHarness)
}

// Execute the sheet's model: while per-app split tunneling is unavailable no
// rule can be added, a rule already set is kept and can only be cleared,
// nothing is drawn as applied, and the summary says why; available and unknown
// draw the sheet as before.
func TestAppSplitPresentation(t *testing.T) {
	t.Parallel()
	runAppSplitHarness(t, "app-split-presentation-tests.cpp")
}

// The state spec fails on the root cause: a failed load that answers nothing
// (the fail-open that kept the answer to the log), and a refused signature read
// as a failure of no particular kind.
func TestAppSplitStateCatchesTheRootCause(t *testing.T) {
	t.Parallel()
	requireAppSplitFailure(t, "a failed load answers nothing", "app-split-tests.cpp",
		map[string]func(string) string{"AppSplit.h": func(source string) string {
			return strings.Replace(source,
				"    default:\n      return {Availability::Unavailable, Reason::LoadFailed, outcome.error};\n",
				"    default:\n      return {};\n", 1)
		}},
		"a load that failed at start_service with 5 reads unknown/none/0")
	requireAppSplitFailure(t, "577 is not read as the signature", "app-split-tests.cpp",
		map[string]func(string) string{"AppSplit.h": func(source string) string {
			return strings.Replace(source,
				"    case kErrorInvalidImageHash:\n      return {Availability::Unavailable, Reason::NotSigned, outcome.error};\n",
				"", 1)
		}},
		"StartService 577 (an unsigned driver, Code Integrity 3004) is unavailable, not signed")
}

// The wire spec fails when the app's reader drops a field the service sends.
func TestAppSplitProtocolCatchesADroppedField(t *testing.T) {
	t.Parallel()
	requireAppSplitFailure(t, "the reader drops the reason", appSplitProtocolHarness,
		map[string]func(string) string{"Protocol.h": func(source string) string {
			return strings.Replace(source, "  get(\"app_split_reason\", v.app_split_reason);\n", "", 1)
		}},
		"status: unavailable/driver_not_signed/577 reads back as unavailable/driver_load_failed/577")
}

// The sheet's model fails when an app with no rule may choose one while
// unavailable: the root cause on the sheet's side.
func TestAppSplitPresentationCatchesTheRootCause(t *testing.T) {
	t.Parallel()
	requireAppSplitFailure(t, "an app with no rule may choose one", "app-split-presentation-tests.cpp",
		map[string]func(string) string{"AppSplitPresentation.h": func(source string) string {
			return strings.Replace(source, "  controls.enabled = rule.has_value();\n",
				"  controls.enabled = true;\n", 1)
		}},
		"an app with no rule can choose one")
}

// The service reports what each load said: the client answers a load with the
// state's mapping, the start's failure carries its step and Windows error, the
// controller keeps the answer of every load and of the image before any, and
// every status it composes or serves carries it.
func TestAppSplitServiceReportsTheLoad(t *testing.T) {
	client := stripComments(readServiceSource(t, "SplitTunnelClient.cpp"))
	start := definitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::LoadOutcome StartDriverService() {")
	provideRequire(t, "StartDriverService", start,
		"return {appsplit::LoadStep::Image, appsplit::kErrorFileNotFound};",
		"return {appsplit::LoadStep::CreateService, e};",
		"if (e != ERROR_SERVICE_ALREADY_RUNNING) outcome = {appsplit::LoadStep::StartService, e};")
	open := definitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::State SplitTunnelClient::Open() {")
	provideRequire(t, "SplitTunnelClient::Open", open,
		"if (IsAvailable()) return appsplit::StateAfterLoad({});",
		"appsplit::LoadOutcome outcome = StartDriverService();",
		"outcome = {appsplit::LoadStep::OpenDevice, ::GetLastError()};",
		"const appsplit::State state = appsplit::StateAfterLoad(outcome);")
	installed := definitionBody(t, "SplitTunnelClient.cpp", client,
		"appsplit::State SplitTunnelClient::InstalledState() {")
	provideRequire(t, "SplitTunnelClient::InstalledState", installed,
		"return appsplit::StateBeforeLoad(DriverImageInstalled(DriverImagePath()));")

	controller := tunnelControllerSource(t)
	if count := strings.Count(controller, "splitTunnel_.Open()"); count != 1 {
		t.Errorf("TunnelController.cpp loads the driver %d times; want one load, whose answer is kept", count)
	}
	provideRequire(t, "TunnelController.cpp", controller, "appSplit_.store(splitTunnel_.Open());")
	constructor := definitionBody(t, "TunnelController.cpp", controller,
		"TunnelController::TunnelController()")
	provideRequire(t, "TunnelController::TunnelController", constructor,
		"const appsplit::State appSplit = SplitTunnelClient::InstalledState();",
		"appSplit_.store(appSplit);")
	compose := definitionBody(t, "TunnelController.cpp", controller,
		"proto::TunnelStatus TunnelController::ComposeStatusLocked() {")
	provideRequire(t, "TunnelController::ComposeStatusLocked", compose,
		"appsplit::ReportInto(s, appSplit_.load());")
	status := definitionBody(t, "TunnelController.cpp", controller,
		"proto::TunnelStatus TunnelController::Status() {")
	provideRequire(t, "TunnelController::Status", status, "appsplit::ReportInto(s, appSplit_.load());")
	header := stripComments(readServiceSource(t, "TunnelController.h"))
	provideRequire(t, "TunnelController.h", header, "std::atomic<appsplit::State> appSplit_{};")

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
	host := sdkHostSource(t)
	adopt := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::AdoptServiceFacts(const proto::TunnelStatus& st) {")
	provideRequire(t, "SdkHost::AdoptServiceFacts", adopt,
		"if (0 < st.protocol_version) AdoptAppSplit(appsplit::FromStatus(st));")
	adoptSplit := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::AdoptAppSplit(const appsplit::State& split) {")
	provideRequire(t, "SdkHost::AdoptAppSplit", adoptSplit,
		"if (serviceAppSplit_.exchange(split) == split) return;",
		"tell = onAppSplit_;",
		"if (tell) tell();")
	dropped := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OnServiceDisconnected() {")
	provideRequire(t, "SdkHost::OnServiceDisconnected", dropped, "AdoptAppSplit({});")
	provideRequire(t, "SdkHost.h", stripComments(readAppSource(t, "SdkHost.h")),
		"appsplit::State CurrentAppSplit() const { return serviceAppSplit_.load(); }")

	sheets := stripComments(readAppSource(t, "StatsSheets.cpp"))
	refresh := definitionBody(t, "StatsSheets.cpp", sheets, "void AppRulesSheet::RefreshRuleState() {")
	provideRequire(t, "AppRulesSheet::RefreshRuleState", refresh,
		"const appsplit::State availability = sdk_.CurrentAppSplit();",
		"const appsplit::Notice notice = appsplit::NoticeFor(availability);",
		"statusText_.Text(Loc(notice.titleKey));",
		"unavailableNote_.Text(Loc(notice.noteKey));",
		"appsplit::RowControlsFor(availability.availability, rule);",
		"row.combo.IsEnabled(controls.enabled);",
		"row.includeItem.IsEnabled(controls.includeEnabled);",
		"row.bypassItem.IsEnabled(controls.bypassEnabled);",
		"appsplit::ChipActive(availability.availability, included, includeMode);")
	row := definitionBody(t, "StatsSheets.cpp", sheets,
		"Grid AppRulesSheet::BuildRow(const InstalledApp& app, int sel) {")
	provideRequireOrder(t, "AppRulesSheet::BuildRow", row,
		"if (!appsplit::AllowsChoice(self->sdk_.CurrentAppSplit().availability, rule, idx)) {",
		"if (idx <= 0) self->sdk_.RemoveAppRule(path);")
	provideRequire(t, "AppRulesSheet::BuildRow", row, "controls.includeItem = includeItem;",
		"controls.bypassItem = bypassItem;")
	// every rule the sheet writes goes through that check
	for _, write := range []string{"sdk_.SetAppRule(", "sdk_.RemoveAppRule("} {
		if count := strings.Count(sheets, write); count != 1 {
			t.Errorf("StatsSheets.cpp calls %s %d times; every rule write goes through BuildRow's AllowsChoice", write, count)
		}
	}
	provideRequire(t, "AppRulesSheet::ApplyAvailability", sheets,
		"void AppRulesSheet::ApplyAvailability() { RefreshRuleState(); }")

	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	provideRequire(t, "SettingsPage.cpp", settings, "Sdk().SetAppSplitHandler(",
		"if (auto self = weak.get()) self->settings().ApplyAppSplit();",
		"appSplitNote_ = Supporting(appSplitNoteHost_, hstring{});")
	apply := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyAppSplit() {")
	provideRequire(t, "SettingsPage::ApplyAppSplit", apply,
		"const urnw::appsplit::Notice notice = urnw::appsplit::NoticeFor(Sdk().CurrentAppSplit());",
		"if (notice.shown) appSplitNote_.Text(Loc(notice.titleKey));",
		"if (appRulesSheet_) appRulesSheet_->ApplyAvailability();")

	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="AppSplitPresentation.h" />`) {
		t.Error("App.vcxproj does not list AppSplitPresentation.h")
	}
}
