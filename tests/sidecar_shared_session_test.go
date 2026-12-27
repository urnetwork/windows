// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"path/filepath"
	"strings"
	"testing"
)

// A teammate's session (sdk, sidecar_team_agents_view_controller.go): only a press asks for one,
// gives it a task, ends an access or sends an answer, each in one place; an access ends after a
// question; what a yes gives stands over Approve; and nothing outside the Team leads to asking.
func TestSharedSessionsArePressedAndAsked(t *testing.T) {
	const (
		listName = "Sidecar/Areas/Account/SharedSessionsScreen.cpp"
		ownName  = "Sidecar/Areas/Bot/SessionAccess.cpp"
	)
	list, _, _ := strings.Cut(StripComments(ReadAppSource(t, listName)), "Session SampleSession(")
	own, _, _ := strings.Cut(StripComments(ReadAppSource(t, ownName)), "AccessSnapshot SampleSessionAccess(")

	// each question says what it does, and the red button is its second
	question := DefinitionBody(t, "SessionAccess.cpp", own, "void ShowSessionAccessEnd(")
	ProvideRequire(t, "the question before an access ends", question,
		`Say("agent_access_end_title",`, `Loc("agent_access_end_line")`, "c.confirmEnd(id);", "c.cancelEnd();", ".danger = true")
	giveUp := memberBody(t, list, "void ShowGiveUp(const urnet::SidecarTeamAgentEnd* end) {")
	ProvideRequire(t, "the question before one's own access ends", giveUp,
		`Loc("agent_access_give_up_title")`, `Loc("agent_access_give_up_line")`, "c.confirmEnd(id);", "c.cancelEnd();", ".danger = true")

	// what the session never does for others is over Send, with what a yes replaces
	ask := memberBody(t, list, "void ShowAsk(const Asking* ask) {")
	requireInOrder(t, listName, ask, `AddSaid(parts.foot, "replaces",`, "parts.foot.push_back(CantItem(session));", "c.sendAsk(id);")

	// more can be asked for in every state of an open session, and what stands stays open while a
	// request for more waits
	ways := memberBody(t, list, "void AddWays(std::vector<kit::Item>& items, const Use& use, const Session& session) {")
	requireInOrder(t, listName, ways, "if (session.can_ask) {", "StartAsk(key);", "if (use.state_id != urnet::SidecarAgentUseEnded) {", "c.askGiveUp(key);")
	requireInOrder(t, listName, memberBody(t, list, "kit::Row RowOf(const Session& session) {"), "if (session.can_open) {", "c.openUse(key);", "if (session.can_take_back")
	requireInOrder(t, listName, DefinitionBody(t, "SharedSessionsScreen.cpp", list, "hstring StateWords("),
		`Say("repo_access_waiting",`, "session.can_open", "SessionAccessText(session.level_id, session.until_millis, session.limit_text)")

	// a task that wasn't taken stays in the field, and is never sent again by itself
	if got := strings.Count(list, "task_.clear();"); got != 1 {
		t.Errorf("the task is emptied in %d places, want where one was taken alone", got)
	}
	ProvideRequire(t, listName, memberBody(t, list, "void TakeUse() {"), "taken_ < taken", "task_.clear();")

	// one that is on another device has no switch, no list and no answer here
	access := DefinitionBody(t, "SessionAccess.cpp", own, "void AddSessionAccess(")
	requireInOrder(t, ownName, access, "if (!page->can_manage) {", "AddShown(items, *page, act);", "people.rows.push_back(")
	// "no files are copied" could be false once the session is shown: its copy may go on without it
	requireInOrder(t, ownName, DefinitionBody(t, "SessionAccess.cpp", own, "void AddShown("), "if (!page.folder.empty()) {",
		`"agent_access_copy_folder"`, "} else if (!page.shown) {", `Loc("agent_access_copy_no_folder")`, "if (!page.shown) return;")
	answers := DefinitionBody(t, "SessionAccess.cpp", own, "void AddSessionAnswers(")
	requireInOrder(t, ownName, answers, "!page->can_manage) return;", "AddAnswer(items, answer, act);")
	// the answer is whole and to the letter, and neither button is pushed on the person
	card := DefinitionBody(t, "SessionAccess.cpp", own, "void AddAnswer(")
	ProvideRequire(t, "an answer that waits", card, ".command = winrt::to_hstring(answer.text)", ".equal = true", "if (answer.blocked_id.empty()) {")

	// the request: exactly what is asked, over Approve
	const approvalsName = "Sidecar/Areas/Settings/ApprovalsScreen.cpp"
	approvals := StripComments(ReadAppSource(t, approvalsName))
	requireInOrder(t, approvalsName, approvals, "if (detail.offers_approve) {", "AddApprovalSessionTerms(asked.said, *detail.agent);")
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalParts.cpp"))
	ProvideRequire(t, "what a yes lets a teammate do", DefinitionBody(t, "ApprovalParts.cpp", parts, "void AddApprovalSessionTerms("),
		`Say("agent_access_replaces_theirs",`, `Loc("agent_access_cant_yours")`)
	// with large text in a small window those words are the end of the request, before the ids, and
	// Approve waits for them there; which place it is was tried in SaidPlaceCases
	asked := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/AskedPage.cpp"))
	requireInOrder(t, "AskedPage::ShowItems", DefinitionBody(t, "AskedPage.cpp", asked, "void AskedPage::ShowItems()"),
		"if (place_.inText()) {", "item.key == endsBefore_;", "items.insert(at, std::move(said))", "column_->Show(std::move(items));",
		"said_->Show(place_.inText() ? std::vector<kit::Item>() : saidItems_);")
	ProvideRequire(t, "AskedPage.cpp", asked, "page->body_.root().SizeChanged(fit);", "page->over_.SizeChanged(fit);", "  DrawFoot();\n  Fit();\n}")
	// the feed's card gives the same yes: it says the same, last before its buttons
	cards := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/RunCards.cpp"))
	requireInOrder(t, "ApprovalCard", DefinitionBody(t, "RunCards.cpp", cards, "WaitingCard ApprovalCard("),
		"if (detail.agent) {", "settings::AddApprovalRequest(items, detail);",
		"if (detail.agent && detail.offers_approve) settings::AddApprovalSessionTerms(items, *detail.agent);", `decision("bot_run_approve",`)
	// a session that ended, or can't be read, still has the answers that wait and the access that
	// was given: neither stands in what is drawn from the session itself
	page := memberBody(t, StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/AgentScreen.cpp")), "void DrawPage() {")
	requireInOrder(t, "AgentScreen::DrawPage", page, "\n    AddSessionAnswers(items, access, name_, act);\n",
		"\n    if (shown_ && shown_->facts) {\n", "\n    }\n", "\n    AddSessionAccess(items, access, name_, act);\n",
		"    ShowSessionAccessEnd(accessEnd_, root(), context(), access, name_, act);")
	// an answer among them is a way to its page and nothing else
	if strings.Contains(approvals, "sendAnswer(") || strings.Contains(approvals, "keepAnswer(") {
		t.Error("an answer is sent before it was read")
	}

	// a teammate's text in the conversation is never the person's own
	thread := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/ThreadViews.cpp"))
	const isOwn = "const bool own = asks && row.person && !guest;"
	ProvideRequire(t, "ThreadViews.cpp", thread, isOwn, `Say("agent_access_from",`, `Loc("agent_access_from_teammate")`)
	if strings.Contains(strings.ReplaceAll(thread, isOwn, ""), "asks && row.person") {
		t.Error("a row is the person's own without asking whose it is")
	}

	// each act has one place in the whole app
	acts := map[string]string{
		"sendAsk(": listName, "takeBack(": listName, "sendTask(": listName, "stopTask(": listName, "askGiveUp(": listName,
		"sendAnswer(": ownName, "keepAnswer(": ownName,
	}
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	if err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || (filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h") {
			return err
		}
		rel, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		name := filepath.ToSlash(rel)
		source := StripComments(ReadAppSource(t, name))
		if strings.Contains(source, "SidecarTeamAgentsViewController") || name == ownName {
			for act, where := range acts {
				want := 0
				if name == where {
					want = 1
				}
				if got := strings.Count(source, "c."+act); got != want {
					t.Errorf("%s has %d of %s, want %d", name, got, act, want)
				}
			}
		}
		// no link, shortcut or notification leads to asking
		switch filepath.Base(path) {
		case "Account.h", "TeamScreen.cpp", "SharedSessionsScreen.cpp":
		default:
			if strings.Contains(source, "kSharedSessions") || strings.Contains(source, `"team_sessions"`) {
				t.Errorf("%s leads to asking a teammate for a session", name)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
}

// A session of another maker's harness is shown as a copy (team-c): whoever shows it reads that under the switch
// before turning it on, whoever answers for it reads it in the request, and the teammate reads it before asking
// and on the session's page.
func TestACopiedSessionSaysSo(t *testing.T) {
	for _, place := range []struct{ file, function, words string }{
		{"Sidecar/Areas/Bot/SessionAccess.cpp", "void AddShown(", `Say("agent_access_copy_yours", account::HarnessIn(page.harness_name))`},
		{"Sidecar/Areas/Settings/ApprovalParts.cpp", "void AddApprovalSessionTerms(", `Say("agent_access_copy_asked", account::HarnessIn(session.harness_name))`},
		{"Sidecar/Areas/Account/SharedSessionsScreen.cpp", "static void AddCopied(", `Say("agent_access_copy_theirs", TeammateIn(session.person_name, session.device_name)`},
	} {
		body := DefinitionBody(t, place.file, StripComments(ReadAppSource(t, place.file)), place.function)
		ProvideRequireOrder(t, place.file, body, "is_copied", place.words)
	}
	shown := DefinitionBody(t, "SessionAccess.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/SessionAccess.cpp")), "void AddShown(")
	ProvideRequireOrder(t, "AddShown", shown, `Say("agent_access_copy_yours"`, "if (!page.shown) return;", `Say("agent_access_copy_files"`)
	if copied := strings.Count(StripComments(ReadAppSource(t, "Sidecar/Areas/Account/SharedSessionsScreen.cpp")), "AddCopied("); copied != 3 {
		t.Errorf("a teammate's copied session is said in %d places, want the sheet and the page", copied-1)
	}
}
