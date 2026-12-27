// SPDX-License-Identifier: MPL-2.0

package tests

import (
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
}

// A message to support is approved with its files, and the sdk takes a file it handed over for one the person saw. So a
// file is read at the press of its button alone, and one that can't be shown here keeps the approval off.
func TestSidecarApprovalShowsAMessagesFilesFirst(t *testing.T) {
	const page, part = "Sidecar/Areas/Settings/ApprovalsScreen.cpp", "Sidecar/Areas/Settings/ApprovalFiles.cpp"
	screen := StripComments(ReadAppSource(t, page))
	for _, want := range []string{
		"readFile(approval, index)", "files_.Add(items, detail);", ".enabled = detail.can_approve && idle && !files_.holds(),", "files_.Leave();",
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
		"if (reading_) return;", "acts_.read(", "if (!shows()) return;", "if (!file) return Opened(index, false);", "Show(file, nullptr);",
		"if (picture) Show(file, picture);", "Opened(index, picture != nullptr);")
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
