// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The rules of the Bot's programs (App/Sidecar/Areas/Programs/ProgramRules.h) as a C++
// spec, with negative controls that rewrite a copy of the header.

const sidecarProgramRules = "app/src/App/Sidecar/Areas/Programs/ProgramRules.h"

func sidecarProgramsProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar programs spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, sidecarProgramRules))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
	}
	dir := t.TempDir()
	copied := filepath.Join(dir, "Sidecar", "Areas", "Programs")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(copied, "ProgramRules.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "sidecar-programs-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+dir,
		filepath.Join(root, "app", "tools", "sidecar-programs-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-programs-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarPrograms(t *testing.T) {
	output, err := exec.Command(sidecarProgramsProgram(t, nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar programs: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each control breaks one rule, and the spec must say which.
func TestSidecarProgramsRejects(t *testing.T) {
	for _, control := range []struct{ name, old, replacement, want string }{
		{"a program taken for an agent", "if (ids[0] != kProgramRoute) return", "if (ids.size() < 3) return",
			"FAIL a program without a run is no agent's"},
		{"boxes too narrow for large text", "(kGraphCell * std::max(textScale, 1.0))", "(kGraphCell * std::min(textScale, 1.0))", "FAIL large text takes twice the room"},
		{"an arrow of a line without length", "if (length <= 0) return {to, to};", "", "FAIL a line of no length has no arrow"},
		{"cells that count from their own start", "before += count;", "before = 0;", "FAIL a cell says the items it is of"},
		{"a line without its sign", `"\xE2\x88\x92 "`, `"  "`, "FAIL each line taken out has its sign"},
		{"a day there never is", "return day.ok() ? std::optional(day) : std::nullopt;", "return day;", "FAIL a day there never is, is none"},
		{"choices beside what was sent", "(state.forGoal || state.sent)", "state.forGoal", "FAIL nothing is chosen once it was sent"},
		{"a link for a word that isn't known", "return LinkFor::Unsaid;", "return LinkFor::Team;", "FAIL any other word claims nothing about who can read it"},
	} {
		t.Run(control.name, func(t *testing.T) {
			program := sidecarProgramsProgram(t, func(source string) string {
				return replaceSlowOnce(t, "ProgramRules.h", source, control.old, control.replacement)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil {
				t.Fatalf("negative control was not detected:\n%s", output)
			}
			if !strings.Contains(string(output), control.want) {
				t.Errorf("negative control did not fail %q:\n%s", control.want, output)
			}
		})
	}
}

// A skill's report names its runs by their place: without the skill, with it, and with each
// of its rewordings. What a score carries as its text is the whole file (T53).
func TestSidecarSkillReportNamesItsRuns(t *testing.T) {
	const name = "TemplateResultsScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Programs/"+name))
	_, scores, found := strings.Cut(page, "for (const auto& score : ValuesOf(report.scores)) {")
	if !found {
		t.Fatalf("%s doesn't list the scores of a report", name)
	}
	scores, _, _ = strings.Cut(scores, "scores.rows.push_back(")
	ProvideRequireOrder(t, name, scores, "if (at == 0) {", `"templates_without_skill"`)
	ProvideRequireOrder(t, name, scores, "} else if (ofSkill) {",
		`wording = Loc(at == 1 ? "templates_with_skill" : "templates_skill_reworded");`)
}

// While nobody provides what templates and skills run in, their pages can be read and
// nothing on them can be pressed (T51, T54 to T56). Both draw their button from ReviewOf,
// which knows that; the snapshot's own review doesn't always say it.
func TestSidecarProgramsNotYet(t *testing.T) {
	areas := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas")
	for _, screen := range []string{"TemplatesScreen.cpp", "SkillsScreen.cpp"} {
		content, err := os.ReadFile(filepath.Join(areas, "Programs", screen))
		if err != nil {
			t.Fatal(err)
		}
		source := string(content)
		if !strings.Contains(source, "ReviewOf(shown_->review, shown_->install_state)") {
			t.Errorf("%s doesn't ask whether anybody can do it yet", screen)
		}
		if !strings.Contains(source, "ReviewButton(ReviewNow(),") || strings.Count(source, "shown_->review") != 1 {
			t.Errorf("%s draws from the snapshot's own review", screen)
		}
	}
	content, err := os.ReadFile(filepath.Join(areas, "Bot", "ReviewParts.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	_, button, _ := strings.Cut(string(content), "kit::Action ReviewButton(")
	button, _, _ = strings.Cut(button, "return {};")
	if !strings.Contains(button, "review->problem == urnet::SidecarReviewProblemNotYet") {
		t.Error("a review that nobody can act on yet has a button")
	}
}
