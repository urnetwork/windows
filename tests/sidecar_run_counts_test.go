// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

func TestSidecarRunCounts(t *testing.T) {
	runToolSpec(t, "sidecar-run-counts-tests")
}

// A run without a plan says what it did so far wherever a plan would say how far it is, and
// never that it has no goal.
func TestSidecarRunCountsStandWhereThePlanWould(t *testing.T) {
	const words = "Sidecar/Areas/Bot/WorkWords.cpp"
	progress := DefinitionBody(t, words, ReadAppSource(t, words), "hstring ProgressWords(const urnet::SidecarWorkStatus& status, bool page) {")
	requireInOrder(t, "ProgressWords", progress, "SidecarWorkKindNoGoal", "FactsLine({outcome, CountsWords(status.counts, page),",
		"program_status_agents_running")
	for path, want := range map[string]string{
		"Sidecar/Areas/Bot/RunCards.cpp":           "status && ShowsOverRun(*status)",
		"Sidecar/Areas/Bot/AgentScreen.cpp":        "CountsWords(facts.counts)",
		"Sidecar/Areas/Programs/PlanScreen.cpp":    "ProgressWords(status, true)",
		"Sidecar/Areas/Programs/ProgramScreen.cpp": "ProgressWords(status, true)",
	} {
		ProvideRequire(t, path, ReadAppSource(t, path), want)
	}
	for _, path := range []string{words, "Sidecar/Areas/Bot/RunCards.cpp", "Sidecar/Areas/Programs/PlanScreen.cpp"} {
		if strings.Contains(ReadAppSource(t, path), "program_status_no_goal") {
			t.Errorf("%s says that a run has no goal", path)
		}
	}
}
