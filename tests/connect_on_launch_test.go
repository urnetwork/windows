// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// "Connect automatically when the app starts": off until the user turns it on,
// and then the one exception to "the tunnel starts only on an explicit Connect
// gesture" (SdkHost.cpp, D8). When a launch connects is App/ConnectOnLaunch.h,
// which runs here on any host; that the launch goes the Connect button's way and
// that the gate itself is unchanged is read from the sources.

func TestConnectOnLaunch(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("connect on launch tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "connect-on-launch-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "connect-on-launch-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build connect on launch tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("connect on launch: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// One place presses Connect for the user, through the button's gate, so the
// balance check, the connecting state and the failure's notice come with it.
func TestConnectOnLaunchIsAPressOfConnect(t *testing.T) {
	t.Parallel()
	controller := appControllerSource(t)
	signOutRequireInOrder(t, "AppController::OnSessionLookedFor",
		DefinitionBody(t, "AppController.cpp", controller, "void AppController::OnSessionLookedFor(bool sessionRuns) {"),
		regexp.QuoteMeta("if (!connectOnLaunch_.Answered(sessionRuns, CountingMillis()) || !sdk_.IsLoggedIn()) return;"),
		regexp.QuoteMeta("sdk_.ConnectOnLaunch();"))
	if strings.Count(controller, "connectOnLaunch_.Launched(") != 1 {
		t.Error("AppController.cpp must tell the launch once, in Start")
	}
	start := DefinitionBody(t, "AppController.cpp", controller, "void AppController::Start() {")
	signOutRequireInOrder(t, "AppController::Start", start,
		regexp.QuoteMeta("sdk_.SetSessionLookedForHandler("),
		regexp.QuoteMeta("connectsOnLaunch_ = LoadAppPrefs().value(kConnectOnLaunchPrefKey, false);"),
		regexp.QuoteMeta("sdk_.Initialize()"),
		regexp.QuoteMeta("connectOnLaunch_.Launched("))
	// the person's own connect or disconnect, a wait for the balance and a
	// sign-out each settle it
	ProvideRequire(t, "AppController::OnTapRecorded",
		DefinitionBody(t, "AppController.cpp", controller, "void AppController::OnTapRecorded("),
		"connectOnLaunch_.Cancel();")
	ProvideRequire(t, "AppController::Start", start, "connectOnLaunch_.Cancel();")
	ProvideRequire(t, "AppController::OnAuthState",
		DefinitionBody(t, "AppController.cpp", controller, "void AppController::OnAuthState("),
		"if (state == AuthState::LoggedOut) connectOnLaunch_.Cancel();")
	// switching it on is the next launch's
	quitForbid(t, "AppController::SetConnectsOnLaunch",
		DefinitionBody(t, "AppController.cpp", controller, "void AppController::SetConnectsOnLaunch(bool on) {"),
		"the switch connects nothing now", "Connect(", "ConnectSelected(", "ConnectBestAvailable(", "ConnectOnLaunch(", "connectOnLaunch_.")
}

// The switch's note says "your selected provider". A launch has no session and so
// no selection: what the user connected to last is the sdk's to keep, and is read
// once the session stands.
func TestConnectOnLaunchGoesToTheLocationChosenLast(t *testing.T) {
	t.Parallel()
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	entry := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ConnectOnLaunch() {")
	signOutRequireInOrder(t, "SdkHost::ConnectOnLaunch", entry,
		regexp.QuoteMeta(`AdmitStartConnect(urnet::ConnectGestureConnectButton, "connect (launch)",`)+`\s*`+
			regexp.QuoteMeta("[this] { ConnectOnLaunch(); })"),
		regexp.QuoteMeta("r.kind = ConnectKind::Selected;"),
		regexp.QuoteMeta("RequestSession(std::move(r));"))
	quitForbid(t, "SdkHost::ConnectOnLaunch", entry, "it would forget the choice", "BestAvailable")
	signOutRequireInOrder(t, "SdkHost::ConnectLocked",
		DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ConnectLocked("),
		regexp.QuoteMeta("selected = connectVc_->getSelectedLocation();"),
		regexp.QuoteMeta("selected = device_->getConnectLocation();"),
		regexp.QuoteMeta("if (!selected && localState_) selected = localState_->getDefaultLocation();"),
		regexp.QuoteMeta("if (IsBestAvailableSelected(selected)) {"))
}

// The gate stays: a pass that only looks for a session starts none, whatever the
// setting, and the host does not know the setting at all.
func TestConnectOnLaunchLeavesTheGateAlone(t *testing.T) {
	t.Parallel()
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	signOutRequireInOrder(t, "SdkHost::BootstrapSession",
		DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {"),
		regexp.QuoteMeta("if (attachOnly && !reattaching) {"),
		regexp.QuoteMeta("bootstrapDeclined_ = true;"),
		regexp.QuoteMeta("return false;"))
	worker := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SessionWorkerLoop() {")
	signOutRequireInOrder(t, "SdkHost::SessionWorkerLoop", worker,
		regexp.QuoteMeta("std::optional<bool> sessionRuns;"),
		regexp.QuoteMeta("const bool attachOnly = g == gesture::Gesture::EnsureSession;"),
		regexp.QuoteMeta("if (req.kind == ConnectKind::None) sessionRuns = true;"),
		regexp.QuoteMeta("} else if (bootstrapDeclined_) {"),
		regexp.QuoteMeta("if (req.kind == ConnectKind::None) sessionRuns = false;"),
		// told outside mutex_, once the pass has settled
		regexp.QuoteMeta("gestureInFlight_ = 0;"),
		regexp.QuoteMeta("if (sessionRuns && onSessionLookedFor_) onSessionLookedFor_(*sessionRuns);"))
	quitForbid(t, "SdkHost.cpp", host, "the launch's connect is the controller's", "connect_on_launch", "ConnectsOnLaunch")
}

// Settings > General: a switch under launch on system startup, off by default,
// with the note that says it changes the next launch.
func TestConnectOnLaunchTheSettingsToggle(t *testing.T) {
	t.Parallel()
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	signOutRequireInOrder(t, "SettingsPage::BuildGeneralSection",
		DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {"),
		regexp.QuoteMeta(`launchAtStartup_ = ToggleRow(`),
		regexp.QuoteMeta(`connectOnLaunch_ = ToggleRow(card, Loc("conn_connect_on_launch"), Loc("conn_connect_on_launch_note"));`),
		regexp.QuoteMeta("ApplyConnectOnLaunch();"),
		regexp.QuoteMeta("if (applyingConnectOnLaunch_) return;"),
		regexp.QuoteMeta("urnw::pages::SetConnectsOnLaunch(connectOnLaunch_.IsOn());"))
	ProvideRequire(t, "AppController.h", StripComments(ReadAppSource(t, "AppController.h")),
		"bool connectsOnLaunch_ = false;")
}
