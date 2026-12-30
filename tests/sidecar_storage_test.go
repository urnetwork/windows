// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// What the pages over Storage work out for themselves (KeptChangesWords.h and TakeoutWords.h in
// App/Sidecar/Core) as a C++ spec.
func TestSidecarStorageRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar storage spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-storage-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-storage-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-storage-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar storage: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// What was written here and isn't in the storage goes only by the person's choice (decision
// 1480): one press sends it, for the versions that stood there, what can't be taken back asks
// first, and a question over versions that changed goes away.
func TestSidecarKeptChangesAreThePersonsToDecide(t *testing.T) {
	const name = "Sidecar/Areas/Storage/StorageConflictsScreen.cpp"
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, name)), "constexpr int64_t kSampleTime")
	for _, want := range []string{"c.settleConflict(key, versionKey, take)", "c.saveVersions(", "c.compareConflict(", "c.clearConflictDone("} {
		if got := strings.Count(page, want); got != 1 {
			t.Errorf("%s calls %q in %d places, want 1", name, want, got)
		}
	}
	take := memberBody(t, page, "void Take(const Conflict& conflict, const Choice& choice) {")
	ProvideRequireOrder(t, name, take, "QuestionOf(conflict, choice)", "if (!question) {")
	// a choice whose words or whose question this app doesn't know has no button
	ProvideRequireOrder(t, name, memberBody(t, page, "void AddActs(Items& items, const Conflict& conflict, const std::string& at, bool compared) {"),
		"if (!Offers(conflict, choice)) continue;", "actions.push_back({.label = Loc(KeptChangeLabelKey(choice.label_id)),")
	ProvideRequire(t, name, page, "(choice.asks_id.empty() || QuestionOf(conflict, choice))")
	ProvideRequireOrder(t, name, take, "question->action.run = settle;", "question_ = Ask(")
	drop := memberBody(t, page, "void DropQuestion(const std::vector<Conflict>& rows) {")
	if !strings.Contains(drop, "row.version_key == askedVersion_") || !strings.Contains(drop, "question.Hide();") {
		t.Error("a question over versions that changed stays open")
	}
	// all are in view and alike: none is the filled button, and none is chosen ahead
	if !strings.Contains(page, "kit::Actions pair{.equal = true};") || strings.Contains(page, ".primary = true") {
		t.Error("one of the choices is pushed on the person")
	}
	// what no folder had a path for is over with the next act, and a text that can't be shown is
	// offered once
	if strings.Count(page, "noPath_.clear();") != 1 || strings.Count(page, "Act([key") != 1 ||
		strings.Count(page, "Press([key") != 2 {
		t.Error("a folder without a path stands over what came of a later act")
	}
	if !strings.Contains(page, "(!compared && version->text_state_id == urnet::SidecarStorageConflictTextNone)") {
		t.Error("a text that can't be read is offered again without a word")
	}
	// each reason why nothing was done has its own words: a full device's was told as "That didn't
	// work", which the person can only try again
	words := DefinitionBody(t, "KeptChangesWords.h", StripComments(ReadAppSource(t, "Sidecar/Core/KeptChangesWords.h")), "inline const char* KeptChangeErrorKey(")
	for _, id := range eachOf(t, sdkSource(t, "sidecar_storage_conflicts.go"), `(?m)^\s*SidecarStorageConflictError\w+\s*=\s*"(\w+)"`) {
		if id != "failed" && !strings.Contains(words, `if (error == "`+id+`") return "`) {
			t.Errorf("a choice can end with %q, which KeptChangeErrorKey doesn't know", id)
		}
	}
	// the text of a file is text
	if !strings.Contains(page, ".title = winrt::to_hstring(version.text), .code = true") {
		t.Error("a version's text isn't drawn as it is")
	}
	// signing out and erasing count them
	for path, wants := range map[string][]string{
		"Sidecar/Areas/Account/SignOutQuestion.cpp": {
			`CountOf("sign_out_unsaved_changes", now.unsaved_change_count)`,
			`now.changes_unread ? Loc("sign_out_unsaved_changes_unknown")`,
		},
		"Sidecar/Areas/Account/DeletedNetworkScreen.cpp": {
			`"deleted_network_unsaved_changes", now.unsaved_change_count`,
			`if (now.changes_unread) lines.push_back(Loc("deleted_network_unsaved_changes_unknown"));`,
		},
		"Sidecar/Areas/Storage/StorageScreen.cpp": {`if (0 < storage.conflict_count) {`, "urnet::SidecarStorageWaitsFull"},
	} {
		source := StripComments(ReadAppSource(t, path))
		for _, want := range wants {
			if !strings.Contains(source, want) {
				t.Errorf("%s lacks %q", path, want)
			}
		}
	}
}

// A computer that was removed from its network may hold the only copy of what was saved there. The sdk
// asks about it only of a page that has the sentences for it, so the page says so first; they say whose
// word the removal is and who else used the storage, and Export comes before the deletion.
func TestSidecarRemovedComputerSaysWhatItsSignOutDeletes(t *testing.T) {
	const ask, question = "Sidecar/Shell/SignOutAsk.cpp", "Sidecar/Areas/Account/SignOutQuestion.cpp"
	asks := StripComments(ReadAppSource(t, ask))
	opened := DefinitionBody(t, ask, asks, "void SignOutAsk::Opened(")
	ProvideRequireOrder(t, "SignOutAsk::Opened", opened, "c.setShowsRemoved(true);", "c.askIfAnythingIsLost();")
	ProvideRequireOrder(t, "SignOutAsk::Opened", opened, "c.setShowsRemoved(true);", "c.ask();")
	// Export takes nothing back and nothing further: the question ends, and Storage opens
	if !strings.Contains(sessionsCode(asks), `.storage=[this]{Stay([follow=context_.follow]{follow(Section::Account,{{"ST3",""}});});}`) {
		t.Error("Export doesn't end the question and open Storage")
	}

	source := StripComments(ReadAppSource(t, question))
	requireInOrder(t, "WhoseStorage", DefinitionBody(t, question, source, "hstring WhoseStorage(const Snapshot& now) {"),
		`if (!now.removed) return Loc("sign_out_storage_own");`,
		`now.removed_by_servers ? "sign_out_storage_removed_servers" : "sign_out_storage_removed"`)
	requireInOrder(t, "SignOutSheet", DefinitionBody(t, question, source, "SheetParts SignOutSheet("),
		"AddLines(parts, {WhoseStorage(now),", "if (now.removed) {", `Say("sign_out_storage_removed_others", others)`,
		`.label = Loc("storage_export"), .run = acts.storage`, `.label = Loc("sign_out_storage_delete")`)
}

// Files come into the storage in use only by the person's yes (owner decision 1593): the number is read
// to its end before it matches, what was deleted for good comes back only by a tick of theirs, the 12
// words are cleared, and using a copy in the old device's place says first what is lost.
func TestSidecarFilesComeInByThePersonsYes(t *testing.T) {
	const areas = "Sidecar/Areas/Storage/"
	join := StripComments(ReadAppSource(t, areas+"StorageJoinScreen.cpp"))
	foot := memberBody(t, join, "void AddFoot(std::vector<kit::Action>& foot, const Snapshot& now) {")
	requireInOrder(t, "StorageJoinScreen.cpp", foot, "version = now.number_version", "c.answer(version, yes)", ".run = answer(true)",
		".agrees = true", ".run = answer(false)")
	if got := strings.Count(join, "c.answer("); got != 1 {
		t.Errorf("the join is answered in %d places, want 1", got)
	}
	back, _, _ := strings.Cut(StripComments(ReadAppSource(t, areas+"StorageBringBackScreen.cpp")), "Snapshot Sample(const char* state)")
	rows := memberBody(t, back, "void AddRows(Items& items, const Snapshot& now) {")
	requireInOrder(t, "StorageBringBackScreen.cpp", rows, "row.can_choose ? kit::End::Switch(row.chosen,", "c.choose(key, on)",
		".enabled = row.can_choose && free")
	// what the full copy of this device has comes back with no picker, and only while the sdk offers it
	requireInOrder(t, "StorageBringBackScreen.cpp", back, "if (now.can_pick_copy) {", `Loc("storage_back_copy")`, "c.checkCopy();")
	if strings.Contains(back, "SidecarStorageBringBackErased") {
		t.Error("the page decides about what was deleted for good itself")
	}
	send := memberBody(t, back, "void Send() {")
	requireInOrder(t, "StorageBringBackScreen.cpp", send, "secret = words_.Read()", "c.open(words)", "apikeys::Wipe(words);", "if (are) words_.Clear();")
	if !strings.Contains(back, "ShowsSecret(words_.isShown());") {
		t.Error("the words are in screenshots")
	}
	copies := StripComments(ReadAppSource(t, areas+"StorageCopiesScreen.cpp"))
	// what the copy lacks is named in the question, and the yes is the sdk's to allow and names that question
	take := memberBody(t, copies, "void DrawQuestion(const Snapshot* now) {")
	requireInOrder(t, "StorageCopiesScreen.cpp", take, `Say("storage_copy_take_over_body"`, `Loc("storage_copy_take_over_unfinished")`,
		`Say("storage_copy_take_over_time"`, "if (!question->missing_known) {", `Loc("storage_copy_take_over_checking")`,
		"AddMissing(items, *question);", "c.confirmTakeOver(version)", ".danger = true", ".enabled = question->can_confirm", ".agrees = true",
		"sheet.asked = std::to_string(version);", "c.cancelTakeOver()")
	missing := memberBody(t, copies, "static void AddMissing(std::vector<kit::Item>& items, const Question& question) {")
	requireInOrder(t, "StorageCopiesScreen.cpp", missing, `SayCount("storage_copy_take_over_missing", question.missing_count`,
		"ValuesOf(question.missing_names)", "NameText(name)", "if (0 < question.more_count) {",
		`SayCount("storage_copy_take_over_missing_more", question.more_count`)
	remove := memberBody(t, copies, "void AskRemove(const CopyRow& copy) {")
	requireInOrder(t, "StorageCopiesScreen.cpp", remove, `Loc("storage_copy_remove_body")`, "c.remove(key)", ".danger = true")
	// "Everything is in your network's storage" stands only where nothing stays on this device: the sdk says so
	line := DefinitionBody(t, "StorageBrought.cpp", StripComments(ReadAppSource(t, areas+"StorageBrought.cpp")), "hstring JoinLine(const JoinStands& now) {")
	requireInOrder(t, "StorageBrought.cpp", line, `SidecarStorageJoinDone) return Loc("storage_join_done");`,
		`SidecarStorageJoinDoneSome) return Loc("storage_join_done_some");`)
	home := StripComments(ReadAppSource(t, areas+"StorageScreen.cpp"))
	if !strings.Contains(home, "storage.join_holder_name})") || strings.Contains(home, `Loc("storage_join_done`) {
		t.Error("the row says that everything came in without the sdk's word for it")
	}
	// the page opens by itself while the shell's snapshot says so, over what shows, and never over a sheet
	shell := DefinitionBody(t, "SidecarShell.cpp", StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp")),
		"void SidecarShell::OpenStorageJoin() {")
	requireInOrder(t, "SidecarShell.cpp", shell, "if (!Snapshot().opens_storage_join) {", "callbacks_.sheetOpen()) return;",
		"navigator_.OpenOver({storage::kStorageJoin")
	// the lost device goes by the button that names it, and only once the storage is with the copy
	head := memberBody(t, copies, "void AddHead(std::vector<kit::Item>& items, const Snapshot& now) {")
	requireInOrder(t, "StorageCopiesScreen.cpp", head, "if (now.holder_kind_id != urnet::SidecarStorageHolderHosted) {", `Say("storage_copy_about", holder)`)
	// an enclave that restarted has everything still, and that is said under "isn't online"
	requireInOrder(t, "StorageCopiesScreen.cpp", head, `Say("storage_copy_away",`, "if (now.holder_locked)", `Say("storage_copy_holder_locked", holder)`)
	requireInOrder(t, "StorageCopiesScreen.cpp", head, "take_over_id == urnet::SidecarStorageTakeOverWaits", "AddLost(items, now);",
		"take_over_id == urnet::SidecarStorageTakeOverRunning")
	lost := memberBody(t, copies, "void AddLost(std::vector<kit::Item>& items, const Snapshot& now) {")
	requireInOrder(t, "StorageCopiesScreen.cpp", lost, `Say("storage_copy_lost_stays", old)`, `Say("storage_copy_lost_remove", old)`, "c.removeLost();")
	for _, act := range []string{"c.askTakeOver(", "c.confirmTakeOver(", "c.remove(", "c.removeLost("} {
		if got := strings.Count(copies, act); got != 1 {
			t.Errorf("%s stands %d times, want once and after its question", act, got)
		}
	}
}

// Only the person starts the readable copy, which isn't sealed (decisions 1497, 1500 to 1502): the
// page says so before the button, chooses nothing ahead, saved logins least of all, and nothing else
// in the app begins one. Both deletions lead to it, and wait for none.
func TestSidecarTakeoutIsThePersonsToStart(t *testing.T) {
	const name = "Sidecar/Areas/Storage/TakeoutScreen.cpp"
	page, _, _ := strings.Cut(StripComments(ReadAppSource(t, name)), "Snapshot SampleReady()")
	// the logins are off each time the page comes into sight, and what there is is counted then
	requireInOrder(t, name, page, "sidecar.openTakeoutViewController(api)", "c.setLogins(false);", "c.measure();")
	ask := memberBody(t, page, "void AddAsk(Items& items) {")
	requireInOrder(t, name, ask, `AddMissing(items, "takeout_missing_now");`, "AddLeft(items);", `Loc("takeout_logins_warning")`, `kit::Attention{.title = Loc("takeout_plain")}`)
	// a copy that goes without something is called ready nowhere, and what it lacks isn't folded away
	done := memberBody(t, page, "void AddDone(Items& items) {")
	requireInOrder(t, name, done, "if (0 < now_.missing_count) {", `AddMissing(items, "takeout_missing_done");`, "} else {", `Loc("takeout_done")`)
	missing := memberBody(t, page, "void AddMissing(Items& items, const char* key) {")
	requireInOrder(t, name, missing, "if (now_.missing_count <= 0) return;", "kit::Attention{.title = Loc(key)}",
		"TakeoutMissingRows(listed, allMissing_)", "face_ == TakeoutFace::Done && 0 < more", `SayCount("takeout_missing_more", more, more)`)
	whole := StripComments(ReadAppSource(t, name))
	ProvideRequire(t, name, DefinitionBody(t, name, whole, "hstring TakeoutLine("), `return Loc(0 < now->missing_count ? "takeout_incomplete" : "takeout_done");`)
	if got := strings.Count(whole, `"takeout_done"`); got != 2 {
		t.Errorf("a copy is called ready in %d places, want 2", got)
	}
	// from a Team the account's deletion takes another network than a copy made here would have
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	requireInOrder(t, "SettingsSheets.cpp", DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::ApplyStorage("),
		"if (snapshot.other_network) {", "if (deletionVc_) add(Loc(\"takeout_before_delete_personal\"));\n    return;\n  }", `Loc("takeout_before_delete")`)
	ProvideRequire(t, "SettingsSheets.cpp", DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::OpenSubscriptions("),
		"failed.other_network = true;")
	// a folder that was picked is the place of the copy, which the sdk begins by itself: also with the logins that the
	// person asked for, and not after they left
	foot := memberBody(t, page, "void DrawFoot() {")
	requireInOrder(t, name, foot, "if (HasPlace()) {", "c.begin(word);", "ChooseFolder(", "c.choosePlaceAndBegin(path, \"\", logins, word);")
	ProvideRequire(t, name, page, "return now_.will_begin || !now_.act_id.empty();")
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	begins, places := 0, 0
	if err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		if strings.Contains(string(source), "SidecarTakeoutViewController") {
			begins += strings.Count(string(source), "c.begin(")
			places += strings.Count(string(source), "c.choosePlace(")
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	// where the word was typed, for the folder that stands there
	if begins != 1 {
		t.Errorf("a copy is begun in %d places, want 1", begins)
	}
	// the choice of another folder while the word is typed, which begins nothing
	if places != 1 {
		t.Errorf("a folder is chosen without a copy in %d places, want 1", places)
	}
	if got := strings.Count(page, "c.choosePlaceAndBegin("); got != 1 {
		t.Errorf("%d choices of a folder begin a copy, want 1", got)
	}
	// each Owner sees the way to a copy, also one whose key is backed up
	team := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamScreen.cpp"))
	requireInOrder(t, "TeamScreen.cpp", team, `Loc("team_delete_storage")`, "if (!sent) {", `Loc("takeout_before_delete")`,
		"if (needsBackup_ && !sent) {", `Loc("team_delete_key_warning")`, `Loc("bittensor_key_back_up_first")`)
	for path, wants := range map[string][]string{
		"Sidecar/Areas/Storage/StorageScreen.cpp": {"rows.push_back(TakeoutRow());", "context().open({kTakeout, \"\"});"},
		"Sidecar/Areas/Account/TeamScreen.cpp":    {`Loc("takeout_before_delete")`, "context().open({storage::kTakeout, \"\"});"},
		"SettingsSheets.cpp":                      {`Loc("takeout_before_delete")`, "self->takeOutChosen_ = true;"},
		"SettingsPage.cpp":                        {"if (takeOut) self->OpenSidecarTakeout();"},
	} {
		source := StripComments(ReadAppSource(t, path))
		for _, want := range wants {
			if !strings.Contains(source, want) {
				t.Errorf("%s lacks %q", path, want)
			}
		}
	}
}

// Each of needles stands in text, and before the next.
func requireInOrder(t *testing.T, where, text string, needles ...string) {
	t.Helper()
	for i := 1; i < len(needles); i++ {
		ProvideRequireOrder(t, where, text, needles[i-1], needles[i])
	}
}
