// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

const recordErasePage = "Sidecar/Areas/Settings/RecordEraseScreen.cpp"

// The page without its previews.
func recordEraseSource(t *testing.T) string {
	t.Helper()
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, recordErasePage)), "constexpr int64_t kSampleTime")
	return page
}

func TestSidecarRecordEraseWords(t *testing.T) {
	runToolSpec(t, "sidecar-record-erase-tests")
}

// A yes here destroys the person's history for good: one press on one button, for the count
// that is drawn, and nothing else anywhere calls it.
func TestSidecarRecordEraseIsOnePressForWhatIsDrawn(t *testing.T) {
	page := recordEraseSource(t)
	for _, once := range []string{"c.erase(", "Erase(revision); }", `Loc("record_erase_yes")`, "AddYes(items, plan.revision);"} {
		if got := strings.Count(page, once); got != 1 {
			t.Errorf("%s has %q in %d places, want 1", recordErasePage, once, got)
		}
	}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name != recordErasePage && strings.Contains(StripComments(source), "SidecarRecordEraseViewController") {
			t.Errorf("%s has the controller that erases", name)
		}
	}
	erase := memberBody(t, page, "void Erase(int64_t revision) {")
	requireInOrder(t, recordErasePage, erase, "shown_->plan->revision != revision || said_ == revision) return;",
		"said_ = revision;", "c.erase(revision);")
	yes := memberBody(t, page, "void AddYes(Items& items, int64_t revision) {")
	requireInOrder(t, recordErasePage, yes, "if (!shown_->can_erase) return;", `Loc("record_erase_undone")`,
		`Loc("record_erase_yes")`, ".danger = true", ".busy = said_ == revision", ".plain = true")
	// it is no foot of the page, whose button is the filled one, and opening the page erases nothing
	if strings.Contains(page, "SetFoot(") || strings.Contains(page, "SetAction(") {
		t.Error("the page has a button of its own beside the one under what stays")
	}
	opens := memberBody(t, page, "void OpenController() {")
	for _, act := range []string{"erase(", "retry(", "takeTeam(", "takeSession("} {
		if strings.Contains(opens, "c."+act) {
			t.Errorf("opening the page calls %s", act)
		}
	}
	ProvideRequire(t, recordErasePage, opens, "c.openSession(of)", "c.openMessage(of, entries)", "c.openTeamEntry(of, entries)")
}

// All that goes and all that stays is on the page before the button, and while it is counted
// again there is none.
func TestSidecarRecordEraseSaysWhatStaysFirst(t *testing.T) {
	page := recordEraseSource(t)
	plan := memberBody(t, page, "void AddPlan(Items& items, const Plan& plan, bool stands) {")
	requireInOrder(t, recordErasePage, plan, `Loc("record_erase_goes")`, `Loc("record_erase_stays")`, "if (!stands) return;",
		"if (plan.can_take_session) {", "if (plan.can_take_team) AddTeam(items);", "AddYes(items, plan.revision);")
	steps := memberBody(t, page, "Items StepItems() {")
	ProvideRequire(t, recordErasePage, steps, "if (now.plan) AddPlan(items, *now.plan, false);",
		"if (now.plan) AddPlan(items, *now.plan, true);")
	requireInOrder(t, recordErasePage, steps, "SidecarRecordEraseStepPlanning", "SidecarRecordEraseStepReview",
		"SidecarRecordEraseStepErasing", "SidecarRecordEraseStepChecking", "SidecarRecordEraseStepDone",
		"SidecarRecordEraseStepGoesOn", "SidecarRecordEraseStepRefused", "SidecarRecordEraseStepPartial",
		"SidecarRecordEraseStepFailed", `Loc("record_erase_unsure")`)
	// one that is under way isn't gone back from: the page is left, and it goes on
	leave := memberBody(t, page, "void Leave() {")
	requireInOrder(t, recordErasePage, leave, "SidecarRecordEraseStepErasing", "SidecarRecordEraseStepChecking",
		"if (opened_ || runs) {", "context().back();", "c.back();")
	// a name is one line of text
	ProvideRequire(t, recordErasePage, page, "OneLine(found.label)", "OneLine(plan.label)")
	for _, forbidden := range []string{"to_hstring(found.label", "to_hstring(plan.label", "Hyperlink", "OpenUrl", "Log"} {
		if strings.Contains(page, forbidden) {
			t.Errorf("%s has %s", recordErasePage, forbidden)
		}
	}
}

// The ways to it: Privacy, a flagged entry of the Team's record, a session and a message that the
// record has.
func TestSidecarRecordEraseIsReached(t *testing.T) {
	const privacyName = "Sidecar/Areas/Settings/PrivacyScreen.cpp"
	privacy := StripComments(ReadAppSource(t, privacyName))
	requireInOrder(t, privacyName, memberBody(t, privacy, "void ShowList() {"), "AddSaved(items);", `Loc("record_erase_title")`,
		`context().open({kRecordErase, ""});`, "HasHarnessFiles(shown_->now)")
	flag := memberBody(t, privacy, "void ShowFlag(const urnet::SidecarPrivacyTeamFlag& flag) {")
	requireInOrder(t, privacyName, flag, "if (flag.CanErase) {", `Loc("record_erase_menu")`,
		"EraseEntryArgument(flag.LogId, flag.EntryId)", "context().open({kRecordErase, argument});")
	if strings.Contains(privacy, "EraseCommand") {
		t.Error("Privacy sends the person to a command")
	}
	const runName = "Sidecar/Areas/Bot/RunScreen.cpp"
	run := StripComments(ReadAppSource(t, runName))
	requireInOrder(t, runName, memberBody(t, run, "void DrawMenu() {"), "if (has && !runId_.empty()) {", `Loc("record_erase_menu")`,
		"settings::EraseSessionArgument(runId_)")
	views := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/ThreadViews.cpp"))
	ProvideRequireOrder(t, "ThreadViews.cpp", views, "text.Tag(row.entry_ids.empty()",
		"settings::EraseMessageArgument(row.run_id, row.entry_ids)", "SetErases(whole_, row);", "SetErases(output_, row);")
	menu := DefinitionBody(t, "RunSecrets.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/RunSecrets.cpp")), "RedactMenu::RedactMenu(")
	ProvideRequire(t, "RedactMenu", menu, `if (!message.empty()) add("record_erase_menu", [erase, message] { erase(message); });`)
}
