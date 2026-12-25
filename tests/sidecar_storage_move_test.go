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
	page := stripComments(readAppSource(t, "Sidecar/Areas/Storage/"+name))

	// that it can't come back, what it costs and whom it gives full access stand in the
	// offer, whose button the controller allows
	offer := definitionBody(t, name, page, "std::vector<kit::Item> OfferItems(const Move& move) {")
	said := []string{"storage_move_offer_cost", "storage_move_offer_plan_end", "storage_move_offer_follows",
		"storage_move_offer_let_in", "storage_move_offer_paired", "storage_move_offer_second",
		"storage_move_offer_no_way_back", "storage_move_offer_no_charge"}
	for i := range said[1:] {
		provideRequireOrder(t, "OfferItems", offer, said[i], said[i+1])
	}
	provideRequireOrder(t, "ShowAct", page, "if (!move->can_start) {", ".label = OfferAct(*move)")
	provideRequire(t, name, page, "if (controller && forTeam) controller.lookForTeam();",
		"if (controller && forPro) controller.lookForPro();")

	// the person's second device asks for a yes of its own, and what they lose with it stands
	// on the page before the button
	state := memberBody(t, page, "void AddState(std::vector<kit::Item>& head, const Move& move) {")
	provideRequireOrder(t, "AddState", state, "if (IsAsk(move)) {", "storage_move_ask_body")
	names := memberBody(t, page, "void AddNames(std::vector<kit::Item>& head, const Move& move) {")
	provideRequireOrder(t, "AddNames", names, "const bool before = IsAsk(move) ||", "storage_move_trash")
	provideRequireOrder(t, "AddNames", names, "storage_move_trash", "storage_move_reconnect")
	act := memberBody(t, page, "void ShowAct() {")
	_, yes, found := strings.Cut(act, "} else if (IsOffer(*move) || IsAsk(*move)) {\n")
	if !found {
		t.Fatal("ShowAct has no button for the second device's yes")
	}
	yes, _, _ = strings.Cut(yes, "} else if (")
	provideRequire(t, "ShowAct", yes, "if (!move->can_start) {", `c.startMove(version, "");`,
		`{.label = Loc("not_now"), .run = [this] { Leave(); }, .plain = true}`)
	provideRequire(t, name, page, `if (IsAsk(move)) return Loc("storage_move_ask_title");`,
		`if (IsAsk(move)) return Loc("storage_move_ask_action");`)

	// a plan that isn't paid opens where that plan is paid, Pro's not the Team's page
	provideRequireOrder(t, "GoToPayment", memberBody(t, page, "void GoToPayment(const std::string& plan) {"),
		"plan == urnet::SidecarStorageMovePlanPro) {", `context().plans->Open(urnet::SidecarComputeSheetPlans, "storage");`)

	// going on without a device takes it out of the network: only from the question, which
	// says so, and for the plan that it showed
	if count := strings.Count(page, "c.goOnWithout("); count != 1 {
		t.Errorf("%s goes on without a device in %d places", name, count)
	}
	question := memberBody(t, page, "void ShowLost() {")
	provideRequireOrder(t, "ShowLost", question, "storage_move_lost_gone", "c.goOnWithout(version)")
	provideRequire(t, "ShowLost", question, "storage_move_lost_changes", ".danger = true", ".agrees = true",
		`parts.leave = Loc("storage_move_lost_wait");`)

	// the core's own words are English, so a person who moves for a Team never reads them
	provideRequireOrder(t, "FailedText", definitionBody(t, name, page, "hstring FailedText(const Move& move) {"),
		"if (IsForPlan(move) ||", "winrt::to_hstring(move.error_text)")

	// a device that was removed here leaves the network, or stays, by the person's answer,
	// and neither answer is the page's to propose
	removed := memberBody(t, page, "void AddRemoved(std::vector<kit::Item>& head, const Move& move) {")
	provideRequire(t, "AddRemoved", removed, "c.answerRemovedDevice(key, remove)", ".equal = true",
		`answer("storage_move_removed_remove", true)`, `answer("storage_move_removed_keep", false)`)

	// the text for support waits in its field: only the person sends it
	provideRequire(t, name, page, "support::ProposedDraft() = text;", "context().follow(Section::Support, {});")
	const supportName = "SupportScreen.cpp"
	support := stripComments(readAppSource(t, "Sidecar/Areas/Support/"+supportName))
	_, proposed, found := strings.Cut(support, "\n  void TakeProposed() {\n")
	if !found {
		t.Fatal("Support's page takes no text that another page wrote")
	}
	proposed, _, _ = strings.Cut(proposed, "\n  }\n")
	provideRequire(t, "TakeProposed", proposed, "std::exchange(ProposedDraft(), {})", "if (!inSight_ ||")
	if strings.Contains(proposed, ".send(") {
		t.Error("Support's page sends a text that the person hasn't seen")
	}

	// the page where the Team is bought opens this one, and asks again when it is back
	const planName = "TeamPlanScreen.cpp"
	plan := stripComments(readAppSource(t, "Sidecar/Areas/Account/"+planName))
	provideRequire(t, planName, plan, `context().open({"ST7", storage::kMoveForTeam});`,
		"if (came && moves_) Act([](const PlanController& c) { c.refresh(); });")
}

// The body of a member that is defined in its class, by its whole first line.
func memberBody(t *testing.T, page string, head string) string {
	t.Helper()
	_, body, found := strings.Cut(page, "\n  "+head+"\n")
	if !found {
		t.Fatalf("the page has no %s", head)
	}
	body, _, _ = strings.Cut(body, "\n  }\n")
	return body
}
