// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

const repositoryFoldersPage = "Sidecar/Areas/Storage/RepositoryFoldersScreen.cpp"

// The page without its previews and comments.
func repositoryFoldersSource(t *testing.T) string {
	t.Helper()
	page, _, found := strings.Cut(StripComments(ReadAppSource(t, repositoryFoldersPage)), "constexpr int64_t kSampleTime")
	if !found {
		t.Fatal("the page has no previews")
	}
	return page
}

func TestSidecarFoldersWords(t *testing.T) {
	runToolSpec(t, "sidecar-folders-tests")
}

// The rules say who changes files, not who reads them: both the page and the sheet say so, in
// view and before anything else that the sdk notes.
func TestSidecarFoldersSayThatEverybodyReads(t *testing.T) {
	page := repositoryFoldersSource(t)
	rules := memberBody(t, page, "void ShowRules() {")
	requireInOrder(t, repositoryFoldersPage, rules, "AddNotes(items, shown_->note_ids);", "shown_->offers_repository",
		"ReadItem(", "AddRules(items, now);", "AddPeople(items, now);", "AddChanges(items, now);")
	sheet := memberBody(t, page, "SheetParts RuleParts(const urnet::SidecarFoldersSheet& sheet) {")
	requireInOrder(t, repositoryFoldersPage, sheet, "AddNotes(parts.foot, sheet.note_ids);", "c.saveRule(id)",
		".enabled = sheet.can_save && !sending")
}

// What takes away, or lets others in, is asked first, and only the question's own button says
// yes, to the question that was read.
func TestSidecarFoldersAskFirst(t *testing.T) {
	page := repositoryFoldersSource(t)
	for _, want := range []string{"c.askRemove(key)", "c.askLift()", "c.askOthersWrite(on)", "c.askReset(key)",
		"c.confirmQuestion(id)", "c.cancelQuestion()", "c.saveRule(id)", "c.closeSheet()"} {
		if got := strings.Count(page, want); got != 1 {
			t.Errorf("%s calls %q in %d places, want 1", repositoryFoldersPage, want, got)
		}
	}
	question := memberBody(t, page, "SheetParts QuestionParts(const urnet::SidecarFoldersQuestion& question) {")
	requireInOrder(t, repositoryFoldersPage, question, "InSentence(WhoName(question.who.value_or(Who{})))",
		"id = question.id", "c.confirmQuestion(id)", ".danger = keys.danger", ".agrees = true",
		"parts.asked = AskedBy(question) + (shown_->others_write")
	// the switch shows what holds, not what was pressed
	if !strings.Contains(page, "kit::End::Switch(now.others_write,") {
		t.Error("the switch doesn't stand as the snapshot says")
	}
}

// Folders, people, devices and branches are named by others: text, and a folder whole.
func TestSidecarFoldersNamesAreText(t *testing.T) {
	page := repositoryFoldersSource(t)
	for _, want := range []string{"NameText(name)", "bot::PathText(path)", "bot::PathText(branch.name)",
		"bot::PathText(breach.path)", "inner().SetTitleWhole(true);"} {
		if !strings.Contains(page, want) {
			t.Errorf("%s has no %s", repositoryFoldersPage, want)
		}
	}
	for _, forbidden := range []string{"to_hstring(who", "to_hstring(person", "to_hstring(branch", "to_hstring(breach",
		"to_hstring(path", "Hyperlink"} {
		if strings.Contains(page, forbidden) {
			t.Errorf("%s has %s", repositoryFoldersPage, forbidden)
		}
	}
}

// The page opens from a repository's own page in both places, where the sdk says that it can.
func TestSidecarFoldersOpenFromTheRepository(t *testing.T) {
	storage := StripComments(ReadAppSource(t, "Sidecar/Areas/Storage/StorageScreen.cpp"))
	if !strings.Contains(storage, "if (one.can_open_folders) items.push_back(RepositoryFoldersItem(context(), one.key, one.name));") {
		t.Error("a repository's page in Storage doesn't lead to its rules")
	}
	team := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamRepositoriesScreen.cpp"))
	requireInOrder(t, "TeamRepositoriesScreen.cpp", team, "project.key == open_ && project.can_open_folders",
		"storage::RepositoryFoldersItem(context(), one->key, one->name)", "if (project.can_open_folders) {")
}
