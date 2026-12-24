// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The network-change notifier (Service/NetworkChangeNotify.h) as a C++ spec,
// with negative controls that rewrite a copy of the header.

// Compile the network-change spec (app/tools/network-change-notify-tests.cpp)
// against Service/NetworkChangeNotify.h, which is portable on purpose: the
// provider-only device is told about Wi-Fi and Ethernet changes through it,
// and the service that calls it cannot be built here. `mutate`, when set,
// rewrites a copy of the header for a negative control.
func networkChangeTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("network change tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	fixtureDir := t.TempDir()
	includeDir := filepath.Join(root, "app", "src", "Service")
	if mutate != nil {
		source, err := os.ReadFile(filepath.Join(includeDir, "NetworkChangeNotify.h"))
		if err != nil {
			t.Fatal(err)
		}
		changed := mutate(string(source))
		if changed == string(source) {
			t.Fatal("negative control did not change the production NetworkChangeNotify.h")
		}
		includeDir = fixtureDir
		if err := os.WriteFile(filepath.Join(includeDir, "NetworkChangeNotify.h"), []byte(changed), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(fixtureDir, "network-change-notify-tests")
	build := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I"+includeDir, filepath.Join(root, "app", "tools", "network-change-notify-tests.cpp"),
		"-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build network change tests: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: one call per burst, quality dropped inside a network pass,
// a window a flapping link cannot starve, nothing after destruction, a
// destructor that waits out a call already running, a call that throws. The
// spec moves the notifier's clock by hand and waits on the thread, never on
// the real window, so a loaded host cannot change a verdict.
func TestNetworkChangeNotifier(t *testing.T) {
	t.Parallel()
	program := networkChangeTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("network change notifier: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Run the spec with args against a rewritten copy of the header and require
// that it fails, naming want.
func requireNetworkChangeFailure(t *testing.T, mutate func(string) string, want string, args ...string) {
	t.Helper()
	program := networkChangeTestProgram(t, mutate)
	output, err := exec.Command(program, args...).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// Every OS observation of a roam becoming its own kick of every transport.
func TestNetworkChangeNotifierRejectsNoCoalescing(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source,
			"    deadlineMillis_ = nowMillis + windowMillis_;",
			"    deadlineMillis_ = nowMillis + 0 * windowMillis_;", 1)
	}, "burst: a burst is one notification")
}

// A re-extending debounce, which a flapping link starves.
func TestNetworkChangeNotifierRejectsReextendingWindow(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "    ++coalesced_;\n    if (pending_) return;\n",
			"    ++coalesced_;\n", 1)
	}, "flapping: told while it still flaps")
}

// A destructor that returns while a call into the device still runs: the
// retire would close the device under it. The spec's own case lets the held
// call go as soon as the destructor has cancelled, when such a destructor may
// not have returned yet; with --hold-call-until-destroyed the spec holds the
// call until the destructor returns, which only such a destructor does, so it
// fails every time.
func TestNetworkChangeNotifierRejectsDetachedDestruction(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "if (thread_.joinable()) thread_.join();",
			"if (thread_.joinable()) thread_.detach();", 1)
	}, "join: destruction returns only after the call into the device has returned",
		"--hold-call-until-destroyed")
}

// A quality change told beside the network change it already rides on.
func TestNetworkChangeNotifierRejectsQualityInsideNetworkPass(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "if (qualityDue && !networkDue && channel->networkQualityChanged)",
			"if (qualityDue && channel->networkQualityChanged)", 1)
	}, "quality in a network pass: dropped")
}

// The watchdog sampler's old sleep, which only cancellation ended: a burst that
// began mid-sleep waited for the next 2 s sample.
func TestSamplerSleepRejectsAnUninterruptibleSleep(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source,
			"  return (!plan.networkPending && network.pending()) ||\n         (!plan.qualityPending && quality.pending());",
			"  (void)plan;\n  (void)network;\n  (void)quality;\n  return false;", 1)
	}, "sampler sleep: a burst that begins mid-sleep ends the sleep")
}

// Every observation reported, as before the filter: churn that moves nothing
// kicked every transport.
func TestEgressFilterRejectsReportingEveryObservation(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "    if (!seeded_) {\n      // nothing to compare with",
			"    if (true) {\n      // nothing to compare with", 1)
	}, "egress: churn that moved nothing is no change")
}

// A filter blind to whether the interface can carry a socket: the cable out under
// a retained index moved nothing else, so the device was never told.
func TestEgressFilterRejectsIgnoringALostLink(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source,
			"    return before.ifIndex != after.ifIndex || before.usable != after.usable ||\n",
			"    return before.ifIndex != after.ifIndex ||\n", 1)
	}, "egress: losing the link under a retained index is a change")
}

// A device told the same network state on every sample, or the first reading
// never told: the sdk would not know the computer has no network.
func TestOfflineReportRejectsRepeatsAndAMissedFirstReading(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "    if (told_ && *told_ == offline) return std::nullopt;\n", "", 1)
	}, "network: the same reading is not told again")
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source, "  return signature.v4.usable || signature.v6.usable;\n",
			"  return signature.v4.usable;\n", 1)
	}, "network: a usable ipv6 path alone is a network")
}

// The split tunnel's address followed only an interface that moved: another
// network on the same adapter left excluded apps bound to an address it no
// longer holds.
func TestEgressFilterRejectsABindingBlindToTheAddress(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source,
			"    return before.ifIndex != after.ifIndex || before.source != after.source;\n",
			"    return before.ifIndex != after.ifIndex;\n", 1)
	}, "egress: a new network on the same adapter is a change, and the split tunnel follows its address")
}

// A window written into the coalescer rather than taken from its settings: the
// default still holds, and nothing a test or a caller sets is honoured.
func TestNetworkChangeNotifierRejectsAHardCodedWindow(t *testing.T) {
	t.Parallel()
	requireNetworkChangeFailure(t, func(source string) string {
		return strings.Replace(source,
			"    deadlineMillis_ = nowMillis + windowMillis_;",
			"    deadlineMillis_ = nowMillis + 750 + 0 * windowMillis_;", 1)
	}, "settings: a coalescer keeps the window it is given")
}
