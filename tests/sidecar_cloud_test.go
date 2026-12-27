// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The way back from AWS's console: the link that the app is opened with goes to the
// sign-in that waits, once and before every other reader of a link, and into no log. What
// finds it in a command line and cuts it out of a log is run by the spec
// (auth-link-tests.cpp).
func TestSidecarCloudLinkGoesToItsSignIn(t *testing.T) {
	controller := StripComments(Lf(ReadAppSource(t, "AppController.cpp")))
	_, handler, found := strings.Cut(controller, "\nvoid AppController::HandleDeepLink(const std::string& url) {\n")
	if !found {
		t.Fatal("AppController has no HandleDeepLink")
	}
	handler, _, _ = strings.Cut(handler, "\n}\n")
	const take = "if (sidecar::TakeCloudLink(sidecar_, url)) return;"
	requireInOrder(t, "HandleDeepLink", handler, "ShowWindow(nullptr);", take, "if (urnet::isTeamSignInReturnUrl(url)) {", "sdk_.HandleDeepLink(url);")

	link := StripComments(ReadAppSource(t, "Sidecar/Shell/CloudLink.cpp"))
	requireInOrder(t, "CloudLink.cpp", link, "if (!authlink::IsCloudLink(link) || !host.attached()) return false;",
		"return host.attached()->sidecar.cloudConsoleLink(link);", "} catch (const std::exception&) {")
	for _, text := range []string{"Log", "Title", "static "} {
		if strings.Contains(link, text) {
			t.Errorf("CloudLink.cpp has %q: the link is a secret, kept and told nowhere", text)
		}
	}
	calls := 0
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		source = StripComments(source)
		if got := strings.Count(source, "cloudConsoleLink("); got != 0 && filepath.Base(name) != "CloudLink.cpp" {
			t.Errorf("%s hands in a link of the console's beside CloudLink.cpp", name)
		} else {
			calls += got
		}
	}
	if calls != 1 {
		t.Errorf("the app calls cloudConsoleLink in %d places, want 1", calls)
	}

	// the installer registers both schemes in one shape
	data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "installer", "Package.wxs"))
	if err != nil {
		t.Fatal(err)
	}
	installer := Lf(string(data))
	component := func(id string) string {
		_, rest, found := strings.Cut(installer, `<Component Id="`+id+`" Guid="*">`)
		if !found || !strings.Contains(installer, `<ComponentRef Id="`+id+`" />`) {
			t.Fatalf("Package.wxs doesn't install %s", id)
		}
		body, _, _ := strings.Cut(rest, "</Component>")
		return body
	}
	want := strings.NewReplacer(`Classes\urnetwork"`, `Classes\ur"`, "URL:URnetwork Protocol", "URL:URnetwork Sidecar Protocol").
		Replace(component("UriScheme"))
	if got := component("CloudUriScheme"); got != want {
		t.Errorf("the ur scheme is registered as\n%s\nwant\n%s", got, want)
	}
}

// The hand-in of that link: a field that Windows neither fills nor changes, whose error
// stands under what was typed, and which is empty again once nothing waits.
func TestSidecarCloudLinkIsHandedIn(t *testing.T) {
	const name = "CloudParts.cpp"
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+name))
	wait := DefinitionBody(t, name, parts, "void ConsoleWait::AddTo(Items& items, bool canHandIn, const std::string& errorId,\n                        std::optional<kit::Action> again) {")
	requireInOrder(t, "ConsoleWait::AddTo", wait, "if (!canHandIn) {", "End();", `Loc("cloud_link_hand_in")`,
		`kit::Field field{.label = Loc("cloud_link_field"), .exact = true};`, "field.line = CloudErrorWords(errorId,", `Loc("continue_txt")`)
	// a new text, or a fill, would take the place of what the person typed
	if regexp.MustCompile(`\bfield\.(text|fill)\b`).MatchString(wait) {
		t.Error("the field for the console's link doesn't keep what was typed")
	}
	ProvideRequire(t, "ConsoleWait::End", DefinitionBody(t, name, parts, "void ConsoleWait::End() {"), "typed_.clear();")
	for _, page := range []string{"CloudSetupScreen.cpp", "CloudMachinesScreen.cpp"} {
		source := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+page))
		ProvideRequire(t, page, source, "if (!shown_ || !shown_->can_paste_link) console_.End();", "c.setConsoleLink(link);", "console_.AddTo(items, ")
	}
}

// What a delete left in the person's cloud may go on costing money, so it is part of the
// page for as long as the sdk names it: no toast, nothing folded.
func TestSidecarCloudLeftStaysOnThePage(t *testing.T) {
	const name = "CloudParts.cpp"
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+name))
	left := DefinitionBody(t, name, parts, "void AddLeft(Items& items, const std::vector<Part>& left, bool isIndexerLeft, const std::string& cloud) {")
	requireInOrder(t, "AddLeft", left, "for (const Part& part : left) {", "Loc(CloudLeftWord(part.costs, part.state_id))",
		"if (part.costs) row.supportingTone = kit::Tone::Caution;", `Say("cloud_left_open", name)`, `Loc("cloud_left_indexer"), kit::Tone::Caution`)
	for _, text := range []string{"Toast", "FoldRow", ".folded", "continue;", "break;"} {
		if strings.Contains(left, text) {
			t.Errorf("AddLeft has %q, want each part on the page", text)
		}
	}
	const from = "AddLeft(items, ValuesOf(now.left), "
	setup := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/CloudSetupScreen.cpp"))
	requireInOrder(t, "the setup's notice", memberBody(t, setup, "void AddNotice(Items& items) {"), "items.push_back(NoticeOf(now));", from+"false, now.left_cloud_id);")
	machines := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/CloudMachinesScreen.cpp"))
	requireInOrder(t, "the machines' notice", memberBody(t, machines, "void AddNotice(Items& items, const std::string& cloud) {"),
		"items.push_back(NoticeOf(", from+"now.left_indexer, now.left_cloud_id);")
	// the machine is gone from the list by then, so the list says it
	ProvideRequire(t, "the machines' list", memberBody(t, machines, "void DrawList() {"), `if (now && now->machine_key.empty()) AddNotice(items, "");`)
}

// A machine whose costly parts are gone: one button, no price, no size and no second way to
// delete it. And the question before a delete says what ends with it.
func TestSidecarCloudEmptiedMachineHasOneButton(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/CloudMachinesScreen.cpp"))
	emptied := memberBody(t, page, "Items EmptiedItems(const Machine& machine) {")
	requireInOrder(t, "EmptiedItems", emptied, "AddNotice(items, machine.cloud_id);", `Say("cloud_emptied_line",`, "AddParts(items, ValuesOf(machine.parts), machine.cloud_id);",
		"if (shown_->finish_signs_in) {", `Loc("cloud_emptied_google_line")`)
	for _, text := range []string{"AddSize(", "CloudMoney(", "CloudStateEnd(", "CloudBills("} {
		if strings.Contains(emptied, text) {
			t.Errorf("the page of an emptied machine has %q", text)
		}
	}
	foot := memberBody(t, page, "std::vector<kit::Action> FootOf(const Machine* machine) {")
	requireInOrder(t, "FootOf", foot, "return {CancelSignIn()};", "if (machine && IsEmptied(*machine)) {", `Loc("cloud_finish_delete")`, "c.finishDelete(key);",
		"if (now.needs_sign_in) {", `Loc("svc_start_action")`)
	ProvideRequire(t, "the menu", memberBody(t, page, "void DrawMachine() {"), "if (machine && !now.needs_sign_in && !IsEmptied(*machine)) {")
	const words = "CloudWords.cpp"
	facts := DefinitionBody(t, words, StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+words)), "kit::Facts CloudFacts(const urnet::SidecarCloudMachine& machine, bool saysKind) {")
	requireInOrder(t, "CloudFacts", facts, "if (machine.state_id == urnet::SidecarCloudMachineEmptied) return facts;", `Loc("storage_move_size")`, `Loc("cloud_cost")`)

	for _, sheet := range []string{"SheetParts DeleteSheet(const Machine& machine) {", "SheetParts RemovedSheet(const Machine& machine) {"} {
		requireInOrder(t, sheet, memberBody(t, page, sheet), "AddEndsIndexer(sheet.items, machine);", ".danger = true,", "withStore_}")
	}
}

// A build that isn't a release has no cloud to offer, and says that in one line alone.
func TestSidecarCloudTestVersionHasNoButton(t *testing.T) {
	setup := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/CloudSetupScreen.cpp"))
	requireInOrder(t, "the first step", memberBody(t, setup, "void Draw(const Snapshot* snapshot) override {"),
		"shown_->missing_id == urnet::SidecarCloudMissingTestVersion) {",
		`first.push_back(MessageItem("test-version", Loc("cloud_setup_test_version")));`, "} else {", "AddClouds(first);")
	requireInOrder(t, "the price", memberBody(t, setup, "void AddPlace(Items& items) {"), "AddPriceParts(items, *now.price);", "PriceWords()", "PriceDay(*now.price, choice.cloud_id)",
		`Loc("create")`)
}
