// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the service's portable capture transaction with injected
// machine effects. No adapter, route, DNS entry, filter, or account is touched.
func captureTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("capture regression tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	fixtureDir := t.TempDir()
	includeDir := filepath.Join(root, "app", "src", "Service")
	if mutate != nil {
		source, err := os.ReadFile(filepath.Join(includeDir, "CaptureReadiness.h"))
		if err != nil {
			t.Fatal(err)
		}
		changed := mutate(string(source))
		if changed == string(source) {
			t.Fatal("negative control did not change the production capture code")
		}
		includeDir = fixtureDir
		if err := os.WriteFile(filepath.Join(includeDir, "CaptureReadiness.h"), []byte(changed), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(fixtureDir, "capture-readiness-tests")
	build := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I"+includeDir,
		"-I"+filepath.Join(root, "app", "src", "Common"),
		filepath.Join(root, "app", "tools", "capture-readiness-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build capture tests: %v\n%s", err, output)
	}
	return program
}

// Execute the production coordinator, including forced cancellation at each
// externally visible step and a barrier-controlled in-flight SDK sample.
func TestCaptureReadinessLifecycle(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("capture lifecycle: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The defect (owner rule, 2026-12-16): capture waited for a proven provider, so
// a fresh connect sat in Preparing with no routes and the user's traffic took
// the ordinary route, kill switch on or off. Put that wait back in an isolated
// header and require the spec to fail. (This control used to pin the opposite:
// the 2026-09-21 design treated eager capture as the defect.)
func TestCaptureReadinessRejectsProofGatedCapture(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"  if (readiness.Cancelled()) return CaptureResult::Cancelled;\n  try {",
			"  if (readiness.Cancelled() || !readiness.Ready()) return CaptureResult::Cancelled;\n  try {", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "connect did not capture without a proven provider") {
		t.Fatalf("proof-gated-capture negative control was not detected: %v\n%s", err, output)
	}
}

// A Stop published while the capture goes in must roll it back: drop the
// per-step cancellation check and require the spec to fail.
func TestCaptureReadinessRejectsIgnoredCancellation(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"      if (readiness.Cancelled()) {\n        rollback();\n        return CaptureResult::Cancelled;\n      }\n",
			"", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "a cancelled capture") {
		t.Fatalf("ignored-cancellation negative control was not detected: %v\n%s", err, output)
	}
}

// Proof churn rolling a committed capture back is the deferred design again.
func TestCaptureReadinessRejectsProofChurnRollback(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"      if (readiness.Cancelled()) {\n        rollback();",
			"      if (readiness.Cancelled() || !readiness.Ready()) {\n        rollback();", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "connect did not capture") {
		t.Fatalf("proof-churn-rollback negative control was not detected: %v\n%s", err, output)
	}
}

// The destination gate must start closed: a device with no destination routes a
// captured packet locally with the kill switch off.
func TestCaptureReadinessRejectsAnOpenDestinationGate(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source, "std::atomic<bool> open_{false};", "std::atomic<bool> open_{true};", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "the gate started open") {
		t.Fatalf("open-gate negative control was not detected: %v\n%s", err, output)
	}
}

// The callbacks are authoritative: a level read that returns after a callback
// must not overwrite it.
func TestCaptureReadinessRejectsALevelOverCallback(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"    if (!heard_) open_.store(hasDestination, std::memory_order_release);",
			"    open_.store(hasDestination, std::memory_order_release);", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "a level read overwrote a newer destination callback") {
		t.Fatalf("level-over-callback negative control was not detected: %v\n%s", err, output)
	}
}

// The old native order installed routes before starting the consumer. This
// control must compile and fail at the injected route effect, not at compilation.
func TestCaptureReadinessRejectsCaptureBeforePump(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"{CaptureStage::Prepare, CaptureStage::Firewall,\n                             CaptureStage::Network, CaptureStage::Connected}",
			"{CaptureStage::Network, CaptureStage::Firewall,\n                             CaptureStage::Prepare, CaptureStage::Connected}", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "before the packet consumer was ready") {
		t.Fatalf("capture-before-pump negative control was not detected: %v\n%s", err, output)
	}
}

// Restore the old event-delivery dependency in a temporary production header:
// a network change invalidates proof only if a watcher is currently registered.
func TestCaptureReadinessRejectsLostNetworkEvent(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"session->NetworkChanged(eventMillis);\n    notify(session, eventMillis);",
			"if (notify(session, eventMillis)) session->NetworkChanged(eventMillis);", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "network event without a watcher retained pre-event proof") {
		t.Fatalf("lost-network-event negative control was not detected: %v\n%s", err, output)
	}
}

// A stall's proof barrier that also queued a network change: the device was
// kicked for a load stall that moved nothing.
func TestCaptureReadinessRejectsAStallThatQueuesANetworkChange(t *testing.T) {
	t.Parallel()
	program := captureTestProgram(t, func(source string) string {
		return strings.Replace(source,
			"proofSinceMillis_ = nowMillis;\n    ++revision_;\n",
			"proofSinceMillis_ = nowMillis;\n    ++networkRevision_;\n    ++revision_;\n", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "a stall queued a network change for the device") {
		t.Fatalf("stall-network-change negative control was not detected: %v\n%s", err, output)
	}
}
