// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A browser that asks for the logins gets them by a press on Allow and by nothing else: Enter allows none, the question is
// about the one browser whose code the person compared, and to close it is a no.
func TestABrowserIsLetInByAPressAlone(t *testing.T) {
	name := "BrowserAsk.cpp"
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/BrowserAsk.cpp"))
	draw := DefinitionBody(t, name, source, "void BrowserAsk::Draw() {")
	ProvideRequireOrder(t, name, draw, "if (std::exchange(asked_, id) != id) {", "slot_.Close();")
	ProvideRequire(t, name, draw, ".run = [this, id] { watch_->Allow(id); },", ".enabled = browser->can_act && !working,",
		".plain = true,", ".agrees = true};", "sheet.asked = id +", "browser->code")
	ProvideRequireOrder(t, name, DefinitionBody(t, name, source, "void BrowserAsk::Left() {"),
		"if (std::exchange(refused_, false)) {", "watch_->Refuse(asked_);")
	allows := 0
	for _, text := range appSourceFiles(t, ".cpp", ".h") {
		allows += strings.Count(StripComments(text), "->Allow(")
	}
	if allows != 1 {
		t.Errorf("a browser is let in from %d places, want 1", allows)
	}
}

// Every kind of the bar over the window has its sentence, by names alone: a kind that this app doesn't know shows nothing,
// and the day comes from the sdk's count, in the words of Windows.
func TestTheMoveBarHasASentenceForEachKind(t *testing.T) {
	name := "MigrationBar.cpp"
	source := StripComments(ReadAppSource(t, "Sidecar/Shell/MigrationBar.cpp"))
	line := DefinitionBody(t, name, source, "kit::hstring LineOf(const urnet::SidecarShellBar& bar) {")
	for _, kind := range []string{"waiting", "moving", "outside", "skipped", "countdown", "ends"} {
		ProvideRequire(t, name, line, `if (bar.kind_id == "`+kind+`")`, `"migration_bar_`+kind+`"`)
	}
	if strings.Count(line, "RelativeDayText(bar.days_left)") != 2 || strings.Contains(source, "chrono") {
		t.Error("the bar counts days itself")
	}
	day := StripComments(ReadAppSource(t, "Sidecar/Shell/RelativeDay.cpp"))
	ProvideRequire(t, "RelativeDay.cpp", day, "LOAD_LIBRARY_SEARCH_SYSTEM32")
	ProvideRequireOrder(t, "RelativeDay.cpp", day, "if (const std::wstring text = Written(days); !text.empty())", "InSentence(DayText(")
}
