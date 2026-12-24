// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"strings"
	"testing"
)

// The provide-while-disconnected specs: the lifecycle
// (Common/ProvideLifecycle.h) and the wire spec (Common/Protocol.h), each with
// negative controls that rewrite a copy of a header.

// Execute the lifecycle spec: the sdk tier for every mode connected and
// disconnected, the service's refusals, and the app's step for every state.
func TestProvideLifecycle(t *testing.T) {
	t.Parallel()
	program := ProvideTestProgram(t, "provide-lifecycle-tests.cpp", nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("provide lifecycle: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The defect: on Windows every mode provided only while connected. Put that
// rule back and Always, Auto and Network must fail while disconnected.
func TestProvideLifecycleRejectsProvidingOnlyWhileConnected(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"return SdkTierFor(mode, connected) != Tier::None;",
				"return connected && SdkTierFor(mode, connected) != Tier::None;", 1)
		},
	}, "always provides while disconnected")
}

// Auto provides publicly only while connected (the sdk); idle, it serves the
// user's own devices. A table that made it public while idle must fail.
func TestProvideLifecycleRejectsAutoPublicWhileIdle(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"return connected ? Tier::Public : Tier::Network;",
				"return connected ? Tier::Public : Tier::Public;", 1)
		},
	}, "tiers: auto disconnected")
}

// One device across connect and disconnect. A stop that is not the user's
// disconnect (the failsafe, a failed or replaced start, a logout, the service
// stopping) must not keep the device; a disconnect that ignored the armed floor
// would leave a provider beside the kill switch's block; and a connect must not
// take a provider-only device built for another identity.
func TestProvideLifecycleRejectsKeepingTheDeviceOnAnyStop(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"if (!facts.sessionDevice || !facts.disconnect) return false;",
				"if (!facts.sessionDevice) return false;", 1)
		},
	}, "one device: a stop that is not the user's disconnect")
}

// Providing keeps working under lockdown (owner decision, 2026-12-16): the
// kill switch's armed floor refusing the provider again, at the start or at a
// disconnect, or the app stopping one under it, fails the spec. These controls
// used to require the opposite.
func TestProvideLifecycleRejectsRefusingUnderTheArmedFloor(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"  if (state.tunnelSession) return ProviderRefusal::TunnelSession;\n",
				"  if (state.tunnelSession) return ProviderRefusal::TunnelSession;\n"+
					"  if (state.firewallInForce) return ProviderRefusal::KillSwitchArmed;\n", 1)
		},
	}, "refusal: none under the kill switch's armed floor")
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"  return DisconnectedStep::Start;\n}",
				"  if (facts.killSwitchArmed) {\n    return facts.providerRunning ? DisconnectedStep::Stop : DisconnectedStep::None;\n  }\n  return DisconnectedStep::Start;\n}", 1)
		},
	}, "step: providing starts under the kill switch's armed floor")
}

func TestProvideLifecycleRejectsPromotingAnotherIdentity(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"         a.instanceId == b.instanceId && a.deviceDescription == b.deviceDescription &&",
				"         a.deviceDescription == b.deviceDescription &&", 1)
		},
	}, "one device: a connect with a changed instance builds its own device")
}

// A rebuild that does not name a differing field leaves the next one to be
// traced by hand, as the connect's jwt refresh was.
func TestProvideLifecycleRejectsAnUnnamedDifference(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"  note(a.instanceId != b.instanceId, \"instance_id\");\n", "", 1)
		},
	}, "one device: the differing fields name instance_id")
}

// Nor beside a tunnel session: two devices under one identity.
func TestProvideLifecycleRejectsProviderBesideTunnel(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"  if (state.tunnelSession) return ProviderRefusal::TunnelSession;\n", "", 1)
		},
	}, "refusal: a tunnel session exists or is starting")
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"if (!facts.answered || facts.tunnelSession) return DisconnectedStep::None;",
				"if (!facts.answered) return DisconnectedStep::None;", 1)
		},
	}, "step: a tunnel session exists")
}

// Never stops a provider the app finds running; a step that left it running
// must fail.
func TestProvideLifecycleRejectsNeverLeavingTheProvider(t *testing.T) {
	t.Parallel()
	RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source,
				"return facts.providerRunning ? DisconnectedStep::Stop : DisconnectedStep::None;\n  }\n  // The kill switch's armed floor",
				"return DisconnectedStep::None;\n  }\n  // The kill switch's armed floor", 1)
		},
	}, "step: a running provider is stopped")
}
