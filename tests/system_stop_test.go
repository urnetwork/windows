// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The system stop (owner decision 2026-12-18, "Yes, admin stop lifts it";
// Service/ServiceStop.h, the sdk's ServiceStopIsSystemStop): an administrator's
// stop of the service, the service manager's stop control, lifts the kill
// switch's floor and the persistent floor and suspends the switch until the
// user connects in the app; a shutdown or restart of the machine, an update
// (Windows Installer running) and a stop with no control keep the 12-16
// lockdown floor.
//
// The root cause before: HandlerEx answered the stop and the shutdown controls
// as one, and every stop reached the teardown as the user's own with the kill
// switch as it was kept (TeardownPolicy.h, Disconnect), so with the switch on
// the floor stayed, and RestoreKillSwitchFloor armed it again at every start
// of the service. The decision is pure and runs here as a C++ spec
// (app/tools/service-stop-tests.cpp) with negative controls that rewrite a
// copy of a header; its call sites need Windows and the sdk and are read with
// every comment blanked, so prose cannot satisfy a contract.

// The headers the spec compiles against, copied so a control can rewrite one.
var serviceStopHeaders = []string{"ServiceStop.h", "TeardownPolicy.h"}

func serviceStopProgram(t *testing.T, mutated string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the service stop spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	for _, header := range serviceStopHeaders {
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
	program := filepath.Join(includeDir, "service-stop-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+includeDir, filepath.Join(root, "app", "tools", "service-stop-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build service stop tests: %v\n%s", err, output)
	}
	return program
}

func requireServiceStopFailure(t *testing.T, mutated string, mutate func(string) string, want string) {
	t.Helper()
	output, err := exec.Command(serviceStopProgram(t, mutated, mutate)).CombinedOutput()
	if err == nil {
		t.Fatalf("the spec passed a rewritten %s, so it cannot catch that regression:\n%s", mutated, output)
	}
	if !strings.Contains(string(output), want) {
		t.Fatalf("the rewritten %s failed without %q:\n%s", mutated, want, output)
	}
}

// The spec: the administrator's stop is a stop request and lifts the floor; a
// shutdown or preshutdown control, a stop while the session shuts down and a
// stop while Windows Installer runs keep it; no control is no request.
func TestServiceStopSpec(t *testing.T) {
	t.Parallel()
	project := ReadServiceSource(t, "Service.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="ServiceStop.h" />`) {
		t.Error("Service.vcxproj does not list ServiceStop.h")
	}
	output, err := exec.Command(serviceStopProgram(t, "", nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("service stop spec: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// A shutdown read as the service manager's stop would lift the floor at every
// restart of the machine.
func TestServiceStopSpecCatchesAShutdownReadAsAStop(t *testing.T) {
	t.Parallel()
	requireServiceStopFailure(t, "ServiceStop.h", func(source string) string {
		return strings.Replace(source,
			"inputs.stopRequested = facts.control == kControlStop;",
			"inputs.stopRequested = facts.control == kControlStop || facts.control == kControlShutdown;", 1)
	}, "FAIL the shutdown control is the machine shutting down")
}

// A stop during an install read as an administrator's would lift the floor at
// every update.
func TestServiceStopSpecCatchesAnUpdateReadAsAnAdministratorsStop(t *testing.T) {
	t.Parallel()
	requireServiceStopFailure(t, "ServiceStop.h", func(source string) string {
		return strings.Replace(source, "inputs.updating = facts.installerRunning;",
			"inputs.updating = false;", 1)
	}, "FAIL the installer's stop is a stop request during an update")
}

// A system stop that does not suspend the switch keeps the floor: the reported
// defect.
func TestServiceStopSpecCatchesTheSwitchKeptThroughASystemStop(t *testing.T) {
	t.Parallel()
	requireServiceStopFailure(t, "TeardownPolicy.h", func(source string) string {
		return strings.Replace(source, "return killSwitchOn && !systemStopped;",
			"return (void)systemStopped, killSwitchOn;", 1)
	}, "FAIL the system stop lifts the floor with the kill switch on")
}

// The service manager's control is recorded before the stop event, the stop is
// read after it by the sdk's rule, and its answer chooses the controller's
// system stop.
func TestServiceStopReachesTheController(t *testing.T) {
	main := squeezeCalls(StripComments(ReadServiceSource(t, "main.cpp")))
	handler := DefinitionBody(t, "main.cpp", main, "DWORD WINAPI HandlerEx(")
	quitRequireSequence(t, "HandlerEx", handler,
		`case SERVICE_CONTROL_STOP:`, `case SERVICE_CONTROL_SHUTDOWN:`, `case SERVICE_CONTROL_PRESHUTDOWN:`,
		`g_stopControl\.compare_exchange_strong\(none, static_cast<uint32_t>\(control\)\);`,
		`if \(g_stopEvent\) ::SetEvent\(g_stopEvent\);`)
	stop := DefinitionBody(t, "main.cpp", main, "bool StopIsSystemStop() {")
	quitRequireSequence(t, "StopIsSystemStop", stop,
		`facts\.control = g_stopControl\.load\(\);`,
		`facts\.sessionShuttingDown = ::GetSystemMetrics\(SM_SHUTTINGDOWN\) != 0;`,
		`facts\.installerRunning = InstallerRunning\(\);`,
		`servicestop::InputsFor\(facts\);`,
		`urnet::serviceStopIsSystemStop\(`,
		`inputs\.stopRequested, inputs\.systemShuttingDown, inputs\.restarting, inputs\.updating\);`,
		`return systemStop;`)
	installer := DefinitionBody(t, "main.cpp", main, "bool InstallerRunning() {")
	quitRequireSequence(t, "InstallerRunning", installer,
		`::OpenMutexW\(SYNCHRONIZE, FALSE, servicestop::kInstallerMutexName\);`,
		`return true;`, `return ::GetLastError\(\) != ERROR_FILE_NOT_FOUND;`)
	run := DefinitionBody(t, "main.cpp", main, "void Run() {")
	// a clock check wakes the wait too, and only the stop ends it
	wait := DefinitionBody(t, "main.cpp", main, "void WaitForStop(ControlServer& server) {")
	quitRequireSequence(t, "WaitForStop", wait, `const HANDLE events\[\] = \{g_stopEvent, g_clockEvent\};`,
		`if \(woke != WAIT_OBJECT_0 \+ 1 && woke != WAIT_TIMEOUT\) return;`)
	quitRequireSequence(t, "Run", run, `WaitForStop\(server\);`,
		`const bool systemStop = StopIsSystemStop\(\);`, `server\.Stop\(systemStop\);`)
	// the console's ^C is no service manager control
	if n := strings.Count(main, "StopIsSystemStop()"); n != 2 {
		t.Errorf("StopIsSystemStop is defined or called %d times, want its definition and Run's call", n)
	}
	ProvideRequire(t, "main.cpp", main,
		"static_assert(servicestop::kControlStop == SERVICE_CONTROL_STOP);",
		"static_assert(servicestop::kControlShutdown == SERVICE_CONTROL_SHUTDOWN);",
		"static_assert(servicestop::kControlPreshutdown == SERVICE_CONTROL_PRESHUTDOWN);")

	control := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	serverStop := DefinitionBody(t, "ControlServer.cpp", control, "void ControlServer::Stop(bool systemStop)")
	quitRequireSequence(t, "ControlServer::Stop", serverStop, `tunnel_\.StopStatePushes\(\);`,
		`if \(systemStop\) \{`, `tunnel_\.SystemStop\(\);`, `tunnel_\.Stop\(\);`)
}

// The controller's system stop suspends the switch before the teardown, which
// then lifts both floors; the stop is kept so that no start of the service
// arms again until the user connects or signs out; every floor decision reads
// the switch through the suspension.
func TestServiceSystemStopSuspendsTheKillSwitchUntilTheUserConnects(t *testing.T) {
	source := squeezeCalls(tunnelControllerSource(t))
	systemStop := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::SystemStop() {")
	quitRequireSequence(t, "SystemStop", systemStop, `systemStopped_\.store\(true\);`,
		`PersistSystemStop\(true\);`, `StopWith\(false\);`,
		`lastStopReason_\.store\(kStopReasonSystemStop\);`)
	restore := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::RestoreKillSwitchFloor() {")
	quitRequireSequence(t, "RestoreKillSwitchFloor", restore, `killSwitch_\.store\(on\);`,
		`systemStopped_\.store\(PersistedSystemStop\(\)\);`, `if \(!KillSwitchInForce\(\)\) \{`,
		`wfp_\.RemovePersistentFloor\(\);`, `return;`, `ApplyWfpLocked\(WfpState::Armed\)`)
	start := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	quitRequireSequence(t, "StartLocked", start, `PersistKillSwitch\(config\.kill_switch\);`,
		`if \(systemStopped_\.exchange\(false\)\) \{`, `PersistSystemStop\(false\);`,
		`TakeProviderDeviceLocked\(config\);`)
	logout := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::Logout(")
	quitRequireSequence(t, "Logout", logout, `PersistKillSwitch\(false\);`, `systemStopped_\.store\(false\);`,
		`PersistSystemStop\(false\);`, `StopLocked\(`)
	kill := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::SetKillSwitch(bool on) {")
	quitRequireSequence(t, "SetKillSwitch", kill, `PersistKillSwitch\(on\);`,
		`if \(systemStopped_\.load\(\)\) \{[^}]*SyncPersistentFloorLocked\(\);\s*return true;\s*\}`,
		`if \(!on && !captured && heldForReconnect_\.load\(\)\) \{`)
	compose := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::ComposeStatusLocked() {")
	ProvideRequire(t, "ComposeStatusLocked", compose, "s.system_stopped = systemStopped_.load();")

	// every floor decision reads the switch through the suspension
	for _, signature := range []string{
		"void TunnelController::SyncPersistentFloorLocked() {",
		"void TunnelController::DropFirewallOnEscape(const char* who) {",
		"void TunnelController::RevertMachineStateLocked(",
		"bool TunnelController::ReleaseOrphanedHold() {",
	} {
		body := DefinitionBody(t, "TunnelController.cpp", source, signature)
		ProvideRequire(t, signature, body, "KillSwitchInForce()")
		requireNone(t, signature, body, "killSwitch_.load()")
	}
	header := StripComments(ReadServiceSource(t, "TunnelController.h"))
	ProvideRequire(t, "TunnelController.h", header,
		"return urnw::KillSwitchInForce(killSwitch_.load(), systemStopped_.load());")
	policy := StripComments(ReadServiceSource(t, "TeardownPolicy.h"))
	ProvideRequire(t, "TeardownPolicy.h", policy, "return killSwitchOn && !systemStopped;")

	// the startup sweep purges the floor a system stop left, and the ways out
	// of the kept switch clear the stop too
	main := squeezeCalls(StripComments(ReadServiceSource(t, "main.cpp")))
	prior := DefinitionBody(t, "main.cpp", main, "void ReportAndClearPriorState(bool observeOnly) {")
	quitRequireSequence(t, "ReportAndClearPriorState", prior,
		`TunnelController::PersistedKillSwitch\(\) &&`, `!TunnelController::PersistedSystemStop\(\);`,
		`WfpPolicy::SweepOrphanedObjects\(!observeOnly, keepFloor\);`)
	for _, signature := range []string{"int PurgeFirewall() {", "int RevertNetwork(bool force) {"} {
		body := DefinitionBody(t, "main.cpp", main, signature)
		ProvideRequireOrder(t, signature, body, "TunnelController::PersistKillSwitch(false);",
			"TunnelController::PersistSystemStop(false);")
	}
	verdict := StripComments(ReadServiceSource(t, "DeadTunnelVerdict.h"))
	ProvideRequire(t, "DeadTunnelVerdict.h", verdict, `kStopReasonSystemStop = "system_stop";`)
}

// The status carries the system stop, and the app shows the system stop notice
// in the kill switch notice's place by the sdk's rule (the connect page's pill
// stack), hiding the kill switch's words, with the store's keys tagged windows.
func TestServiceSystemStopNoticeInTheApp(t *testing.T) {
	protocol := StripComments(readCommonSource(t, "Protocol.h"))
	ProvideRequire(t, "Protocol.h", protocol, "bool system_stopped = false;",
		`{"system_stopped", v.system_stopped},`, `get("system_stopped", v.system_stopped);`)

	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	adopt := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::AdoptServiceFacts(const proto::TunnelStatus& st) {")
	quitRequireSequence(t, "SdkHost::AdoptServiceFacts", adopt, `0 < st\.protocol_version &&`,
		`lastServiceSystemStopped_\.exchange\(st\.system_stopped\) != st\.system_stopped`,
		`handler = onServiceSystemStopped_;`, `if \(handler\) handler\(st\.system_stopped\);`)

	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	build := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::BuildPillStack() {")
	quitRequireSequence(t, "ConnectPage::BuildPillStack", build,
		`Sdk\(\)\.SetServiceSystemStoppedHandler\(`,
		`page\.systemStopped_ = systemStopped;\s*page\.ApplyPillStack\(\);`,
		`systemStopped_ = Sdk\(\)\.ServiceSystemStopped\(\);\s*killSwitchOn_ = Sdk\(\)\.StoredKillSwitch\(\);\s*ApplyPillStack\(\);`)
	// the pill stack (owner, 2026-12-21) applies both rules, the system stop
	// hiding the kill switch's words, and names windows' words for it
	apply := DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ApplyPillStack() {")
	quitRequireSequence(t, "ConnectPage::ApplyPillStack", apply,
		`state\.Platform = urnet::SplitPlatformWindows;`,
		`state\.KillSwitch = killSwitchOn_;`,
		`state\.SystemStopped = systemStopped_;`,
		`urnet::connectPillStackFor\(state\)`,
		`pillstack::RowsFor\(pills, w_\.RegionPromptBar\(\)\.IsOpen\(\)\)`)
	presentation := StripComments(ReadAppSource(t, "ConnectPillStackPresentation.h"))
	quitRequireSequence(t, "ConnectPillStackPresentation.h kLabelKeys", presentation,
		`inline constexpr const char\* kLabelKeys\[\] = \{`, `"system_stop_notice_outside_app",`)
	quitRequireSequence(t, "ConnectPillStackPresentation.h kAccessibilityKeys", presentation,
		`inline constexpr const char\* kAccessibilityKeys\[\] = \{`, `"system_stop_notice_outside_app_accessibility",`)

	keys, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"system_stop_notice_outside_app", "system_stop_notice_outside_app_accessibility"} {
		if !strings.Contains(string(keys), "\n"+key+"\n") {
			t.Errorf("windows-keys.txt does not tag %s windows", key)
		}
	}
}
