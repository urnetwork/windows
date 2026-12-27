// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A run that didn't start says why under the form, which keeps what was typed, and nothing starts it again but a press.
func TestSidecarProgramRunSaysWhyItDidNotStart(t *testing.T) {
	name := "ProgramSheets.cpp"
	sheets := StripComments(ReadAppSource(t, "Sidecar/Areas/Programs/ProgramSheets.cpp"))
	ProvideRequireOrder(t, name, sheets, "if (now.refusal) {", "AddRefusal(sheet, *now.refusal, starts, acts);")
	ProvideRequire(t, name, sheets, "if (form.can_run_by) AddDue(", "AddPlaces(sheet.items, form, starts, acts);",
		"place.this_ ? Loc(\"programs_place_this_device\") : NameText(place.name)")
	name = "ProgramScreen.cpp"
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Programs/ProgramScreen.cpp"))
	if starts := strings.Count(screen, "c.startRun();"); starts != 1 {
		t.Errorf("a run is started from %d places, want 1", starts)
	}
	way := DefinitionBody(t, name, screen, "void TakeWayOut() {")
	ProvideRequireOrder(t, name, way, "if (refusal.needs_tiers) {", "readsTiers_ = true;", "return;")
	// the form steps back and is there again: the controller keeps it open
	ProvideRequireOrder(t, name, way, "away_ = true;", "Redraw();", "opens();")
	if strings.Contains(way, "closeSheet") {
		t.Error("the way out closes the form, and what was typed is gone")
	}
	ProvideRequireOrder(t, name, screen, "bool FocusRow(const Route& closed) override {", "if (away_) {", "DrawSheet();")
}
