// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// What a run's thread draws again (App/Sidecar/Areas/Bot/ThreadRows.h) as a C++ spec:
// a word that streams in touches one row. With negative controls that rewrite a copy
// of the header.

const sidecarBotThread = "app/src/App/Sidecar/Areas/Bot/ThreadRows.h"

func sidecarBotProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar bot spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, sidecarBotThread))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
	}
	dir := t.TempDir()
	copied := filepath.Join(dir, "Sidecar", "Areas", "Bot")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(copied, "ThreadRows.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "sidecar-bot-tests")
	// the copy comes before the app's own; the list's core is the app's
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+dir,
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-bot-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-bot-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarBot(t *testing.T) {
	output, err := exec.Command(sidecarBotProgram(t, nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar bot: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each control breaks one rule, and the spec must say which.
func TestSidecarBotRejects(t *testing.T) {
	for _, control := range []struct{ name, old, replacement, want string }{
		{"the whole list again for each word", "change.rows = !shown_ || !splices.empty()", "change.rows = !shown_ || texts || !splices.empty()",
			"FAIL a word draws one row in a thread of 200"},
		{"the whole answer again for each word", "std::string_view rest = grown.added;", "std::string_view rest = now.text;",
			"FAIL a word is drawn once, and alone"},
		{"a new row drawn twice", "if (index && !IsNew(splices, *index))", "if (index)",
			"FAIL a row that has just come is not drawn a second time for its text"},
		{"an edge that changed and is not drawn", " || !(edges == edges_);", ";", "FAIL an edge that opens is given to the list"},
		{"an answer that stays one block", "if (lastByteCount_ + line < kBlockByteCount) continue;", "continue;", "FAIL no block grows long"},
		{"the line's end drawn beside the break", "step.blocks.push_back(rest.substr(0, line));", "step.blocks.push_back(rest.substr(0, line + 1));",
			"FAIL the blocks read as the one text"},
		{"no room between two things", "return row.status || row.line ? gaps.line : gaps.thing;", "return gaps.line;", "FAIL two things stand apart"},
	} {
		t.Run(control.name, func(t *testing.T) {
			program := sidecarBotProgram(t, func(source string) string {
				return replaceSlowOnce(t, "ThreadRows.h", source, control.old, control.replacement)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil {
				t.Fatalf("negative control was not detected:\n%s", output)
			}
			if !strings.Contains(string(output), control.want) {
				t.Errorf("negative control did not fail %q:\n%s", control.want, output)
			}
		})
	}
}

// In a low window a card can keep its first action and put the others in its menu. A
// card whose actions are different answers must not: only the question's may, where the
// second action sends the answer that is marked in the list.
func TestSidecarBotAnswersNeverFold(t *testing.T) {
	area := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot")
	entries, err := os.ReadDir(area)
	if err != nil {
		t.Fatal(err)
	}
	cards, folded := 0, 0
	for _, entry := range entries {
		if filepath.Ext(entry.Name()) != ".cpp" {
			continue
		}
		source, err := os.ReadFile(filepath.Join(area, entry.Name()))
		if err != nil {
			t.Fatal(err)
		}
		function := ""
		for i, line := range strings.Split(string(source), "\n") {
			// a definition begins at the line's start
			if line != "" && line[0] != ' ' && strings.Contains(line, "(") {
				function = line
			}
			if strings.Contains(line, "folds = true") {
				cards++
				if !strings.Contains(function, " QuestionCard(") {
					t.Errorf("%s:%d: a card that isn't a question folds, in %s", entry.Name(), i+1, function)
				}
			}
			if strings.Contains(line, "folded = low_") {
				folded++
				if !strings.Contains(line, "&& cards[i].folds;") {
					t.Errorf("%s:%d: a card folds that doesn't say it may", entry.Name(), i+1)
				}
			}
		}
	}
	if cards != 1 || folded != 1 {
		t.Errorf("found %d cards that fold and %d places that fold them, want 1 and 1", cards, folded)
	}
}

// What a run read from outside is said over a card's buttons, where nothing scrolls it
// out of sight. A line of the card's text can stand below its edge, and then a person
// approves without having had it in sight.
func TestSidecarBotWarningsStandOverTheButtons(t *testing.T) {
	area := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot")
	source, err := os.ReadFile(filepath.Join(area, "RunCards.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	warnings := 0
	for i, line := range strings.Split(string(source), "\n") {
		if !strings.Contains(line, `Loc("private_outside")`) && !strings.Contains(line, `Loc("bot_run_untrusted_text")`) {
			continue
		}
		warnings++
		if !strings.Contains(line, `card.warning = Loc(`) {
			t.Errorf("RunCards.cpp:%d: a warning that isn't the card's own can scroll out of sight", i+1)
		}
	}
	if warnings != 6 {
		t.Errorf("found %d warnings, want 6: of an approval, one elsewhere, a request, a service's request, one of another device's run and a question", warnings)
	}
	// the text scrolls in the first row, the warning has the second and the buttons the third
	if rows := "parts[] = {made->read->root(), made->pinned, acts};"; strings.Count(string(source), rows) != 1 {
		t.Errorf("RunCards.cpp: no %q", rows)
	}
}

// That the failed call may have been charged is part of the question: it stands over the
// answers, Retry among them, and not as a note or under them.
func TestSidecarBotChargeStandsOverTheAnswers(t *testing.T) {
	source, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot", "RunCards.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	// a run of this computer, and one of another device, which the thread asks for
	for name, answersAt := range map[string]string{"RequestCard": "ChoiceRows(request, ", "DialogCard": "rows.push_back("} {
		_, card, found := strings.Cut(string(source), "\nWaitingCard "+name+"(")
		if !found {
			t.Errorf("RunCards.cpp: no %s", name)
			continue
		}
		card, _, _ = strings.Cut(card, "\n}\n")
		asks := strings.Index(card, "if (request.maybe_charged) ")
		line := strings.Index(card, `.push_back({.key = key + "-charged", .part = kit::Words{Loc("bot_run_maybe_charged")}});`)
		answers := strings.Index(card, answersAt)
		if asks < 0 || line < asks || answers < line {
			t.Errorf("RunCards.cpp, %s: that a call may have been charged stands at %d and the answers at %d", name, line, answers)
		}
	}
}

// A person may wipe the device on "Nothing left behind": only the sdk's own word that
// nothing is left says it, and never a count of 0, which leaves out unsaved work.
func TestSidecarBotNothingLeftIsTheSdksWord(t *testing.T) {
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar")
	said := 0
	err := filepath.WalkDir(root, func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for i, line := range strings.Split(string(source), "\n") {
			if !strings.Contains(line, `"bot_thr_zero"`) {
				continue
			}
			said++
			if strings.TrimSpace(line) != `if (open.nothing_left) return Loc("bot_thr_zero");` {
				t.Errorf("%s:%d: says that nothing is left on something else than the sdk's word", filepath.Base(path), i+1)
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if said != 1 {
		t.Errorf("found %d places that say that nothing is left, want 1", said)
	}
}

// Every yes to what an agent asks waits until the end of the request was on the screen
// (decision 1155); the rule itself is EndSeenCases of sidecar-core-tests.cpp. The words
// name the yes, and what marks it stands in the same action.
func TestSidecarBotApprovalsWaitForTheEnd(t *testing.T) {
	area := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot")
	for _, yes := range []struct{ file, words, mark string }{
		{"RunCards.cpp", `decision("bot_run_approve",`, "agrees = true;"},
		{"RunCards.cpp", `.label = Loc("delivery_review_send_anyway")`, ".agrees = true}"},
		// the same as one of a review's choices, and the settings that a removed device left
		{"RunCards.cpp", `.title = ChoiceWords(option, limited, 0 < request.reset_millis)`, ".agrees = option.choice == urnet::SidecarRunChoiceSendAnyway ||\n" +
			"                              option.choice == urnet::SidecarRunChoiceConfirmSettings}"},
		// the Yes of a run of this computer, and of one on another device
		{"RunCards.cpp", `c.confirm(key, true);`, ".agrees = true}"},
		{"RunCards.cpp", `answer("confirmed", true)`, ".agrees = true}"},
		{"RunCards.cpp", `Loc("plan_use_recommendation")`, ".agrees = true}"},
		{"AttachedParts.cpp", `Loc("hotspot_proxy_allow")`, ".agrees = allow}"},
		// a notice too: who sees the person's words, and a price
		{"RunSheets.cpp", `Loc("bot_run_understand")`, ".agrees = true}"},
		// who can read the person's work, on its page and over the act that waits for it
		{"TiersScreen.cpp", `return {.label = Loc("continue_txt")`, ".agrees = true}"},
		{"../Compute/PlanSheet.cpp", `if (button.act != urnet::SidecarComputeActStart || !now.launch) return;`,
			"sheet.action.agrees = true;"},
		{"PlansScreen.cpp", `goesOn(Say("plans_continue_to", company));`, "agrees();"},
		{"PlansScreen.cpp", `goesOn(step.act == urnet::SidecarPersonalPlanAllow ?`, "agrees();"},
		{"PlansScreen.cpp", `goesOn(Loc("plans_background_allow"));`, "agrees();"},
		// decision 1156: a session with all that comes with it, other models with their
		// prices, a domain's records, and the number that two devices compare
		{"SwitchSheet.cpp", `.label = Loc("bot_sessions_switch_action")`, ".agrees = true}"},
		{"ModelSettingsScreen.cpp", `.label = Loc("picker_reset")`, ".agrees = asks}"},
		{"../Burner/RecordsScreen.cpp", `.label = Loc("burner_records_replace_button")`, ".agrees = true}"},
		// a machine that may read the person's mail
		{"../Burner/IndexerScreen.cpp", `.label = Loc(act)`, ".agrees = allows}"},
		{"../Burner/RecordsScreen.cpp", `.label = Loc("burner_records_fix")`, ".agrees = true}"},
		{"../Storage/StoragePairScreen.cpp", `.label = Loc("storage_pair_match")`, ".agrees = true}"},
		{"../Storage/StorageJoinScreen.cpp", `.run = answer(true),`, ".agrees = true}"},
		{"../Settings/ApprovalsScreen.cpp", `.label = detail.mail_session ? Loc("approval_mail_send_one") : Loc("bot_run_approve")`, ".agrees = true}"},
		// Send copies that button's read check. Both chat answers also wait.
		{"../Settings/ApprovalsScreen.cpp", `auto session = approve;`, "Decide(version, urnet::SidecarDecisionMailSession)"},
		{"RunCards.cpp", `decision("approval_mail_send_one", urnet::SidecarDecisionApprove)`, "actions.back().agrees = true;"},
		{"RunCards.cpp", `decision("burner_send", urnet::SidecarDecisionMailSession)`, "actions.back().agrees = true;"},
		// the same where they are asked on a page of Account
		{"../Account/TeamWaitingScreen.cpp", `.label = Loc("team_wait_matches")`, ".agrees = true}"},
		{"../Account/BridgeScreen.cpp", `c.acknowledgeDisclosure`, ".agrees = true}"},
		{"../Account/TeamPlanScreen.cpp", `.busy = button.state == urnet::SidecarComputeButtonBusy`,
			".agrees = Buys(button) && !asked.request.empty()}"},
		{"../Account/TeamPlanScreen.cpp", `c.confirmS`, ".agrees = true}"},
		// the words of a recovery code, and a storage that nothing brings back
		{"../Account/SetUpScreen.cpp", `.label = Loc("set_up_wrote_down")`, ".agrees = true}"},
		{"../Account/SetUpScreen.cpp", `.label = Loc("set_up_action")`, ".agrees = now.own_store}"},
		// leaving the network, and its storage with it
		{"../Account/SignOutQuestion.cpp", `kit::Action signOut{.label = Loc("sign_out")`, ".agrees = true}"},
		{"../Account/SignOutQuestion.cpp", `.label = Loc("sign_out_storage_delete")`, ".agrees = true}"},
		// everything that earlier sign-ins left here, and a repository for the cloud computers
		{"../Account/LeftDataPane.cpp", `.label = Loc("deleted_network_erase")`, ".agrees = true}"},
		{"GitScreen.cpp", `sheet.action = Agrees(Loc("turn_on")`, "c.setRepositoryCloudComputers(name, true);"},
		// mail to a server that can't be authenticated
		{"../Burner/AllowedDomains.cpp", `parts.action = {.label = Say("burner_allow_domain"`, ".agrees = true}"},
	} {
		source, err := os.ReadFile(filepath.Join(area, yes.file))
		if err != nil {
			t.Fatal(err)
		}
		parts := strings.Split(string(source), yes.words)
		if len(parts) != 2 {
			t.Errorf("%s: %s stands there %d times, want once", yes.file, yes.words, len(parts)-1)
			continue
		}
		action := parts[1][:min(len(parts[1]), 700)]
		if !strings.Contains(action, yes.mark) {
			t.Errorf("%s: %s can be pressed before the end of the request was on the screen", yes.file, yes.words)
		}
	}
	cards, err := os.ReadFile(filepath.Join(area, "RunCards.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	for _, step := range []string{"card->read->Ask(", "card.read->Hold(acts->actions)", "card.read->Hold(group->rows)"} {
		if strings.Count(string(cards), step) != 1 {
			t.Errorf("RunCards.cpp: no %q", step)
		}
	}
}

// What those buttons agree to is all that is shown, and only that: another model starts
// nothing again, and what is still being read asks for nothing. A plain question waits too,
// where its words don't fit the window.
func TestSidecarYesAsksByWhatIsShown(t *testing.T) {
	sidecar := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar")
	for _, asks := range []struct{ file, step string }{
		{"Areas/Bot/SwitchSheet.cpp",
			`sheet.asked = AskedBy(switching, {"state", "error_id", "plan", "can_switch", "model", "model_name"});`},
		{"Areas/Bot/ModelSettingsScreen.cpp", "const bool asks = !rows.rows.empty();"},
		{"Areas/Bot/ModelSettingsScreen.cpp", "if (asks) sheet.asked = AskedBy(ValuesOf(review.rows));"},
		{"Areas/Burner/RecordsScreen.cpp", "asked = AskedBy(*fix.key);"},
		{"Areas/Burner/RecordsScreen.cpp", "asked = AskedBy(ValuesOf(fix.changes));"},
		{"Areas/Burner/RecordsScreen.cpp", "mail.closeFix(); }); }, std::move(asked));"},
		{"Areas/Burner/IndexerScreen.cpp", "parts.asked = std::move(asked);"},
		{"Areas/Storage/StoragePairScreen.cpp", `{.request = AskedBy(number, {"version"})}`},
		{"Shell/Screen.cpp", `open->read->Ask(winrt::to_string(question.title + L"\n" + question.text));`},
		{"Shell/Screen.cpp", "shown.IsPrimaryButtonEnabled(act[0].enabled);"},
		// it is the kit's question that starts off, and nothing else turns it on
		{"Kit/Kit.cpp", "dialog.IsPrimaryButtonEnabled(false);"},
	} {
		source, err := os.ReadFile(filepath.Join(sidecar, filepath.FromSlash(asks.file)))
		if err != nil {
			t.Fatal(err)
		}
		if found := strings.Count(string(source), asks.step); found != 1 {
			t.Errorf("%s: %q stands there %d times, want once", asks.file, asks.step, found)
		}
	}
}

// T35's review is what the person confirms: a command, a check and a path stand there
// whole, in the block for exact text, and none of its other lines is cut.
func TestSidecarBotReviewIsWhole(t *testing.T) {
	area := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot")
	source, err := os.ReadFile(filepath.Join(area, "LeftOpenReview.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	text := string(source)
	_, exact, _ := strings.Cut(text, "\nbool IsExact(")
	exact, rows, found := strings.Cut(exact, "\n}\n")
	_, rows, foundRows := strings.Cut(rows, "\nkit::Row RowOf(")
	rows, _, _ = strings.Cut(rows, "\n}\n")
	if !found || !foundRows {
		t.Fatal("LeftOpenReview.cpp: no IsExact with RowOf after it")
	}
	for _, kind := range []string{"Command", "Check", "CommitFile", "File", "IgnoredFile"} {
		if !strings.Contains(exact, "kind == urnet::SidecarLeftOpenEffect"+kind+" ") &&
			!strings.Contains(exact, "kind == urnet::SidecarLeftOpenEffect"+kind+";") {
			t.Errorf("a line of the kind %s doesn't use the block for exact text", kind)
		}
	}
	if !strings.Contains(rows, ".code = IsExact(effect.kind)") {
		t.Error("the review's rows don't ask IsExact")
	}
	if drawn, whole := strings.Count(rows, ".title = "), strings.Count(rows, ".whole = true"); drawn != 3 || whole != drawn {
		t.Errorf("%d kinds of rows and %d of them whole, want 3 and 3", drawn, whole)
	}
	if strings.Contains(text, "supportingLines") {
		t.Error("a line under a title is cut")
	}
}

// Who can read a person's work is the sdk's word alone: a pill is drawn from the tier that
// a row says and never from its provider or its label, and what asked for one model or one
// machine at a time stays gone since the page of the three tiers asks once.
func TestSidecarTierIsTheSdksWord(t *testing.T) {
	root := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar")
	pill := regexp.MustCompile(`\bTierPill\(([^()]*)\)`)
	gone := regexp.MustCompile(`\b(setTeeOnly|disclosureShown|retryDisclosure|SidecarModelSessionTeeOnly|SidecarModelActTeeOnly|SidecarComputeReasonDisclosure|SidecarAttachedSendDisclosure|SidecarComputeActAcknowledge|SidecarBotHoldTeeOnly)\b|"models_tee_only(?:_scope)?"`)
	pills := 0
	err := filepath.WalkDir(root, func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		text := StripComments(string(source))
		for _, call := range pill.FindAllStringSubmatch(text, -1) {
			pills++
			if of := call[1]; !strings.HasSuffix(of, "tier_id") && of != "tierId" && of != "const std::string& tierId" {
				t.Errorf("%s: a pill is made of %s, which isn't a tier that the sdk says", filepath.Base(path), of)
			}
		}
		if filepath.Base(path) == "SettingToConfirmWords.h" {
			// the old switch's name, where a setting that a removed device left is confirmed
			// (PORTING-LOST-DEVICE, A3): once, for that setting alone, and with nothing to set
			text = strings.Replace(text, `if (setting == "models.tee_only") return "models_tee_only";`, "", 1)
		}
		for _, name := range gone.FindAllString(text, -1) {
			t.Errorf("%s: %s is back", filepath.Base(path), name)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	// a search that finds nothing would pass
	if pills < 30 {
		t.Errorf("found only %d pills", pills)
	}
}

// Agents on the person's cloud computers get into a repository by the question's yes alone
// (owner decision 1475): the switch opens it, and only turning them off asks nothing.
func TestCloudComputersOfARepositoryAskFirst(t *testing.T) {
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/GitScreen.cpp"))
	sheet := DefinitionBody(t, "GitScreen.cpp", source, "SheetParts CloudSheet(")
	const allows = "c.setRepositoryCloudComputers(name, true);"
	if strings.Count(source, "setRepositoryCloudComputers(") != 2 || strings.Count(source, allows) != 1 || !strings.Contains(sheet, allows) {
		t.Error("a repository is let to the cloud computers by more than the question")
	}
	for _, want := range []string{`Loc("approval_note_does_git_cloud")`, "PathText(repository.name)", `Agrees(Loc("turn_on")`} {
		if !strings.Contains(sheet, want) {
			t.Errorf("the question before a repository is let to the cloud computers lacks %s", want)
		}
	}
	row := DefinitionBody(t, "GitScreen.cpp", source, "void AddCloud(")
	ProvideRequireOrder(t, "GitScreen::AddCloud", row, "if (on) {", "OpenForm(kCloudComputers);")
	ProvideRequireOrder(t, "GitScreen::AddCloud", row, "OpenForm(kCloudComputers);", "c.setRepositoryCloudComputers(name, false);")
}

// An agent ends by the person's yes to its page's question and by nothing else, and one
// that was stopped says so in the place of Idle alone (owner decisions 1423 and 1477).
func TestEndingAnAgentAsksFirst(t *testing.T) {
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/AgentScreen.cpp"))
	ask := DefinitionBody(t, "AgentScreen.cpp", source, "void AskToEnd()")
	if strings.Count(source, "c.end();") != 1 || !strings.Contains(ask, "c.end();") || strings.Count(source, "AskToEnd();") != 1 {
		t.Error("an agent ends by more than its page's question")
	}
	for _, want := range []string{`Say("bot_agent_end_title", InSentence(name_))`, `Loc("bot_agent_end_body")`, ".danger = true"} {
		if !strings.Contains(ask, want) {
			t.Errorf("the question before an agent ends lacks %s", want)
		}
	}
	end := DefinitionBody(t, "AgentScreen.cpp", source, "void AddEnd(")
	ProvideRequireOrder(t, "AgentScreen::AddEnd", end, "if (!now.can_end && !now.ending) return;", "AskToEnd();")
	ProvideRequireOrder(t, "AgentScreen::AddEnd", end, "if (!now.end_retired)", `Loc("bot_agent_end_later")`)
	words := DefinitionBody(t, "AgentParts.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/AgentParts.cpp")), "hstring AgentStateWords(")
	if !strings.Contains(words, `if (stopped && state == urnet::SidecarAgentStateIdle) return Loc("bot_run_stopped");`) {
		t.Error("an agent that was stopped doesn't say so, or says it in another state")
	}
	for _, place := range []struct{ file, words string }{
		{"FeedScreen.cpp", "AgentStateWords(agent.state, agent.retired, agent.stopped)"},
		{"AgentStrip.cpp", "AgentStateWords(agent.state, agent.retired, agent.stopped)"},
		{"AgentScreen.cpp", "AgentStateWords(facts.state, facts.retired, facts.stopped)"},
		{"AgentScreen.cpp", "AgentStatus(child.state, child.retired, child.stopped)"},
	} {
		if !strings.Contains(ReadAppSource(t, "Sidecar/Areas/Bot/"+place.file), place.words) {
			t.Errorf("%s doesn't say that an agent was stopped", place.file)
		}
	}
}

// A device has harnesses, a harness has sessions and a session has agents: what is counted for
// a harness and at the Bot's head are sessions, and "agents" stays for those inside one session.
func TestSidecarCountsSessions(t *testing.T) {
	source := func(name string) string { return StripComments(ReadAppSource(t, "Sidecar/Areas/"+name)) }

	words := DefinitionBody(t, "BotWords.cpp", source("Bot/BotWords.cpp"), "hstring SessionsText(")
	ProvideRequireOrder(t, "SessionsText", words, "if (0 < count) return SayCount(\"bot_harnesses_sessions\"",
		"const bool answers = status == urnet::SidecarHarnessReady || status == urnet::SidecarHarnessWorking;")
	if !strings.Contains(words, `return answers ? Loc("bot_harnesses_no_sessions") : hstring{};`) {
		t.Error("a harness that doesn't answer says that it has no sessions")
	}

	head := source("Bot/RunHead.cpp")
	for _, want := range []string{`agents_->Show(Loc("bot_feed_title"));`, `SayCount("bot_harnesses_sessions", agentCount_, count)`} {
		if !strings.Contains(head, want) {
			t.Errorf("the Bot's head has no %s", want)
		}
	}
	harnesses := source("Bot/HarnessesScreen.cpp")
	for _, want := range []string{"SessionsText(here->status, here->agent_count)", "SessionsText(harness.status, count)", "1 < agent.agent_count"} {
		if !strings.Contains(harnesses, want) {
			t.Errorf("Harnesses has no %s", want)
		}
	}
	for name, title := range map[string]string{
		"Bot/FeedScreen.cpp":          `ListScreen(context, Loc("bot_feed_title")`,
		"Bot/AgentSettingsScreen.cpp": `ControllerScreen(context, Loc("bot_harness_title"))`,
	} {
		if !strings.Contains(source(name), title) {
			t.Errorf("%s has not the title %s", name, title)
		}
	}
	if strings.Contains(source("Bot/AgentScreen.cpp"), `Loc("bot_runs")`) {
		t.Error("an agent's page calls its sessions runs")
	}

	// the sheet of a connected harness's sessions follows its row, and closes with it
	page := source("Account/BridgeScreen.cpp")
	sheet := DefinitionBody(t, "BridgeScreen.cpp", page, "void ShowSessions() {")
	for _, want := range []string{"shown_->device->key == sessionsOf_.first", "harness.key == sessionsOf_.second", "1 < ValuesOf(harness.sessions).size()"} {
		if !strings.Contains(sheet, want) {
			t.Errorf("ShowSessions has no %s", want)
		}
	}
	ProvideRequireOrder(t, "ShowSessions", sheet, "if (!open) {", "sessions_.Close();")
	follow := DefinitionBody(t, "BridgeScreen.cpp", page, "void Follow(urnet::SidecarBridgeHarness harness) {")
	ProvideRequireOrder(t, "Follow", follow, "sessions_.Close();", "OpenHarness(")
}

// "Add credit" at a call that nobody could pay opens the compute balance's page. It is no
// answer: the question stands until the person comes back and says Retry, which sends its
// own.
func TestSidecarBotAddCreditOpensTheBalance(t *testing.T) {
	area := filepath.Join(RepositoryRoot(t), "app", "src", "App", "Sidecar", "Areas", "Bot")
	read := func(name string) string {
		source, err := os.ReadFile(filepath.Join(area, name))
		if err != nil {
			t.Fatal(err)
		}
		return StripComments(string(source))
	}
	cards := read("RunCards.cpp")
	rows := DefinitionBody(t, "RunCards.cpp", cards, "std::vector<kit::Row> ChoiceRows(")
	at := 0
	for _, step := range []string{"c.choose(key, answer);",
		"if (option.choice == urnet::SidecarRunChoiceAddCredit) press = acts.credit;", ".enabled = enabled,",
		".press = std::move(press),"} {
		next := strings.Index(rows[at:], step)
		if next < 0 {
			t.Fatalf("ChoiceRows: no %q after what stands before it", step)
		}
		at += next + len(step)
	}
	// every card with a call's choices draws them there
	if count := strings.Count(cards, "c.choose(key, answer)"); count != 1 {
		t.Errorf("RunCards.cpp answers a request with a choice in %d places, want 1", count)
	}
	if !strings.Contains(read("RunScreen.cpp"), `.credit = [this] { Go("T7"); }`) {
		t.Error("RunScreen.cpp: \"Add credit\" doesn't open the compute balance")
	}
}
