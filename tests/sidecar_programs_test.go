// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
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
		{"a digest told though Windows refused it", "if (shown) told(key);", "told(key);", "FAIL one that Windows refused is not told"},
		{"a digest shown against the person's setting", "if (!permitted) return false;", "(void)permitted;", "FAIL with the notifications off it is neither shown nor told"},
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

// A repository that gets no plan says why under its field, in place of the review's general line, and
// leads at most to one page: the connections, or that repository's own page in Storage.
func TestSidecarTemplateRepositoryProblem(t *testing.T) {
	const name = "Sidecar/Areas/Programs/TemplatesScreen.cpp"
	screen := StripComments(ReadAppSource(t, name))
	ProvideRequire(t, name, screen, "form_.Show(std::move(items), HasRepositoryProblem(*form) ? ReviewProblem{} : ReviewProblem(ReviewNow()));",
		"if (HasRepositoryProblem(form)) AddRepositoryProblem(items, *form.repository_problem);")
	problem := memberBody(t, screen, "void AddRepositoryProblem(std::vector<kit::Item>& items, const urnet::SidecarTemplateRepositoryProblem& problem) {")
	ProvideRequireOrder(t, name, problem, "RepositoryProblemWordsOf(problem.id)", "InSentence(NameText(problem.name))",
		"InSentence(NameText(problem.other))", `context().open({"connected_services", ""});`,
		"storage::RepositoryArgument(problem.repository_key)", `context().open({"ST3", argument});`)
	// one of the person's own is picked by its name, and its key is shown nowhere
	own := memberBody(t, screen, "SheetParts OwnSheet(const Form& form) {")
	ProvideRequireOrder(t, name, own, `PartReadItem("own", form.repositories_read,`, `Loc("templates_repository_pick_none")`,
		`Loc("storage_repositories_failed")`, ".title = NameText(one.name)", "c.setRepository(key);", "OpenSheet({});")
	if strings.Contains(screen, "to_hstring(one.key)") || strings.Contains(screen, "PathText(one.key)") || strings.Contains(screen, "NameText(one.key)") {
		t.Error("a repository's key is shown")
	}
	ProvideRequire(t, name, screen, "if (form.teach && !(form.repository.empty() && form.repository_name.empty())) {")
	if parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Programs/TemplateParts.cpp")); !strings.Contains(parts, "plan.repository_name.empty() ? PathText(plan.repository) : NameText(plan.repository_name)") {
		t.Error("a plan for one of the person's own repositories doesn't name it")
	}
	const words = "Sidecar/Core/TemplateRepositoryWords.h"
	table := ReadAppSource(t, words)
	for id, names := range map[string]string{
		"connect": "", "two_connections": ", 2", "models": ", 1", "write": ", 1", "read": ", 1", "host": "", "renamed": ", 1",
		"enclave": ", 1", "empty": "", "large": "", "name": "", "browser": "",
	} {
		if row := `if (id == "` + id + `") return {"templates_repository_` + id + `"` + names + `};`; !strings.Contains(table, row) {
			t.Errorf("%s lacks %s", words, row)
		}
	}
	const storageName = "Sidecar/Areas/Storage/StorageScreen.cpp"
	storage := StripComments(ReadAppSource(t, storageName))
	ProvideRequire(t, storageName, storage, "std::string opensOne_ = OneOf(route().argument);", "cameForOne_ = true;")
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

// A skill's price of 0 is one that can't be told now, not one of nothing (the sdk's sidecar_skill.go): neither the list (T54)
// nor the skill's page (T55) shows "$0.00 an hour", and the review tells it, or says what is wrong.
func TestSidecarSkillsShowNoPriceOfNothing(t *testing.T) {
	const name = "Sidecar/Areas/Programs/SkillsScreen.cpp"
	screen := StripComments(ReadAppSource(t, name))
	requireInOrder(t, "RowOf", memberBody(t, screen, "kit::Row RowOf(const urnet::SidecarSkill& skill, bool notYet) {"),
		"notYet || skill.price_per_hour_nano_usd == 0", "? kit::End::Go()", ": kit::End::Go(PerHourText(skill.price_per_hour_nano_usd)),")
	requireInOrder(t, "AddSkill", memberBody(t, screen, "void AddSkill(std::vector<kit::Item>& items, const urnet::SidecarSkill& skill, bool gets) {"),
		"if (gets && skill.price_per_hour_nano_usd != 0) {", ".title = PerHourText(skill.price_per_hour_nano_usd),")
	if got := strings.Count(screen, "PerHourText("); got != 2 {
		t.Errorf("%s shows a price in %d places, want 2", name, got)
	}
}

// The weekly digest's notification stands on a locked screen too (DESIGN-UI.md T72): it has
// the two counts and nothing else of what is left open, its click opens the list, and it is
// told by the rule that WeeklyCases of sidecar-programs-tests.cpp runs.
func TestSidecarWeeklyNoticeHasItsCountsAlone(t *testing.T) {
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	notice := readFileOrFail(t, filepath.Join(app, "Sidecar", "Areas", "Bot", "LeftOpenNotice.cpp"))
	controller := readFileOrFail(t, filepath.Join(app, "AppController.cpp"))

	start := strings.Index(notice, "kit::hstring LeftOpenNoticeWords(")
	if start < 0 {
		t.Fatal("LeftOpenNotice.cpp has no LeftOpenNoticeWords")
	}
	words, _, _ := strings.Cut(notice[start:], "\n}\n")
	fields := map[string]bool{}
	for _, field := range regexp.MustCompile(`notice\.(\w+)`).FindAllStringSubmatch(words, -1) {
		fields[field[1]] = true
	}
	if len(fields) != 2 || !fields["new_count"] || !fields["waiting_count"] {
		t.Errorf("the notification says more or less than its two counts: %v", fields)
	}
	for _, want := range []string{
		// a count of none is left out
		`0 < notice.new_count ? SayCount("bot_thr_weekly_new", notice.new_count) : kit::hstring{}`,
		`0 < notice.waiting_count ? SayCount("bot_thr_weekly_waiting", notice.waiting_count)`,
	} {
		if !strings.Contains(words, want) {
			t.Errorf("LeftOpenNoticeWords lacks %q", want)
		}
	}
	// the title is the setting's own name, and `told` has the one way through the rule
	for _, want := range []string{
		`callbacks_.show(std::wstring(Loc("agent_prefs_digest")), std::wstring(LeftOpenNoticeWords(*notice_)))`,
		`TellNext(`,
	} {
		if strings.Count(notice, want) != 1 {
			t.Errorf("LeftOpenNotice.cpp has %q %d times, want once", want, strings.Count(notice, want))
		}
	}
	if strings.Count(notice, "callbacks_.show(") != 1 || strings.Count(notice, ".told(") != 1 {
		t.Error("the digest is shown or told past the rule of TellNext")
	}
	for _, want := range []string{
		"return tray_.ShowBalloon(title, text, kBalloonLeftOpen);",
		"if (tag == kBalloonLeftOpen) OpenLeftOpen();",
	} {
		if !strings.Contains(controller, want) {
			t.Errorf("AppController.cpp lacks %q", want)
		}
	}
}
