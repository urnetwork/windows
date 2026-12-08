// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The connect screen's status and its main control are the sdk's (owner,
// 2026-12-08: "Fix now, through the SDK"; for Connected, "Extras for all
// apps"). This app said Connected at the first Added provider, kept its own
// 7 s degrade hold over the provider grid, and held its Disconnect disabled
// for the first 8 s of every CONNECTING (DecideConnectButton's watchdog),
// where android, apple and linux keep it live. These pin that it draws the
// sdk's display state and asks the sdk's main-control rule, and that no copy
// of the Connected rule, the hold or the watchdog is left.

// ReadStats carries the presented controller's display state into the
// tracker, clears it with the rpc-only and service-down clamps, and the
// controller's snapshot listener pushes the hold's end, which no status or
// grid event does.
func TestConnectDisplayStateIsTheSdks(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	read := functionBody(host, "LiveStats SdkHost::ReadStats(")
	quitRequireSequence(t, "SdkHost::ReadStats", read,
		regexp.QuoteMeta("if (auto snapshot = connectVc_->getSnapshot()) s.displayState = snapshot->DisplayState;"),
		`s\.connectionStatus = "RPC_ONLY";\s*s\.displayState\.clear\(\);`,
		`s\.connectionStatus = "SERVICE_DOWN";\s*s\.displayState\.clear\(\);`,
		regexp.QuoteMeta("hs.displayKnown = !s.rpcOnly && connectVc_.has_value() && hs.serviceConnected;"),
		regexp.QuoteMeta("hs.display = health::FromDisplayState(s.displayState);"),
		regexp.QuoteMeta("s.health = healthTracker_.Update(hs);"))
	requireNone(t, "SdkHost::ReadStats", read,
		"CellProven", "CellOccupiesWindow", "provenProviderCount", "ReevalAtMillis", "healthReevalAtMillis")
	subscribe := functionBody(host, "void SdkHost::SubscribeStats(")
	quitRequireSequence(t, "SdkHost::SubscribeStats", subscribe,
		regexp.QuoteMeta("connectVc_->addConnectionStatusListener(pub)"),
		`connectVc_->addSnapshotListener\(\[this\]\(std::optional<urnet::ConnectSnapshot>\) \{ PublishStats\(\); \}\)`)

	// the shared state names the sdk's display states and keeps no Connected
	// rule, hold or clock of its own
	health := stripComments(readCommonSource(t, "ConnectionHealth.h"))
	quitRequireSequence(t, "ConnectionHealth.h", health,
		regexp.QuoteMeta(`inline constexpr State FromDisplayState(std::string_view display) {`),
		regexp.QuoteMeta(`if (display == "CONNECTED") return State::Connected;`),
		regexp.QuoteMeta(`if (display == "FINDING_PROVIDERS") return State::Evaluating;`),
		regexp.QuoteMeta(`if (display == "DEGRADED") return State::Degraded;`),
		regexp.QuoteMeta(`if (display == "FAILED") return State::Failed;`),
		regexp.QuoteMeta(`if (in.displayKnown) {`),
		regexp.QuoteMeta(`return state_ = in.display;`))
	requireNone(t, "ConnectionHealth.h", health,
		"kDegradeHoldMillis", "provenLostAtMillis_", "ReevalAtMillis", "CellProven", "provenCount",
		"gridKnown", "nowMillis")
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	requireNone(t, "ConnectPage.cpp", page, "healthReevalAtMillis_")
}

// The connect button, the hero and a press all read the sdk's main-control
// rule, asked with this page's failed state, the gesture predicate and the
// balance states, so a Disconnect is taken at once while a connection is
// still being made; the 8 s watchdog and DecideConnectButton are gone.
func TestConnectMainControlIsTheSdksRule(t *testing.T) {
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	control := functionBody(page, "urnet::ConnectMainControl ConnectPage::MainControl() const")
	quitRequireSequence(t, "ConnectPage::MainControl", control,
		regexp.QuoteMeta("urnet::connectMainControlFor(RenderHealth() == urnw::health::State::Failed,"),
		regexp.QuoteMeta("ConnectActionIsDisconnect(),"),
		regexp.QuoteMeta("w_.outOfBalance() || w_.balanceExhausted(),"),
		regexp.QuoteMeta("w_.balanceConfirming())"))
	status := functionBody(page, "void ConnectPage::ApplyConnectStatus()")
	quitRequireSequence(t, "ConnectPage::ApplyConnectStatus", status,
		regexp.QuoteMeta("const urnet::ConnectMainControl control = MainControl();"),
		regexp.QuoteMeta(`const bool failedAction = control.Action == "RETRY";`),
		regexp.QuoteMeta(`const bool disconnectAction = control.Action == "DISCONNECT";`),
		regexp.QuoteMeta("w_.ConnectButton().IsEnabled(control.Enabled);"),
		regexp.QuoteMeta("w_.ConnectHero().IsEnabled(control.Enabled);"))
	toggle := functionBody(page, "void ConnectPage::OnConnectToggle(")
	quitRequireSequence(t, "ConnectPage::OnConnectToggle", toggle,
		regexp.QuoteMeta("const urnet::ConnectMainControl control = MainControl();"),
		regexp.QuoteMeta(`if (control.Action == "DISCONNECT") {`),
		regexp.QuoteMeta("Sdk().Disconnect();"))
	requireNone(t, "ConnectPage.cpp", page,
		"kConnectWatchdog", "connectWatchdogFired_", "connectingSince_", "DecideConnectButton")
	requireNone(t, "ConnectPage.h", stripComments(readAppSource(t, "ConnectPage.h")),
		"connectWatchdogFired_", "connectingSince_")
	requireNone(t, "BalanceGate.h", stripComments(readCommonSource(t, "BalanceGate.h")),
		"DecideConnectButton", "watchdogFired", "ConnectButtonAction")
}

// The status row's processing line and its dot's tone are the sdk's (owner,
// 2026-12-08: every app shows the same "Processing subscription balance..."
// while a purchase is confirmed, and degraded takes the failure colour as
// failed does): the page asks urnet::connectStatusNoticeFor and
// urnet::connectDotToneFor with the state it renders, colours each tone, and
// keeps its own colours only for this platform's states.
func TestConnectStatusNoticeAndDotToneAreTheSdks(t *testing.T) {
	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	status := functionBody(page, "void ConnectPage::ApplyConnectStatus()")
	quitRequireSequence(t, "ConnectPage::ApplyConnectStatus", status,
		regexp.QuoteMeta("const std::string statusNotice = urnet::connectStatusNoticeFor(processing);"),
		regexp.QuoteMeta("const bool processingLine = statusNotice == urnet::ConnectStatusNoticeProcessing;"),
		`const urnw::colors::ThemeColor toneDot = DotForTone\(urnet::connectDotToneFor\(\s*std::string\(urnw::health::ToDisplayState\(render\)\), statusNotice\)\);`,
		`case Health::Connected:[^}]*?dot = toneDot;`,
		`case Health::Evaluating:[^}]*?dot = toneDot;`,
		`case Health::Degraded:[^}]*?dot = toneDot;`,
		`case Health::Connecting:[^}]*?dot = toneDot;`,
		`case Health::Failed:[^}]*?dot = toneDot;`,
		`postQuantumUnavailable_ && render != Health::Connected && !processingLine;`,
		`if \(processingLine\) \{\s*text = Loc\("processing_subscription_balance"\);\s*dot = toneDot;`,
		`if \(processingLine\) \{\s*heroState = urnw::ConnectCanvas::State::Processing;`)
	// the state-to-colour table is gone: the only colours left in the status
	// switch are this platform's own states' (a capture still standing, the
	// kill switch's floor) and the post-quantum notice's
	switchBody := status[regexp.MustCompile(`switch \(render\) \{`).FindStringIndex(status)[0]:]
	switchBody = switchBody[:regexp.MustCompile(`const bool postQuantumNotice =`).FindStringIndex(switchBody)[0]]
	if n := regexp.MustCompile(`dot = urnw::colors::k`).FindAllStringIndex(switchBody, -1); len(n) != 2 {
		t.Errorf("the status switch sets %d colours of its own, expected 2 (the capture and the kill switch's floor)", len(n))
	}
	toneColours := functionBody(page, "urnw::colors::ThemeColor DotForTone(const std::string& tone)")
	quitRequireSequence(t, "DotForTone", toneColours,
		regexp.QuoteMeta("if (tone == urnet::ConnectDotToneConnected) return urnw::colors::kProviderGreen;"),
		regexp.QuoteMeta("if (tone == urnet::ConnectDotToneConnecting) return urnw::colors::kStatusConnecting;"),
		regexp.QuoteMeta("if (tone == urnet::ConnectDotToneFailure) return urnw::colors::kUrCoral;"),
		regexp.QuoteMeta("return urnw::colors::kStatusIdle;"))
	keys := readAppSource(t, "Strings/windows-keys.txt")
	if !regexp.MustCompile(`(?m)^processing_subscription_balance$`).MatchString(keys) {
		t.Error("processing_subscription_balance is not tagged windows")
	}
}
