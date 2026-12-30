package tests

import (
	"strings"
	"testing"
)

// The screens of what the sdk says since: each draws the view's fields and calls the named
// functions, and words nothing by a rule of its own.

func gapsSource(t *testing.T, path string) string {
	return StripComments(ReadAppSource(t, "Sidecar/Areas/"+path))
}

// A session that a removed device wrote and nobody checked: marked quietly, said once over its
// thread, and gone on with only by a press of the person.
func TestSidecarNotChecked(t *testing.T) {
	sheet := gapsSource(t, "Bot/SwitchSheet.cpp")
	ProvideRequire(t, "SwitchSheet.cpp", sheet,
		"switching.error_id == urnet::SidecarSessionErrorNotChecked",
		`Loc("sessions_not_checked_title")`,
		`Say("sessions_not_checked_body", InSentence(switching.not_checked_device_name))`,
		`Loc("sessions_not_checked_none")`,
		`Say("sessions_not_checked_start", InSentence(DateTimeText(switching.last_checked->time_millis)))`,
		`Say("sessions_not_checked_last", InSentence(DateTimeText(switching.last_checked->time_millis)))`,
		"if (switching.from_last_checked && switching.last_checked) {")
	if n := strings.Count(sheet, "planFromLastChecked()"); n != 1 {
		t.Errorf("planFromLastChecked is called %d times, and only the button calls it", n)
	}

	ProvideRequire(t, "SessionsScreen.cpp", gapsSource(t, "Bot/SessionsScreen.cpp"),
		`session.not_checked ? Loc("sessions_not_checked")`)
	for _, name := range []string{"Bot/RunScreen.cpp", "Bot/RemoteScreen.cpp"} {
		ProvideRequire(t, name, gapsSource(t, name), "not_checked))",
			`Say("thread_not_checked", InSentence(one.device_name))`)
	}
	rows := gapsSource(t, "Bot/ThreadViews.cpp")
	ProvideRequire(t, "ThreadViews.cpp", rows,
		`Say("thread_gone_hidden", InSentence(row.gone_device))`,
		`Loc("thread_not_checked_part")`,
		"SetErases(words, row);")
}

// Rules that a device took over are a card over the rules, with what they allow more before
// the button, which changes no rule.
func TestSidecarRulesTakenOver(t *testing.T) {
	const name = "Account/TeamRulesScreen.cpp"
	page := gapsSource(t, name)
	card := MemberBody(t, name, page, "void AddTaken(std::vector<kit::Item>& items, const urnet::SidecarTeamRulesTaken& taken) {")
	ProvideRequireOrder(t, "AddTaken", card, `Loc("team_rules_taken_title")`, `Loc("team_rules_taken_body_unknown")`,
		`Say("team_rules_taken_body"`, `Say("team_rules_taken_signed"`, `Loc("team_rules_taken_unknown")`,
		`Loc("team_rules_taken_same")`, `Loc("team_rules_taken_more")`, `Say("team_rules_effects_more"`,
		`Loc("team_rules_taken_failed")`, `Loc("team_rules_taken_seen")`, "c.seeRulesTaken(key);",
		"urnet::SidecarTeamRulesTakenWorking")
	ProvideRequire(t, name, page, "if (snapshot->taken) AddTaken(items, *snapshot->taken);")
}

// At a blocked endpoint, who decides stands before the button that asks, and every state of
// the request has its words.
func TestSidecarRequestAccess(t *testing.T) {
	const name = "Account/BridgeScreen.cpp"
	page := gapsSource(t, name)
	access := MemberBody(t, name, page, "void AddAccess(std::vector<kit::Item>& items, const Access& access, const Entry& entry, bool ruleRead) {")
	ProvideRequire(t, "AddAccess", access, `Loc("bridge_access_title")`, "c.retryRule();",
		`Say("bridge_access_waiting"`, `Loc("bridge_access_approved")`, `Say("bridge_access_granted"`,
		`Loc("bridge_access_refused_plain")`, `Say("bridge_access_refused",`, `Loc("bridge_access_no_rule")`,
		`Loc("bridge_access_cancel")`, "c.cancelAccess();", `Loc("bridge_access_changed")`,
		`Loc("bridge_access_too_many")`, `Loc("bridge_access_failed")`)
	ProvideRequireOrder(t, "AddAccess", access, "AddDeciders(items, access);", "AddAsk(items, access, working);")
	ProvideRequire(t, name, page, `Loc("bridge_access_deciders")`, `Loc("bridge_access_owner")`,
		`Loc("bridge_access_sponsor")`, `Say("bridge_access_role"`, `Say("bridge_access_more"`,
		`SayCount("bridge_access_count", access.count, access.count)`, `Loc("bridge_access_admin_too")`, `Loc("bridge_access_for")`,
		"c.setAccessHours(hours);", `Loc("bridge_access_reason")`, "c.askAccess(reason);",
		`Loc("bridge_access_ask")`)
}

// What a shortened log decided is a section after the log, with the device, the person and
// the signer by name, else by the id's start.
func TestSidecarShortenedLog(t *testing.T) {
	const name = "Account/TeamAuditScreen.cpp"
	page := gapsSource(t, name)
	ProvideRequire(t, name, page, "snapshot->show_decided", "snapshot->decided_read",
		`list().SetTail(Loc("team_audit_decided_title"), std::move(rows));`, `Loc("team_audit_decided_line")`,
		`Say("team_audit_decided_add_device"`, `Say("team_audit_decided_confirm_device"`,
		`Say("team_audit_decided_remove_device"`, `Say("team_audit_decided_remove_person"`,
		`Loc("team_audit_decided_other")`, `Loc("team_audit_decided_took")`, `Loc("team_audit_decided_not")`,
		`Say("team_audit_decided_signed"`, `Loc("team_audit_decided_recovery")`,
		`Say("team_audit_decided_list"`)
}

// What a removed device turned off says so in place of the other reasons, and a text is kept
// only after a question that names the plans chosen again with it.
func TestSidecarTurnedOffByRemovedDevice(t *testing.T) {
	const name = "Programs/ProgramScreen.cpp"
	page := gapsSource(t, name)
	ProvideRequire(t, name, page, `Loc("programs_not_checked_title")`, `Say("programs_not_checked_body"`,
		`Loc("programs_removed_device")`, `Say("programs_text_saved"`, `Loc("programs_text_not_checked")`,
		`Loc("programs_not_checked_elsewhere")`, `Loc("programs_keep_failed")`,
		`Say("programs_schedule_off_removed"`, `Say("programs_share_off_removed"`, `Loc("programs_share_closed")`)
	ask := MemberBody(t, name, page, "void AskKeep(const urnet::SidecarProgramText& text) {")
	ProvideRequireOrder(t, "AskKeep", ask, `Loc("programs_keep_body")`, `Say("programs_keep_plan"`,
		`Loc("programs_keep_title")`, "c.keepText(version);")
	if n := strings.Count(page, "c.keepText("); n != 1 {
		t.Errorf("keepText is called %d times, and only the question's yes calls it", n)
	}
	ProvideRequire(t, "ProgramsScreen.cpp", gapsSource(t, "Programs/ProgramsScreen.cpp"),
		`if (program.not_checked) facts.push_back(Loc("programs_not_checked"));`,
		"if (program.not_checked) row.under = {};")
}

// A tuning paused by an update says so over Continue, and one without a result offers what it
// measured.
func TestSidecarTuningUpdatedAndUnfinished(t *testing.T) {
	const name = "Bot/TuningScreen.cpp"
	page := gapsSource(t, name)
	state := MemberBody(t, name, page, "void AddState(std::vector<kit::Item>& items, const ModelSnapshot& now) {")
	ProvideRequireOrder(t, "AddState", state, `Loc("tuning_updated_app")`, "AddGoOn(items, now);")
	ProvideRequire(t, name, page, `Loc("tuning_unfinished")`, `Say("tuning_sent", InSentence(TuningDay(unfinished.sent_day)))`,
		"if (unfinished.can_send) {", "m.openSend(id);", "if (now->unfinished) AddUnfinished(")
}

// The task files that can't be read are named under the counts, which hold none of them.
func TestSidecarUnreadTaskFiles(t *testing.T) {
	const name = "Programs/TemplateParts.cpp"
	teach := DefinitionBody(t, name, gapsSource(t, name), "void AddTeach(std::vector<kit::Item>& items, const Plan& plan) {")
	ProvideRequireOrder(t, "AddTeach", teach, `Say("templates_teach_tasks"`, "ValuesOf(teach.unread_tasks)",
		"NameText(name)", `Loc("templates_teach_unread_how")`, `Loc("templates_teach_unread")`)
}

// Each place that keeps the account's sign-in readable is a line above the page, with another
// look and no way to put it away.
func TestSidecarReadableSignIns(t *testing.T) {
	const name = "SidecarShell.cpp"
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	words := DefinitionBody(t, name, shell, "hstring ReadableSignInWords(const urnet::SidecarDaemonReadableSignIn& signIn) {")
	ProvideRequire(t, "ReadableSignInWords", words, `Loc("readable_sign_in_app")`, `Loc("readable_sign_in_browser")`,
		`Say("readable_sign_in_extension_off"`, `Say("readable_sign_in_extension",`,
		`Say("readable_sign_in_extension_version"`)
	lines := DefinitionBody(t, name, shell, "void SidecarShell::ShowReadableSignIns() {")
	ProvideRequire(t, "ShowReadableSignIns", lines, `Loc("readable_sign_in_check")`, "self->host_.CheckSignIns();")
	ProvideRequire(t, "ShowLines", DefinitionBody(t, name, shell, "void SidecarShell::ShowLines() {"), "ShowReadableSignIns();")
	ProvideRequire(t, name, shell, "place(readableLines_, kReadableRow, 0, 2);")
	ProvideRequire(t, "SidecarHost.cpp", StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp")),
		"view.daemon.readableSignIns = *hold.readable_sign_ins;", "daemon->retry();")
}

// The same message again is refused with when it went, and one button of its own sends it once
// more.
func TestSidecarMailSentBefore(t *testing.T) {
	const name = "Burner/ComposeScreen.cpp"
	page := gapsSource(t, name)
	refused := MemberBody(t, name, page, "void AddRefused(std::vector<kit::Item>& told) {")
	// a busy mail's words stand first, and return
	_, refused, _ = strings.Cut(refused, "return;")
	ProvideRequireOrder(t, "AddRefused", refused, `"MAIL_SENT_BEFORE"`, `Say("mail_sent_before"`,
		"held_.sent_before_ms", "kit::Tone::Danger", `Loc("mail_send_again_anyway")`, "compose.sendAnyway();",
		".text = true}});\n      return;",
		`Loc("burner_not_sent")`)
}

// A calendar is reached through the network unless the person chooses the device's own
// connection, and the review says how the check really went.
func TestSidecarCalendarOwnConnection(t *testing.T) {
	const name = "Settings/CalendarsScreen.cpp"
	page := gapsSource(t, name)
	choice := MemberBody(t, name, page,
		"void AddConnectionChoice(std::vector<kit::Item>& items, const Adding& add, bool enabled) {")
	ProvideRequireOrder(t, "AddConnectionChoice", choice, `Loc("calendar_add_over_title")`,
		"c.setOwnConnection(own);", `"calendar_add_over_network"`, `"calendar_add_over_network_note"`,
		`"calendar_add_over_device"`, `"calendar_add_over_device_note"`)
	if n := strings.Count(page, "c.setOwnConnection("); n != 1 {
		t.Errorf("setOwnConnection is called %d times, and only the two choices call it", n)
	}
	ProvideRequire(t, name, page, "if (add.can_choose_connection) AddConnectionChoice(items, add, enabled);",
		`"calendar_add_over_is_device"`, `"calendar_add_over_rule_device"`, `"calendar_add_over_rule_network"`,
		`"calendar_add_over_private"`, `calendar.own_connection ? Loc("calendar_row_own_connection")`)
}

// What a removed device erased is shown again or erased for good only by the person's press,
// with the list that they had before them; neither answer is pushed on them, and erasing asks
// first.
func TestSidecarHiddenTexts(t *testing.T) {
	const name = "Settings/HiddenTexts.cpp"
	page := gapsSource(t, name)
	entry := DefinitionBody(t, name, page, "void AddEntry(")
	ProvideRequireOrder(t, "AddEntry", entry, `"hidden_texts_keep_erased"`, "if (now.can_show) {",
		`"hidden_texts_show"`, ".equal = true", `Loc("hidden_texts_other_device")`)
	if strings.Contains(entry, ".danger = true") || strings.Count(entry, "review = row.review") != 2 {
		t.Error("one of the two answers is pushed on the person, or answers another list than the shown one")
	}
	ProvideRequire(t, name, page, `Loc("hidden_texts_title")`, `Loc("hidden_texts_intro")`,
		`Loc("hidden_texts_failed")`, `SayCount("hidden_texts_conversations"`, `Loc("hidden_texts_notes")`,
		`Loc("hidden_texts_erase_title")`, `Loc("hidden_texts_erase_body")`, `Loc("hidden_texts_erase")`,
		`Loc("hidden_texts_erased")`, `Loc("hidden_texts_shown")`, `Loc("hidden_texts_shown_later")`,
		`Loc("hidden_texts_changed")`, `Loc("record_erase_error_not_admin")`,
		`Loc("record_erase_error_not_confirmed")`, `Loc("connections_refused")`, `Loc("connections_check")`,
		"return now && now->read && now->read->state == urnet::SidecarReadContent;")
	// keepErased stands behind the question alone, on the page and on the sheet
	if strings.Count(page, "c.keepErased(key, review)") != 2 || strings.Count(page, "Ask(EraseQuestion(") != 1 ||
		strings.Count(page, "asks_(EraseQuestion(") != 1 {
		t.Error("hidden texts are erased without the question")
	}
	rows := gapsSource(t, "Bot/ThreadViews.cpp")
	ProvideRequire(t, "ThreadViews.cpp", rows, `Loc("thread_gone_hidden_review")`, "links_.review(entryIds)")
	for _, screen := range []string{"Bot/RunScreen.cpp", "Bot/RemoteScreen.cpp"} {
		ProvideRequire(t, screen, gapsSource(t, screen), "hidden_.Open(entryIds);")
	}
}

// A service that may not get what a session read ends the run in the app's words, and the id of
// that yes is on no screen.
func TestSidecarServiceModelRefused(t *testing.T) {
	ProvideRequire(t, "BotWords.cpp", gapsSource(t, "Bot/BotWords.cpp"),
		`failedId == urnet::SidecarThreadFailedServiceModel) return Loc("bot_run_failed_limited");`)
	ProvideRequire(t, "DisclosureText.cpp", gapsSource(t, "Settings/DisclosureText.cpp"),
		`text.id.starts_with("limited:")`)
}
