// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The developer page's exit policy part (App/DeveloperExitPresentation.h): the
// built-in security rules generation of each exit's provider, in the exit's
// State cell. The C++ spec runs alone and against the generated sdk header,
// and the page's wiring is read from the app sources, which cannot be built
// off Windows.

// Compile and execute the developer exit spec: no policy part before the
// provider's first diagnostics, "unknown" for a provider without a
// generation, and the number otherwise.
func TestDeveloperExitPresentation(t *testing.T) {
	t.Parallel()
	RunDeveloperExitTests(t, BuildDeveloperExitTests(t))
}

// The page cannot be built off Windows, so its half is checked on its source:
// the exit table's State cell takes the policy part from the presentation for
// every exit, with the store's two strings, which exist in the neutral
// catalog with the generation's placeholder; the project lists the header.
func TestDeveloperExitPolicyGenerationWiring(t *testing.T) {
	page := ReadAppSource(t, "DeveloperPage.cpp")
	for _, want := range []string{
		`#include "DeveloperExitPresentation.h"`,
		`if (auto policy = developerexit::PolicyGenerationOf(e)) {`,
		`urnw::Format("dev_exit_policy_generation", *policy->generation)`,
		`urnw::Localized("dev_exit_policy_generation_unknown")`,
	} {
		if !strings.Contains(page, want) {
			t.Errorf("DeveloperPage.cpp is missing %q", want)
		}
	}
	// the part joins the State cell's parts after proven, before the cell is written
	proven := strings.Index(page, `if (e.Proven) state.push_back(DevW("dev_state_proven", L"proven"));`)
	policy := strings.Index(page, `developerexit::PolicyGenerationOf(e)`)
	written := strings.Index(page, `cells.state.Text(hstring{joined});`)
	if proven < 0 || policy < proven || written < policy {
		t.Error("the policy part is not composed into the State cell after proven")
	}

	root := RepositoryRoot(t)
	for key, want := range map[string]string{
		"dev_exit_policy_generation":         "policy generation {}",
		"dev_exit_policy_generation_unknown": "policy generation unknown",
	} {
		if got := ReswValue(t, root, "en", key); got != want {
			t.Errorf("%s = %q in the neutral catalog, want %q", key, got, want)
		}
	}
	if got := ReswValue(t, root, "de", "dev_exit_policy_generation"); got != "Richtliniengeneration {}" {
		t.Errorf("dev_exit_policy_generation de = %q", got)
	}

	project := ReadAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="DeveloperExitPresentation.h" />`) {
		t.Error("App.vcxproj does not list DeveloperExitPresentation.h")
	}
}
