// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Mail that leaves the network: the words by their ids as a C++ spec, and what must stay
// true of the pages, which no compiler reads.

func TestSidecarOutgoingRules(t *testing.T) {
	runAppToolTests(t, "sidecar-outgoing-tests")
}

// The places in the app's sources where `call` stands, by file.
func sidecarCallsOf(t *testing.T, call string) map[string]int {
	t.Helper()
	calls := map[string]int{}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if count := strings.Count(StripComments(source), call); 0 < count {
			calls[filepath.Base(name)] += count
		}
	}
	return calls
}

// Copies of a person's mail go to an address outside the network by the yes to one
// question alone, which names that address and says who can read them. Another address
// takes the question away.
func TestSidecarForwardingAsksFirst(t *testing.T) {
	const name = "ForwardingScreen.cpp"
	page := StripComments(ReadAppSource(t, sidecarBurnerDir+name))
	for call, in := range map[string]string{"c.sendCode();": "void AskToSendCode() {", "c.save();": "void AskToSave() {"} {
		body := MemberBody(t, name, page, in)
		if strings.Count(page, call) != 1 || !strings.Contains(body, call) || !strings.Contains(body, "AskAbout(") {
			t.Errorf("%s: %s stands outside the question", name, call)
		}
	}
	if calls := sidecarCallsOf(t, ".sendCode("); len(calls) != 1 || calls[name] != 1 {
		t.Errorf("a code is sent from %v, want %s once", calls, name)
	}
	ask := MemberBody(t, name, page, "void AskAbout(const std::string& address, std::function<void(const Forwarding&)> act) {")
	requireInOrder(t, "ForwardingScreen::AskAbout", ask, "asked_ = address;", `question_ = Ask({.title = Say("burner_forwarding_ask", InSentence(address)),`,
		`.text = Loc("burner_forwarding_ask_line"),`, ".run = [this, act = std::move(act)] { Act(act); }")
	if strings.Count(page, "AskAbout(") != 3 {
		t.Error("ForwardingScreen asks from more than Send code and Save")
	}
	drop := MemberBody(t, name, page, "void DropQuestion() {")
	ProvideRequire(t, "ForwardingScreen::DropQuestion", drop, "held_.can_send_code && address_.text() == asked_", "held_.can_save && held_.to == asked_")
	requireInOrder(t, "ForwardingScreen::Draw", MemberBody(t, name, page, "void Draw(const ForwardingSnapshot* snapshot) override {"),
		"address_.Take(held_.address);", "DropQuestion();", "Redraw();")
	// the buttons ask, and do nothing by themselves
	foot := MemberBody(t, name, page, "void DrawFoot() {")
	ProvideRequire(t, "ForwardingScreen::DrawFoot", foot, ".run = [this] { AskToSave(); }", ".run = [this] { AskToSendCode(); }")
	if strings.Contains(foot, "Act(") {
		t.Error("a button at the page's foot does its act without the question")
	}
}

// The code is typed by the person, goes to the controller alone, and into no log, preview
// or other text. Another code finds an empty field.
func TestSidecarForwardingCodeStaysHere(t *testing.T) {
	const name = "ForwardingScreen.cpp"
	page := StripComments(ReadAppSource(t, sidecarBurnerDir+name))
	if found := regexp.MustCompile(`\b(Log\w*|OutputDebugString\w*|Copy|Clipboard)\b`).FindString(page); found != "" {
		t.Errorf("%s has %s: the code and the addresses are told nowhere", name, found)
	}
	if strings.Count(page, "c.confirm(code);") != 1 {
		t.Error("the code goes out by more than one act")
	}
	requireInOrder(t, "ForwardingScreen::Confirm", MemberBody(t, name, page, "void Confirm() {"),
		"if (!held_.can_confirm || code_.empty()) return;", "Act([code = code_](const Forwarding& c) { c.confirm(code); });")
	requireInOrder(t, "ForwardingScreen::TakeCode", MemberBody(t, name, page, "bool TakeCode() {"),
		"if (codeOf == codeOf_) return false;", "code_.clear();", "++codeFill_;")
	ProvideRequire(t, name, page, "ShowsSecret(!code_.empty());")
	field := MemberBody(t, name, page, "void AddCode(std::vector<kit::Item>& items) {")
	requireInOrder(t, "ForwardingScreen::AddCode", field, "if (held_.code_to.empty()) return;", ".exact = true,", ".keys = kit::Keys::Digits,",
		"code_ = std::move(code);")
	if strings.Contains(field, ".text = winrt::to_hstring(code_)") {
		t.Error("the code is written back into its field")
	}
}

// An agent's address is made and deleted by its question alone, each of which names the
// address, and an agent that has ended is offered no new one.
func TestSidecarAgentAddressAsksFirst(t *testing.T) {
	const name = "AgentAddress.cpp"
	part := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/"+name))
	for _, act := range []struct{ call, in, title string }{
		{"c.create();", "void AskToCreate(", `Say("burner_agent_address_create_ask", shown)`},
		{"c.delete_();", "void AskToDelete(", `Say("burner_agent_address_delete_ask", InSentence(address))`},
	} {
		body := DefinitionBody(t, name, part, act.in)
		if strings.Count(part, act.call) != 1 {
			t.Errorf("%s: %s stands outside the question", name, act.call)
		}
		requireInOrder(t, act.in, body, "acts.ask({.title = "+act.title, ".action = {", act.call)
	}
	add := DefinitionBody(t, name, part, "void AddAgentAddress(")
	requireInOrder(t, "AddAgentAddress", add, "if (own) {", "} else if (ended) {", "} else if (none) {",
		"if (none && (now.can_create || creating)) {", "AskToCreate(address, acts);", "if (own && (now.can_delete || deleting)) {",
		"AskToDelete(address, acts);")
	if strings.Contains(add, "acts.act(") {
		t.Error("a button of the agent's address does its act without the question")
	}
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/AgentScreen.cpp"))
	ProvideRequire(t, "AgentScreen.cpp", screen, "[name = shown_->facts->name]", "return sidecar.openAgentMailAddressViewController(api, name);",
		"const bool ended = shown_->facts->retired || shown_->end_outcome == urnet::SidecarAgentEndDone;",
		"AddAgentAddress(items, *address_, ended, AddressActs());", "[this](kit::Question question) { Ask(std::move(question)); }")
}

// An answer to a category's mail goes out from that category's address, which can't be
// changed for one of the person's own, and a category that takes no answer says so on both
// pages.
func TestSidecarCategoryAnswersAsItself(t *testing.T) {
	compose := StripComments(ReadAppSource(t, sidecarBurnerDir+"ComposeScreen.cpp"))
	requireInOrder(t, "ComposeScreen::FromRow", MemberBody(t, "ComposeScreen.cpp", compose, "kit::Row FromRow() {"),
		"const bool chooses = !held_.from_category && (", "if (held_.locked || !chooses) {", "ChooseFrom();")
	requireInOrder(t, "ComposeScreen::DrawForm", MemberBody(t, "ComposeScreen.cpp", compose, "void DrawForm() {"),
		"kit::Group{{FromRow()}}", "if (held_.from_category) {", `Say("burner_reply_as_category", InSentence(held_.from))`)
	ProvideRequire(t, "ComposeScreen::DrawOther", MemberBody(t, "ComposeScreen.cpp", compose, "void DrawOther() {"),
		"if (const char* blocked = ReplyCategoryKey(held_.state)) {")
	message := StripComments(ReadAppSource(t, sidecarBurnerDir+"MessageScreen.cpp"))
	requireInOrder(t, "MessageScreen.cpp", message, "if (const char* blocked = ReplyCategoryKey(message.reply_blocked)) {",
		"} else if (!message.reply_from.empty()) {")
}

// Files go with a message from every device, and one that is sent on says which of them
// couldn't be copied, with the way to try once more.
func TestSidecarFilesGoWithEveryMessage(t *testing.T) {
	compose := StripComments(ReadAppSource(t, sidecarBurnerDir+"ComposeScreen.cpp"))
	requireInOrder(t, "ComposeScreen::AddFiles", MemberBody(t, "ComposeScreen.cpp", compose, "void AddFiles(std::vector<kit::Item>& items) {"),
		"if (held_.can_copy_files_again) {", `Loc("burner_files_not_copied")`, `Loc("try_again")`, "compose.copyFilesAgain();",
		"if (held_.can_attach) {", "Attach();")
	for _, gone := range []string{"burner_files_stay", "burner_attach_other_device", "burner_reply_from_category"} {
		if calls := sidecarCallsOf(t, gone); len(calls) != 0 {
			t.Errorf("%s is still said in %v", gone, calls)
		}
	}
}
