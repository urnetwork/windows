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
	requireInOrder(t, name, sheets, "if (now.refusal) {", "AddRefusal(sheet, *now.refusal, starts, acts);")
	ProvideRequire(t, name, sheets, "if (form.can_run_by) AddDue(", "AddPlaces(sheet.items, form, starts, acts);",
		"place.this_ ? Loc(\"programs_place_this_device\") : NameText(place.name)")
	name = "ProgramScreen.cpp"
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Programs/ProgramScreen.cpp"))
	if starts := strings.Count(screen, "c.startRun();"); starts != 1 {
		t.Errorf("a run is started from %d places, want 1", starts)
	}
	way := memberBody(t, screen, "void TakeWayOut() {")
	requireInOrder(t, name, way, "if (refusal.needs_tiers) {", "readsTiers_ = true;", "away_ = true;")
	// the form steps back and is there again: the controller keeps it open
	requireInOrder(t, name, way, "away_ = true;", "Redraw();", "opens();")
	if strings.Contains(way, "closeSheet") {
		t.Error("the way out closes the form, and what was typed is gone")
	}
	requireInOrder(t, name, screen, "bool FocusRow(const Route& closed) override {", "if (away_) {", "DrawSheet();")
}
