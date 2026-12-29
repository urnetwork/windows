// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

const (
	skillLibraryPage = "Sidecar/Areas/Settings/SkillLibraryScreen.cpp"
	skillsPage       = "Sidecar/Areas/Programs/SkillsScreen.cpp"
)

// The page as it is drawn, without what its previews show.
func skillLibrarySource(t *testing.T) string {
	t.Helper()
	page, _, found := strings.Cut(StripComments(ReadAppSource(t, skillLibraryPage)), "constexpr int64_t kSampleTime")
	if !found {
		t.Fatalf("%s has no previews", skillLibraryPage)
	}
	return page
}

func TestSidecarSkillLibraryWords(t *testing.T) {
	runToolSpec(t, "sidecar-skill-library-tests")
}

// The page's row is the sdk's, by the id that its route has, and it is named.
func TestSidecarSkillLibraryIsARowOfSettings(t *testing.T) {
	ProvideRequire(t, "SettingsRows.cpp", ReadAppSource(t, "Sidecar/Areas/Settings/SettingsRows.cpp"),
		`if (id == "skills") return Loc("skills_kind_skills");`)
	ProvideRequire(t, "SettingsArea.cpp", ReadAppSource(t, "Sidecar/Areas/Settings/SettingsArea.cpp"), "settings::AddSkillLibrary(areas);")
	ProvideRequire(t, skillLibraryPage, ReadAppSource(t, skillLibraryPage),
		`constexpr const char* kSkills = "skills";`, "areas.AddScreen(kSkills, MakesScreen<SkillLibraryScreen>());")
}

// The library leaves this device, and a skill all of them, by the yes to a question alone. Each
// other act is one press, and no button of the page is the filled one.
func TestSidecarSkillLibraryAsksBeforeItDeletes(t *testing.T) {
	page := skillLibrarySource(t)
	for signature, wants := range map[string][]string{
		"void AskDelete() {": {`Loc("skill_library_delete_title")`, `Loc("skill_library_delete_body")`, "c.deleteLibrary();"},
		"void AskRemove(const std::string& key, const std::string& name) {": {
			`Say("models_remove_title", InSentence(name))`, `Loc("skills_own_remove_body")`, "c.removeOwnSkill(key);"},
	} {
		requireInOrder(t, signature, MemberBody(t, skillLibraryPage, page, signature), append(append([]string{"Ask({"}, wants...), ".danger = true")...)
	}
	for _, act := range []string{"c.deleteLibrary()", "c.removeOwnSkill(key)", "c.setLibraryOn(on)", "c.bringLibraryBack()", "c.updateLibrary()",
		"c.setReportOn(on)", "c.clearError()"} {
		if got := strings.Count(page, act); got != 1 {
			t.Errorf("%s calls %s in %d places, want 1", skillLibraryPage, act, got)
		}
	}
	for _, not := range []string{".primary = true", "SetFoot("} {
		if strings.Contains(page, not) {
			t.Errorf("%s has a filled button: %s", skillLibraryPage, not)
		}
	}
}

// What may be done with the library is the sdk's word, whatever its state is called: one that
// isn't here offers Download, and one that is held up Download now.
func TestSidecarSkillLibraryActsAreTheSdks(t *testing.T) {
	page := skillLibrarySource(t)
	acts := MemberBody(t, skillLibraryPage, page, "void AddLibraryActs(std::vector<kit::Item>& items, const Snapshot& now) {")
	requireInOrder(t, "AddLibraryActs", acts,
		"if (now.can_bring_back || now.bringing_back) {", `Loc("models_pull")`, ".busy = now.bringing_back",
		"if (now.can_update || now.updating) {", `Loc("auto_approvals_check_get")`, ".busy = now.updating",
		"if (now.can_delete || now.deleting) {", `Loc("delete")`, ".danger = true", ".busy = now.deleting")
	if strings.Contains(acts, "library_state_id") {
		t.Error("a button of the library goes by its state, not by what the sdk lets the person do")
	}
	library := MemberBody(t, skillLibraryPage, page, "void AddLibrary(std::vector<kit::Item>& items, const Snapshot& now) {")
	requireInOrder(t, "AddLibrary", library, "state == urnet::SidecarSkillLibraryNone) return;", `Loc("skill_library_title")`,
		"now.skill_count == 0", `Loc("skill_library_line_unknown")`, `SayCount("skill_library_line", now.skill_count, now.skill_count)`,
		".enabled = now.can_set_library_on")
	// a download that failed isn't said to be on its way, and says why
	requireInOrder(t, "AddLibrary", library, "now.updating ? hstring{} : NameText(now.problem_text)", "WhereWords(now, !problem.empty())",
		".supporting = problem")
}

// The library, the person's own skills and the report fail apart, each on its own card.
func TestSidecarSkillLibraryPartsFailApart(t *testing.T) {
	page := skillLibrarySource(t)
	requireInOrder(t, "Draw", MemberBody(t, skillLibraryPage, page, "void Draw(const Snapshot* snapshot) override {"),
		`CardRead("read", snapshot->read,`, "AddOwn(items, *snapshot);", `CardRead("report-read", snapshot->report_read,`, "AddMissing(items, *snapshot);")
	ProvideRequire(t, "CardRead", page, "part.inCard = true;", "part.skeletonRowCount = rowCount;")
	own := MemberBody(t, skillLibraryPage, page, "void AddOwn(std::vector<kit::Item>& items, const Snapshot& now) {")
	// that they can't be read is never that there are none
	requireInOrder(t, "AddOwn", own, `CardRead("own-read", now.read, Loc("skills_own_failed"),`, "if (!now.own_problem_text.empty()) {",
		"NameText(now.own_problem_text)", "} else if (skills.empty()) {", `Loc("skills_own_none")`)
	if strings.Count(page, "own_problem_text") != 2 {
		t.Error("another card says why the person's own skills can't be read")
	}
	// what went wrong stands with what it was about
	for act, body := range map[string]string{
		"SidecarSkillLibraryActRemoveSkill && now.error_key == skill.key": "kit::Row RowOf(const urnet::SidecarOwnSkill& skill, const Snapshot& now) {",
		`SidecarSkillLibraryActSetReport) AddProblem(`:                    "void AddMissing(std::vector<kit::Item>& items, const Snapshot& now) {",
	} {
		ProvideRequire(t, body, MemberBody(t, skillLibraryPage, page, body), act)
	}
}

// Each word that others wrote is drawn as text, by the helper that takes the controls and the
// marks out of it, and leads nowhere.
func TestSidecarSkillLibraryDrawsOthersWordsAsText(t *testing.T) {
	page := skillLibrarySource(t)
	ProvideRequire(t, skillLibraryPage, page, "NameText(errorText)", "NameText(now.problem_text)", "NameText(now.own_problem_text)",
		"NameText(skill.name)", "InSentence(name)", "bot::PathText(command.name)")
	skills := StripComments(ReadAppSource(t, skillsPage))
	row := MemberBody(t, skillsPage, skills, "kit::Row RowOf(const urnet::SidecarLibrarySkill& skill) {")
	requireInOrder(t, skillsPage, row, "NameText(skill.name)", "NameText(skill.description)", "PathText(skill.repository)", "NameText(skill.license)")
	for name, source := range map[string]string{skillLibraryPage: page, skillsPage: row} {
		for _, not := range []string{"to_hstring(", "Hyperlink", "OpenUrl", "LaunchUri", "MarkedText"} {
			if strings.Contains(source, not) {
				t.Errorf("%s has %s", name, not)
			}
		}
	}
}

// The session's switch is on the agent's page where the sdk says that it has one, over every
// other row of the card, and one that wasn't saved says why.
func TestSidecarAgentHasTheSkillLibrarysSwitch(t *testing.T) {
	const name = "Sidecar/Areas/Bot/AgentScreen.cpp"
	page := StripComments(ReadAppSource(t, name))
	requireInOrder(t, name, MemberBody(t, name, page, "void AddSkillLibrary(kit::Group& group, const Snapshot& now) {"),
		"if (!now.can_set_skill_library) return;", "SkillLibraryProblem(now.skill_library_error_id, now.skill_library_error_text)",
		`Loc("skill_library_title")`, "kit::End::Switch(now.skill_library_on,", "c.setSkillLibraryOn(on);")
	requireInOrder(t, name, MemberBody(t, name, page, "kit::Group PartsOf(const Snapshot& now) {"),
		"AddSkillLibrary(group, now);", "AddStarted(group, facts);", "AddPart(")
}

// What the search finds in SkillHub's library stands under the release's skills, said not to be
// read by us, and isn't there without a search or a library.
func TestSidecarSkillSearchTellsTheLibraryApart(t *testing.T) {
	page := StripComments(ReadAppSource(t, skillsPage))
	requireInOrder(t, skillsPage, MemberBody(t, skillsPage, page, "void Draw(const Snapshot* snapshot) override {"),
		"AddRelease(items, *snapshot);", "AddLibrary(items, *snapshot);")
	requireInOrder(t, skillsPage, MemberBody(t, skillsPage, page, "void AddLibrary(std::vector<kit::Item>& items, const Snapshot& now) {"),
		"if (!ShowsLibrary(now)) return;",
		`Loc("skill_library_from")`, `PartReadItem("library-read", now.library_read,`, "ValuesOf(now.library_skills)")
	ProvideRequire(t, skillsPage, MemberBody(t, skillsPage, page, "static bool ShowsLibrary(const Snapshot& now) {"),
		"now.library_read && now.library_read->state != urnet::SidecarReadUnavailable")
	// that the release has none is never that nothing was found
	ProvideRequire(t, skillsPage, page, `ShowsLibrary(now) ? "skills_none_found" : "search_none_found"`)
	row := MemberBody(t, skillsPage, page, "kit::Row RowOf(const urnet::SidecarLibrarySkill& skill) {")
	requireInOrder(t, skillsPage, row, `Loc("skills_get")`, "c.copyLibrarySkill(key);", "if (skill.getting)", "if (skill.is_owned)", `Loc("skill_library_owned")`)
	if got := strings.Count(page, "c.copyLibrarySkill("); got != 1 {
		t.Errorf("%s copies a skill from %d places, want 1", skillsPage, got)
	}
}
