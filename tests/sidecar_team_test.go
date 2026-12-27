// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// An act that takes a recent sign-in was not done, and the person is still signed in: the
// Team's pages say to sign in again (TeamWords.cpp), and not that the role doesn't have it.
func TestSidecarTeamRefusalAsksForANewSignIn(t *testing.T) {
	const name = "TeamWords.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	refusal := DefinitionBody(t, name, page, "hstring RefusalText(const std::string& errorId, const std::string& message) {")
	ProvideRequireOrder(t, "RefusalText", refusal,
		`if (errorId == urnet::SidecarTeamErrorSignInAgain) return Loc("api_error_sign_in_again");`, `return Loc("storage_act_refused");`)
}

// The review of a change to a Team's access rules (Areas/Account/TeamReview.cpp): the save
// puts in force what somebody else changed too, and the person reads that before they agree.
func TestSidecarTeamRulesSaveSaysWhatElseItSaves(t *testing.T) {
	const name = "TeamReview.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))

	asked := DefinitionBody(t, name, page,
		"void AddAsked(std::vector<kit::Item>& items, const Change& change, const ReviewActs& acts, bool saving) {")
	ProvideRequireOrder(t, "AddAsked", asked, `Loc("team_rules_pending"), change.pending);`,
		`Loc("team_rules_left_out"), change.left_out);`)

	// whose repositories it moves, and which cloud computers it closes, are read before the yes, and a
	// change of either asks again: nothing but the review's own state is left out of what was asked
	ProvideRequireOrder(t, "AddAsked", asked, "AddRepos(items, change);", "AddClosedEnclaves(items, change);")
	repos := DefinitionBody(t, name, page, "void AddRepos(std::vector<kit::Item>& items, const Change& change) {")
	ProvideRequire(t, "AddRepos", repos, `count("team_rules_repo_gains", repo.added_count)`,
		`count("team_rules_repo_loses", repo.removed_count)`, `count("team_rules_repo_unseated", repo.unseated_count)`,
		`Loc("team_rules_repos_moved")`)
	closed := DefinitionBody(t, name, page, "void AddClosedEnclaves(std::vector<kit::Item>& items, const Change& change) {")
	ProvideRequireOrder(t, "AddClosedEnclaves", closed, `Loc("team_rules_closed_enclaves")`, `Loc("team_rules_closed_enclaves_why")`)
	ProvideRequire(t, name, page, `AskedBy(change, {"state_id", "error_id", "presence_id", "understood", "can_confirm"})`)

	// each with what it is, and one that this app doesn't know is still said to be there
	record := DefinitionBody(t, name, page, "hstring RecordName(const std::string& id) {")
	ProvideRequire(t, "RecordName", record, "urnet::SidecarTeamRecordServices", "urnet::SidecarTeamRecordVersions",
		"urnet::SidecarTeamRecordPolicy", "urnet::SidecarTeamRecordBridge")
	ProvideRequireOrder(t, "RecordName", record, "urnet::SidecarTeamRecordBridge", `return Loc("team_rules_left_other");`)

	// a save that got no answer may have gone through
	ProvideRequireOrder(t, "RefusalOf", DefinitionBody(t, name, page, "hstring RefusalOf(const std::string& id) {"),
		`if (id == urnet::SidecarTeamErrorUnknown) return Loc("product_updates_email_outcome_unknown");`,
		`return Loc("storage_act_refused");`)

	// the same review stands before every change that writes the rules
	for _, screen := range []string{"TeamRulesScreen.cpp", "TeamGroupScreen.cpp", "TeamOwnRoleScreen.cpp", "TeamRolesScreen.cpp"} {
		ProvideRequire(t, screen, StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+screen)), " ReviewSheet(")
	}

	// the sheet's yes waits for the end of all of it, and starts again when it changes
	ProvideRequire(t, name, page, "parts.asked = AskedBy(change, {", ".agrees = true};")
}

// The page of a device that waits, after a recovery code was entered on it (SetUpScreen.cpp):
// an id without words of its own would say that the recovery ended.
func TestSidecarWaitingCodeNeedsASignature(t *testing.T) {
	const name = "SetUpScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	entered := DefinitionBody(t, name, page, "hstring EnteredWords(const WaitSnapshot& now) {")
	ProvideRequireOrder(t, "EnteredWords", entered,
		`if (code == urnet::SidecarWaitingCodeSignature) return Loc("waiting_code_signature");`, `return Loc("waiting_code_ended");`)
}

// The switch for approving with a computer's own unlock (decision 1151): each way has its own
// question and its own button, and a test of the policy that refuses the save says so.
func TestSidecarTeamRulesUnlockSwitch(t *testing.T) {
	const name = "TeamRulesScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	ProvideRequireOrder(t, name, page, "AddOwnSessions(items, *snapshot->own_sessions);", "AddComputerUnlock(items, *snapshot->computer_unlock);")
	ProvideRequireOrder(t, name, page, "AddComputerUnlock(items, *snapshot->computer_unlock);", "AddPolicy(items, *snapshot);")
	drawn := DefinitionBody(t, name, page,
		"void AddComputerUnlock(std::vector<kit::Item>& items, const ComputerUnlock& unlock) {")
	ProvideRequireOrder(t, "AddComputerUnlock", drawn, "if (unlock.state_id.empty()) return;", "c.openComputerUnlock(wanted);")
	ProvideRequireOrder(t, "AddComputerUnlock", drawn, "c.openComputerUnlock(wanted);", `Loc("team_rules_unlock_some")`)
	ProvideRequireOrder(t, "AddComputerUnlock", drawn, `Loc("team_rules_unlock_some")`, `Loc("team_rules_unlock_on_except")`)
	ProvideRequireOrder(t, "AddComputerUnlock", drawn, `Loc("team_rules_unlock_on_except")`, `Loc("team_rules_unlock_note")`)

	const review = "TeamReview.cpp"
	asked := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+review))
	ProvideRequire(t, review, asked,
		`if (id == urnet::SidecarTeamRulesUnlockOn) return Loc("team_rules_unlock_ask_on");`,
		`if (id == urnet::SidecarTeamRulesUnlockOff) return Loc("team_rules_unlock_ask_off");`,
		`if (id == urnet::SidecarTeamRulesUnlockOn) return Loc("turn_on");`,
		`if (id == urnet::SidecarTeamRulesUnlockOff) return Loc("turn_off");`,
		`if (id == urnet::SidecarTeamRulesErrorTests) return Loc("team_rules_tests_fail");`)
}

// A browser can be let in only once the page says, whole and over its two buttons, what one can
// do (decision 1550): the core is told so by the page that draws the sentence, after it did.
func TestSidecarBrowserIsLetInWithItsNoteInView(t *testing.T) {
	const name = "TeamWaitingScreen.cpp"
	page, _, _ := strings.Cut(ReadAppSource(t, "Sidecar/Areas/Account/"+name), "// ---- to look at with no account")
	page = StripComments(page)

	note := DefinitionBody(t, name, page, "hstring BrowserNote(const Request& request) {")
	ProvideRequireOrder(t, "BrowserNote", note, "if (request.browser_note_id.empty()) return {};",
		`settings::ApprovalKey("approval_note_", request.browser_note_id)`)
	ProvideRequire(t, "BrowserNote", note, "return key.empty() ? NameText(request.browser_note_text) : Loc(key);")

	request := DefinitionBody(t, name, page,
		"void ShowRequest(settings::AskedPage& page, const Request& request, const std::string& notRefused,\n"+
			"                 const RequestActs& acts) {")
	for _, order := range [][2]string{
		// not where the two buttons aren't
		{"const hstring note = offered ? BrowserNote(request) : hstring{};",
			`if (!note.empty()) asked.said.push_back(WordsItem("browser", note));`},
		{`if (!note.empty()) asked.said.push_back(WordsItem("browser", note));`,
			"page.Show(std::move(items), std::move(asked), std::move(foot));"},
		{"page.Show(std::move(items), std::move(asked), std::move(foot));",
			"if (offered && whole && !(note.empty() && signsOut.empty())) acts.noteShown();"},
	} {
		ProvideRequireOrder(t, "ShowRequest", request, order[0], order[1])
	}
	if got := strings.Count(request, ".enabled = request.can_approve"); got != 2 {
		t.Errorf("%d of the two buttons wait for the core's word", got)
	}
	// both pages of a request tell it, of the request that they draw, and nothing else does
	if got := strings.Count(page, ".noteShown = [this, id] { Act([id](const Controller& c) { c.sayBrowserNoteShown(id); }); }"); got != 2 ||
		strings.Count(page, "sayBrowserNoteShown") != 2 || strings.Count(page, "noteShown()") != 1 {
		t.Errorf("%s says in another place than ShowRequest that the note is there", name)
	}

	// the lists say what it is
	row := MemberBody(t, name, page, "kit::Row RowOf(const Device& device) {")
	ProvideRequire(t, "RowOf", row, `device.browser ? Loc("waiting_device_browser") : hstring{}`)
	const devices = "OtherDevicesScreen.cpp"
	ProvideRequire(t, "WaitingRowOf", MemberBody(t, devices, StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/"+devices)),
		"kit::Row WaitingRowOf(const urnet::SidecarWaitingDeviceRow& device) {"), `device.browser ? Loc("waiting_device_browser") : hstring{}`)
	keys := ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalKeys.h")
	ProvideRequire(t, "ApprovalKeys.h", keys, `"approval_note_does_admit_browser"`, `"approval_field_public_name_also"`)
}

// A device that the network's storage still comes from isn't removed the ordinary way: the page
// says why, and offers to go on without it or to remove it as lost or stolen.
func TestSidecarRemovalWhileTheStorageMoves(t *testing.T) {
	const name = "OtherDevicesScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/"+name))
	ProvideRequire(t, name, page,
		"if (revocation.refusal_id == urnet::SidecarCodeRevokeMoving) items.push_back(WaysItem(revocation));")
	ways := DefinitionBody(t, name, page, "kit::Item WaysItem(const Revocation& revocation) {")
	ProvideRequireOrder(t, "WaysItem", ways, `context().open({"ST7", ""});`, "c.back();")
	ProvideRequireOrder(t, "WaysItem", ways, "c.back();", "c.answer(urnet::SidecarRevokeCompromise);")
}

// A recovery code that an Owner or admin has to approve (decision 1406). Who signs reads whose
// it is, whether it takes another one's place, and always what it opens; who asked reads that
// it doesn't count yet.
func TestSidecarRecoveryCodeThatWaits(t *testing.T) {
	const name = "TeamChangeWords.cpp"
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	ProvideRequire(t, "ChangeTitle", DefinitionBody(t, name, words, "hstring ChangeTitle(const Change& change) {"),
		`const char* title = TeamChangeTitleKey(change.change_id);`)
	ProvideRequire(t, "TeamChangeTitleKey", StripComments(ReadAppSource(t, "Sidecar/Core/TeamChangeKeys.h")),
		`if (change == "recovery_code") return "team_change_recovery_code";`)
	notes := DefinitionBody(t, name, words, "std::vector<hstring> ChangeNotes(const Change& change) {")
	said := []string{"if (change.change_id == urnet::SidecarTeamChangeRecoveryCode) {",
		`change.replaces ? "team_change_recovery_code_replaces" : "team_change_recovery_code_first"`,
		`if (change.compromised) notes.push_back(Loc("team_change_recovery_code_compromised"));`,
		`notes.push_back(Loc("team_change_recovery_code_body"));`,
		"} else if (change.compromised) {"}
	for i := range said[1:] {
		ProvideRequireOrder(t, "ChangeNotes", notes, said[i], said[i+1])
	}

	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/SetUpScreen.cpp"))
	ProvideRequire(t, "SetUpScreen.cpp", page,
		`if (now.code_id == urnet::SidecarSetUpCodeApproval) return Loc("recovery_code_waits");`,
		`if (waits && now.can_create_code) items.push_back(NoteItem("waits-replace", Loc("recovery_code_waits_replace")));`)
}

// How a rented computer reaches the internet (1577): the row's value is what the computer says
// that it has, a choice goes with the version that was on the screen, and any way out of the
// question but its yes is a no.
func TestSidecarEnclaveInternetIsAskedFirst(t *testing.T) {
	facts := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeEnclave.cpp"))
	row := DefinitionBody(t, "BridgeEnclave.cpp", facts, "kit::Row InternetRow(")
	ProvideRequire(t, "InternetRow", row, "const hstring way = InternetWay(internet.mode_id, internet.mode_name);",
		"row.end = kit::End::Go(way);", "row.end = kit::End::Value(way);")
	ProvideRequireOrder(t, "InternetRow", row, "row.end = kit::End::Busy(row.title);", "} else if (internet.can_change) {")
	enclave := DefinitionBody(t, "BridgeEnclave.cpp", facts, "void AddEnclaveFacts(")
	ProvideRequireOrder(t, "AddEnclaveFacts", enclave, `Loc("compute_launch_price")`, "if (enclave.internet) {")
	ProvideRequireOrder(t, "AddEnclaveFacts", enclave, "if (enclave.internet) {", `Loc("bridge_enclave_delete")`)

	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeScreen.cpp"))
	_, asks, found := strings.Cut(page, "void ShowInternet(const urnet::SidecarBridgeEnclave* enclave) {")
	asks, _, _ = strings.Cut(asks, "\n  }\n")
	if !found {
		t.Fatal("BridgeScreen.cpp has no question before an enclave's internet access is changed")
	}
	ProvideRequire(t, "ShowInternet", asks, "c.confirmEnclaveInternet(id);", "c.cancelEnclaveInternet(id);")
	ProvideRequireOrder(t, "ShowInternet", asks, "internet->step_id == urnet::SidecarBridgeStepConfirm", "!internet->can_change")
	ProvideRequireOrder(t, "ShowInternet", asks, "version = enclave->version", "c.chooseEnclaveInternet(id, version, key);")
	if strings.Contains(asks, "pprove(") || strings.Contains(page, "gressPlan(") {
		t.Error("the page answers the approval of an enclave's internet access itself")
	}
}

// Deleting an enclave is asked first, says what is lost with it, and stands by itself under
// Stop (PORTING-DELETE-COMPUTER). The approval is the core's to ask for: nothing here opens
// or answers it, and one that was denied says nothing.
func TestSidecarEnclaveDeletionAsksFirst(t *testing.T) {
	facts := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeEnclave.cpp"))
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeScreen.cpp"))

	text := DefinitionBody(t, "BridgeEnclave.cpp", facts, "kit::hstring EnclaveDeletionText(")
	if !strings.Contains(text, `enclave.delete_loses_work ? Loc("bridge_enclave_delete_body_work") : Loc("bridge_enclave_delete_body")`) {
		t.Error("the question before an enclave is deleted doesn't say whether work is lost")
	}
	rows := DefinitionBody(t, "BridgeEnclave.cpp", facts, "void AddEnclaveFacts(")
	offered := strings.Index(rows, "if (!enclave.can_delete && !deleting && !failed) return;")
	row := strings.Index(rows, `Loc("bridge_enclave_delete")`)
	if offered < 0 || row < offered || strings.Count(rows, `Loc("bridge_enclave_delete")`) != 1 {
		t.Error("an enclave shows Delete where the core doesn't offer it")
	}
	if stop := strings.Index(rows, `Loc("bridge_enclave_stop")`); stop < 0 || offered < stop {
		t.Error("Delete stands beside Stop, not by itself under it")
	}
	for _, want := range []string{
		`if (deleting) items.push_back(NoteItem("enclave-delete-waits", Loc("bridge_enclave_delete_waits")));`,
		`if (failed) items.push_back(NoteItem("enclave-delete-failed", Loc("compute_launch_failed")));`,
	} {
		if !strings.Contains(rows, want) {
			t.Errorf("AddEnclaveFacts lacks %q", want)
		}
	}

	_, asks, found := strings.Cut(page, "void ShowDelete(const urnet::SidecarBridgeEnclave* enclave) {")
	asks, _, _ = strings.Cut(asks, "\n  }\n")
	if !found || !strings.Contains(asks, "enclave->delete_step_id != urnet::SidecarBridgeStepConfirm") ||
		!strings.Contains(asks, "EnclaveDeletionText(*enclave)") {
		t.Error("an enclave's deletion has no question that says what is lost")
	}
	for call, want := range map[string]int{
		// with the version that is shown
		"[id, version](const Controller& c) { c.deleteEnclave(id, version); }": 1,
		"c.deleteEnclave(": 1,
		// the question's yes, and its close
		"c.confirmDeleteEnclave(id);": 1, "c.cancelDeleteEnclave(id);": 1,
	} {
		if got := strings.Count(page, call); got != want {
			t.Errorf("BridgeScreen.cpp has %q %d times, want %d", call, got, want)
		}
	}
	if yes, no := strings.Index(asks, "confirmDeleteEnclave"), strings.Index(asks, "cancelDeleteEnclave"); yes < 0 || no < yes {
		t.Error("closing the question doesn't cancel the deletion")
	}
}

// Every plan has own domains. A network that is no Team has them behind the person's own page
// Account, by the sdk's word alone, and the page is the one a Team has.
func TestSidecarOwnDomainsWithoutATeam(t *testing.T) {
	list := StripComments(ReadAppSource(t, "Sidecar/Shell/AccountList.cpp"))
	tell := DefinitionBody(t, "AccountList.cpp", list, "void AccountList::TellPage() {")
	ProvideRequireOrder(t, "TellPage", tell, "bool domains = false;", "row.id == urnet::SidecarAccountRowDomains")
	ProvideRequireOrder(t, "TellPage", tell, "row.id == urnet::SidecarAccountRowDomains", "context().accountDomains(domains);")
	if strings.Count(list, "TellPage();") != 2 {
		t.Error("Account's list doesn't tell the page of each change of its rows")
	}

	page := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	row := DefinitionBody(t, "AccountPage.cpp", page, "void AccountPage::ShowDomainsNav(bool shown) {")
	ProvideRequireOrder(t, "ShowDomainsNav", row, "host.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);", `Loc("team_custom_domain")`)
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	open := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenOwnDomains() {")
	ProvideRequireOrder(t, "OpenOwnDomains", open, `sidecarShell_->OpenOver({urnw::sidecar::account::kTeamDomains, ""}`, "FocusDomainsNav();")
	// it is a screen of the shell, so the row goes with the shell
	ProvideRequireOrder(t, "OnSidecarChanged", DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnSidecarChanged() {"),
		"sidecarShell_.reset();", "account_->ShowDomainsNav(false);")

	// what is offered hangs on the reason why nothing may be changed, never on a Team
	domains := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamDomainsScreen.cpp"))
	domains, _, _ = strings.Cut(domains, "Domain SampleDomain(")
	for _, want := range []string{"mayChange_ = snapshot && snapshot->change_reason_id.empty();", "reason != urnet::SidecarTeamNotRole && reason != urnet::SidecarTeamNotUnread",
		"if (shown && !snapshot->whole)"} {
		if !strings.Contains(domains, want) {
			t.Errorf("the domains' page has no %s", want)
		}
	}
	for _, never := range []string{"is_team", "team_failed", "team_none"} {
		if strings.Contains(domains, never) {
			t.Errorf("the domains' page asks whether there is a Team: %s", never)
		}
	}
}

// A share's page covers the list, and a code's sheet lies over it: each says what came of its
// own press, and that it has to be approved first.
func TestSidecarNetworkSharesSayWhatCame(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/NetworkSharesScreen.cpp"))
	page := DefinitionBody(t, "NetworkSharesScreen.cpp", screen, "void ShowShare(const Share& share) {")
	ProvideRequireOrder(t, "ShowShare", page, "AddNotice(items, *now_, &share);", "AddNetwork(items,")
	notice := DefinitionBody(t, "NetworkSharesScreen.cpp", screen, "void AddNotice(")
	for _, want := range []string{"now.waiting && (!share || now.waiting->key == share->key)", "now.notice->share && now.notice->share->key == share->key"} {
		if !strings.Contains(notice, want) {
			t.Errorf("a share's page says what is about another one: no %s", want)
		}
	}
	draft := DefinitionBody(t, "NetworkSharesScreen.cpp", screen, "void DrawDraft() {")
	ProvideRequireOrder(t, "DrawDraft", draft, "AddRefused(parts);", "draft_.Show(")
	look := DefinitionBody(t, "NetworkSharesScreen.cpp", screen, "void DrawLook() {")
	ProvideRequireOrder(t, "DrawLook", look, "if (look) AddRefused(parts);", "look_.Show(")
}

// The Team's open invitations (PORTING-TEAM-INVITES, decision 1452): whoever may invite sees
// them, each is somebody's words and no link, and taking one back is asked first. It gives
// nobody anything, so it takes no unlock (decision 1489).
func TestSidecarTeamOpenInvitations(t *testing.T) {
	const name = "TeamInvitesScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	row := MemberBody(t, name, page, "kit::Row RowOf(const Invite& invite, bool changes) {")
	ProvideRequire(t, "RowOf", row, ".title = NameText(invite.email),", "TeamRole(invite.role_id)")
	ProvideRequireOrder(t, "RowOf", row, "if (changes) {", "c.openTakeBack(key);")
	back := MemberBody(t, name, page, "void ShowTakeBack(const TakeBack* back) {")
	ProvideRequireOrder(t, "ShowTakeBack", back, "back->state_id == urnet::SidecarTeamStepDone", "back_.Close();")
	ProvideRequireOrder(t, "ShowTakeBack", back, "if (!failed) {", "c.confirmTakeBack(id);")
	ProvideRequire(t, "ShowTakeBack", back, `Say("team_invite_take_back_effect", InSentence(back->email))`)
	if strings.Count(page, "c.confirmTakeBack(") != 1 {
		t.Error("an invitation is taken back from more than one place")
	}
	refusal := DefinitionBody(t, name, page, "hstring NotTakenBack(const TakeBack& back) {")
	ProvideRequireOrder(t, "NotTakenBack", refusal, `Loc("team_invite_take_back_accepted")`, "return RefusalText(")

	access := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamAccessScreen.cpp"))
	ProvideRequireOrder(t, "TeamAccessScreen.cpp", access,
		"if (way.id != urnet::SidecarTeamWayInvite) continue;", `context().open({kTeamInvites, ""});`)
}

// A device that somebody doesn't know can be refused (decision 1452): asked first, by whoever
// may, for the request that is drawn, and never by the filled button. A refusal that failed is
// told as one, and a device with another number can't be approved after it.
func TestSidecarTeamWaitingDeviceIsRefused(t *testing.T) {
	const name = "TeamWaitingScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	shows := DefinitionBody(t, name, page,
		"void ShowRequest(settings::AskedPage& page, const Request& request, const std::string& notRefused,\n                 const RequestActs& acts) {")
	ProvideRequireOrder(t, "ShowRequest", shows, "if (offered && request.can_refuse) {", ".press = acts.refuse")
	ProvideRequireOrder(t, "ShowRequest", shows, "} else if (request.can_refuse) {", ".run = acts.refuse, .danger = true, .plain = true")
	ProvideRequire(t, "ShowRequest", shows, `asked.endsBefore = "refuse";`, "const bool mismatch = Mismatched(request);",
		"!mismatch && !Refuses(request)")
	asks := DefinitionBody(t, name, page,
		"void ShowRefusal(SheetSlot& sheet, const Request& request, const kit::FrameworkElement& over,\n                 const ScreenContext& context, std::function<void()> refuse, std::function<void()> cancel) {")
	ProvideRequireOrder(t, "ShowRefusal", asks, "if (!Refuses(request)) {", ".run = std::move(refuse)")
	ProvideRequireOrder(t, "Mismatched", DefinitionBody(t, name, page, "bool Mismatched(const Request& request) {"),
		"urnet::SidecarTeamStepMismatch", "(RefusalFailed(request) && !request.can_approve")
	for _, call := range []string{"c.openRefusal(id);", "c.refuse(id);", "c.cancelRefusal(id);"} {
		if found := strings.Count(page, call); found != 2 {
			t.Errorf("%s: %s stands there %d times, want once on each of the two pages", name, call, found)
		}
	}
	if strings.Contains(page, "team_wait_leave") {
		t.Error("the page still says that a device can't be refused")
	}

	// a yes to an invited person's first device lets the person in too (decision 1575)
	ProvideRequire(t, "TeamWords.h", StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamWords.h")),
		"return asked.invited && !asked.in_team ? LetsPersonIn(asked.invited_email, asked.gives_role_id) : kit::hstring{};")
	approvals := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalsScreen.cpp"))
	ProvideRequireOrder(t, "ApprovalsScreen.cpp", approvals, "asked.request = ApprovalAsked(detail);",
		"const hstring letsIn = account::LetsPersonIn(detail)")
	ProvideRequireOrder(t, "ApprovalsScreen.cpp", approvals, `account::WordsItem("lets-in", letsIn)`,
		"item_->Show(std::move(items), std::move(asked)")
	ProvideRequireOrder(t, "ShowRequest", shows, `asked.said.push_back(WordsItem("lets-in", letsIn));`, "page.Show(")
	ProvideRequire(t, "ShowRequest", shows, `AskedBy(device, {"version", "signature_count"})`)

	// an approval that another admin has to sign too isn't in yet, and a page that went
	// without a word would say that it is
	ProvideRequireOrder(t, "DeviceApprovalScreen", page[strings.Index(page, "class DeviceApprovalScreen"):],
		"snapshot->approved_id == urnet::SidecarTeamApprovedSigned", "if (snapshot && !snapshot->approved_id.empty()) {")
}
