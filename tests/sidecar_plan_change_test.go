// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Another amount for the monthly plan: the page draws the shared controller's rows, a press asks, and only the question's
// button changes anything, with the revision of the words that stood there.
func TestSidecarPlanChangeIsAgreedToOnce(t *testing.T) {
	name := "PlanChangePage.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanChangePage.cpp"))
	plans := DefinitionBody(t, name, page, "void PlanChangePage::AddPlans(std::vector<kit::Item>& items, const Change& change) const {")
	ProvideRequireOrder(t, name, plans, "if (row.can_now) {", "c.openPlan(id);")
	ProvideRequireOrder(t, name, plans, "PlanAtRenewalKey(row.at_renewal_id)", "c.askChange(id);")
	ask := DefinitionBody(t, name, page, "void PlanChangePage::DrawAsk() {")
	ProvideRequire(t, name, ask, "c.sendChange(revision);", ".enabled = !ask.revision.empty() && !line.empty(),", ".agrees = true};",
		"sheet.asked = winrt::to_string(line);", "sheet.canLeave = !sending;", `c.askChange("");`)
	// a change whose answer was lost isn't sent a second time
	ProvideRequire(t, name, ask, "const bool asks = !unknown && ask.state != urnet::SidecarComputeActionDone;")
	sends := 0
	for _, text := range appSourceFiles(t, ".cpp", ".h") {
		sends += strings.Count(StripComments(text), ".sendChange(")
	}
	if sends != 1 {
		t.Errorf("the plan is changed from %d places, want 1", sends)
	}
	// it is open for as long as somebody looks at it, one page at a time
	balance := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	ProvideRequireOrder(t, "BalanceScreen.cpp", balance, "~BalanceScreen() override {", "if (changeShown_) context().plans->CloseChange();")
	ProvideRequireOrder(t, "BalanceScreen.cpp", balance, "if (paygoShown_) context().plans->ClosePaygo();", "context().plans->OpenChange();")
}
