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
