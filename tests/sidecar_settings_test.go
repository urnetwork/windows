// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// What the sidecar's pages of Settings work out for themselves
// (App/Sidecar/Areas/Settings/PrivateInputRules.h) as a C++ spec.
func TestSidecarSettingsRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar settings spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-settings-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-settings-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-settings-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar settings: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// The dialog for a private input follows those rules: each way that ends a request empties
// the fields before anything is drawn again, and no secret goes through the kit's Field,
// which tells its text at each letter.
func TestSidecarPrivateInputWiring(t *testing.T) {
	const file = "Sidecar/Areas/Settings/PrivateInput.cpp"
	dialog := StripComments(ReadAppSource(t, file))
	for signature, order := range map[string][2]string{
		"void PrivateInput::OnHost() {":               {"if (rules_.OnHost()) Forget();", "Draw();"},
		"void PrivateInput::SetLocked(bool locked) {": {"if (rules_.SetLocked(locked)) Forget();", "Draw();"},
		"void PrivateInput::Take(const Asked* now) {": {"if (rules_.OnSnapshot(", "Draw();"},
		"void PrivateInput::Draw() {":                 {"slot_.Close();", "SetOpen(!dialog.empty());"},
		"void PrivateInput::Give(std::function<void(const PrivateInputController&, int64_t requestVersion)> act) {": {
			"if (rules_.OnAnswered()) Forget();", "Draw();\n}"},
	} {
		ProvideRequireOrder(t, signature, DefinitionBody(t, file, dialog, signature)+"}", order[0], order[1])
	}
	for _, not := range []string{"kit::Field", "Clipboard", "e.what()"} {
		if strings.Contains(dialog, not) {
			t.Errorf("%s has %s", file, not)
		}
	}
	field := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/SecretField.cpp"))
	ProvideRequire(t, "SecretField.cpp", field, "PasswordRevealMode::Hidden", "::SecureZeroMemory(bytes_.data(), bytes_.size());")

	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	ProvideRequireOrder(t, "SidecarShell::End", DefinitionBody(t, "SidecarShell.cpp", shell, "std::string SidecarShell::End() {"),
		"privateInput_.reset();", "callbacks_.leaveOutOfCapture(false);")
	ProvideRequireOrder(t, "SidecarShell::SetLocked", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetLocked(bool locked) {"),
		"privateInput_->SetLocked(locked);", "Cover();")
	ProvideRequire(t, "SidecarShell::OnHost", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnHost() {"),
		"privateInput_->OnHost();")
	ProvideRequire(t, "SidecarShell::OnSecret", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::OnSecret() {"),
		"privateInput_->isOpen()")
}

// A private value saved in the app (T41): it is in the hidden field until Save, which empties that, then on its way to
// the sdk and nowhere else, and the window is out of every capture while the sheet is there.
func TestSidecarASecretIsSavedFromItsFieldAlone(t *testing.T) {
	const name = "SecretSave.cpp"
	sheet := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/"+name))
	save := DefinitionBody(t, name, sheet, "void SecretSave::Save() {")
	ProvideRequireOrder(t, "Save", save, "if (!CanSave()) return;", "[value = field_->Take()](const Controller& c) { c.save(value->data(), value->size()); }")
	ProvideRequire(t, "CanSave", sheet, "now_ && now_->can_save && !now_->saving && !field_->empty()")
	for signature, order := range map[string][2]string{
		"void SecretSave::Open() {":  {"Begin();", "holder_.Open("},
		"void SecretSave::Begin() {": {"field_ = std::make_unique<SecretField>(", "acts_.secret(true);"},
		"void SecretSave::End() {":   {"field_->Clear();", "acts_.secret(false);"},
	} {
		ProvideRequireOrder(t, signature, DefinitionBody(t, name, sheet, signature), order[0], order[1])
	}
	for _, not := range []string{"Clipboard", "Log.h", ".secret = true", "field_->Read()"} {
		if strings.Contains(sheet, not) {
			t.Errorf("%s has %s", name, not)
		}
	}
	if got := strings.Count(sheet, "c.save("); got != 1 {
		t.Errorf("%s saves in %d places, want 1", name, got)
	}
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/PrivacyScreen.cpp"))
	ProvideRequire(t, "PrivacyScreen.cpp", page, "void OnLeavingSidecar() override { save_.Close(); }",
		".secret = [this](bool shows) { ShowsSecret(shows); }", ".saved = [this] { Refresh(); }")
}

// What a removed device may still open (PORTING-unbound-c): replacing one and taking it off
// the list are asked first and are done nowhere else, a list that couldn't be read says so,
// and an old sign-in is said to have ended only where the service said it.
func TestSidecarRemovedAccessAsksFirst(t *testing.T) {
	read := func(name string) string { return StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/"+name)) }
	page, words := read("ConnectionsScreen.cpp"), read("ConnectionReplaces.cpp")

	for _, question := range []struct{ body, title, text, call string }{
		{"void AskReplace(const Replace& replace) {", `Say("plans_replace_title",`, "ReplaceQuestion(replace)", "c.replace(key);"},
		{"void AskDismiss(const Replace& replace) {", `Say("removed_access_dismiss_title",`, `Loc("removed_access_dismiss_body")`, "c.dismissReplace(key);"},
	} {
		_, asks, found := strings.Cut(page, question.body)
		asks, _, _ = strings.Cut(asks, "\n  }\n")
		if !found || !strings.Contains(asks, "Ask({") {
			t.Errorf("%s asks nothing", question.body)
		}
		for _, want := range []string{question.title, question.text, question.call} {
			if !strings.Contains(asks, want) {
				t.Errorf("%s lacks %q", question.body, want)
			}
		}
		if got := strings.Count(page, question.call); got != 1 {
			t.Errorf("ConnectionsScreen.cpp calls %s %d times, want the question alone", question.call, got)
		}
	}
	// only the notice that the sdk names so says that the old sign-ins have ended
	if strings.Count(page, "removed_access_replaced\"") != 1 ||
		!strings.Contains(page, `if (id == urnet::SidecarConnectionNoticeReplaced) return Say("removed_access_replaced", name);`) {
		t.Error("ConnectionsScreen.cpp says that old sign-ins have ended where the service didn't say so")
	}
	if !strings.Contains(page, `Loc("removed_access_not_ended")`) {
		t.Error("a service that confirmed nothing isn't told from another refusal")
	}

	// not read is not "none", and only what is read and empty shows nothing
	shows := DefinitionBody(t, "ConnectionReplaces.cpp", words, "bool ShowsReplaces(")
	if !strings.Contains(shows, "read->state != urnet::SidecarReadLoading && read->state != urnet::SidecarReadEmpty") {
		t.Error("a list that couldn't be read is hidden")
	}
	if !strings.Contains(words, `Loc("removed_access_failed")`) {
		t.Error("a list that couldn't be read says nothing")
	}
	// one of a kind that this app doesn't know has no button but the last
	for signature, want := range map[string]string{
		"bool ReplacesHere(": "IsConnection(replace) && replace.can_replace",
		"bool SetsAgain(":    "!replace.gone && (IsCalendar(",
	} {
		if !strings.Contains(DefinitionBody(t, "ConnectionReplaces.cpp", words, signature), want) {
			t.Errorf("%s lacks %q", signature, want)
		}
	}
	// a service that ends no sign-in may name no page: the sdk says which it is, not the page
	question := DefinitionBody(t, "ConnectionReplaces.cpp", words, "hstring ReplaceQuestion(")
	if !strings.Contains(question, `replace.keeps_old ? Say("removed_access_page_first", service) : Say("plans_replace_body", service)`) ||
		strings.Contains(question, "page_url") {
		t.Error("Replace promises to end sign-ins that the service doesn't end")
	}
	// Other devices leads there and does nothing itself
	devices := read("OtherDevicesScreen.cpp")
	if !strings.Contains(devices, "AddReplacesRow(") || strings.Contains(devices, "dismissReplace(") || strings.Contains(devices, ".replace(") {
		t.Error("Other devices does more than lead to Connected services")
	}
}

// Access to a repository goes to a teammate as they asked or for less time, by the version
// that was read, with what a yes takes from them in view. It ends only after a question,
// and neither page opens by a link, a shortcut or an agent.
func TestTeammateRepositoryAccess(t *testing.T) {
	read := func(name string) string { return StripComments(ReadAppSource(t, "Sidecar/Areas/"+name)) }
	page, approvals, parts := read("Storage/RepositoryAccess.cpp"), read("Settings/ApprovalsScreen.cpp"), read("Settings/ApprovalParts.cpp")
	team, storage := read("Account/TeamRepositoriesScreen.cpp"), read("Storage/StorageScreen.cpp")

	// the row asks, and the question alone ends
	if got := strings.Count(page, "c.confirmEnd("); got != 1 {
		t.Errorf("an access ends in %d places, want the question alone", got)
	}
	question := DefinitionBody(t, "RepositoryAccess.cpp", page, "void ShowAccessEnd(")
	for _, want := range []string{`Say("repo_access_end_title",`, `Loc("repo_access_end_line")`, "c.confirmEnd(id);", "c.cancelEnd();", ".danger = true"} {
		if !strings.Contains(question, want) {
			t.Errorf("the question before an access ends lacks %s", want)
		}
	}
	if strings.Contains(storage, "confirmEnd") {
		t.Error("Storage ends an access without the question")
	}
	// one that is told to be elsewhere has no switch and no list
	elsewhere := strings.Index(page, "if (!page->can_manage) {")
	if elsewhere < 0 || strings.Index(page, "c.setShown(on);") < elsewhere || strings.Index(page, "people.rows.push_back(") < elsewhere {
		t.Error("a repository that another device administers can be changed here")
	}

	// less time than was asked, for the version that is on the page
	if !strings.Contains(approvals, "c.setAccessHours(version, hours);") || !strings.Contains(approvals, "ValuesOf(detail.access->hour_choices)") {
		t.Error("the time of an access isn't the sdk's choices for the shown version")
	}
	// over Approve, and not among what scrolls
	ProvideRequireOrder(t, "ApprovalsScreen.cpp", approvals, "if (detail.offers_approve) {", "AddApprovalReplaces(asked.said, *detail.access);")
	for _, want := range []string{`Loc("repo_access_replaces_less")`, "access.replaces_more"} {
		if !strings.Contains(DefinitionBody(t, "ApprovalParts.cpp", parts, "void AddApprovalReplaces("), want) {
			t.Errorf("what a yes takes from the teammate lacks %s", want)
		}
	}
	// the choice of the time is no other request, anything else of it is
	if !strings.Contains(parts, `for (const char* set : {"hours", "hour_choices", "replaces_more"}) access->erase(set);`) {
		t.Error("the request is read anew for another time, or not for another access")
	}
	// the asker sees what they would lose over Send
	if !strings.Contains(team, `AddSaid(parts.foot, "replaces",`) || strings.Count(team, "c.sendAsk(") != 1 {
		t.Error("asking doesn't say what it replaces, or is sent from elsewhere")
	}

	// nothing outside leads there
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	if err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || (filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h") {
			return err
		}
		switch filepath.Base(path) {
		case "Account.h", "TeamScreen.cpp", "TeamRepositoriesScreen.cpp":
			return nil
		}
		name, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		if source := ReadAppSource(t, filepath.ToSlash(name)); strings.Contains(source, "kTeamRepositories") || strings.Contains(source, `"team_repositories"`) {
			t.Errorf("%s leads to asking a teammate", name)
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
}

// What a removed device had deleted goes by the person's yes to one device's question, with
// the list that they had before them, and never by opening, closing or reading the page.
func TestRemovedDeletionsAskFirst(t *testing.T) {
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/RemovedDeletions.cpp"))
	ask := DefinitionBody(t, "RemovedDeletions.cpp", source, "void AskToDelete(")
	if strings.Count(source, "c.delete_(key, review)") != 1 || !strings.Contains(ask, "c.delete_(key, review)") || strings.Count(source, "AskToDelete(key, review);") != 1 {
		t.Error("the deletions of a removed device go by more than the question")
	}
	for _, want := range []string{`Loc("removed_deletions_delete_title")`, `Loc("removed_deletions_delete_body")`, ".danger = true"} {
		if !strings.Contains(ask, want) {
			t.Errorf("the question before they go lacks %s", want)
		}
	}
	entry, _, _ := strings.Cut(DefinitionBody(t, "RemovedDeletions.cpp", source, "void AddEntry("), "\n  }\n")
	if !strings.Contains(entry, ".equal = true") || strings.Contains(entry, ".danger = true") || strings.Count(entry, "review = row.review") != 2 {
		t.Error("one of the two answers is pushed on the person, or answers another list than the shown one")
	}
	if strings.Count(source, "c.keep(key, review);") != 1 || !strings.Contains(entry, "c.keep(key, review);") || strings.Contains(source, "c.unlocked(") {
		t.Error("the page answers by itself, or says that the computer was unlocked")
	}
	if !strings.Contains(source, "return now && now->read && now->read->state == urnet::SidecarReadContent;") {
		t.Error("the row stands where nothing waits")
	}
}

// Where no calendar took an agent's events the thread says what the call came to. The titles
// are the agent's words, and nothing adds an event.
func TestThreadSaysThatNoCalendarTookTheEvents(t *testing.T) {
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/ThreadViews.cpp"))
	words := DefinitionBody(t, "ThreadViews.cpp", source, "static hstring NotAddedWords(")
	ProvideRequireOrder(t, "NotAddedWords", words, `Loc("calendar_not_added")`, "NameText(titles[i])")
	ProvideRequireOrder(t, "NotAddedWords", words, "events.count - static_cast<int64_t>(count)", `SayCount("bridge_holds_more"`)
	if !strings.Contains(ReadAppSource(t, "Sidecar/Areas/Bot/RunScreen.cpp"), `{{"settings"}, {"calendars"}}`) {
		t.Error("the thread has no way to the calendars")
	}
}

// Storage says why it isn't open, why this device keeps its own and what a restored export
// brings back, and "Keep offline" shows what is, not what was pressed.
func TestSidecarStorageSmallRows(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/StorageScreen.cpp"))
	home := DefinitionBody(t, "StorageScreen.cpp", screen, "void DrawHome()")
	ProvideRequireOrder(t, "StorageScreen::DrawHome", home, "NotOpenWords(shown_->not_open_id)", "items.push_back(ReadItem(")
	ProvideRequireOrder(t, "StorageScreen::DrawHome", home, `.key = "where-row"`, "if (!storage.join_state_id.empty()) {", `context().open({kStorageJoin, ""})`)
	about := DefinitionBody(t, "Repositories.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/Repositories.cpp")), "void AddRepositoryAbout(")
	ProvideRequireOrder(t, "AddRepositoryAbout", about, "if (repository.can_keep_offline && acts.keepOffline) {", "kit::End::Switch(repository.keeps_offline,")
	restore := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/RestoreScreen.cpp"))
	ProvideRequireOrder(t, "RestoreScreen::AddChosen", restore, `Say("storage_restore_made"`, `Loc("storage_restore_erased")`)
}

// Where the computer's unlock came to nothing as a device was let in, the page says why, in
// the words of an approval: nothing was let in (owner decision 1489).
func TestLettingADeviceInSaysWhyItWasNotUnlocked(t *testing.T) {
	refusal := DefinitionBody(t, "TeamWords.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamWords.cpp")), "hstring RefusalText(")
	ProvideRequireOrder(t, "RefusalText", refusal, "return settings::NotUnlocked(errorId);", `return Loc("storage_act_refused");`)
	if !strings.Contains(refusal, "if (!urnet::sidecarUnlockKindOf(errorId).empty())") {
		t.Error("a refusal that is no unlock's is said as one")
	}
}

// This computer's logs go to support only after they were read (DESIGN-UI.md S2): the switch and Preview show the
// whole text, its Add alone adds it, and leaving it adds nothing. The service's own come from the session's device.
func TestSupportShowsTheLogsBeforeTheyGo(t *testing.T) {
	const areas = "Sidecar/Areas/Support/"
	sheets := StripComments(ReadAppSource(t, areas+"SupportSheets.cpp"))
	if strings.Count(sheets, "c.addDeviceLogs();") != 1 {
		t.Error("the logs are added by more than the button under their text")
	}
	sheet := DefinitionBody(t, "SupportSheets.cpp", sheets, "SheetParts DeviceLogsSheet(")
	ProvideRequireOrder(t, "DeviceLogsSheet", sheet, `Loc("support_device_logs_warning")`, "MakeLogText(", "c.addDeviceLogs();", ".enabled = logs.can_add")
	row := DefinitionBody(t, "SupportSheets.cpp", sheets, "void AddDeviceLogsRow(")
	ProvideRequireOrder(t, "AddDeviceLogsRow", row, "c.readDeviceLogs();", "c.removeDeviceLogs();")
	screen := StripComments(ReadAppSource(t, areas+"SupportScreen.cpp"))
	ProvideRequireOrder(t, "SupportScreen.cpp", screen, "controller.setDeviceLogsHost(", "giveDevice(controller);")
	left := DefinitionBody(t, "SupportScreen.cpp", screen, "void OnSheetLeft(")
	ProvideRequireOrder(t, "OnSheetLeft", left, `sheet == "logs"`, "c.closeDeviceLogs();", `sheet == "attach"`)
}

// A person whose only device this is, and who has no recovery code, is asked for one before the first approval key.
func TestTheFirstApprovalKeyAsksForARecoveryCode(t *testing.T) {
	part := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/ApprovalKeyPart.cpp"))
	own := DefinitionBody(t, "ApprovalKeyPart.cpp", part, "void AddOwn(")
	ProvideRequireOrder(t, "AddOwn", own, "now.asks_recovery_code", `Loc("approval_key_make_code")`, `Loc("approval_key_without_code")`, `Loc("private_add_key")`)
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/PrivacyScreen.cpp"))
	if strings.Count(page, "c.addWithoutRecoveryCode();") != 1 {
		t.Error("a key is made without a recovery code by more than the quiet button")
	}
	ProvideRequireOrder(t, "PrivacyScreen.cpp", page, "AskToAddApprovalKey([this] { ActOnKey([](const KeyController& c) { c.addWithoutRecoveryCode(); })",
		"context().open({account::kRecoveryCode});")
}
