// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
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
	// a plan's end and the offer of its storage are the sdk's own lines
	ProvideRequire(t, name, line, `if (bar.kind_id == "plan_end" || bar.kind_id == "offer") {`)
	day := StripComments(ReadAppSource(t, "Sidecar/Shell/RelativeDay.cpp"))
	ProvideRequire(t, "RelativeDay.cpp", day, "LOAD_LIBRARY_SEARCH_SYSTEM32")
	ProvideRequireOrder(t, "RelativeDay.cpp", day, "if (const std::wstring text = Written(days); !text.empty())", "InSentence(DayText(")
}

// The kinds of the bar, the names of its buttons and the screens that they open are the sdk's, which has no list of them
// that this app is compiled against: one that isn't known here shows nothing, or is a button that does nothing. The sdk is
// the checkout beside this one or URNETWORK_SDK_SOURCE; without it there is nothing to compare.
func TestTheMoveBarHasTheSdksNames(t *testing.T) {
	read := func(name string) string {
		source, err := os.ReadFile(filepath.Join(sdkSourceDirectory(t), name))
		if err != nil {
			t.Skipf("NOT TESTED: no sdk beside this repository: %v", err)
		}
		return StripComments(Lf(string(source)))
	}
	names := func(source, pattern string) []string {
		t.Helper()
		found := []string{}
		for _, match := range regexp.MustCompile(pattern).FindAllStringSubmatch(source, -1) {
			if match[1] != "" {
				found = append(found, match[1])
			}
		}
		if len(found) == 0 {
			t.Fatalf("the sdk's source has no %s; update this contract", pattern)
		}
		return found
	}
	rules := read("sidecar_shell_rules.go")
	bar := StripComments(ReadAppSource(t, "Sidecar/Shell/MigrationBar.cpp"))

	// none is no bar, and provider is where one comes from; a kind whose names aren't known is said as another
	kinds := names(read("sidecar_storage_bar.go"), `(?m)^\s*sidecarStorageBar\w+\s*=\s*"(\w+)"`)
	_, said, _ := strings.Cut(rules, "saidKindId() string {")
	said, _, _ = strings.Cut(said, "\n}")
	kinds = append(kinds, names(said, `return "(\w+)"`)...)
	line := DefinitionBody(t, "MigrationBar.cpp", bar, "kit::hstring LineOf(const urnet::SidecarShellBar& bar) {")
	for _, kind := range kinds {
		_, sentence, known := strings.Cut(line, `bar.kind_id == "`+kind+`"`)
		sentence, _, _ = strings.Cut(sentence, "\n  if (")
		if kind != "none" && kind != "provider" && (!known ||
			!strings.Contains(sentence, `"migration_bar_`+kind+`"`) && !strings.Contains(sentence, "ValuesOf(bar.lines)")) {
			t.Errorf("the sdk's bar can be %q, and MigrationBar.cpp has no sentence for it", kind)
		}
	}
	action := DefinitionBody(t, "MigrationBar.cpp", bar, "const char* ActionKeyOf(std::string_view actionId) {")
	for _, id := range names(rules, `(?m)^\s*SidecarShellBarAction\w+\s*=\s*"(\w*)"`) {
		ProvideRequire(t, "ActionKeyOf", action, `if (actionId == "`+id+`") return "migration_bar_`)
	}

	_, opens, found := strings.Cut(StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp")), "migrationBar_ = std::make_unique<MigrationBar>(")
	opens, _, ended := strings.Cut(opens, "\n  });")
	if !found || !ended {
		t.Fatal("SidecarShell.cpp no longer makes the bar; update this contract")
	}
	for _, name := range names(read("sidecar_shell_view_controller.go"), `bar\.ScreenId = (\w+)`) {
		for _, screen := range names(rules, `(?m)^\s*`+name+`\s*=\s*"(\w+)"`) {
			ProvideRequire(t, "the bar's button", opens, `if (screenId == "`+screen+`")`)
		}
	}
	// what a plan offers is in no list of moves: the page has to look for it, as it does from Storage
	ProvideRequire(t, "MigrationBar::Show", bar, `const bool ofOffer = bar.kind_id == "offer";`, "act(screenId, ofOffer);")
	ProvideRequire(t, "the bar's button", opens, `{"ST7", ofOffer ? storage::kMoveForPro : ""}`)
}
