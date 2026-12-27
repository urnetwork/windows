// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

const signInsPart = "Sidecar/Areas/Account/AccountSignIns.cpp"

// The sign-ins at other companies end before the account does, while this computer still holds them: the deletion is
// asked for in one place, behind the controller's answer, and going on without is a button of its own.
func TestSidecarSignInsEndBeforeTheAccountIsDeleted(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	submit := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Submit(bool anyway) {")
	ProvideRequireOrder(t, "DeleteAccountSheet::Submit", submit, "typed != networkName_) return;", "deleting_ = true;",
		"signIns_->End(anyway,", "if (mayDelete) return self->Delete();", "self->deleting_ = false;")
	if strings.Contains(submit, "networkDelete(") {
		t.Error("the account is deleted before its sign-ins have their answer")
	}
	if strings.Count(sheets, "networkDelete(") != 1 || strings.Count(sheets, "->Delete()") != 1 || strings.Count(sheets, "Submit(true)") != 1 {
		t.Error("an account is deleted from more than one place")
	}
	// whoever signed in while they ended was never asked
	ProvideRequireOrder(t, "DeleteAccountSheet::Delete", DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Delete() {"),
		"!= networkId_) {", "return;", "networkDelete(")
	gate := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::UpdateGate() {")
	for _, want := range []string{"armed && signIns_ && signIns_->CanDelete()", "signIns_->SetArmed(armed)"} {
		if !strings.Contains(gate, want) {
			t.Errorf("the gate lacks %s", want)
		}
	}
	part := StripComments(ReadAppSource(t, signInsPart))
	for _, want := range []string{
		`Loc("delete_account_connections")`, `Loc("delete_account_connections_checking")`, `"delete_account_connections_check_failed"`,
		`"delete_account_connections_not_ended"`, `Say("delete_account_connections_row", InSentence(signIn.name)`,
		`Say("delete_account_connections_page", InSentence(signIn.name))`, "now ? now->can_delete_anyway : gone_", ".enabled = armed_",
		"OpenLink(url)",
	} {
		if !strings.Contains(part, want) {
			t.Errorf("%s lacks %s", signInsPart, want)
		}
	}
}

// Who leaves a Team may take keys along that nobody else has. That is said before, and agreed to by a switch that this app
// never turns on by itself; whether the button works is the controller's to say.
func TestSidecarKeysLostForGoodAreAgreedTo(t *testing.T) {
	const page = "Sidecar/Areas/Account/TeamPeopleScreen.cpp"
	people := StripComments(ReadAppSource(t, page))
	for _, want := range []string{
		"AddInboxKeysLosses(parts.items, removal->inbox_keys,", "if (removal->asks_lose_keys) {", ".enabled = removal->can_confirm",
		"c.setRemovalLosesKeys(id, on);", "AddInboxKeysLosses(parts.items, change->inbox_keys,", "if (change->asks_lose_keys) {",
		"c.setRoleChangeLosesKeys(id, on);", `Loc("team_remove_keeps")`, `Loc("team_remove_services")`,
	} {
		if strings.Count(people, want) != 1 {
			t.Errorf("%s has %q %d times, want once", page, want, strings.Count(people, want))
		}
	}
	for _, never := range []string{"LosesKeys(id, true)", "LosesKeys(true)"} {
		if strings.Contains(people, never) {
			t.Errorf("%s agrees for the person: %s", page, never)
		}
	}
}

// Without the provider an account may stay open. Whose is said before the yes, and where that isn't known there is no yes.
func TestSidecarProviderGoesOnlyWithItsEffectKnown(t *testing.T) {
	const page = "Sidecar/Areas/Account/TeamProviderChange.cpp"
	change := StripComments(ReadAppSource(t, page))
	for _, want := range []string{
		"change.state_id == urnet::SidecarTeamStepFailed && !change.effect", "if (!ended && !unknown) {", `Say("team_idp_open", effect.open_count)`,
		`Loc("team_idp_open_more")`, `Say("team_idp_bounded", effect.bounded_count)`, `Say("team_idp_over", effect.over_count)`,
		`Loc("team_idp_sync_ends")`,
	} {
		if !strings.Contains(change, want) {
			t.Errorf("%s lacks %s", page, want)
		}
	}
}

// Automatic failure reports: what one holds is said beside the switch, and the network's own rule shows.
func TestSidecarSupportSaysWhatAnAutomaticReportHolds(t *testing.T) {
	const page = "Sidecar/Areas/Support/SupportSheets.cpp"
	sheet := DefinitionBody(t, page, StripComments(ReadAppSource(t, page)), "SheetParts AgentsSheet(")
	ProvideRequireOrder(t, page, sheet, "automatic && automatic->shown", `Loc("support_automatic")`, `Say("support_automatic_until",`,
		"policy(automatic->network_off)", ".enabled = automatic->can_set", `Say("support_automatic_detail", automatic->day_count)`,
		"automatic->failed")
}

// A plan that was cancelled says the day it ends, and never that it renews then.
func TestSidecarBalanceSaysWhenAPlanEnds(t *testing.T) {
	for name, want := range map[string]string{
		"PlanWords.cpp":     `Say(ends ? "site_sub_ends_on" : "compute_tier_renews",`,
		"BalanceScreen.cpp": "PlanDayWords(now.plan_renew_millis, now.plan_ending)",
		"PlanSheet.cpp":     "PlanDayWords(now.paid_end_millis, now.paid_ending)",
	} {
		page := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+name))
		if !strings.Contains(page, want) {
			t.Errorf("%s lacks %s", name, want)
		}
		if said := strings.Contains(page, `"compute_tier_renews"`); said != (name == "PlanWords.cpp") {
			t.Errorf("%s says itself that a plan renews: %t", name, said)
		}
	}
}

// Erasing one's own support record: that it waits, and what this device couldn't read, are said, the second
// also once it is done.
func TestSidecarSupportErasureSaysWhatIsLeft(t *testing.T) {
	const page = "Sidecar/Areas/Support/SupportSheets.cpp"
	sheet := DefinitionBody(t, page, StripComments(ReadAppSource(t, page)), "SheetParts ErasureSheet(")
	ProvideRequireOrder(t, page, sheet, "if (erasure.waits) AddSaid(", `Loc("support_record_waiting")`)
	ProvideRequireOrder(t, page, sheet, "if (erasure.unread_count != 0) AddSaid(", `Loc("support_record_unread")`)
}

// `/open` with words looks for a file by them and opens nothing by itself; an approval that was answered here
// and has not gone out says so, in place of where it can be answered.
func TestSidecarRunFindsAFileAndSaysAnUnsentAnswer(t *testing.T) {
	const areas = "Sidecar/Areas/Bot/"
	run := StripComments(ReadAppSource(t, areas+"RunScreen.cpp"))
	ProvideRequire(t, "RunScreen.cpp", run,
		`if (id == urnet::SidecarBotOpenFile) Go("T44", ArgumentOf({agentId_, words, "", "", "find"}));`)
	file := StripComments(ReadAppSource(t, areas+"FileScreen.cpp"))
	ProvideRequireOrder(t, "FileScreen.cpp", file, `exact = id(4) != "find"`, "c.show(path, agent, exact);")
	cards := StripComments(ReadAppSource(t, areas+"RunCards.cpp"))
	card := DefinitionBody(t, "RunCards.cpp", cards, "WaitingCard ApprovalElsewhereCard(")
	ProvideRequireOrder(t, "ApprovalElsewhereCard", card, "approval.answer_unsent", `Loc("bot_run_approval_unsent")`)
	ProvideRequireOrder(t, "ApprovalElsewhereCard", card, `Loc("bot_run_approval_unsent")`, "AnswerOnWords(")
	if strings.Contains(card, "kit::Action") {
		t.Error("an approval that isn't answered here has a button")
	}
}

// A page that this computer's ur is too old for says so, in every page that draws a read, and never that it is to come.
func TestSidecarSaysThatUrIsOlder(t *testing.T) {
	const screen = "Sidecar/Shell/Screen.h"
	view := DefinitionBody(t, screen, StripComments(ReadAppSource(t, screen)), "ReadView ViewOfRead(")
	ProvideRequireOrder(t, screen, view, "read->error_id == urnet::SidecarViewUpdateRequired", `Localized("ur_older_than_app")`, "return ReadViewOf(")
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		for _, line := range strings.Split(StripComments(source), "\n") {
			if strings.Contains(line, "SidecarViewUpdateRequired") && strings.Contains(line, "Loc(") && !strings.Contains(line, `"ur_older_than_app"`) {
				t.Errorf("%s says something else of an older ur: %s", name, strings.TrimSpace(line))
			}
		}
	}
}

// Where the network's policy leaves mail out nobody has an address: one line says so, with nothing to press.
func TestSidecarBurnerSaysThatThePolicyLeavesMailOut(t *testing.T) {
	const page = "Sidecar/Areas/Burner/HomeScreen.cpp"
	home := StripComments(ReadAppSource(t, page))
	if got := strings.Count(home, "if (held_.policy_leaves_mail_out) "); got != 2 {
		t.Errorf("%s says it in %d places, want with mail on and with mail off", page, got)
	}
	if body := MemberBody(t, page, home, "static void AddMailLeftOut(std::vector<kit::Item>& items) {"); !strings.Contains(body, `Loc("burner_rules_policy")`) || strings.Contains(body, "kit::Action") {
		t.Errorf("%s: the line has something to press, or says something else", page)
	}
}

// A role that follows a group of the provider goes from whoever left that group. Who, and which keys go with them, is said
// to the admin who changes it, to the second one who signs it, and to whoever gives such a role by hand.
func TestSidecarSaysWhoLosesARoleThatFollowsAGroup(t *testing.T) {
	account := func(name string) string {
		return StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	}
	losses := DefinitionBody(t, "TeamGroupWords.cpp", account("TeamGroupWords.cpp"), "void AddGroupLosses(")
	ProvideRequireOrder(t, "AddGroupLosses", losses, `"team_groups_follow_losing"`, "PersonName(person.email)", ".whole = true",
		"GroupPersonNote(person)", `Loc("team_groups_follow_by_sign_in")`)
	groups := account("TeamGroupRolesScreen.cpp")
	for _, want := range []string{
		"AddGroupLosses(items, change.losing, change.by_sign_in);", "AddAddresses(parts.items, change->addresses);",
		"AddInboxKeysLosses(parts.items, change->inbox_keys,", "if (change->asks_lose_keys) {", "c.setChangeLosesKeys(id, on);",
		"SaysWarnings(change->warnings) && SaysAddresses(change->addresses)",
	} {
		if strings.Count(groups, want) != 1 {
			t.Errorf("the page Groups and roles has %q %d times, want once", want, strings.Count(groups, want))
		}
	}
	rules := account("TeamRulesScreen.cpp")
	ProvideRequireOrder(t, "the second admin's page", rules, "const bool reads = step == urnet::SidecarTeamStepChecking;",
		"if (!done && !failed && !reads) {", "if (change && !reads) {", "AddGroupLosses(parts.items, sign.losing, sign.by_sign_in);")
	for name, want := range map[string]string{
		"TeamPeopleScreen.cpp":  "AddFollowsGroup(items, TeamRole(change.to_role_id), change.follows_group);",
		"TeamOwnRoleScreen.cpp": "AddFollowsGroup(parts.items, NameText(shown_->role->name), change.follows_group);",
		"TeamRuleParts.cpp":     `Say("team_rules_warn_follows_group",`,
	} {
		if !strings.Contains(account(name), want) {
			t.Errorf("%s gives a role that follows a group and doesn't say so: lacks %s", name, want)
		}
	}
	// the role's own page says it too, and the review of a change, but not of a role that goes
	if own := "AddFollowsGroup(items, NameText(role->name), role->follows_group);"; !strings.Contains(account("TeamOwnRoleScreen.cpp"), own) {
		t.Error("a role's page lacks ", own)
	}
	ProvideRequireOrder(t, "a role's change", account("TeamReview.cpp"), "if (item.mark_id != urnet::SidecarTeamRulesMarkRemoved) {",
		"AddFollowsGroup(follows, NameText(item.group), item.follows_group);")
}

// A message to support is approved with its files, and the sdk takes a file it handed over for one the person saw. So a
// file is read at the press of its button alone, and one that can't be shown here keeps the approval off.
func TestSidecarApprovalShowsAMessagesFilesFirst(t *testing.T) {
	const page, part = "Sidecar/Areas/Settings/ApprovalsScreen.cpp", "Sidecar/Areas/Settings/ApprovalFiles.cpp"
	screen := StripComments(ReadAppSource(t, page))
	for _, want := range []string{
		"readFile(approval, index)", "sayFileShown(approval, index)", "SayFileDrawn(approval, index); }", "files_.Add(items, detail);", ".enabled = detail.can_approve && idle && !files_.holds(),", "files_.Leave();",
	} {
		if strings.Count(screen, want) != 1 {
			t.Errorf("%s has %q %d times, want once", page, want, strings.Count(screen, want))
		}
	}
	files := StripComments(ReadAppSource(t, part))
	if strings.Count(files, "acts_.read(") != 1 || strings.Count(files, "Open(index); }") != 1 {
		t.Error("a file is read without the person's press")
	}
	ProvideRequireOrder(t, "ApprovalFiles::Open", DefinitionBody(t, part, files, "void ApprovalFiles::Open(int64_t index) {"),
		"if (reading_) return;", "acts_.read(", "if (!shows()) return;", "if (!file) return Opened(index, false);", "Show(index, file, nullptr);",
		"if (picture) Show(index, file, picture);", "Opened(index, picture != nullptr);")
	// read isn't seen: a file counts from the frame after it was laid out in the window, and one that
	// can't be drawn never does
	ProvideRequireOrder(t, "ApprovalFiles::SayDrawn", DefinitionBody(t, part, files, "void ApprovalFiles::SayDrawn("),
		"part.Loaded(", "CompositionTarget::Rendering(", "shown.IsLoaded() && approval == approval_", "if (!there) return frames_.revoke();",
		"0 < shown.ActualHeight())) return;", "drawn(of, at);")
	if strings.Count(files, "acts_.drawn") != 1 || strings.Count(files, "SayDrawn(image, index);") != 1 || strings.Count(files, "SayDrawn(end, index);") != 1 {
		t.Error("a file is said to be shown somewhere else than where it is drawn")
	}
	for _, want := range []string{`Loc("approval_field_files")`, "detail.files->withheld", `Loc("approval_file_failed")`, `"approval_file_again" : "approval_file_open"`} {
		if !strings.Contains(files, want) {
			t.Errorf("%s lacks %s", part, want)
		}
	}
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalWords.cpp"))
	for _, want := range []string{`return Loc("approval_files_first");`, `return Loc("bot_run_approval_unsent");`} {
		if !strings.Contains(words, want) {
			t.Errorf("ApprovalWords.cpp lacks %s", want)
		}
	}
}

// An application that the person allowed gave itself its name: where it leads stands with it, and it is never called
// verified. Its end is asked first, sent by its own button alone, and says what it doesn't reach.
func TestSidecarEndsWhatAnApplicationMayDo(t *testing.T) {
	const page = "Sidecar/Areas/Account/ApplicationsScreen.cpp"
	screen := StripComments(ReadAppSource(t, page))
	for want, count := range map[string]int{
		".supporting = FactsLine({GoesTo(application), AllowedBy(application)})": 1, "if (!application.verified) items.push_back(": 1,
		"c.openEnd();": 1, "c.confirmEnd(id);": 1, `Say("applications_end_until",`: 1, `if (end->mcp_enclave_remains) say("enclave", Loc("applications_end_enclave"));`: 1,
		`Loc("applications_end_not_allowed")`: 1, `Say("applications_end_body_other", InSentence(end->email))`: 1, "OpenWithoutSidecar(": 1,
	} {
		if found := strings.Count(screen, want); found != count {
			t.Errorf("%s has %q %d times, want %d", page, want, found, count)
		}
	}
	ProvideRequireOrder(t, "ShowEnd", DefinitionBody(t, page, screen, "void ShowEnd(const End* end) {"),
		"ValuesOf(end->remaining).empty() && !end->mcp_enclave_remains", "question_.Close();", "SidecarApplicationEndNotAllowed", "c.confirmEnd(id);")
	apps := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/ConnectedAppsScreen.cpp"))
	if !strings.Contains(apps, "context().open({kApplications});") {
		t.Error("Connected apps doesn't lead to the applications")
	}
}

// Another program's file is rewritten at the yes of a question alone, of the reading that was asked about, and never while
// something is on its way. A path is no link, and no part of a button's name.
func TestSidecarHarnessFilesAreRedactedByAYesAlone(t *testing.T) {
	const privacy, run, part = "Sidecar/Areas/Settings/PrivacyScreen.cpp", "Sidecar/Areas/Bot/RunScreen.cpp", "Sidecar/Areas/Settings/HarnessFiles.cpp"
	const redact = "c.redactStore(asked.version, asked.index, asked.all);"
	for _, name := range []string{privacy, run} {
		screen := StripComments(ReadAppSource(t, name))
		if strings.Count(screen, "redactStore(") != 1 || strings.Count(screen, "HarnessFilesQuestion(") != 1 {
			t.Errorf("%s redacts in a file from more than its question", name)
		}
		_, asks, _ := strings.Cut(screen, "HarnessFilesQuestion(")
		ProvideRequireOrder(t, name, asks, "StillAsks(", ") return;", redact)
	}
	question := DefinitionBody(t, privacy, StripComments(ReadAppSource(t, privacy)), "void ShowQuestion() {")
	ProvideRequireOrder(t, "ShowQuestion", question, "StillAsks(*shown_, shown_->version == searched_, asked_)) asked_.reset();", "HarnessFilesQuestion(", "question_.Close();")

	files := StripComments(ReadAppSource(t, part))
	for want, count := range map[string]int{
		"asked->version == snapshot.version": 1, ".describes = true": 1, "bot::LeftToRight(": 1, `Loc("private_file_ask_line")`: 1,
		".danger = true": 1, "OpenLink(": 0, "redactStore(": 0, ".enabled = !busy": 3,
	} {
		if found := strings.Count(files, want); found != count {
			t.Errorf("%s has %q %d times, want %d", part, want, found, count)
		}
	}
	flags := DefinitionBody(t, privacy, StripComments(ReadAppSource(t, privacy)), "void ShowFlag(const urnet::SidecarPrivacyTeamFlag& flag) {")
	ProvideRequireOrder(t, "ShowFlag", flags, "if (flag.CanErase) {", "EraseEntryArgument(flag.LogId, flag.EntryId)", "} else {", `Loc("private_flag_others")`)
}

// While a payment waits, or once it went through, the sheet tells of it alone: rows that choose would do nothing.
func TestSidecarAPaymentStandsAlone(t *testing.T) {
	const page = "Sidecar/Areas/Compute/PlanSheet.cpp"
	sheet := StripComments(ReadAppSource(t, page))
	body := DefinitionBody(t, page, sheet, "void PlanSheet::AddBody(")
	alone, _, _ := strings.Cut(body, "return;")
	ProvideRequireOrder(t, "AddBody", body, "if (now.payment_only) {", "AddPayment(items, now);", "return;", "if (now.page_left)", "AddChoice(items, now);")
	for _, choice := range []string{"AddChoice", "AddCredits", "AddUpgrade", "storage_byte_count", "raise_cap"} {
		if strings.Contains(alone, choice) {
			t.Errorf("a payment that stands alone has %s beside it", choice)
		}
	}
	payment := DefinitionBody(t, page, sheet, "void PlanSheet::AddPayment(")
	ProvideRequireOrder(t, "AddPayment", payment, "if (!purchase.choose_another.empty()) {", "SidecarComputeButtonBusy", "if (!looks) {", "c.chooseAnother(id);", "if (purchase.can_pay_again) {")
	foot := DefinitionBody(t, page, sheet, "void PlanSheet::AddFoot(")
	if !strings.Contains(foot, "(looksAgain || !purchase.choose_another.empty()) && !purchase.check_error_id.empty()") {
		t.Error("the sheet doesn't say why the last look failed")
	}
}

// An agent's request for a service leads to the page where the person signs in, and says no by Cancel alone. Nothing here
// answers it: the sign-in does.
func TestSidecarARequestForAServiceIsAnsweredByTheSignIn(t *testing.T) {
	const cards, page = "Sidecar/Areas/Bot/RunCards.cpp", "Sidecar/Areas/Settings/ConnectionsScreen.cpp"
	card := DefinitionBody(t, cards, StripComments(ReadAppSource(t, cards)), "WaitingCard RequestCard(const urnet::SidecarRunRequest& request, const RunCardActs& acts, TypedFields& fields) {")
	if !strings.Contains(card, `if (service->tainted) card.warning = Loc("private_outside");`) {
		t.Error("the card doesn't say that the agent read text from outside")
	}
	at := strings.LastIndex(card, "} else if (service) {")
	if at < 0 {
		t.Fatal("no buttons for a service")
	}
	buttons, _, _ := strings.Cut(card[at+1:], "} else {")
	ProvideRequireOrder(t, "the buttons", buttons, `later.label = Loc("bot_run_not_now");`, "open(asked);", "later};")
	for _, answer := range []string{"c.confirm(", "c.choose(", "c.sendText("} {
		if strings.Contains(buttons, answer) {
			t.Errorf("a button answers by %s", answer)
		}
	}
	screen := StripComments(ReadAppSource(t, page))
	if strings.Count(screen, "c.chooseAsked(asked[1], asked[2]);") != 1 || !strings.Contains(screen, "!std::exchange(*done, true)") {
		t.Error("the service isn't chosen once, as it was asked for")
	}
	// the person presses Connect themselves
	_, opening, _ := strings.Cut(screen, "explicit ConnectionsScreen(")
	opening, _, _ = strings.Cut(opening, "protected:")
	if strings.Contains(opening, "c.connect(") {
		t.Error("opening the page connects")
	}
}

// Lines that the sdk writes for a phone or a browser alone.
var storageLinesElsewhere = map[string]string{
	"storage_home_offer_browser":   "a browser",
	"storage_move_blocked_reload":  "a browser",
	"storage_move_blocked_session": "a browser",
	"storage_move_load":            "a browser",
	"storage_move_load_failed":     "a browser",
	"storage_move_use_mobile_data": "a phone",
	"storage_move_wait_unmetered":  "a phone",
}

// The sdk writes the lines and the questions of a storage's move, each by the id of its words. A line without words here
// would be left out of a question without a trace, so every id of them is in the app's table.
func TestSidecarEveryLineOfAStoragesMoveHasWords(t *testing.T) {
	sdkDir := os.Getenv("URNETWORK_SDK")
	if sdkDir == "" {
		sdkDir = filepath.Join(filepath.Dir(RepositoryRoot(t)), "sdk")
	}
	tagged, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	catalog := readCatalogTaggedKeys(string(tagged))
	app := ReadAppSource(t, "Sidecar/Core/StorageLineWords.h")
	idPattern := regexp.MustCompile(`"((?:storage|other_device)_[a-z0-9_]+)"`)
	count := 0
	for _, name := range []string{"sidecar_storage_home.go", "sidecar_storage_move_words.go"} {
		source, err := os.ReadFile(filepath.Join(sdkDir, name))
		if err != nil {
			t.Logf("no sdk checkout at %s (%v)", sdkDir, err)
			return
		}
		for _, match := range idPattern.FindAllStringSubmatch(string(source), -1) {
			id := match[1]
			if !catalog[id] || storageLinesElsewhere[id] != "" {
				continue
			}
			count++
			if !strings.Contains(app, `"`+id+`"`) {
				t.Errorf("%s writes %s, which StorageLineWords.h has no words for", name, id)
			}
		}
	}
	if count < 60 {
		t.Errorf("only %d ids were found in the sdk's source", count)
	}
}

// Whoever has a lost device removed reads first that its app is signed out too, where the sdk says so.
func TestSidecarALostDeviceSaysThatItsAppIsSignedOut(t *testing.T) {
	const copies, restore = "Sidecar/Areas/Storage/StorageCopiesScreen.cpp", "Sidecar/Areas/Account/RestoreScreen.cpp"
	screen := StripComments(ReadAppSource(t, copies))
	for _, signature := range []string{"void AddLost(std::vector<kit::Item>& items, const Snapshot& now) {", "void DrawQuestion(const Snapshot* now) {"} {
		if !strings.Contains(DefinitionBody(t, copies, screen, signature), "AddSignsOut(items, ") {
			t.Errorf("%s doesn't say that the app is signed out", signature)
		}
	}
	ProvideRequireOrder(t, restore, StripComments(ReadAppSource(t, restore)),
		"chosen.sign_out_hint_id == urnet::SidecarSignOutHintEnds", `Loc("storage_restore_none_left_signs_out")`, `Loc("storage_restore_none_left"),`, ".supporting = signsOut,")
}

// This device's copy has changes that may be nowhere else: it goes at the yes of its own question alone.
func TestSidecarACopyIsDeletedByAYesAlone(t *testing.T) {
	const copies = "Sidecar/Areas/Storage/StorageCopiesScreen.cpp"
	screen := StripComments(ReadAppSource(t, copies))
	if strings.Count(screen, "c.delete_(key)") != 1 {
		t.Error("the copy is deleted from more than its question")
	}
	ask := DefinitionBody(t, copies, screen, "void AskDelete(const CopyRow& copy) {")
	ProvideRequireOrder(t, "AskDelete", ask, `Loc("storage_copy_delete_body")`, "c.delete_(key)", ".danger = true")
	row := DefinitionBody(t, copies, screen, "kit::Row RowOf(const Snapshot& now, const CopyRow& copy) {")
	ProvideRequireOrder(t, "RowOf", row, "SidecarStorageCopyActionDelete", "AskDelete(copy);")
}
