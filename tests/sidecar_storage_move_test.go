// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The page of a storage's move (Areas/Storage/StorageMoveScreen.cpp): the sdk writes what it
// says and offers, a press names the plan that was drawn, and what gives something up is
// asked once more, in the sdk's own words, before it is sent.
func TestSidecarStorageMovePressesWhatWasDrawn(t *testing.T) {
	const name = "StorageMoveScreen.cpp"
	page, _, found := strings.Cut(StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/"+name)), "\nSnapshot Sample(")
	if !found {
		t.Fatalf("%s has no previews after its page", name)
	}
	ProvideRequire(t, name, page, "if (of == kMoveForTeam) controller.lookForTeam();", "if (of == kMoveForPro) controller.lookForPro();",
		"if (of == kMoveHome) controller.lookForHome();", "if (of == kMoveToDevice) controller.lookForDevice();",
		"AddLines(head, \"line\", lines, To());", "ActionsOf(ValuesOf(move->buttons), shown_->act_id,")

	// one way to the sdk, and no act beside it
	for call, want := range map[string]int{"c.press(version, key, actionId)": 1, "Send(": 3, "c.startMove(": 0, "c.goOnWithout(": 0,
		"c.cancel(": 0, "c.answerRemovedDevice(": 0} {
		if got := strings.Count(page, call); got != want {
			t.Errorf("%s has %q in %d places, want %d", name, call, got, want)
		}
	}
	press := memberBody(t, page, "void Press(const SaidButton& button) {")
	requireInOrder(t, "Press", press, "case StorageAct::Press:", "if (!ValuesOf(button.confirm_lines).empty()) {",
		"AskFirst(button.action_id);", "} else {", "Send(move->plan_version, move->key, button.action_id);")
	// the yes is to the lines that stand in the question, which goes with its button
	question := memberBody(t, page, "void ShowQuestion() {")
	requireInOrder(t, "ShowQuestion", question, "each.enabled && !ValuesOf(each.confirm_lines).empty()", "asks_.clear();", "question_.Close();",
		"QuestionOf(*button, move->plan_version, To(),", "[this, version = move->plan_version, key = move->key, id = button->action_id]",
		"Send(version, key, id);", "AddLeft(parts.items, *move);", "question_.Show(")

	// the devices to turn on first, and what can't be kept, stand over the button
	show := memberBody(t, page, "void ShowMove() {")
	requireInOrder(t, "ShowMove", show, "AddLinesOf(head, *move);", "AddLeft(head, *move);", "AddTurnOn(head, *move);", "actions.quiet")
	// an offer is read to its end before its yes, and another plan's again; "Not now" never waits
	requireInOrder(t, "ShowMove", show, "ShowBody(move && !clash && IsOffer(*move));", "asked.request = RequestOf(*move);",
		"action.agrees = !asked.request.empty() && !action.plain;", "offer_->Show(std::move(head), std::move(asked), std::move(actions.foot));",
		"ShowQuestion();", "return;", "list().ShowHead(std::move(head));")
	requireInOrder(t, "RequestOf", DefinitionBody(t, name, page, "std::string RequestOf(const Move& move) {"),
		"button.primary && button.enabled && button.action_id == urnet::SidecarStorageActionStart", "move.step_id", "move.plan_version")
	requireInOrder(t, "ShowBody", memberBody(t, page, "void ShowBody(bool offers) {"), "settings::AskedPage::Make(",
		"SetBody(offer_ ? offer_->root() : list().root());")
	turnOn := memberBody(t, page, "void AddTurnOn(std::vector<kit::Item>& head, const Move& move) {")
	ProvideRequire(t, "AddTurnOn", turnOn, `device.phone ? Loc("storage_move_turn_on_phone")`, "HeardText(device.heard_at_millis)",
		`context().open({"other_devices", ""});`)
	// a place that can't take it can't be chosen, and which one is chosen is the sdk's
	places := memberBody(t, page, "void AddPlaces(std::vector<kit::Item>& head, const Move& move) {")
	ProvideRequire(t, "AddPlaces", places, "place.blocked_id.empty()", "c.choosePlace(key);", "place.key == move.to->key")

	// a plan that isn't paid opens where that plan is paid, Pro's not the Team's page
	ProvideRequireOrder(t, "GoToPayment", memberBody(t, page, "void GoToPayment(const std::string& plan) {"),
		"plan == urnet::SidecarStorageMovePlanPro) {", "OpenPlan(context());")

	// the text for support waits in its field: only the person sends it
	ProvideRequire(t, name, page, "support::ProposedDraft() = SupportText(*move);", "context().follow(Section::Support, {});")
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

// The one drawing of the sdk's lines and buttons (Areas/Storage/StorageLines.cpp).
func TestSidecarStorageLinesAreDrawnOneWay(t *testing.T) {
	const name = "StorageLines.cpp"
	lines, _, found := strings.Cut(StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/"+name)), "\nSaidLine SampleLine(")
	if !found {
		t.Fatalf("%s has no samples after its drawing", name)
	}
	// a caution has its mark wherever it stands, and is on no row that folds
	draw := DefinitionBody(t, name, lines, "void AddLines(std::vector<kit::Item>& items, const std::string& key, const std::vector<SaidLine>& lines,")
	requireInOrder(t, "AddLines", draw, "case StorageTone::Caution:", "MarkedItem(id, DotOf(tone), words)", "case StorageTone::Quiet:")
	if strings.Contains(lines, "FoldRow") || strings.Contains(lines, ".folded") {
		t.Errorf("%s folds something away", name)
	}
	// a button whose action or word isn't known is left out, and one that is pressed takes no
	// second press
	ProvideRequireOrder(t, name, lines, "if (act == StorageAct::Unknown || words.empty()) continue;", ".enabled = button.enabled && busyId.empty(),")
	// the question has the lines and the words of its button, and all of them were in view
	// before the yes
	question := DefinitionBody(t, name, lines, "SheetParts QuestionOf(const SaidButton& button, int64_t version, const SaidPlace& place, std::function<void()> run) {")
	ProvideRequire(t, "QuestionOf", question, "ValuesOf(button.confirm_lines)", "parts.title = LineText(lines.front(), place);",
		`AddLines(parts.items, "question", lines, place);`, ".danger = button.danger,", ".agrees = true}", "parts.leave = ButtonText(button.stay_word_id);")

	// the card stands on top of both pages, and the bar over the tabs says the same
	storage := memberBody(t, StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/StorageScreen.cpp")), "void DrawHome() {")
	ProvideRequireOrder(t, "Storage", storage, "AddPlanEnd(items, shown_->plan_end, context());", "AddActNotice(items);")
	// the enclave that has the storage stands over the read that fails while it is locked
	ProvideRequireOrder(t, "Storage", storage, "AddEnclave(items, enclave_ ? &*enclave_ : nullptr,", "AddPlanEnd(items,")
	balance := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	requireInOrder(t, "Compute balance", memberBody(t, balance, "void DrawPage() {"), "Items items;", "storage::AddPlanEnd(items, planEnd_, context());", "providers_.Add(items);")
	ProvideRequire(t, "MigrationBar.cpp", StripComments(ReadAppSource(t, "Sidecar/Shell/MigrationBar.cpp")), "ValuesOf(bar.lines)", "storage::LineText(each)")
}

// What fills each place of a sentence, by the name that the words give it.
var storageSaysOfPlaceholders = map[string]string{
	"size": "Size", "moved": "Size", "total": "Total", "included": "Total", "count": "Count", "device": "Name", "name": "Name",
	"names": "Names", "duration": "Duration", "date": "Day", "when": "Time", "amount": "Amount", "button": "Button", "place": "Place",
}

// StorageLineWords.h has a row for every line that the sdk writes for a computer, whose
// numbers and names are in the order of the words. The sdk and the words are read from the
// checkouts beside this one; without them there is nothing to compare.
func TestSidecarStorageLinesAreTheSdks(t *testing.T) {
	header := StripComments(ReadAppSource(t, "Sidecar/Core/StorageLineWords.h"))
	table, _, _ := strings.Cut(header, "constexpr const StorageLineWords* StorageLineWordsOf(")
	rows := map[string][]string{}
	says := regexp.MustCompile(`StorageSays::(\w+)`)
	for _, row := range regexp.MustCompile(`(?m)^    \{"(\w+)"(.*)\},$`).FindAllStringSubmatch(table, -1) {
		rows[row[1]] = []string{}
		for _, said := range says.FindAllStringSubmatch(row[2], -1) {
			rows[row[1]] = append(rows[row[1]], said[1])
		}
	}
	if len(rows) < 100 {
		t.Fatalf("StorageLineWords.h has %d lines", len(rows))
	}
	beside := filepath.Dir(RepositoryRoot(t))
	placeholder := regexp.MustCompile(`(?m)^  - name: (\w+)$`)
	for id, said := range rows {
		words, err := os.ReadFile(filepath.Join(beside, "localizations", "keys", id+".yaml"))
		if err != nil {
			t.Logf("no words for %s beside this repository: %v", id, err)
			continue
		}
		want := []string{}
		for _, name := range placeholder.FindAllStringSubmatch(Lf(string(words)), -1) {
			want = append(want, storageSaysOfPlaceholders[name[1]])
		}
		// a device was paired on a day, not at a time
		if id == "storage_move_offer_paired" {
			want = []string{"Day"}
		}
		if !slices.Equal(said, want) {
			t.Errorf("%s says %v, and its words name %v", id, said, want)
		}
	}

	// what only a phone or a browser gets
	elsewhere := map[string]bool{"storage_home_offer_browser": true, "storage_move_blocked_reload": true, "storage_move_blocked_session": true,
		"storage_move_load": true, "storage_move_load_failed": true, "storage_move_use_mobile_data": true, "storage_move_wait_unmetered": true}
	key := regexp.MustCompile(`"((?:storage|migration)_\w+|enclave_reopen_unlock|account_compute_balance|done|not_now|retry|try_again|templates_resume|takeout_title)"`)
	for _, file := range []string{"sidecar_storage_home.go", "sidecar_storage_move_words.go", "sidecar_storage_stays.go"} {
		source, err := os.ReadFile(filepath.Join(beside, "sdk", file))
		if err != nil {
			t.Logf("no sdk beside this repository: %v", err)
			return
		}
		for _, word := range key.FindAllStringSubmatch(StripComments(Lf(string(source))), -1) {
			if _, isLine := rows[word[1]]; !isLine && !elsewhere[word[1]] && !strings.Contains(header, "    \""+word[1]+"\",\n") {
				t.Errorf("the sdk's %s says %s, which StorageLineWords.h doesn't know", file, word[1])
			}
		}
	}
}

// A storage in an enclave that is locked, or has to be left by a day (PORTING-F-cloud 7): one line that can't be put
// away, on the first page, on Storage and under a move that waits for it. Only the sdk says whether Unlock is offered.
func TestSidecarALockedEnclaveIsUnlockedByItsOwnController(t *testing.T) {
	const name = "StorageEnclave.cpp"
	line, _, found := strings.Cut(StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/"+name)), "\nEnclaveSnapshot SampleEnclave(")
	if !found {
		t.Fatalf("%s has no sample after its drawing", name)
	}
	add := DefinitionBody(t, name, line, "void AddEnclave(std::vector<kit::Item>& items, const EnclaveSnapshot* now, const EnclaveActs& acts) {")
	requireInOrder(t, "AddEnclave", add, "if (!line.key) return;", "if (paged) {", "acts.cancelSignIn", "now->needs_sign_in", "acts.signIn",
		"acts.unlock && (now->can_unlock || now->is_unlocking)", ".enabled = now->can_unlock && !now->is_unlocking,", ".busy = now->is_unlocking",
		"if (now->also_move_out) {")
	for _, not := range []string{"error_text", "dismiss", "system_clock"} {
		if strings.Contains(line, not) {
			t.Errorf("%s has %s", name, not)
		}
	}

	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/StorageMoveScreen.cpp"))
	press := memberBody(t, page, "void Press(const SaidButton& button) {")
	ProvideRequireOrder(t, "Press", press, "case StorageAct::Unlock:", "enclave_->Act([](const EnclaveController& c) { c.unlock(); });")
	ProvideRequire(t, "AddEnclaveLine", memberBody(t, page, "void AddEnclaveLine(std::vector<kit::Item>& head) {"), "acts.unlock = {};")
	// the move's own act says nothing of the button that unlocks
	lines := StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/StorageLines.cpp"))
	ProvideRequireOrder(t, "ActionsOf", lines, "if (act == StorageAct::Unlock) {", "action.enabled = button.enabled && unlock.can && !unlock.busy;",
		"action.busy = unlock.busy;")

	head := memberBody(t, StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/RunScreen.cpp")), "void DrawThreadHead() {")
	ProvideRequireOrder(t, "DrawThreadHead", head, "storage::AddEnclave(items, view_.enclave.get(),", `read("run", state, {}, {});`)

	// out of an enclave the way is to another device: without a look for one that page has nothing to move
	for _, cloud := range []string{"CloudMachinesScreen.cpp", "CloudSetupScreen.cpp"} {
		ProvideRequire(t, cloud, StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+cloud)), `{{"ST3", ""}, {"ST7", storage::kMoveToDevice}}`)
	}
	// a code doesn't open such a storage, a second device does
	warning := DefinitionBody(t, "ControllerScreen.h", StripComments(ReadAppSource(t, "Sidecar/Shell/ControllerScreen.h")), "inline void AddOnlyDevice(")
	requireInOrder(t, "AddOnlyDevice", warning, "urnet::SidecarShellWarningOnlyEnclave", ".run = std::move(devices)", "only_device_enclave")
}

// StorageEnclaveWords.h knows every state and every error of the sdk's line.
func TestSidecarEnclaveLinesAreTheSdks(t *testing.T) {
	source, err := os.ReadFile(filepath.Join(filepath.Dir(RepositoryRoot(t)), "sdk", "sidecar_storage_enclave_view_controller.go"))
	if err != nil {
		t.Skipf("no sdk beside this repository: %v", err)
	}
	header := StripComments(ReadAppSource(t, "Sidecar/Core/StorageEnclaveWords.h"))
	ids := regexp.MustCompile(`(?m)^\tSidecarStorageEnclave(Error)?\w+ += "(\w+)"$`).FindAllStringSubmatch(Lf(string(source)), -1)
	if len(ids) < 14 {
		t.Fatalf("the sdk names %d states and errors", len(ids))
	}
	for _, id := range ids {
		if by := map[bool]string{true: "error", false: "state"}[id[1] != ""]; !strings.Contains(header, by+` == "`+id[2]+`"`) {
			t.Errorf("StorageEnclaveWords.h has no words for the %s %q", by, id[2])
		}
	}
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
