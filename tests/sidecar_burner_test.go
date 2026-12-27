// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// What Burner's screens work out for themselves (App/Sidecar/Areas/Burner/BurnerRules.h)
// as a C++ spec, and the parts of its files that no compiler reads.

const sidecarBurnerDir = "Sidecar/Areas/Burner/"

func TestSidecarBurnerRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar burner spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-burner-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-burner-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-burner-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar burner: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Every place that Burner names has a screen, for a route to one that has none opens
// nothing.
func TestSidecarBurnerPlaces(t *testing.T) {
	rules := StripComments(ReadAppSource(t, sidecarBurnerDir+"BurnerRules.h"))
	area := StripComments(ReadAppSource(t, sidecarBurnerDir+"BurnerArea.cpp"))
	places := regexp.MustCompile(`inline constexpr const char\* (k\w+) = "`).FindAllStringSubmatch(rules, -1)
	if len(places) == 0 {
		t.Fatal("BurnerRules.h names no places")
	}
	for _, place := range places {
		if !strings.Contains(area, "place::"+place[1]) {
			t.Errorf("BurnerArea.cpp registers no screen for place::%s", place[1])
		}
	}
}

// Every word key that the rules give is in the app's strings: these are read by a
// name in a variable, which no other check can follow.
func TestSidecarBurnerWords(t *testing.T) {
	rules := StripComments(ReadAppSource(t, sidecarBurnerDir+"BurnerRules.h"))
	words := ReadAppSource(t, "Strings/en/Resources.resw")
	keys := regexp.MustCompile(`(?:return \{?|\? |: )"([a-z]+_\w+|available|blocked|delete|guest)"`).FindAllStringSubmatch(rules, -1)
	if len(keys) < 100 {
		t.Fatalf("read only %d word keys from BurnerRules.h", len(keys))
	}
	for _, key := range keys {
		if !strings.Contains(words, `<data name="`+key[1]+`"`) {
			t.Errorf("the strings have no %s", key[1])
		}
	}
}

// Each style that Burner looks up by its key is in Burner.xaml, and none there is idle.
func TestSidecarBurnerStyleKeys(t *testing.T) {
	look := stripXamlComments(ReadAppSource(t, sidecarBurnerDir+"Burner.xaml"))
	defined := map[string]bool{}
	for _, match := range regexp.MustCompile(`x:Key="(\w+)"`).FindAllStringSubmatch(look, -1) {
		if match[1] != "Default" && match[1] != "Light" && match[1] != "HighContrast" {
			defined[match[1]] = true
		}
	}
	sources, err := filepath.Glob(filepath.Join(RepositoryRoot(t), "app", "src", "App", sidecarBurnerDir, "*.*"))
	if err != nil || len(sources) == 0 {
		t.Fatalf("no sources of Burner: %v", err)
	}
	used := map[string]bool{}
	for _, source := range sources {
		if filepath.Ext(source) == ".xaml" {
			continue
		}
		name := filepath.Base(source)
		code := StripComments(ReadAppSource(t, sidecarBurnerDir+name))
		for _, match := range regexp.MustCompile(`L"(Burner[A-Z]\w*(?:Style|Brush))"`).FindAllStringSubmatch(code, -1) {
			used[match[1]] = true
			if !defined[match[1]] {
				t.Errorf("%s names %s, which Burner.xaml has not", name, match[1])
			}
		}
	}
	for key := range defined {
		if !used[key] && !strings.Contains(look, "Resource "+key+"}") {
			t.Errorf("Burner.xaml's %s is used nowhere", key)
		}
	}
}

// A message comes from a stranger: no page draws its HTML, nothing of it opens by itself, and
// a file of it reaches the person's folder only as Windows' own copy, which keeps the mark
// that it came from outside.
func TestSidecarBurnerMessageIsOutside(t *testing.T) {
	sources, err := filepath.Glob(filepath.Join(RepositoryRoot(t), "app", "src", "App", sidecarBurnerDir, "*.*"))
	if err != nil || len(sources) == 0 {
		t.Fatalf("no sources of Burner: %v", err)
	}
	for _, source := range sources {
		name := filepath.Base(source)
		code := ReadAppSource(t, sidecarBurnerDir+name)
		if filepath.Ext(name) == ".xaml" {
			code = stripXamlComments(code)
		} else {
			code = StripComments(code)
		}
		for _, web := range []string{"WebView2", "NavigateToString", "XamlReader"} {
			if strings.Contains(code, web) {
				t.Errorf("%s names %s", name, web)
			}
		}
	}

	sheet := StripComments(ReadAppSource(t, sidecarBurnerDir+"MailFileSheet.cpp"))
	for _, need := range []string{"::CopyFile2(", "urnet::markSavedSidecarMailFile(", "urnet::removeSidecarMailFiles(", "burner_file_unmarked"} {
		if !strings.Contains(sheet, need) {
			t.Errorf("MailFileSheet.cpp has no %s", need)
		}
	}
	for _, wrong := range []string{"ofstream", "WriteBufferAsync", "WriteFile("} {
		if strings.Contains(sheet, wrong) {
			t.Errorf("MailFileSheet.cpp writes a file's bytes itself: %s", wrong)
		}
	}
	// a file that may only be saved has no way to open
	_, mayOpen, found := strings.Cut(sheet, "if (file.can_open) {")
	mayOpen, _, ends := strings.Cut(mayOpen, "} else {")
	if !found || !ends || !strings.Contains(mayOpen, `"migration_bar_open"`) || strings.Count(sheet, `"migration_bar_open"`) != 1 {
		t.Error("Open stands on a file that may only be saved")
	}
	if !strings.Contains(StripComments(ReadAppSource(t, sidecarBurnerDir+"BurnerArea.cpp")), "burner::ClearMailFiles();") {
		t.Error("nothing removes the files that an app which stopped left")
	}

	// a link asks first: only its own sheet opens one
	parts := StripComments(ReadAppSource(t, sidecarBurnerDir+"BurnerParts.cpp"))
	if strings.Count(parts, "LaunchUriAsync(") != 1 || !strings.Contains(parts, `Loc("burner_link_open"), .run = [held, url]`) {
		t.Error("a link of a message opens in another way than by its sheet's button")
	}
	for _, page := range []string{"MessageScreen.cpp", "SentBody.cpp"} {
		if strings.Contains(StripComments(ReadAppSource(t, sidecarBurnerDir+page)), "Launch") {
			t.Errorf("%s opens something by itself", page)
		}
	}
}

// A domain whose mail server can't be authenticated is allowed by the yes to its question
// alone, for the days that stand there, and what is sent there again is only written: the
// person sends it. A list that couldn't be read never reads as none.
func TestSidecarBurnerAllowsADomainByItsQuestion(t *testing.T) {
	compose := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/ComposeScreen.cpp"))
	if strings.Count(compose, "mail.allow(") != 1 || strings.Contains(compose, "mail.end(") {
		t.Error("a message allows a domain by more than the question")
	}
	draw := DefinitionBody(t, "ComposeScreen.cpp", compose, "void DrawAllowing()")
	ProvideRequireOrder(t, "ComposeScreen::DrawAllowing", draw, "allowing_.Draw(", "mail.allow(domain, days);")
	again := DefinitionBody(t, "ComposeScreen.cpp", compose, "void AddAllowing(")
	ProvideRequireOrder(t, "ComposeScreen::AddAllowing", again, "if (!domain.can_allow) continue;", "c.sendToAllowed(name);")
	ProvideRequireOrder(t, "ComposeScreen::AddAllowing", again, "if (IsAllowed(allowed_, name)) {", "c.sendToAllowed(name);")
	if strings.Contains(again, ".send()") {
		t.Error("a message to an allowed domain goes without the person's Send")
	}
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/AllowedDomains.cpp"))
	sheet := DefinitionBody(t, "AllowedDomains.cpp", parts, "void AllowDomainSheet::Draw(")
	for _, want := range []string{`Say("burner_allow_domain_body", InSentence(domain_))`, "parts.asked = domain_;", ".enabled = shown && shown->can_allow,"} {
		if !strings.Contains(sheet, want) {
			t.Errorf("the question before a domain is allowed lacks %s", want)
		}
	}
	list := DefinitionBody(t, "AllowedDomains.cpp", parts, "void AddAllowedDomains(")
	ProvideRequireOrder(t, "AddAllowedDomains", list, "if (now.read->state != urnet::SidecarReadContent) {", "items.push_back(std::move(state));")
	ProvideRequireOrder(t, "AddAllowedDomains", list, "items.push_back(std::move(state));", "ValuesOf(now.domains)")
}

// Another device's mail is taken over by the person's yes alone, and mail that the storage
// takes nothing of now is only shown: its row opens nothing and has no unread mark.
func TestSidecarBurnerReceivesHereAndWaits(t *testing.T) {
	records := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/RecordsScreen.cpp"))
	ask := DefinitionBody(t, "RecordsScreen.cpp", records, "void AskToReceiveHere()")
	if strings.Count(records, "mail.receiveHere();") != 1 || !strings.Contains(ask, "mail.receiveHere();") ||
		!strings.Contains(ask, `Loc("burner_mail_receive_here_ask")`) {
		t.Error("a device takes the mail over by more than the question")
	}
	list := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/MailListScreen.cpp"))
	if !strings.Contains(list, "MailCard waits_{MailRowActs{}};") {
		t.Error("mail that waits to come in can be pressed")
	}
	row := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/MailRow.cpp"))
	if !strings.Contains(row, "const bool unread = row.unread && !still_;") || !strings.Contains(row, "SetShown(unread_, unread);") {
		t.Error("mail that waits to come in has an unread mark")
	}
}

// Every member is told of a cloud computer that receives the network's mail and who can read it
// there: on the home until their own Got it, on the indexer's page always, and before each yes
// that gives it mail. Nothing there calls it checked or secure.
func TestSidecarBurnerTellsWhoCanReadTheMail(t *testing.T) {
	home := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/HomeScreen.cpp"))
	notice := DefinitionBody(t, "HomeScreen.cpp", home, "void AddNotice(")
	ProvideRequireOrder(t, "HomeScreen::AddNotice", notice, "if (!held_.indexer_notice) return;", "home.dismissIndexerNotice(key);")
	if strings.Count(home, "dismissIndexerNotice(") != 1 {
		t.Error("the home puts the notice away by more than Got it")
	}
	mail := DefinitionBody(t, "HomeScreen.cpp", home, "void AddMail(")
	ProvideRequireOrder(t, "HomeScreen::AddMail", mail, "AddTurnedOff(items);", "AddNotice(items);")
	ProvideRequireOrder(t, "HomeScreen::AddMail", mail, "AddNotice(items);", "AddInboxes(items);")

	indexer := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/IndexerScreen.cpp"))
	draw := DefinitionBody(t, "IndexerScreen.cpp", indexer, "void Draw(const IndexerSnapshot* snapshot)")
	ProvideRequireOrder(t, "IndexerScreen::Draw", draw, "if (held_.mail_off) {", "Show(MailOffItems());",
		"AddNotice(items, *held_.notice);", "AddStanding(items);")
	if _, off, _ := strings.Cut(draw, "Show(MailOffItems());"); !strings.HasPrefix(strings.TrimSpace(off), "return;") {
		t.Error("IndexerScreen::Draw goes on to the mail computer while the network's mail is off")
	}
	// who can't turn mail on is offered nothing
	off := DefinitionBody(t, "IndexerScreen.cpp", indexer, "std::vector<kit::Item> MailOffItems()")
	ProvideRequireOrder(t, "IndexerScreen::MailOffItems", off, "held_.mail_off_ask == urnet::SidecarBurnerAskSetUp",
		"context().open({place::kRecords});", "held_.mail_off_ask == urnet::SidecarBurnerAskAdmin", `"burner_mail_turned_off_ask"`)
	saved := DefinitionBody(t, "IndexerScreen.cpp", indexer, "void AddSavedMail(")
	for _, want := range []string{"indexer.reviewMailbox(on);", ".enabled = (held_.can_share_mail || (shared && held_.can_change)) &&"} {
		if !strings.Contains(saved, want) {
			t.Errorf("a member's own switch lacks %s", want)
		}
	}
	if strings.Count(indexer, "reviewMailbox(") != 2 {
		t.Error("saved mail is given or taken away in more places than the member's switch and the menu's stop")
	}
	// while nobody knows how it stands there is no switch, and the menu can only end it
	menu := DefinitionBody(t, "IndexerScreen.cpp", indexer, "std::vector<kit::Action> MachineMenu(")
	ProvideRequireOrder(t, "MachineMenu", menu, "if (held_.saved_mail.empty()) {", "indexer.reviewMailbox(false);")
	// taking it back waits for no notice, giving it does
	ProvideRequireOrder(t, "MachineMenu", menu, "indexer.reviewMailbox(false);", ".enabled = (held_.can_share_mail || held_.can_change) && !IsRunning(held_.mailbox_task)")
	review := DefinitionBody(t, "IndexerScreen.cpp", indexer, "void DrawReview(")
	ProvideRequireOrder(t, "IndexerScreen::DrawReview", review, "ReadersKey(review.readers)", "indexer.confirm(number);")
	// by the review alone: a notice whose read failed must not take the warning along
	if strings.Contains(review, "held_.notice") {
		t.Error("the question for saved mail takes its warning from the notice, which may be missing")
	}
	// Allow waits for the end of that text, and for the end of another one again
	ProvideRequire(t, "IndexerScreen::DrawReview", review, "const bool allows = review.kind == urnet::SidecarMailIndexerMailbox && review.on;",
		"says(line);", "says(Loc(readers));", "says(pill.text);", "parts.asked = std::move(asked);")
	setup := DefinitionBody(t, "IndexerScreen.cpp", indexer, "void AddSetup(")
	if strings.Contains(setup, `"burner_indexer_ask"`) {
		t.Error("an Admin is asked for a computer that only an Owner can set up")
	}

	enclave := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/EnclaveBody.cpp"))
	terms := DefinitionBody(t, "EnclaveBody.cpp", enclave, "void AddTerms(")
	ProvideRequireOrder(t, "EnclaveBody AddTerms", terms, "if (terms.mail_readers == urnet::SidecarMailReadersCathedral) {", `Loc("burner_indexer_readers_cathedral")`)
	if key := DefinitionBody(t, "EnclaveBody.cpp", enclave, "std::string TermsKey("); !strings.Contains(key, "terms->mail_readers") {
		t.Error("other readers of the mail are not read again before the start")
	}
	sheet := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanSheet.cpp"))
	way := DefinitionBody(t, "PlanSheet.cpp", sheet, "void PlanSheet::AddWayOn(")
	for _, want := range []string{"SidecarComputeErrorCreditFirst", "SidecarComputeErrorDeviceLimit", `Loc("compute_add_credit")`, `Loc("compute_tier_plans")`} {
		if !strings.Contains(way, want) {
			t.Errorf("a refused start has no way on by %s", want)
		}
	}

	words := ReadAppSource(t, "Strings/en/Resources.resw")
	claims := regexp.MustCompile(`(?i)\b(verified|genuine|secure|trusted|checked)\b`)
	keys := regexp.MustCompile(`<data name="(burner_indexer_\w+|compute_launch_(?:credit_first|device_limit))"[^>]*>\s*<value>([^<]*)</value>`)
	found := keys.FindAllStringSubmatch(words, -1)
	if len(found) < 30 {
		t.Fatalf("read only %d texts of the indexer", len(found))
	}
	for _, text := range found {
		if claims.MatchString(text[2]) {
			t.Errorf("%s claims of the computer what nothing shows: %s", text[1], text[2])
		}
	}
}
