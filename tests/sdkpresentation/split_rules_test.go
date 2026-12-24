// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The service's upkeep of the split rules (owner decisions, 2026-12-21) as
// C++ specs against its own headers: the decisions in Service/SplitRules.h
// (app/tools/split-rules-tests.cpp) and the flow-owner lookup's answer in
// Service/FlowOwner.h (app/tools/flow-owner-tests.cpp), with negative controls
// that rewrite a copy of a header to its old behavior.

// The headers the specs compile against, copied so a control can rewrite one.
var splitRulesHeaders = []string{"SplitRules.h", "FlowOwner.h"}

// Builds `harness` against a copy of the service headers, `mutate` applied to
// the one named `mutated`, and returns the program's path.
func splitRulesProgram(t *testing.T, harness string, mutated string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("split rules tests require a C++20 compiler: ", err)
	}
	root := tests.RepositoryRoot(t)
	includeDir := t.TempDir()
	for _, header := range splitRulesHeaders {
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
	program := filepath.Join(includeDir, strings.TrimSuffix(harness, ".cpp"))
	// the copies first, then Common for ThreadGuard.h, which FlowOwner.h uses
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-I" + includeDir,
		"-I" + filepath.Join(root, "app", "src", "Common")}
	args = append(args, provideJsonFlags(t)...)
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

// The rules' decisions: which programs go out directly, the named apps'
// children the firewall names with them, the connections a change resets so
// they reconnect on their new path, and the service's kept copy.
func TestSplitRules(t *testing.T) {
	t.Parallel()
	project := tests.ReadServiceSource(t, "Service.vcxproj")
	for _, entry := range []string{`<ClInclude Include="SplitRules.h" />`, `<ClInclude Include="SplitConnections.h" />`,
		`<ClCompile Include="SplitConnections.cpp" />`} {
		if !strings.Contains(project, entry) {
			t.Errorf("Service.vcxproj does not list %s", entry)
		}
	}
	if output, err := exec.Command(splitRulesProgram(t, "split-rules-tests.cpp", "", nil)).CombinedOutput(); err != nil {
		t.Fatalf("split rules: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A change of the rules resets the connections it moves: the control keeps
// every connection on its old path, as before, and the spec sees it.
func TestSplitRulesResetsMovedConnections(t *testing.T) {
	t.Parallel()
	program := splitRulesProgram(t, "split-rules-tests.cpp", "SplitRules.h", func(source string) string {
		return strings.Replace(source, "  if (before == after) return out;\n", "  return out;\n", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "excluding an app resets its connection through the tunnel") {
		t.Fatalf("the spec passes with no connection ever reset:\n%s", output)
	}
}

// The lookup answers only for a pinned app, with the rule's own id, and does
// nothing while none is pinned; it is right at a flow's first packet; UDP,
// dual-stack and v4-mapped sockets answer their flows; a reused pid is named
// again; and a slow read holds the packet path no longer than the max wait.
func TestFlowOwnerAnswersOnlyForPinnedApps(t *testing.T) {
	t.Parallel()
	if output, err := exec.Command(splitRulesProgram(t, "flow-owner-tests.cpp", "", nil)).CombinedOutput(); err != nil {
		t.Fatalf("flow owner: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Replaces each `from` with its `to` in a copy of a header, once each, and
// fails the test when one is not there: a control must rewrite exactly the
// code it names.
func replaceEach(t *testing.T, source string, pairs ...string) string {
	t.Helper()
	for i := 0; i+1 < len(pairs); i += 2 {
		if !strings.Contains(source, pairs[i]) {
			t.Fatalf("negative control: the header no longer has %q", pairs[i])
		}
		source = strings.Replace(source, pairs[i], pairs[i+1], 1)
	}
	return source
}

// Runs the flow-owner spec against FlowOwner.h with `pairs` replaced, and
// requires it to fail naming `want`.
func requireFlowOwnerSpecFails(t *testing.T, want string, pairs ...string) {
	t.Helper()
	program := splitRulesProgram(t, "flow-owner-tests.cpp", "FlowOwner.h", func(source string) string {
		return replaceEach(t, source, pairs...)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "FAIL "+want) {
		t.Fatalf("the spec does not fail on %q:\n%s", want, output)
	}
}

// A control: a lookup that answers with the owner of any flow it can
// attribute pins every app connect is told about, and the spec fails on it.
func TestFlowOwnerAnsweringEveryOwnerFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "with no app pinned every flow is answered with no app",
		"    if (!HasPinnedApps()) return {};\n    if (key.protocol != kFlowProtocolTcp",
		"    if (key.protocol != kFlowProtocolTcp",
		"      if (foldedId == folded) return id;\n    }\n    return {};\n",
		"      if (foldedId == folded) return id;\n    }\n    return imagePath;\n")
}

// The root cause, as a control: a lookup that answers from the newest read
// and only schedules another on a miss, as this one did (a read about once a
// second), leaves a flow opened since that read unpinned, and connect keeps
// that answer for the flow's life. The spec fails on it. The control checks
// for the read without letting go of the lock: a zero-length wait lets go of
// it, and the worker could finish the read in that gap.
func TestFlowOwnerAnsweringFromTheLastReadFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a flow opened after the newest read is answered at its first packet",
		"readDone_.wait_for(lock, maxWait_, [&] {\n      return target <= readsDone_ || !running_;\n    });",
		"target <= readsDone_;")
}

// A control: matching a UDP flow only to a socket bound to its exact address
// misses the sockets bound to every address, which most UDP sockets are, and
// the spec fails on it.
func TestFlowOwnerUdpExactAddressOnlyFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a UDP socket bound to every address (0.0.0.0) answers its flows",
		"    if (key.version == FlowIpVersion::V4) {\n      if (auto pid = Get(udpAny4_, key.sourcePort)) return pid;\n    }\n    return Get(udpAny6_, key.sourcePort);\n",
		"    return std::nullopt;\n")
}

// A control: trusting a known pid's image without checking that the process
// is the same one (its creation time) takes a reused pid for the old app, and
// the spec fails on it.
func TestFlowOwnerTrustingAReusedPidFails(t *testing.T) {
	t.Parallel()
	requireFlowOwnerSpecFails(t, "a pid the OS gave to another process is named again",
		"it->second.process.createdTime == process.createdTime",
		"it->second.process.createdTime != 0")
}
