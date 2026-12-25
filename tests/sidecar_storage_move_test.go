// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The move of a network's storage to our servers before a Team is bought (Areas/Storage/
// StorageMoveScreen.cpp): what is said before the yes, and what can't be undone.
func TestSidecarStorageMovesForATeam(t *testing.T) {
	const name = "StorageMoveScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/"+name))

	// that it can't come back, what it costs and whom it gives full access stand in the
	// offer, whose button the controller allows
	offer := DefinitionBody(t, name, page, "std::vector<kit::Item> OfferItems(const Move& move) {")
	said := []string{"storage_move_offer_cost", "storage_move_offer_plan_end", "storage_move_offer_follows",
		"storage_move_offer_let_in", "storage_move_offer_paired", "storage_move_offer_second",
		"storage_move_offer_no_way_back", "storage_move_offer_no_charge"}
	for i := range said[1:] {
		ProvideRequireOrder(t, "OfferItems", offer, said[i], said[i+1])
	}
	ProvideRequireOrder(t, "ShowAct", page, "if (!move->can_start) {", ".label = OfferAct(*move)")
	ProvideRequire(t, name, page, "if (controller && forTeam) controller.lookForTeam();",
		"if (controller && forPro) controller.lookForPro();")

	// going on without a device takes it out of the network: only from the question, which
	// says so, and for the plan that it showed
	if count := strings.Count(page, "c.goOnWithout("); count != 1 {
		t.Errorf("%s goes on without a device in %d places", name, count)
	}
	_, question, found := strings.Cut(page, "\n  void ShowLost() {\n")
	if !found {
		t.Fatal("the page asks no question before it goes on without a device")
	}
	question, _, _ = strings.Cut(question, "\n  }\n")
	ProvideRequireOrder(t, "ShowLost", question, "storage_move_lost_gone", "c.goOnWithout(version)")
	ProvideRequire(t, "ShowLost", question, "storage_move_lost_changes", ".danger = true", ".agrees = true",
		`parts.leave = Loc("storage_move_lost_wait");`)

	// the core's own words are English, so a person who moves for a Team never reads them
	ProvideRequireOrder(t, "FailedText", DefinitionBody(t, name, page, "hstring FailedText(const Move& move) {"),
		"if (IsForPlan(move) ||", "winrt::to_hstring(move.error_text)")

	// a device that was removed here leaves the network, or stays, by the person's answer,
	// and neither answer is the page's to propose
	_, removed, found := strings.Cut(page, "\n  void AddRemoved(std::vector<kit::Item>& head, const Move& move) {\n")
	if !found {
		t.Fatal("the page doesn't ask about a device that was removed here")
	}
	removed, _, _ = strings.Cut(removed, "\n  }\n")
	ProvideRequire(t, "AddRemoved", removed, "c.answerRemovedDevice(key, remove)", ".equal = true",
		`answer("storage_move_removed_remove", true)`, `answer("storage_move_removed_keep", false)`)

	// the text for support waits in its field: only the person sends it
	ProvideRequire(t, name, page, "support::ProposedDraft() = text;", "context().follow(Section::Support, {});")
	const supportName = "SupportScreen.cpp"
	support := StripComments(ReadAppSource(t, "Sidecar/Areas/Support/"+supportName))
	_, proposed, found := strings.Cut(support, "\n  void TakeProposed() {\n")
	if !found {
		t.Fatal("Support's page takes no text that another page wrote")
	}
	proposed, _, _ = strings.Cut(proposed, "\n  }\n")
	ProvideRequire(t, "TakeProposed", proposed, "std::exchange(ProposedDraft(), {})", "if (!inSight_ ||")
	if strings.Contains(proposed, ".send(") {
		t.Error("Support's page sends a text that the person hasn't seen")
	}

	// the page where the Team is bought opens this one, and asks again when it is back
	const planName = "TeamPlanScreen.cpp"
	plan := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+planName))
	ProvideRequire(t, planName, plan, `context().open({"ST7", storage::kMoveForTeam});`,
		"if (came && moves_) Act([](const PlanController& c) { c.refresh(); });")
}
