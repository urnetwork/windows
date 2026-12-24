// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// What the tray says about the connection (App/TrayConnectionState.h) as a C++
// spec, with negative controls that rewrite a copy of the header, and the
// tray's use of it in AppController and TrayIcon, read with comments blanked.

// Compile the spec (app/tools/tray-connection-state-tests.cpp) against a copy
// of TrayConnectionState.h; `mutate`, when set, rewrites the copy.
func trayStateTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("tray state tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "TrayConnectionState.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production TrayConnectionState.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "TrayConnectionState.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "tray-connection-state-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		"-I"+filepath.Join(root, "app", "src", "Common"),
		filepath.Join(root, "app", "tools", "tray-connection-state-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build tray state tests: %v\n%s", err, output)
	}
	return program
}

// Run the spec against a rewritten copy of the header and require that it
// fails, naming each of wants.
func requireTrayStateFailure(t *testing.T, mutate func(string) string, wants ...string) {
	t.Helper()
	program := trayStateTestProgram(t, mutate)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil {
		t.Fatalf("negative control was not detected:\n%s", output)
	}
	for _, want := range wants {
		if !strings.Contains(string(output), want) {
			t.Errorf("negative control did not fail %q:\n%s", want, output)
		}
	}
}

// The source with the one occurrence of old rewritten; the control fails when
// the header no longer has exactly one.
func replaceTrayStateOnce(t *testing.T, source, old, replacement string) string {
	t.Helper()
	if strings.Count(source, old) != 1 {
		t.Fatalf("TrayConnectionState.h no longer has exactly one %q; update this control", old)
	}
	return strings.Replace(source, old, replacement, 1)
}

// Execute the spec: Connected only with the tunnel up, a connect in progress
// reads connecting, a failed start says couldn't connect, the tunnel-down lines
// keep their order, and no action is offered without a status.
func TestTrayConnectionState(t *testing.T) {
	t.Parallel()
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="TrayConnectionState.h" />`) {
		t.Error("App.vcxproj does not list TrayConnectionState.h")
	}
	program := trayStateTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("tray state: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The tray as it decided before this header, rebuilt over the same facts: every
// status but the tunnel up's from the #41 lines (a connect in progress read as
// the app name alone, or as blocked), no "Couldn't connect" for a failed start,
// an empty wfp state read as a policy in force, and Connect or Disconnect
// offered with no status at all.
func TestTrayConnectionStateRejectsThePreviousMapping(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		start := strings.Index(source, "inline constexpr View Decide(const Facts& facts) {")
		end := strings.Index(source, "// The menu's item: none without a status to act on.")
		if start < 0 || end < start {
			t.Fatal("TrayConnectionState.h no longer has Decide before ActionFor; update this control")
		}
		previous := `inline constexpr View Decide(const Facts& facts) {
  View view;
  const health::State shown = facts.health.value_or(health::State::Connected);
  const bool connected = facts.statusKnown && facts.tunnel == Tunnel::Up;
  view.connectedIcon = connected && shown == health::State::Connected;
  if (!connected && facts.statusKnown) {
    if (facts.routesInstalled) {
      view.status = Status::Disconnecting;
      return view;
    }
    if (facts.wfpState == "armed") {
      view.status = Status::BlockedKillSwitch;
      return view;
    }
    if (facts.wfpState != "off") {
      view.status = Status::BlockedNoTunnel;
      return view;
    }
    if (facts.failsafeStop) {
      view.status = Status::FailsafeStopped;
      return view;
    }
  }
  if (connected) {
    switch (shown) {
      case health::State::Connected: view.status = Status::Connected; break;
      case health::State::Evaluating: view.status = Status::FindingProviders; break;
      case health::State::Degraded: view.status = Status::Degraded; break;
      case health::State::Connecting: view.status = Status::Connecting; break;
      case health::State::Failed: view.status = Status::Failed; break;
      default: break;
    }
  }
  return view;
}

`
		source = source[:start] + previous + source[end:]
		return replaceTrayStateOnce(t, source,
			"  if (!facts.signedIn || !facts.statusKnown) return Action::None;\n", "")
	},
		"FAIL a connect in progress reads connecting",
		"FAIL a failed start says couldn't connect",
		"FAIL the tunnel-down lines keep their order",
		"FAIL no action without a status",
		"no action without a status: signed out",
		"no action without a status: signed in, no status")
}

// Read a connect in progress through the tunnel-down lines and it is named idle
// or blocked again.
func TestTrayConnectionStateRejectsAConnectReadAsTunnelDown(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source,
			"  if (facts.tunnel == Tunnel::Starting || facts.connectHeld) {\n",
			"  if (false) {\n")
	}, "FAIL a connect in progress reads connecting")
}

// Read a connect in progress as the tunnel up and it claims Connected, and the
// connected icon, before there is a tunnel.
func TestTrayConnectionStateRejectsConnectedBeforeTheTunnel(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source, "  if (facts.tunnel == Tunnel::Up) {\n",
			"  if (facts.tunnel == Tunnel::Up || facts.tunnel == Tunnel::Starting) {\n")
	}, "FAIL connected needs the tunnel up", "connected only with the tunnel up: tunnel starting")
}

// Without the SDK's no post-quantum exits notice in its place, a start in
// progress said "Connecting" for as long as the connect page said the notice.
func TestTrayConnectionStateRejectsConnectingOverNoPostQuantumExits(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source,
			"    if (facts.postQuantumUnavailable && !facts.connectHeld) {\n      view.status = Status::PostQuantumUnavailable;\n    }\n",
			"")
	}, "FAIL no post-quantum exits replaces the attempt", "no post-quantum exits over a start in progress")
}

// A failed start with nothing else to say read as the app name alone.
func TestTrayConnectionStateRejectsAFailedStartReadAsIdle(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source,
			"  } else if (facts.tunnel == Tunnel::Failed) {\n    view.status = Status::Failed;\n", "")
	}, "FAIL a failed start says couldn't connect")
}

// Signed out, the menu's Connect reached a bootstrap that declines it.
func TestTrayConnectionStateRejectsAnActionWhileSignedOut(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source, "  if (!facts.signedIn || !facts.statusKnown) return Action::None;\n",
			"  if (!facts.statusKnown) return Action::None;\n")
	}, "FAIL no action without a status", "no action without a status: signed out, a status")
}

// The routes still installed come before the armed kill switch: the reverse
// called a machine with no internet "Blocked (kill switch on)" with the kill
// switch off, the owner's bug A.
func TestTrayConnectionStateRejectsTheKillSwitchBeforeTheRoutes(t *testing.T) {
	t.Parallel()
	requireTrayStateFailure(t, func(source string) string {
		return replaceTrayStateOnce(t, source, `  if (facts.routesInstalled) {
    view.status = Status::Disconnecting;
  } else if (facts.wfpState == "armed") {
    view.status = Status::BlockedKillSwitch;
  }`, `  if (facts.wfpState == "armed") {
    view.status = Status::BlockedKillSwitch;
  } else if (facts.routesInstalled) {
    view.status = Status::Disconnecting;
  }`)
	}, "FAIL the tunnel-down lines keep their order", "routes still installed come first")
}

// The spec folds a stand-in for proto::TunnelState by its enumerators' names:
// they must be exactly Protocol.h's, so a new state fails here until the tray
// decides what it says.
func TestTrayConnectionStateFoldsEveryServiceState(t *testing.T) {
	protocol := StripComments(readCommonSource(t, "Protocol.h"))
	match := regexp.MustCompile(`enum class TunnelState \{([^}]*)\}`).FindStringSubmatch(protocol)
	if match == nil {
		t.Fatal("Protocol.h no longer declares enum class TunnelState; update this contract")
	}
	names := func(body string) []string {
		var out []string
		for _, part := range strings.Split(body, ",") {
			if name := strings.TrimSpace(part); name != "" {
				out = append(out, name)
			}
		}
		sort.Strings(out)
		return out
	}
	spec, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "tools", "tray-connection-state-tests.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	standIn := regexp.MustCompile(`enum class StandInTunnelState \{([^}]*)\}`).FindStringSubmatch(string(spec))
	if standIn == nil {
		t.Fatal("the spec no longer declares StandInTunnelState; update this contract")
	}
	if got, want := strings.Join(names(standIn[1]), ","), strings.Join(names(match[1]), ","); got != want {
		t.Errorf("the spec folds the states %s, Protocol.h has %s", got, want)
	}
	for _, name := range names(match[1]) {
		if !strings.Contains(string(spec), "StandInTunnelState::"+name+",") {
			t.Errorf("the spec does not fold the service state %s", name)
		}
	}
}

// The text of the first `case <status>:` in body through its break.
func trayStatusCase(t *testing.T, body, status string) string {
	t.Helper()
	opener := "case tray::Status::" + status + ":"
	start := strings.Index(body, opener)
	if start < 0 {
		t.Fatalf("AppController::UpdateTray has no %s; update this contract", opener)
	}
	end := strings.Index(body[start:], "break;")
	if end < 0 {
		t.Fatalf("AppController::UpdateTray: %s has no break", opener)
	}
	return body[start : start+end]
}

// AppController decides the tray's status, icon and menu item through the
// header, from the sign-in, the service's last status and the last stats
// push's health, and names each status with the connect page's or the tray's
// own string; TrayIcon offers the item only when the decision has one.
func TestTrayConnectionStateWiring(t *testing.T) {
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	update := DefinitionBody(t, "AppController.cpp", app, "void AppController::UpdateTray()")
	quitRequireSequence(t, "AppController::UpdateTray", update,
		regexp.QuoteMeta("const tray::View view = tray::Decide(CurrentTrayFacts());"),
		regexp.QuoteMeta("tray_.SetState(view.connectedIcon ? TrayState::NoProvideConnect"),
		regexp.QuoteMeta("switch (view.status) {"),
		regexp.QuoteMeta("tray_.SetTooltip(tip);"))
	quitForbid(t, "AppController::UpdateTray", update,
		"the decision reads the status; a second reading here can disagree with it",
		"lastTunnelStatus_", "connected_", "trayHealth_")
	for status, id := range map[string]string{
		"Connected":              `Localized("connected")`,
		"FindingProviders":       `"conn_finding_providers"`,
		"Degraded":               `"conn_degraded"`,
		"Connecting":             `Localized("connecting_status_indicator")`,
		"Failed":                 `"conn_failed"`,
		"PostQuantumUnavailable": `"post_quantum_no_exits"`,
		"Disconnecting":          `"conn_tray_disconnecting"`,
		"BlockedKillSwitch":      `"conn_tray_blocked_kill_switch"`,
		"BlockedNoTunnel":        `"conn_tray_blocked_no_tunnel"`,
		"FailsafeStopped":        `"conn_tray_failsafe_stopped"`,
	} {
		if !strings.Contains(trayStatusCase(t, update, status), id) {
			t.Errorf("AppController::UpdateTray: %s is not named %s", status, id)
		}
	}
	if strings.Contains(trayStatusCase(t, update, "None"), "status =") {
		t.Error("AppController::UpdateTray: no status must leave the app name alone")
	}

	facts := DefinitionBody(t, "AppController.cpp", app, "tray::Facts AppController::CurrentTrayFacts() const")
	for _, want := range []string{
		"facts.signedIn = authState_ == AuthState::LoggedIn && sdk_.IsLoggedIn();",
		"facts.statusKnown = lastTunnelStatus_.has_value();",
		"facts.tunnel = tray::TunnelOf(lastTunnelStatus_->state);",
		"facts.routesInstalled = lastTunnelStatus_->routes_installed;",
		"facts.wfpState = lastTunnelStatus_->wfp_state;",
		"facts.failsafeStop = proto::IsFailsafeStop(lastTunnelStatus_->stop_reason);",
		"facts.health = held ? held : trayHealth_;",
		"facts.actionIsDisconnect = gesture::ActionIsDisconnect(CurrentServiceFacts(), TrayHealth());",
		"facts.postQuantumUnavailable = trayPostQuantumUnavailable_;",
	} {
		if !strings.Contains(facts, want) {
			t.Errorf("AppController::CurrentTrayFacts: missing %s", want)
		}
	}

	toggle := quitSourceFrom(t, "AppController.cpp", app, "cb.onConnectToggle = [this] {", "cb.connectAction = ")
	quitRequireSequence(t, "the tray's connect toggle", toggle,
		regexp.QuoteMeta("const tray::Action action = tray::ActionFor(CurrentTrayFacts());"),
		regexp.QuoteMeta("if (action == tray::Action::None) return;"),
		regexp.QuoteMeta("if (action == tray::Action::Disconnect) {"),
		regexp.QuoteMeta("sdk_.Disconnect();"),
		regexp.QuoteMeta("sdk_.ConnectBestAvailable();"))
	if !strings.Contains(app, "cb.connectAction = [this] { return tray::ActionFor(CurrentTrayFacts()); };") {
		t.Error("AppController.cpp: the menu's item is not the tray decision's")
	}
	if strings.Contains(app, "cb.isConnected") {
		t.Error("AppController.cpp: the tray still labels its item by a bare connected flag")
	}

	trayHeader := StripComments(ReadAppSource(t, "TrayIcon.h"))
	if !strings.Contains(trayHeader, "std::function<tray::Action()> connectAction;") ||
		strings.Contains(trayHeader, "isConnected") {
		t.Error("TrayIcon.h: the menu's item must come from the tray decision's action")
	}
	trayIcon := StripComments(ReadAppSource(t, "TrayIcon.cpp"))
	menu := DefinitionBody(t, "TrayIcon.cpp", trayIcon, "void TrayIcon::ShowContextMenu(POINT pt)")
	quitRequireSequence(t, "TrayIcon::ShowContextMenu", menu,
		regexp.QuoteMeta("const tray::Action action = cb_.connectAction ? cb_.connectAction() : tray::Action::None;"),
		regexp.QuoteMeta("if (action != tray::Action::None) {"),
		regexp.QuoteMeta("::AppendMenuW(menu, MF_STRING, kMenuConnect,"),
		regexp.QuoteMeta(`Localized(action == tray::Action::Disconnect ? "disconnect" : "connect")`))
}

// The tray had the no post-quantum exits notice only from the connect view
// controller, which a hidden window closes, so hidden it said Connecting, or
// the location's Connected, over a location with none. The device's notice
// reaches it now: SdkHost keeps it from the device's listener, registered for
// the session before the first sync and asking for a stats push on each
// change, and ReadStats carries it when no controller is open (the page stays
// on the controller's), where it turns the location's Connected into
// connecting; the teardown ends it, and AppController holds it across the live
// session's transitions.
func TestTrayPostQuantumNoticeWhileHidden(t *testing.T) {
	host := SdkHostSource(t)
	bootstrap := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(")
	quitRequireSequence(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("subs_.push_back(device_->addPostQuantumUnavailableChangeListener("),
		regexp.QuoteMeta("if (generation != devicePostQuantumGeneration_) return;"),
		regexp.QuoteMeta("devicePostQuantumUnavailable_ = std::move(notice);"),
		regexp.QuoteMeta("RepublishStats();"),
		regexp.QuoteMeta("device_->setRpcServer(clientPem, serverCertPem, hostPort);"))
	requireNone(t, "SdkHost.cpp", host,
		"presentationSubs_.push_back(device_->addPostQuantumUnavailableChangeListener")

	read := functionBody(host, "LiveStats SdkHost::ReadStats(")
	quitRequireSequence(t, "SdkHost::ReadStats", read,
		regexp.QuoteMeta("if (auto notice = connectVc_->getPostQuantumUnavailable()) {"),
		`\} else if \(device_ && serviceUp\) \{`,
		regexp.QuoteMeta("if (devicePostQuantumUnavailable_) {"),
		regexp.QuoteMeta(`s.connectionStatus = "RPC_ONLY";`),
		regexp.QuoteMeta("s.health = healthTracker_.Update(hs);"),
		regexp.QuoteMeta("if (!hs.displayKnown && s.postQuantumUnavailable && s.health == health::State::Connected) {"),
		regexp.QuoteMeta("s.health = health::State::Connecting;"))
	teardown := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel, bool hold) {")
	ProvideRequireOrder(t, "SdkHost::TeardownSessionLocked", teardown,
		"devicePostQuantumGeneration_ = 0;", "if (device_) { device_->close(); device_.reset(); }")

	tunnel := DefinitionBody(t, "AppController.cpp", appControllerSource(t),
		"void AppController::OnTunnelState(const proto::TunnelStatus& status) {")
	quitRequireSequence(t, "AppController::OnTunnelState", tunnel,
		regexp.QuoteMeta("if (!(connected_ && isUp)) trayHealth_.reset();"),
		regexp.QuoteMeta("if (!proto::IsSessionLive(status.state)) {"),
		regexp.QuoteMeta("trayPostQuantumUnavailable_ = false;"),
		regexp.QuoteMeta("UpdateTray();"))
}

// Explorer restarted takes every icon down, and AddIcon puts this one back: with
// the tooltip it had, not the app's name alone until the next change.
func TestTrayTooltipSurvivesAnExplorerRestart(t *testing.T) {
	source := StripComments(ReadAppSource(t, "TrayIcon.cpp"))
	set := DefinitionBody(t, "TrayIcon.cpp", source, "void TrayIcon::SetTooltip(const std::wstring& tip) {")
	quitRequireSequence(t, "TrayIcon::SetTooltip", set,
		regexp.QuoteMeta("tip_ = tip;"),
		regexp.QuoteMeta("::Shell_NotifyIconW(NIM_MODIFY, &nid)"))
	add := DefinitionBody(t, "TrayIcon.cpp", source, "bool TrayIcon::AddIcon() {")
	quitRequireSequence(t, "TrayIcon::AddIcon", add,
		regexp.QuoteMeta(`wcsncpy_s(nid.szTip, (tip_.empty() ? Localized("app_name") : tip_).c_str(), _TRUNCATE);`),
		regexp.QuoteMeta("::Shell_NotifyIconW(NIM_ADD, &nid)"))
	wndProc := DefinitionBody(t, "TrayIcon.cpp", source, "LRESULT CALLBACK TrayIcon::WndProc(")
	quitRequireSequence(t, "TrayIcon::WndProc", wndProc,
		regexp.QuoteMeta("wmTaskbarCreated_"), regexp.QuoteMeta("AddIcon()"))
}
