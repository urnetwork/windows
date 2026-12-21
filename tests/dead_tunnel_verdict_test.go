// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The dead-tunnel failsafe on an account out of balance (Service/DeadTunnelVerdict.h)
// as a C++ spec, with negative controls that rewrite a copy of the header, and the
// watchdog's two threads, which need Windows and the sdk, read with every comment
// blanked so prose cannot satisfy a contract.

// The headers the spec compiles against, copied so a control can rewrite one.
var deadTunnelVerdictHeaders = []string{"DeadTunnelVerdict.h", "TunnelWatchdogSettings.h", "NetworkChangeNotify.h", "CaptureReadiness.h", "TeardownPolicy.h"}

// Compile the spec (app/tools/dead-tunnel-verdict-tests.cpp). `mutate`, when set,
// rewrites the copy of DeadTunnelVerdict.h.
func deadTunnelVerdictProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	return deadTunnelVerdictProgramRewriting(t, "DeadTunnelVerdict.h", mutate)
}

// The spec with `mutated` (one of deadTunnelVerdictHeaders) rewritten by `mutate`.
func deadTunnelVerdictProgramRewriting(t *testing.T, mutated string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("dead tunnel verdict tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	for _, header := range deadTunnelVerdictHeaders {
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
	program := filepath.Join(includeDir, "dead-tunnel-verdict-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread",
		"-I"+includeDir,
		"-I"+filepath.Join(root, "app", "src", "Common"),
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "dead-tunnel-verdict-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build dead tunnel verdict tests: %v\n%s", err, output)
	}
	return program
}

// The spec: an out-of-balance session with no exit past every window is not
// stopped; the same session in balance is; the balance returning starts every
// window again; a stale or missing signal keeps the hold; a balance never reported
// is judged by the rules; a wedged sdk still stops the session; and the notice, the
// banner and the Disconnect stay for the whole hold.
func TestDeadTunnelVerdict(t *testing.T) {
	t.Parallel()
	project := ReadServiceSource(t, "Service.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="DeadTunnelVerdict.h" />`) {
		t.Error("Service.vcxproj does not list DeadTunnelVerdict.h")
	}
	if output, err := exec.Command(deadTunnelVerdictProgram(t, nil)).CombinedOutput(); err != nil {
		t.Fatalf("dead tunnel verdict: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Rewrite the copy and require the spec to fail, naming want.
func requireDeadTunnelVerdictFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := deadTunnelVerdictProgram(t, func(source string) string {
		return strings.ReplaceAll(source, old, replacement)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil {
		t.Fatalf("the spec passed with %q rewritten\n%s", old, output)
	}
	if !strings.Contains(string(output), want) {
		t.Fatalf("the spec did not name %q:\n%s", want, output)
	}
}

// The defect: nothing tells the verdict the session is out of balance, which is
// what the verdict was before the hold.
func TestDeadTunnelVerdictNegativeNoHold(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (!reading.sampled) return BalanceStep::None;",
		"return BalanceStep::None;",
		"a session that starts out of balance is not stopped past NoExit's window")
}

// The other way to get it wrong: a hold for everybody takes the watchdog's
// reconnect away from the dead tunnels it exists for.
func TestDeadTunnelVerdictNegativeHoldsEverybody(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"constexpr bool held() const { return held_; }",
		"constexpr bool held() const { return true; }",
		"the same session in balance is held with NoExit, at its window")
}

// A hold that believes a cleared status whatever cleared it: a reset stops the
// account it was holding.
func TestDeadTunnelVerdictNegativeReleasesOnAReset(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"const bool granted = reading.connectionGeneration <= refusedGeneration_ ||\n                         reading.providerAddedCount > 0;",
		"const bool granted = true;",
		"a reset by a new destination, with nothing admitted, keeps the hold")
}

// A hold that believes the window alone: providers from before the refusal.
func TestDeadTunnelVerdictNegativeReleasesOnStaleProviders(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"    if (reading.insufficientBalance) {\n      refusedGeneration_",
		"    if (reading.insufficientBalance && reading.providerAddedCount == 0) {\n      refusedGeneration_",
		"providers admitted before the refusal, still counted Added, keep the hold")
}

// A no-permission result pushing the refusal out reads as a grant.
func TestDeadTunnelVerdictNegativeReleasesOnNoPermission(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (!held_ || reading.noPermission) return BalanceStep::None;",
		"if (!held_) return BalanceStep::None;",
		"no-permission results pushing the refusal out of the status keep the hold")
}

// An unreadable status reads as the balance being back.
func TestDeadTunnelVerdictNegativeUnreadableStatusReleases(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (!reading.sampled) return BalanceStep::None;",
		"if (!reading.sampled) { const bool was = held_; held_ = false; return was ? BalanceStep::Released : BalanceStep::None; }",
		"a status that can no longer be read keeps the hold")
}

// The hold taking a hung process with it.
func TestDeadTunnelVerdictNegativeHoldsAHungSdk(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (sampleAge >= settings.sdkUnresponsiveMillis) {",
		"if (!s.outOfBalance && sampleAge >= settings.sdkUnresponsiveMillis) {",
		"a wedged sdk stops the session, out of balance")
}

// A teardown countdown left running for a rule that will not fire.
func TestDeadTunnelVerdictNegativeCountsDownForAHeldRule(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (slowApplies) consider(DeadTunnelReason::NoExit, settings.deadSlowMillis - provenAge);",
		"if (s.provenCount == 0 && s.lastSampleMillis >= 0) consider(DeadTunnelReason::SdkUnresponsive, settings.deadSlowMillis - provenAge);",
		"no warning that the tunnel will be turned off")
}

// ---- a connected session holds its traffic (owner rule, 2026-12-16) ---------
//
// connect/CODESTYLE.md "Connected apps hold traffic until a provider is
// available". The defect: NoExit at 90 s and NoInbound at 20 s tore a connected
// session down, to the ordinary route with the kill switch off and to Armed
// with it on. The controls below put each part back and require the spec to
// fail.

// NoExit back to the teardown.
func TestDeadTunnelVerdictNegativeNoExitStops(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"case DeadTunnelReason::NoExit: return DeadTunnelAction::HoldAndReconnect;",
		"case DeadTunnelReason::NoExit: return DeadTunnelAction::Stop;",
		"a connected session with no provider is held, never stopped")
}

// NoInbound back to the teardown.
func TestDeadTunnelVerdictNegativeNoInboundStops(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"case DeadTunnelReason::NoInbound: return DeadTunnelAction::HoldAndReconnect;",
		"case DeadTunnelReason::NoInbound: return DeadTunnelAction::Stop;",
		"a connected session that lost every provider is held, never stopped")
}

// A wedged sdk held: the tunnel is not running, and nothing would ever say so.
func TestDeadTunnelVerdictNegativeWedgeHolds(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"case DeadTunnelReason::SdkUnresponsive: return DeadTunnelAction::Stop;",
		"case DeadTunnelReason::SdkUnresponsive: return DeadTunnelAction::HoldAndReconnect;",
		"a wedged sdk still ends a held session's watch in the teardown")
}

// A hold's countdown shown as a teardown warning: the app would say the tunnel
// is about to be turned off, which no longer happens.
func TestDeadTunnelVerdictNegativeHoldCountdownWarns(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"    if (DeadTunnelActionFor(reason) != DeadTunnelAction::Stop) return;\n",
		"    (void)reason;\n",
		"no countdown warned of a teardown")
}

// The two threads the spec cannot run. The sampler reads the balance off the
// session's device, on its own thread like every other call on it, ahead of the
// window status it is paired with, and publishes it whole under the channel's lock
// before the stamp that means a sample completed. The evaluator reads it there, and
// observes it ahead of the freeze rebase. On a release it rebases and reaches no
// verdict. Nothing else writes the reading: the app's balance fetch never reaches
// the service.
func TestDeadTunnelWatchdogReadsTheBalanceOffItsDevice(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "TunnelWatchdog.cpp"))
	sampler := DefinitionBody(t, "TunnelWatchdog.cpp", source,
		"void TunnelWatchdog::RunSampler(std::shared_ptr<WatchdogChannel> channel)")
	order := []string{
		"device->getContractStatus();",
		"const auto balanceWindow = readWindow();",
		"if (contractStatus && balanceWindow) {",
		"std::scoped_lock lock(channel->mutex);",
		"channel->balance = BalanceReading{",
		".insufficientBalance = contractStatus->InsufficientBalance,",
		".noPermission = contractStatus->NoPermission,",
		".connectionGeneration = balanceWindow->ConnectionGeneration,",
		".providerAddedCount = balanceWindow->ProviderStateAdded,",
		"channel->lastSampleMillis.store(now);",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunSampler", sampler, order[i], order[i+1])
	}

	evaluator := DefinitionBody(t, "TunnelWatchdog.cpp", source, "void TunnelWatchdog::RunEvaluator(")
	order = []string{
		"balance = channel->balance;",
		"const BalanceStep balanceStep = outOfBalance.Observe(balance);",
		"if (freeze.rebase) {",
		"if (balanceStep == BalanceStep::Released) {",
		"signals.outOfBalance = outOfBalance.held();",
		"const DeadTunnelVerdict verdict = Evaluate(signals, now, channel->settings.deadTunnel);",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunEvaluator", evaluator, order[i], order[i+1])
	}
	released := evaluator[strings.Index(evaluator, "if (balanceStep == BalanceStep::Released) {"):]
	released = released[:strings.Index(released, "continue;")]
	ProvideRequire(t, "the release", released,
		"sessionStartMillis = now;",
		"trafficStartMillis = now;",
		"traffic.Reset(",
		"armed_.store(false, std::memory_order_relaxed);",
		"connectionEpoch.Observe(connectionGeneration,")
	// kept for the life of the watch: one hold, never rebuilt in the loop
	if n := strings.Count(evaluator, "OutOfBalanceHold outOfBalance;"); n != 1 {
		t.Errorf("RunEvaluator declares the hold %d times", n)
	}
	loop := evaluator[strings.Index(evaluator, "for (;;) {"):]
	requireNone(t, "RunEvaluator's loop", loop, "OutOfBalanceHold outOfBalance;", "outOfBalance = OutOfBalanceHold")

	// the channel holds one copy, and the app's side has no way to write it
	header := StripComments(ReadServiceSource(t, "TunnelWatchdog.h"))
	ProvideRequire(t, "WatchdogChannel", header, "BalanceReading balance;")
	requireNone(t, "TunnelController.cpp", tunnelControllerSource(t), "BalanceReading", "getContractStatus")
}

// What the header no longer keeps stays one copy.
func TestDeadTunnelVerdictHasOneHome(t *testing.T) {
	header := StripComments(ReadServiceSource(t, "TunnelWatchdog.h"))
	ProvideRequire(t, "TunnelWatchdog.h", header, `#include "DeadTunnelVerdict.h"`)
	requireNone(t, "TunnelWatchdog.h", header,
		"inline constexpr DeadTunnelVerdict Evaluate(", "class TrafficTracker", "class ConnectionEpochTracker",
		"struct DeadTunnelSignals", "class OutOfBalanceHold", "class ClientLimitHold")
	verdict := StripComments(ReadServiceSource(t, "DeadTunnelVerdict.h"))
	requireNone(t, "DeadTunnelVerdict.h", verdict, "windows.h", "Sdk.h", "urnet::")
}

// ---- a device the client limit holds off (owner, 2026-11-08) ----------------
//
// The root cause: the verdict knew nothing of the device's client limit hold
// (ClientLimitStatus), so a session the platform held off for its network's
// concurrent client limit read as a dead tunnel and NoExit stopped it at its
// window. The stop let the traffic out with the kill switch off, and the device
// that replaced the session's, the provider-only device the app reconciles after
// the drop (SdkHost's unexpected drop) or the next Connect's, dialed the platform
// at once, past the hold the sdk keeps per device. The controls below put each
// piece of the hold back the way it was, or wrong the other way, and require the
// spec (tools/dead-tunnel-verdict-tests.cpp) to fail.

// The defect itself: nothing tells the verdict the device is held.
func TestDeadTunnelVerdictNegativeNoClientLimitHold(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (!reading.sampled || reading.exceeded == held_) return ClientLimitStep::None;",
		"return ClientLimitStep::None;",
		"a session the client limit holds from the start is not stopped past NoExit's window")
}

// NoExit not told of the hold.
func TestDeadTunnelVerdictNegativeNoExitIgnoresTheClientLimitHold(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"const bool slowApplies = !s.outOfBalance && !s.clientLimitHeld && s.provenCount == 0 &&",
		"const bool slowApplies = !s.outOfBalance && s.provenCount == 0 &&",
		"a session the client limit holds from the start is not stopped past NoExit's window")
}

// NoInbound not told of the hold.
func TestDeadTunnelVerdictNegativeNoInboundIgnoresTheClientLimitHold(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"!s.outOfBalance && !s.clientLimitHeld && s.providerWindowReady && s.provenCount == 0 &&",
		"!s.outOfBalance && s.providerWindowReady && s.provenCount == 0 &&",
		"a session the client limit holds once up is not stopped past NoInbound's window")
}

// The other way to get it wrong: a hold for every device takes the failsafe away
// from the dead tunnels it exists for.
func TestDeadTunnelVerdictNegativeClientLimitHoldsEverybody(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"    return held_ ? ClientLimitStep::Entered : ClientLimitStep::Released;\n  }\n\n  constexpr bool held() const { return held_; }",
		"    return held_ ? ClientLimitStep::Entered : ClientLimitStep::Released;\n  }\n\n  constexpr bool held() const { return true; }",
		"the same session in balance is held with NoExit, at its window")
}

// A hold that outlives the device's: a session dead after its hold ended is never
// stopped.
func TestDeadTunnelVerdictNegativeClientLimitHoldNeverEnds(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"    held_ = reading.exceeded;\n    return held_ ? ClientLimitStep::Entered",
		"    held_ = held_ || reading.exceeded;\n    return held_ ? ClientLimitStep::Entered",
		"the end of the device's hold ends the hold")
}

// An unreadable status read as the hold's end.
func TestDeadTunnelVerdictNegativeUnreadableClientLimitReleases(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (!reading.sampled || reading.exceeded == held_) return ClientLimitStep::None;",
		"if (reading.exceeded == held_) return ClientLimitStep::None;",
		"an unreadable client limit status keeps the hold")
}

// The hold taking a hung process with it.
func TestDeadTunnelVerdictNegativeClientLimitHoldsAHungSdk(t *testing.T) {
	t.Parallel()
	requireDeadTunnelVerdictFailure(t,
		"if (sampleAge >= settings.sdkUnresponsiveMillis) {",
		"if (!s.clientLimitHeld && sampleAge >= settings.sdkUnresponsiveMillis) {",
		"a wedged sdk stops the session, held by the client limit")
}

// The two threads, for the client limit as for the balance. The sampler reads the
// device's ClientLimitStatus off the session's device, on its own thread, and
// publishes it whole under the channel's lock before the stamp that means a
// sample completed. The evaluator reads it there and observes it ahead of the
// freeze rebase; on the hold's end it rebases and reaches no verdict, and the
// held state reaches the verdict. One hold for the life of the watch, and nothing
// in the controller writes the reading.
func TestDeadTunnelWatchdogReadsTheClientLimitOffItsDevice(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "TunnelWatchdog.cpp"))
	sampler := DefinitionBody(t, "TunnelWatchdog.cpp", source,
		"void TunnelWatchdog::RunSampler(std::shared_ptr<WatchdogChannel> channel)")
	order := []string{
		"device->getClientLimitStatus();",
		"if (clientLimitStatus) {",
		"channel->lastSampleMillis.store(now);",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunSampler", sampler, order[i], order[i+1])
	}
	published := clientLimitBlock(t, "RunSampler", sampler,
		"if (clientLimitStatus) {", "channel->lastSampleMillis.store(now);")
	for _, step := range [][2]string{
		{"std::scoped_lock lock(channel->mutex);", "channel->clientLimit = ClientLimitReading{"},
		{"channel->clientLimit = ClientLimitReading{", ".sampled = true,"},
		{".sampled = true,", ".exceeded = clientLimitStatus->Status == urnet::ClientLimitStatusExceeded,"},
	} {
		ProvideRequireOrder(t, "the client limit's publish", published, step[0], step[1])
	}

	evaluator := DefinitionBody(t, "TunnelWatchdog.cpp", source, "void TunnelWatchdog::RunEvaluator(")
	order = []string{
		"clientLimitReading = channel->clientLimit;",
		"const ClientLimitStep clientLimitStep = clientLimit.Observe(clientLimitReading);",
		"if (freeze.rebase) {",
		"if (clientLimitStep == ClientLimitStep::Released) {",
		"signals.clientLimitHeld = clientLimit.held();",
		"const DeadTunnelVerdict verdict = Evaluate(signals, now, channel->settings.deadTunnel);",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "RunEvaluator", evaluator, order[i], order[i+1])
	}
	released := clientLimitBlock(t, "RunEvaluator", evaluator,
		"if (clientLimitStep == ClientLimitStep::Released) {", "continue;")
	ProvideRequire(t, "the hold's end", released,
		"sessionStartMillis = now;",
		"trafficStartMillis = now;",
		"traffic.Reset(",
		"armed_.store(false, std::memory_order_relaxed);",
		"connectionEpoch.Observe(connectionGeneration,")
	if n := strings.Count(evaluator, "ClientLimitHold clientLimit;"); n != 1 {
		t.Errorf("RunEvaluator declares the client limit hold %d times", n)
	}
	loop := clientLimitBlock(t, "RunEvaluator", evaluator, "for (;;) {", "")
	requireNone(t, "RunEvaluator's loop", loop, "ClientLimitHold clientLimit;", "clientLimit = ClientLimitHold")

	header := StripComments(ReadServiceSource(t, "TunnelWatchdog.h"))
	ProvideRequire(t, "WatchdogChannel", header, "ClientLimitReading clientLimit;")
	requireNone(t, "TunnelController.cpp", tunnelControllerSource(t), "ClientLimitReading", "getClientLimitStatus")
}

// The text of `source` from `start` up to the first `end` after it (the rest
// when `end` is empty), or a fatal error naming what is missing.
func clientLimitBlock(t *testing.T, where, source, start, end string) string {
	t.Helper()
	i := strings.Index(source, start)
	if i < 0 {
		t.Fatalf("%s has no %q", where, start)
	}
	block := source[i:]
	if end == "" {
		return block
	}
	j := strings.Index(block, end)
	if j < 0 {
		t.Fatalf("%s has no %q after %q", where, end, start)
	}
	return block[:j]
}

// ---- self-initiated teardowns hold the floor (owner rule, 2026-12-16) ------
//
// "Restarts the app starts on its own keep traffic held": the failsafe's
// teardown, a restart over a live session and the app's own stop with hold
// keep the armed floor, kill switch on or off. The defect: with the kill switch
// off, a failsafe teardown lifted the policy (FailsafeFinalDisarm) and the
// machine's traffic went out in the clear while the user was still connected.
// The controls rewrite TeardownPolicy.h and require the spec to fail.

func requireTeardownFloorFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := deadTunnelVerdictProgramRewriting(t, "TeardownPolicy.h", func(source string) string {
		return strings.ReplaceAll(source, old, replacement)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil {
		t.Fatalf("the spec passed with %q rewritten\n%s", old, output)
	}
	if !strings.Contains(string(output), want) {
		t.Fatalf("the spec did not name %q:\n%s", want, output)
	}
}

// The old failsafe: a self-initiated teardown follows the kill switch.
func TestTeardownFloorNegativeSelfInitiatedFollowsTheKillSwitch(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"      return policyInForce || hadRoutes ? TeardownFloor::Arm : TeardownFloor::Leave;\n  }",
		"      return killSwitchOn && (policyInForce || hadRoutes) ? TeardownFloor::Arm : TeardownFloor::Lift;\n  }",
		"a self-initiated teardown of a captured session holds the floor (kill switch off)")
}

// The soft kill switch back: the user's Disconnect lifting the policy with
// the switch on (owner decision 2026-12-16, third round: that is lockdown now).
func TestTeardownFloorNegativeDisconnectIgnoresTheKillSwitch(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"      if (killSwitchOn && (policyInForce || hadRoutes)) return TeardownFloor::Arm;\n      return TeardownFloor::Lift;",
		"      return TeardownFloor::Lift;",
		"the user's Disconnect with the kill switch on holds the floor (lockdown)")
}

// Lockdown for everybody: the user's Disconnect holding with the switch off.
func TestTeardownFloorNegativeDisconnectAlwaysHolds(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"      if (killSwitchOn && (policyInForce || hadRoutes)) return TeardownFloor::Arm;\n      return TeardownFloor::Lift;",
		"      return TeardownFloor::Arm;",
		"the user's Disconnect with the kill switch off lifts the policy")
}

// A held floor the app cannot tell from the kill switch's block.
func TestTeardownFloorNegativeHeldNotReported(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"  return kind == TeardownKind::SelfInitiated && floor == TeardownFloor::Arm;",
		"  (void)kind; (void)floor; return false;",
		"says the session is held for its reconnect")
}

// The orphaned hold (owner decision, 2026-12-16): a hold that is never
// released strands the machine behind a session nobody is coming back for.
func TestTeardownFloorNegativeOrphanNeverReleased(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"  return heldSinceMillis >= 0 && nowMillis - heldSinceMillis >= settings.heldReconnectOrphanMillis;",
		"  (void)heldSinceMillis; (void)nowMillis; (void)settings; return false;",
		"a hold nothing reconnects is released after two minutes")
}

// An orphaned hold that ignores the kill switch: kept with it off.
func TestTeardownFloorNegativeOrphanIgnoresTheKillSwitch(t *testing.T) {
	t.Parallel()
	requireTeardownFloorFailure(t,
		"  return FloorAfterTeardown(TeardownKind::Disconnect, killSwitchOn, policyInForce,\n                            /*hadRoutes=*/false);",
		"  (void)killSwitchOn; (void)policyInForce; return TeardownFloor::Arm;",
		"kill switch off lifts an orphaned hold")
}
