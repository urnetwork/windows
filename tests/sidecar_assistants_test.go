// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Builds and runs a spec of app/tools, which needs nothing of Windows.
func runToolSpec(t *testing.T, name string) {
	t.Helper()
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal(name, " requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), name)
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", name+".cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s.cpp: %v\n%s", name, err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("%s: %v\n%s", name, err, output)
	}
	t.Logf("%s", output)
}

func TestSidecarAssistantsWords(t *testing.T) {
	runToolSpec(t, "sidecar-assistants-tests")
}

// Who may read the person's files from outside changes only by their yes to the question that
// the sdk asks: the button waits for its end, the answer names the question that was read, and
// what can't be taken back stands in the danger tone.
func TestSidecarAssistantsAskFirst(t *testing.T) {
	const name = "Sidecar/Areas/Settings/AssistantsScreen.cpp"
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, name)), "constexpr int64_t kSampleTime")
	for _, want := range []string{"c.askTurnOn()", "c.askTurnOff()", "c.askRemove(key)", "c.confirm(revision)", "c.cancelReview()",
		"c.askTurnOnCloud(key)", "c.askTurnOffCloud(key)", "c.connectCloud(key)", "AddComputer(items, of, *cloud.status,"} {
		if got := strings.Count(page, want); got != 1 {
			t.Errorf("%s calls %q in %d places, want 1", name, want, got)
		}
	}
	question := memberBody(t, page, "void ShowQuestion(const urnet::SidecarAssistantsReview* review) {")
	// who else could read it is over the button of a cloud computer's question, not in what scrolls
	requireInOrder(t, name, question, "review->cloud) {", `Loc("assistants_cloud_turn_on_body")`,
		`AddSaid(parts.foot, "warning", Loc("assistants_cloud_cathedral"), kit::Tone::Caution);`, `Loc("assistants_turn_on_body")`)
	requireInOrder(t, name, question,
		`Loc("assistants_turn_on_body")`,
		`SayCount("assistants_turn_off_body", review->assistant_count, review->assistant_count)`,
		`Loc("assistants_remove_body")`,
		"question_.Close();",
		"revision = review->revision",
		"c.confirm(revision)",
		"parts.action.danger = act != urnet::SidecarAssistantsActTurnOn;",
		"parts.action.agrees = true;",
		"parts.asked = review->revision;",
		"question_.Show(")
}

// An assistant names itself, so its name and its site are text and no link, and the page says
// that the name is its own.
func TestSidecarAssistantsNamesAreText(t *testing.T) {
	const name = "Sidecar/Areas/Settings/AssistantsScreen.cpp"
	page := StripComments(ReadAppSource(t, name))
	if !strings.Contains(page, `Loc("approval_field_assistant") : NameText(assistant.name)`) {
		t.Error("an assistant's name isn't drawn as text")
	}
	for _, forbidden := range []string{"to_hstring(assistant.", "Hyperlink", "OpenUrl", "LaunchUri"} {
		if strings.Contains(page, forbidden) {
			t.Errorf("%s has %s", name, forbidden)
		}
	}
	facts := memberBody(t, page, "static kit::Group FactsOf(const Assistant& assistant) {")
	requireInOrder(t, name, facts, `AssistantName(assistant), Loc("assistants_own_name")`,
		"bot::PathText(assistant.assistant_site)", "ReadsWords(assistant)", "assistant.may_change")
}

// The request that lets one in shows its code large and whole: the person compares it with the
// one that the assistant shows.
func TestSidecarAssistantCodeStandsLarge(t *testing.T) {
	const name = "Sidecar/Areas/Settings/ApprovalParts.cpp"
	parts := StripComments(ReadAppSource(t, name))
	requireInOrder(t, name, parts, `field.label_id == "assistant_code"`, "kit::WordsUse::Figure")
	keys := ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalKeys.h")
	for _, key := range []string{"approval_field_assistant_code", "approval_note_does_assistant_read",
		"approval_note_does_assistant_change", "approval_note_does_assistant_code",
		"approval_note_does_assistants_open", "approval_note_does_assistants_provider", "approval_word_assistant_reads_only"} {
		if !strings.Contains(keys, `"`+key+`"`) {
			t.Errorf("an approval has no words for %s", key)
		}
	}
	if !strings.Contains(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalWords.cpp"), `Loc("approval_act_assistant_use")`) {
		t.Error("an approval doesn't say that it lets an assistant in")
	}
}
