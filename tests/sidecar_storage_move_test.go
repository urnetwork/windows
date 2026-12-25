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

	// that it can't come back and costs credit stands in the offer, whose button the
	// controller allows
	provideRequire(t, "OfferLines", definitionBody(t, name, page, "std::vector<hstring> OfferLines(const Move& move) {"),
		"storage_move_offer_no_way_back", "storage_move_offer_cost", "if (!move.blocked_id.empty()) return lines;")
	provideRequireOrder(t, "ShowAct", page, "if (!move->can_start) {", `Loc("storage_move_offer_action")`)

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
	provideRequireOrder(t, "ShowLost", question, "storage_move_lost_gone", "c.goOnWithout(version)")
	provideRequire(t, "ShowLost", question, "storage_move_lost_changes", ".danger = true", ".agrees = true",
		`parts.leave = Loc("storage_move_lost_wait");`)

	// the core's own words are English, so a person who moves for a Team never reads them
	provideRequireOrder(t, "FailedText", definitionBody(t, name, page, "hstring FailedText(const Move& move) {"),
		`move.reason_id == "upgrade"`, "winrt::to_hstring(move.error_text)")

	// the page where the Team is bought opens this one, and asks again when it is back
	const planName = "TeamPlanScreen.cpp"
	plan := stripComments(readAppSource(t, "Sidecar/Areas/Account/"+planName))
	provideRequire(t, planName, plan, `context().open({"ST7", storage::kMoveForTeam});`,
		"if (came && moves_) Act([](const PlanController& c) { c.refresh(); });")
}
