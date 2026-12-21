// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Connected apps hold traffic until a provider is available (owner rule,
// 2026-12-16; connect/CODESTYLE.md). The pure halves run on this host:
// tools/capture-readiness-tests.cpp (capture at Connect, the destination gate)
// and tools/dead-tunnel-verdict-tests.cpp (a hold and a reconnect for NoExit
// and NoInbound, a teardown only for a wedged sdk). The wiring around them needs
// Windows, the sdk and an elevated service, so it is read here with every
// comment blanked, so prose cannot satisfy a contract. The selftest
// (TestDeadTunnelHoldsConnectedTraffic, TestPreparingSession) and
// capture-native-tests (tools/capture-native-tests.md) cover the rest on a VM.

// The defect: StartLocked returned Preparing with no routes and waited for a
// proven provider before the capture, so the machine's traffic left on the
// ordinary route meanwhile, kill switch on or off. The capture now runs in
// StartLocked, past the rpc-only fence and before Preparing is reported; a
// failed capture is a failed start (the kill switch decides the gap); and the
// report of Up touches nothing on the machine.
// The gap before capture (check 5 on a VM, 2026-12-17: from Off a connection
// opened in the 0.3-0.6 s before the capture stage completed in the clear;
// owner 2026-12-18 "fix it"). A tunnel start puts CONNECTING in force before
// step 1/8, kill switch on or off: after the idempotent teardown that settles
// the previous session's floor, before anything that resolves or dials.
func TestHoldTrafficFromTheConnectRequest(t *testing.T) {
	source := tunnelControllerSource(t)
	start := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	entry := "if (StartEntryPolicyFor(rpcOnly, killSwitch_.load()) == StartEntryPolicy::Connecting) {"
	ProvideRequireOrder(t, "StartLocked", start, "StopLocked(", entry)
	ProvideRequireOrder(t, "StartLocked", start, entry, "if (!ApplyWfpLocked(WfpState::Connecting)) {")
	ProvideRequireOrder(t, "StartLocked", start, "if (!ApplyWfpLocked(WfpState::Connecting)) {", `step = "1/8 wintun";`)
	// the hold is no longer only for a policy already in force
	requireNone(t, "StartLocked", start, "if (!rpcOnly && wfp_.State() != WfpState::Off) {")
	header := StripComments(ReadServiceSource(t, "WfpPolicy.h"))
	ProvideRequire(t, "WfpPolicy.h", header,
		"return rpcOnly ? StartEntryPolicy::Untouched : StartEntryPolicy::Connecting;")
	// a failed start with the kill switch off lifts what the start put in force
	teardown := StripComments(ReadServiceSource(t, "TeardownPolicy.h"))
	ProvideRequire(t, "TeardownPolicy.h", teardown,
		"return policyInForce ? TeardownFloor::Lift : TeardownFloor::Leave;")
}

// The balance gate's wait (owner 2026-12-18, "Fix all closable"): the app's
// connect that waits on a stale balance read before start_tunnel holds the
// user's traffic meanwhile; admitted, the start takes the hold over; refused,
// it is given back, nothing new armed. The decisions are pure and pinned by
// the selftest (TestStartGateHold); this pins where they run.
func TestHoldTrafficWhileTheBalanceGateWaits(t *testing.T) {
	host := SdkHostSource(t)
	admit := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::AdmitStartConnect(")
	ProvideRequireOrder(t, "AdmitStartConnect", admit,
		"if (admission == urnet::ConnectAdmissionWaiting) {", "HoldForStartWait(what);")
	ProvideRequireOrder(t, "AdmitStartConnect", admit,
		"HoldForStartWait(what);", "*token = WaitForGate(what, std::move(again));")
	blocked := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::BlockedByBalance(")
	ProvideRequireOrder(t, "BlockedByBalance", blocked,
		`ReleaseStartWaitHold("refused by the balance gate");`, "if (startConnectUpgrade_)")
	answered := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::StartGateAnswered(")
	admitted := answered[strings.Index(answered, "if (admission == urnet::ConnectAdmissionAdmitted) {"):strings.Index(answered, "if (admission == urnet::ConnectAdmissionBlocked) {")]
	ProvideRequireOrder(t, "StartGateAnswered (admitted)", admitted, "startWaitHeld_ = false;", "RetryRefusedConnect(again);")
	requireNone(t, "StartGateAnswered (admitted)", admitted, "ReleaseStartWaitHold(")
	hold := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::HoldForStartWait(")
	ProvideRequire(t, "HoldForStartWait", hold, "PostWrite(", "service_.HoldStart()")
	release := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReleaseStartWaitHold(")
	ProvideRequire(t, "ReleaseStartWaitHold", release, "if (!startWaitHeld_) return;", "PostWrite(", "service_.ReleaseStartHold()")

	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	ProvideRequireOrder(t, "ControlServer::Handle", server,
		"} else if (type == proto::msg::kHoldStart) {", "reply.ok = tunnel_.HoldForStartGate();")
	ProvideRequireOrder(t, "ControlServer::Handle", server,
		"} else if (type == proto::msg::kReleaseStartHold) {", "reply.ok = tunnel_.ReleaseStartGateHold();")

	source := tunnelControllerSource(t)
	holdFn := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::HoldForStartGate() {")
	ProvideRequireOrder(t, "HoldForStartGate", holdFn,
		"if (!StartGateHolds(inProgress, heldForReconnect_.load(), rpcOnly)) {", "if (!ApplyWfpLocked(WfpState::Armed)) {")
	ProvideRequire(t, "HoldForStartGate", holdFn, "startGateEntry_ = wfp_.State();", "SetStartGateDeadline(SteadyMillis() + kStartGateHoldMillis);")
	releaseFn := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::ReleaseStartGateHoldLocked(const char* why) {")
	ProvideRequireOrder(t, "ReleaseStartGateHoldLocked", releaseFn,
		"switch (ReleaseOfRefusedStart(startGateEntryKillSwitch_, killSwitch_.load(),", "if (wfp_.State() != back) ApplyWfpLocked(back);")
	ProvideRequire(t, "ReleaseStartGateHoldLocked", releaseFn, "systemStopped_.load())) {")
	// admitted: the start takes the hold over across its opening teardown
	start := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", start, "startGateHandover_ = startGateHeld;", "StopLocked(")
	ProvideRequireOrder(t, "StartLocked", start, "StopLocked(", "startGateHandover_ = false;")
	revert := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::RevertMachineStateLocked(")
	ProvideRequireOrder(t, "RevertMachineStateLocked", revert,
		"if (startGateHandover) {", "} else if (floor == TeardownFloor::Lift && kind == TeardownKind::Disconnect) {")
	// the kill switch turned off does not lift a waiting connect's hold
	kill := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::SetKillSwitch(bool on) {")
	ProvideRequireOrder(t, "SetKillSwitch", kill, "if (!on && !captured && startGateHold_) {", "ApplyWfpLocked(WfpState::Off);")
}

func TestHoldTrafficCaptureAtConnect(t *testing.T) {
	source := tunnelControllerSource(t)
	start := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", start,
		"if (rpcOnly) {\n      SetStateLocked(proto::TunnelState::RpcOnly);",
		"captured = BringUpTunnelLocked(*readiness, step, restartingCapturedSession);")
	// a capture failure is named by its stage, never by the sdk's text
	ProvideRequireOrder(t, "StartLocked", start,
		"captured = BringUpTunnelLocked(*readiness, step, restartingCapturedSession);",
		`throw std::runtime_error(std::string("tunnel capture failed at ") + step);`)
	capture := start[switchIndex(t, "StartLocked", start, "switch (captured) {"):]
	// StripComments blanks the /*finalDisarm=*/ labels, so the arguments are
	// read by their values alone
	capture = normalizeStopLocked(capture)
	order := []string{
		"switch (captured) {",
		"case CaptureResult::Cancelled:",
		"StopLocked(true);",
		"SetStateLocked(proto::TunnelState::Preparing);",
		"WatchForCaptureLocked();",
		"} catch (const std::exception& e) {",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "StartLocked's capture", capture, order[i], order[i+1])
	}
	failed := capture[switchIndex(t, "StartLocked's capture", capture, "} catch (const std::exception& e) {"):]
	// a failed start follows the kill switch, unless it was a restart over a
	// live captured session (TestHoldTrafficSelfInitiatedTeardownsHoldTheFloor)
	ProvideRequire(t, "StartLocked's failed start", failed,
		"StopLocked(false, false, restartingCapturedSession);")
	if n := strings.Count(source, "BringUpTunnelLocked(*readiness"); n != 1 {
		t.Errorf("the capture transaction runs from %d places, want StartLocked's alone", n)
	}
	bringUp := DefinitionBody(t, "TunnelController.cpp", source,
		"CaptureResult TunnelController::BringUpTunnelLocked(")
	ProvideRequire(t, "BringUpTunnelLocked", bringUp, "return ApplyCapture(\n      readiness,\n")
	// a restart's rollback keeps the floor the StopLocked after it holds
	if !regexp.MustCompile(`RevertMachineStateLocked\(\s*false,\s*netConfig_ != nullptr,\s*holdFloorOnRollback\);`).MatchString(bringUp) {
		t.Errorf("the capture's rollback does not keep a restart's floor")
	}
	requireNone(t, "BringUpTunnelLocked", bringUp, "CaptureTicket", "Ready()", "Current(")

	activate := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::ActivateCapture(")
	ProvideRequireOrder(t, "ActivateCapture", activate,
		"readiness->Commit(ticket)", "SetStateLocked(proto::TunnelState::Up);")
	requireNone(t, "ActivateCapture", activate,
		"BringUpTunnelLocked", "ApplyWfpLocked", "NetworkConfig", "RevertMachineStateLocked")

	watch := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::WatchForCaptureLocked() {")
	ProvideRequire(t, "WatchForCaptureLocked", watch, "pump_ ? pump_->Counters() : nullptr")

	header := StripComments(ReadServiceSource(t, "CaptureReadiness.h"))
	transaction := header[strings.Index(header, "CaptureResult ApplyCapture("):]
	requireNone(t, "ApplyCapture", transaction[:strings.Index(transaction, "\n}\n")],
		"Ready()", "Current(", "CaptureTicket")
}

// The two traffic verdicts end in a hold: the evaluator asks the sampler to
// reconnect, starts every window again and keeps watching. Only a verdict whose
// action is a teardown reaches Fire, which stays the thread's last statement.
func TestHoldTrafficEvaluatorHoldsAndReconnects(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "TunnelWatchdog.cpp"))
	evaluator := DefinitionBody(t, "TunnelWatchdog.cpp", source, "void TunnelWatchdog::RunEvaluator(")
	ProvideRequireOrder(t, "RunEvaluator", evaluator,
		"const DeadTunnelVerdict verdict = Evaluate(signals, now, channel->settings.deadTunnel);",
		"if (DeadTunnelActionFor(verdict.reason) == DeadTunnelAction::HoldAndReconnect) {")
	order := []string{
		"if (DeadTunnelActionFor(verdict.reason) == DeadTunnelAction::HoldAndReconnect) {",
		"channel->reconnectRequested = true;",
		"channel->wake.notify_all();",
		"sessionStartMillis = now;",
		"trafficStartMillis = now;",
		"traffic.Reset(",
		"connectionEpoch.Observe(connectionGeneration, providerWindowMinSatisfied);",
		"continue;",
		"Fire(channel, verdict.reason);",
	}
	verdict := evaluator[strings.Index(evaluator, order[0]):]
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunEvaluator's verdict", verdict, order[i], order[i+1])
	}
	if n := strings.Count(evaluator, "Fire(channel"); n != 1 {
		t.Errorf("RunEvaluator fires %d times, want once, after the hold", n)
	}
	// it judges a captured session, Preparing as well as Up
	ProvideRequire(t, "TunnelWatchdog.cpp", source,
		`return published == "up" || published == "preparing";`,
		"signals.tunnelUp = TunnelIsCaptured();")
}

// The sampler, the one thread that calls the device, takes the request and
// reconnects the destination the device has; never without a network, and
// never with nothing set.
func TestHoldTrafficSamplerReconnects(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "TunnelWatchdog.cpp"))
	sampler := DefinitionBody(t, "TunnelWatchdog.cpp", source,
		"void TunnelWatchdog::RunSampler(std::shared_ptr<WatchdogChannel> channel)")
	order := []string{
		"return channel->cancelled.load() || channel->reconnectRequested ||",
		"reconnectDue = std::exchange(channel->reconnectRequested, false);",
		"if (reconnectDue) {",
		"if (channel->networkAvailable.load() == 0) {",
		"device->getConnectLocation();",
		"if (location) {",
		"device->reconnect(location);",
		"if (NowMillis() < nextSampleMillis) continue;",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunSampler", sampler, order[i], order[i+1])
	}
	header := StripComments(ReadServiceSource(t, "TunnelWatchdog.h"))
	ProvideRequire(t, "WatchdogChannel", header, "bool reconnectRequested = false;")
	// the controller never reconnects on its own: the hold is the watchdog's
	requireNone(t, "TunnelController.cpp", tunnelControllerSource(t), "->reconnect(")
}

// The failsafe's teardown refuses a hold's reason before anything moves.
func TestHoldTrafficFailsafeStopRefusesAHold(t *testing.T) {
	source := tunnelControllerSource(t)
	stop := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::FailsafeStop(DeadTunnelReason reason) {")
	ProvideRequireOrder(t, "FailsafeStop", stop,
		"if (DeadTunnelActionFor(reason) != DeadTunnelAction::Stop) {", "return;")
	ProvideRequireOrder(t, "FailsafeStop", stop,
		"if (DeadTunnelActionFor(reason) != DeadTunnelAction::Stop) {", "stopGeneration_.fetch_add(1);")
	ProvideRequireOrder(t, "FailsafeStop", stop,
		"if (DeadTunnelActionFor(reason) != DeadTunnelAction::Stop) {", "StopLocked(")
	guard := stop[strings.Index(stop, "if (DeadTunnelActionFor(reason)"):]
	guard = guard[:strings.Index(guard, "return;")]
	requireNone(t, "FailsafeStop's refusal", guard, "StopLocked", "CrashRevert", "DropFirewallOnEscape")
}

// The pump hands the device nothing until it has a destination: subscribed
// before the level is read, both before the outbound thread starts, the gate
// read on the one path to sendPacketBatch, the listener closed with the pump.
func TestHoldTrafficPumpHoldsUntilDestination(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "PacketPump.cpp"))
	start := DefinitionBody(t, "PacketPump.cpp", source, "bool PacketPump::Start() {")
	order := []string{
		"destination_ = std::make_shared<DestinationGate>();",
		"destinationSub_ = device_.addConnectLocationChangeListener(",
		"gate->Changed(location.has_value());",
		"destination_->Level(device_.getConnectLocation().has_value());",
		`StartGuardedThread("pump-outbound"`,
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "PacketPump::Start", start, order[i], order[i+1])
	}
	loop := DefinitionBody(t, "PacketPump.cpp", source, "void PacketPump::OutboundLoop() {")
	if n := strings.Count(source, "sendPacketBatch("); n != 1 {
		t.Errorf("the pump sends to the device from %d places, want the gated one", n)
	}
	held := loop[strings.Index(loop, "if (!destination || !destination->Open()) {"):]
	ProvideRequireOrder(t, "the held batch", held, "heldNoDestination.fetch_add(", "continue;")
	ProvideRequireOrder(t, "OutboundLoop", held, "continue;", "device_.sendPacketBatch(")
	ProvideRequireOrder(t, "OutboundLoop", loop, "if (packetBatchBytes.empty()) break;",
		"if (!destination || !destination->Open()) {")
	stop := DefinitionBody(t, "PacketPump.cpp", source, "void PacketPump::Stop() {")
	ProvideRequireOrder(t, "PacketPump::Stop", stop, "outbound_.join();", "destinationSub_ = urnet::Sub{};")
	requireNone(t, "PacketPump::Stop", stop, "destinationSub_.reset()")
}

// An app that asks for a tunnel refuses a service older than capture at
// Connect: that service would answer Preparing with nothing captured.
func TestHoldTrafficAppRefusesAServiceThatPassesTrafficThrough(t *testing.T) {
	protocol := StripComments(readCommonSource(t, "Protocol.h"))
	ProvideRequire(t, "Protocol.h", protocol,
		"inline constexpr int kProtocolVersion = 5;",
		"inline constexpr int kFirstCaptureAtConnectVersion = 5;")
	bootstrap := DefinitionBody(t, "SdkHost.cpp", SdkHostSource(t), "bool SdkHost::BootstrapSession(")
	ProvideRequireOrder(t, "BootstrapSession", bootstrap,
		"hello.protocol_version < proto::kFirstCaptureAtConnectVersion) {",
		"proto::TunnelStatus st = service_.StartTunnel(cfg);")
	requireNone(t, "BootstrapSession", bootstrap, "kFirstDeferredCaptureVersion")
}

// The waiting state: the connect page's held line ("No working provider right
// now — your traffic is held, not exposed, …") is keyed off the routes the
// service reports as well as Up, so a captured session still Preparing tells
// the user it is waiting for a provider. Existing strings only.
func TestHoldTrafficWaitingLine(t *testing.T) {
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	apply := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyConnectStatus() {")
	const heldLine = "if ((connected_ || captured || heldForReconnect) &&"
	ProvideRequireOrder(t, "ApplyConnectStatus", apply,
		"const bool captured = w_.statusRoutesInstalled();", heldLine)
	ProvideRequireOrder(t, "ApplyConnectStatus", apply,
		"const bool heldForReconnect = w_.statusHeldForReconnect();", heldLine)
	start := strings.Index(apply, heldLine)
	if start < 0 {
		t.Fatal("ApplyConnectStatus has no held line keyed off the routes and the held floor")
	}
	held := apply[start:]
	end := strings.Index(held, "} else if (!connected_ && proto::IsFailsafeStop(")
	if end < 0 {
		t.Fatal("cannot find the end of the held line")
	}
	held = held[:end]
	ProvideRequire(t, "the held line", held, "render == Health::Failed || heldForReconnect)")
	for _, key := range []string{`"conn_traffic_blocked"`, `"conn_traffic_blocked_unprotected"`} {
		if !strings.Contains(held, key) {
			t.Errorf("the held line no longer says %s", key)
		}
	}
	if regexp.MustCompile(`AdvW\("conn_(waiting|holding)`).MatchString(apply) {
		t.Errorf("the waiting state grew a new string; reuse the held line or add it to localizations")
	}
}

// ---- self-initiated teardowns hold the floor (owner rule, 2026-12-16) ------
//
// "Restarts the app starts on its own keep traffic held". The failsafe's
// teardown (a wedged sdk), a start over a live captured session, and the app's
// own stop with hold keep the armed floor, kill switch on or off, until the
// session reconnects; only the user's Disconnect, quitting the app and a crash
// of the whole service follow the kill switch. The table is TeardownPolicy.h
// (tools/dead-tunnel-verdict-tests.cpp); this reads that every path uses it.

// StripComments blanks /*label=*/ arguments, leaving runs of spaces inside a
// call: collapse them, so a needle reads the arguments by value.
var callOpenSpace = regexp.MustCompile(`\(\s+`)
var callCommaSpace = regexp.MustCompile(`,\s+`)

func squeezeCalls(source string) string {
	return callCommaSpace.ReplaceAllString(callOpenSpace.ReplaceAllString(source, "("), ", ")
}

// StripComments blanks /*label=*/ arguments; read StopLocked's by value.
var stopLockedArgs = regexp.MustCompile(`StopLocked\(\s*([a-zA-Z!]+)\s*(?:,\s*([a-zA-Z!]+)\s*)?(?:,\s*([a-zA-Z!]+)\s*)?\);`)

func normalizeStopLocked(source string) string {
	return stopLockedArgs.ReplaceAllStringFunc(source, func(call string) string {
		m := stopLockedArgs.FindStringSubmatch(call)
		args := []string{m[1]}
		for _, a := range m[2:] {
			if a != "" {
				args = append(args, a)
			}
		}
		return "StopLocked(" + strings.Join(args, ", ") + ");"
	})
}

func TestHoldTrafficSelfInitiatedTeardownsHoldTheFloor(t *testing.T) {
	source := squeezeCalls(normalizeStopLocked(tunnelControllerSource(t)))

	// the failsafe: self-initiated in the ordinary path, the floor in its escape
	failsafe := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::FailsafeStop(DeadTunnelReason reason) {")
	ProvideRequire(t, "FailsafeStop", failsafe,
		"StopLocked(false, false, true);", `HoldFloorOnEscape("failsafe");`)
	requireNone(t, "FailsafeStop", failsafe, "DropFirewallOnEscape", "FailsafeFinalDisarm",
		"StopLocked(finalDisarm")

	// a start over a live captured session holds across the gap and after a failure
	start := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", start,
		"const bool restartingCapturedSession =",
		"StopLocked(false, false, restartingCapturedSession);")
	failed := start[switchIndex(t, "StartLocked", start, "} catch (const std::exception& e) {"):]
	ProvideRequire(t, "StartLocked's failed start", failed,
		"StopLocked(false, false, restartingCapturedSession);")

	// a captured session whose watch could not restart
	activate := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::ActivateCapture(")
	ProvideRequire(t, "ActivateCapture's failure", activate, "StopLocked(false, false, true);")

	// the app's own stop
	hold := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::Hold() {")
	ProvideRequire(t, "Hold", hold, "StopWith(false, true);")
	stopWith := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::StopWith(bool disconnect, bool selfInitiated) {")
	ProvideRequire(t, "StopWith", stopWith,
		"StopLocked(!selfInitiated, disconnect, selfInitiated);",
		"lastStopReason_.store(selfInitiated ? kStopReasonRestart : kStopReasonUser);")
	ProvideRequireOrder(t, "StopWith's escape", stopWith, "if (selfInitiated) {", `HoldFloorOnEscape("hold");`)

	// one table decides the floor, and the escape narrows rather than lifts
	revert := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::RevertMachineStateLocked(")
	ProvideRequire(t, "RevertMachineStateLocked", revert,
		"FloorAfterTeardown(kind, KillSwitchInForce(), policyInForce, hadRoutes);",
		"SetHeldForReconnect(HeldForReconnect(kind, floor));")
	escape := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::HoldFloorOnEscape(const char* who) {")
	ProvideRequire(t, "HoldFloorOnEscape", escape, "wfp_.Apply(WfpState::Armed, BaseWfpConfig())")
	requireNone(t, "HoldFloorOnEscape", escape, "Revert", "killSwitch_")

	// the kill switch turned off does not lift a held floor
	kill := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::SetKillSwitch(bool on) {")
	ProvideRequireOrder(t, "SetKillSwitch", kill,
		"if (!on && !captured && heldForReconnect_.load()) {", "ApplyWfpLocked(WfpState::Off);")

	// the status says so, and the control server routes the app's hold
	compose := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::ComposeStatusLocked() {")
	ProvideRequire(t, "ComposeStatusLocked", compose, "s.held_for_reconnect =")
	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	ProvideRequireOrder(t, "ControlServer", server,
		"if (request.get<proto::StopTunnel>().hold) {", "tunnel_.Hold();")
	protocol := StripComments(readCommonSource(t, "Protocol.h"))
	ProvideRequire(t, "Protocol.h", protocol,
		`{"held_for_reconnect", v.held_for_reconnect},`, `get("held_for_reconnect", v.held_for_reconnect);`,
		`j = {{"hold", v.hold}};`)
}

// The app: a held failsafe drop is reconnected (backed off, to the last
// destination, never after the user's Disconnect); its own teardowns while
// connected send the hold; a held floor reads as connecting with Disconnect
// on the button, never as the kill switch's block.
func TestHoldTrafficAppReconnectsAHeldSession(t *testing.T) {
	host := squeezeCalls(SdkHostSource(t))
	reconnect := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReconnectHeldSession(const char* reason) {")
	order := []string{
		"if (userDisconnected_.load()) {",
		"location = lastConnectLocation_;",
		"heldReconnectAttempt_.fetch_add(1);",
		"recovery::ServiceRetryDelay(attempt);",
		"r.notBefore = std::chrono::steady_clock::now() + delay;",
		"RequestSession(std::move(r));",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "ReconnectHeldSession", reconnect, order[i], order[i+1])
	}
	ProvideRequireOrder(t, "the unexpected drop", host,
		"if (st.held_for_reconnect) {",
		`ReconnectHeldSession("reconnect after the service held a failsafe teardown");`)
	ProvideRequire(t, "SdkHost.cpp", host,
		"TeardownSessionLocked(true, reconnectAfterRegistration);",
		"reconnectAfterRegistration = UserConnectedTunnelLocked();",
		`ReconnectHeldSession("reconnect after a new credential");`,
		"TeardownSessionLocked(!reattached, !reattached);",
		"service_.StopTunnel(nullptr, hold);",
		"if (st.state == proto::TunnelState::Up) heldReconnectAttempt_.store(0);",
		"lastServiceHeldForReconnect_.load()),",
		"facts.heldForReconnect = svc.held_for_reconnect;")
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequire(t, "AppController.cpp", app,
		"f.heldForReconnect = lastTunnelStatus_->held_for_reconnect;",
		"facts.heldForReconnect = lastTunnelStatus_->held_for_reconnect;")

	action := StripComments(readCommonSource(t, "ConnectAction.h"))
	ProvideRequire(t, "ConnectAction.h", action,
		`return !f.routesInstalled && f.wfpState == "armed" && !f.heldForReconnect;`,
		"f.state == proto::TunnelState::Preparing || f.heldForReconnect ||",
		"f.state != proto::TunnelState::Up && !f.heldForReconnect &&")
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	apply := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyConnectStatus() {")
	ProvideRequireOrder(t, "ApplyConnectStatus", apply,
		"if (w_.statusHeldForReconnect()) {", `if (w_.statusWfpState() == "armed") {`)
}

// ---- lockdown and a block that survives the service (owner decisions,
// 2026-12-16, third round) ------------------------------------------------
//
// With the kill switch on, the user's Disconnect or quit blocks until they
// connect or turn the switch off, and on Windows the block outlives urnetworkd
// (a crash, a kill, an upgrade): a persistent WFP floor beside the dynamic
// policy. Every way out must exist and run without the dead process. The floor's
// shape is pinned by the selftest (TestPersistentFloor); a VM proves it holds
// across a killed process and comes off (tools/capture-native-tests.md,
// persistent-floor-crash).

func TestHoldTrafficPersistentFloorFollowsTheKillSwitch(t *testing.T) {
	source := tunnelControllerSource(t)
	apply := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::ApplyWfpLocked(WfpState state) {")
	if n := strings.Count(apply, "SyncPersistentFloorLocked();"); n != 2 {
		t.Errorf("ApplyWfpLocked syncs the persistent floor %d times, want once per branch (Off and the rest)", n)
	}
	sync := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::SyncPersistentFloorLocked() {")
	ProvideRequireOrder(t, "SyncPersistentFloorLocked", sync,
		"if (!KillSwitchInForce() || state == WfpState::Off) {", "wfp_.RemovePersistentFloor();")
	ProvideRequireOrder(t, "SyncPersistentFloorLocked", sync,
		"wfp_.RemovePersistentFloor();", "wfp_.ApplyPersistentFloor(state, cfg);")
	kill := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::SetKillSwitch(bool on) {")
	ProvideRequireOrder(t, "SetKillSwitch", kill, "PersistKillSwitch(on);", "SyncPersistentFloorLocked();")
	// lockdown now: turning it on while disconnected arms, never in rpc-only
	ProvideRequireOrder(t, "SetKillSwitch", kill,
		"} else if (on && !captured && !rpcOnlyClamp_.load() &&", "ok = ApplyWfpLocked(WfpState::Armed);")
	start := DefinitionBody(t, "TunnelController.cpp", source, "proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", start, "killSwitch_.store(config.kill_switch);", "PersistKillSwitch(config.kill_switch);")
	// signing out turns the switch off first, so nobody is held offline signed out
	logout := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::Logout(")
	ProvideRequireOrder(t, "Logout", logout, "PersistKillSwitch(false);", "StopLocked(")
	drop := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::DropFirewallOnEscape(const char* who) {")
	ProvideRequireOrder(t, "DropFirewallOnEscape", drop, "if (KillSwitchInForce()) {", "wfp_.RemovePersistentFloor();")
	restore := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::RestoreKillSwitchFloor() {")
	ProvideRequireOrder(t, "RestoreKillSwitchFloor", restore, "const bool on = PersistedKillSwitch();", "ApplyWfpLocked(WfpState::Armed)")
	ProvideRequire(t, "RestoreKillSwitchFloor", restore, "wfp_.RemovePersistentFloor();")
}

func TestHoldTrafficPersistentFloorShapeAndSafety(t *testing.T) {
	wfp := StripComments(ReadServiceSource(t, "WfpPolicy.cpp"))
	floor := DefinitionBody(t, "WfpPolicy.cpp", wfp, "bool WfpPolicy::ApplyPersistentFloor(WfpState state, const WfpConfig& cfg) {")
	ProvideRequire(t, "ApplyPersistentFloor", floor,
		"if (cfg.service_image_path.empty()) {",
		"provider.flags = FWPM_PROVIDER_FLAG_PERSISTENT;",
		"provider.serviceName = serviceName.data();",
		"sub.flags = FWPM_SUBLAYER_FLAG_PERSISTENT;",
		"filter.flags = FWPM_FILTER_FLAG_PERSISTENT;",
		"filter.providerKey = const_cast<GUID*>(&kPersistentProviderGuid);",
		"(*flags & FWPM_PROVIDER_FLAG_DISABLED)")
	// a provider BFE disabled at boot (urnetworkd not auto-start then) is
	// registered again before the floor is added: removed, then added enabled
	ProvideRequireOrder(t, "ApplyPersistentFloor", floor,
		"const std::optional<UINT32> before = PersistentProviderFlags(engine);",
		"FloorProviderActionFor(before) == FloorProviderAction::Reregister;")
	ProvideRequireOrder(t, "ApplyPersistentFloor", floor,
		"if (!RemovePersistentObjects(engine, lastError_, removed)) {",
		"const std::vector<UINT64> previous = PersistentFilterIds(engine);")
	ProvideRequireOrder(t, "ApplyPersistentFloor", floor,
		"const std::vector<UINT64> previous = PersistentFilterIds(engine);",
		"err = ::FwpmProviderAdd0(engine, &provider, nullptr);")
	ProvideRequire(t, "WfpPolicy.cpp", wfp, "static_assert(kFloorProviderFlagDisabled == FWPM_PROVIDER_FLAG_DISABLED);")
	// the decision itself is pure and pinned by the selftest
	header := StripComments(ReadServiceSource(t, "WfpPolicy.h"))
	ProvideRequire(t, "WfpPolicy.h", header,
		"if (!flags) return FloorProviderAction::Add;",
		"if (*flags & kFloorProviderFlagDisabled) return FloorProviderAction::Reregister;")
	// boot-time filters bypass the serviceName gate, the last way back
	requireNone(t, "WfpPolicy.cpp", wfp, "FWPM_FILTER_FLAG_BOOTTIME")
	// the live policy stays on the dynamic session alone
	open := DefinitionBody(t, "WfpPolicy.cpp", wfp, "bool WfpPolicy::OpenEngine() {")
	ProvideRequire(t, "OpenEngine", open, "session.flags = FWPM_SESSION_FLAG_DYNAMIC;")
	build := DefinitionBody(t, "WfpPolicy.cpp", wfp, "std::vector<WfpFilterSpec> BuildPersistentFilterSet(WfpState state, const WfpConfig& cfg) {")
	ProvideRequire(t, "BuildPersistentFilterSet", build,
		"const WfpState shape = state == WfpState::Connected ? WfpState::Connected : WfpState::Armed;",
		"BuildFilterSet(shape, cfg);")
	sweep := DefinitionBody(t, "WfpPolicy.cpp", wfp, "int WfpPolicy::SweepOrphanedObjects(bool remove, bool keepPersistentFloor) {")
	if n := strings.Count(sweep, "!(keepPersistentFloor && IsPersistentProvider("); n != 3 {
		t.Errorf("the sweep keeps the floor's filters, sublayers and provider in %d of 3 places", n)
	}
}

func TestHoldTrafficEveryWayOutOfThePersistentFloor(t *testing.T) {
	main := squeezeCalls(StripComments(ReadServiceSource(t, "main.cpp")))
	prior := DefinitionBody(t, "main.cpp", main, "void ReportAndClearPriorState(bool observeOnly) {")
	ProvideRequireOrder(t, "ReportAndClearPriorState", prior,
		"const bool keepFloor = !observeOnly && TunnelController::PersistedKillSwitch() &&",
		"WfpPolicy::SweepOrphanedObjects(!observeOnly, keepFloor);")
	ProvideRequireOrder(t, "the service's start", main, "server.RestoreKillSwitchFloor();", "if (!server.Start()) {")
	ProvideRequire(t, "the console's start", main, "if (!rpcOnly) server.RestoreKillSwitchFloor();")
	revert := DefinitionBody(t, "main.cpp", main, "int RevertNetwork(bool force) {")
	ProvideRequireOrder(t, "RevertNetwork", revert,
		"WfpPolicy::SweepOrphanedObjects(true);", "TunnelController::PersistKillSwitch(false);")
	purge := DefinitionBody(t, "main.cpp", main, "int PurgeFirewall() {")
	ProvideRequireOrder(t, "PurgeFirewall", purge,
		"WfpPolicy::SweepOrphanedObjects(true);", "TunnelController::PersistKillSwitch(false);")
	ProvideRequire(t, "main.cpp", main, `if (cmd == L"purge-firewall") return PurgeFirewall();`)

	installer := readInstallerSource(t)
	action := regexp.MustCompile(`(?s)<CustomAction Id="PurgeFirewall"[^>]*/>`).FindString(installer)
	ProvideRequire(t, "the PurgeFirewall custom action", action,
		`DllEntry="WixQuietExec"`, `Execute="deferred"`, `Impersonate="no"`, `Return="ignore"`)
	ProvideRequire(t, "Package.wxs", installer,
		`Value="&quot;[INSTALLFOLDER]urnetworkd.exe&quot; purge-firewall"`,
		`<Custom Action="PurgeFirewall" After="StopServices"`,
		`Condition="(REMOVE~=&quot;ALL&quot; OR REINSTALL) AND NOT UPGRADINGPRODUCTCODE"`)
}

// Package.wxs with its XML comments removed, so prose cannot satisfy a contract.
func readInstallerSource(t *testing.T) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "installer", "Package.wxs"))
	if err != nil {
		t.Fatal(err)
	}
	return regexp.MustCompile(`(?s)<!--.*?-->`).ReplaceAllString(string(data), "")
}

// The orphaned hold's wiring: every write of the held flag goes through the
// one setter the watch reads, the watch waits on the pure rule, and the
// release applies the app-quit floor through the ordinary transition (which
// syncs the persistent floor). The watch is stopped before the controller's
// own teardown.
func TestHoldTrafficOrphanedHoldIsReleased(t *testing.T) {
	source := tunnelControllerSource(t)
	if n := strings.Count(source, "heldForReconnect_.store("); n != 0 {
		t.Errorf("TunnelController.cpp writes the held flag %d times past SetHeldForReconnect", n)
	}
	set := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::SetHeldForReconnect(bool held) {")
	ProvideRequire(t, "SetHeldForReconnect", set,
		"heldForReconnect_.exchange(held);", "heldSinceMillis_ = SteadyMillis();",
		"heldSinceMillis_ = -1;", "RunHeldOrphanWatch();")
	watch := DefinitionBody(t, "TunnelController.cpp", source, "void TunnelController::RunHeldOrphanWatch() {")
	ProvideRequireOrder(t, "RunHeldOrphanWatch", watch,
		"HeldReconnectOrphaned(heldSinceMillis_, now, teardownSettings_)", "lock.unlock();")
	ProvideRequireOrder(t, "RunHeldOrphanWatch", watch, "lock.unlock();", "ReleaseOrphanedHold();")
	release := DefinitionBody(t, "TunnelController.cpp", source, "bool TunnelController::ReleaseOrphanedHold() {")
	order := []string{
		"lock.try_lock_for(kStopLockBudget)",
		"FloorAfterOrphanedHold(KillSwitchInForce(), wfp_.State() != WfpState::Off);",
		"SetHeldForReconnect(false);",
		"ApplyWfpLocked(WfpState::Armed);",
		"ApplyWfpLocked(WfpState::Off);",
		"NotifyStateChanged();",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "ReleaseOrphanedHold", release, order[i], order[i+1])
	}
	destructor := DefinitionBody(t, "TunnelController.cpp", source, "TunnelController::~TunnelController() {")
	ProvideRequireOrder(t, "~TunnelController", destructor, "heldOrphanStop_ = true;", "heldOrphanThread_.join();")
	ProvideRequireOrder(t, "~TunnelController", destructor, "heldOrphanThread_.join();", "Stop();")
}
