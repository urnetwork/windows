package tests

import (
	"strings"
	"testing"
)

// Letting a browser in can sign out others that nobody used for long. No yes goes out without
// the sentence that says which: the core is told that it stands there after it was drawn, and
// only where each sentence that the request has is there.
func TestSidecarSaysWhichBrowsersAYesSignsOut(t *testing.T) {
	const name = "TeamWaitingScreen.cpp"
	page, _, _ := strings.Cut(ReadAppSource(t, "Sidecar/Areas/Account/"+name), "// ---- to look at with no account")
	page = StripComments(page)

	note := DefinitionBody(t, name, page, "hstring SignsOutNote(const Request& request) {")
	ProvideRequireOrder(t, "SignsOutNote", note, "if (request.signs_out_note_id.empty()) return {};",
		"settings::SignsOutWords(request.signs_out_note_id, out)")
	ProvideRequire(t, "SignsOutNote", note, "return words.empty() ? NameText(request.signs_out_note_text) : words;")

	request := DefinitionBody(t, name, page,
		"void ShowRequest(settings::AskedPage& page, const Request& request, const std::string& notRefused,\n"+
			"                 const RequestActs& acts) {")
	const shown = "page.Show(std::move(items), std::move(asked), std::move(foot));"
	for _, order := range [][2]string{
		{"const hstring signsOut = offered ? SignsOutNote(request) : hstring{};",
			`asked.said.push_back(WordsItem("signs-out", signsOut));`},
		{`asked.said.push_back(WordsItem("browser", note));`, `asked.said.push_back(WordsItem("signs-out", signsOut));`},
		{`asked.said.push_back(WordsItem("signs-out", signsOut));`, "AddSignedOut(asked.said, request);"},
		{"AddSignedOut(asked.said, request);", shown},
		{shown, "signsOut.empty() == request.signs_out_note_id.empty();"},
		{"signsOut.empty() == request.signs_out_note_id.empty();",
			"if (offered && whole && !(note.empty() && signsOut.empty())) acts.noteShown();"},
	} {
		ProvideRequireOrder(t, "ShowRequest", request, order[0], order[1])
	}
	// another list is read again before the yes
	if strings.Contains(request, `"signs_out`) {
		t.Error("the page doesn't ask again when another browser is signed out")
	}

	const parts = "ApprovalParts.cpp"
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Settings/"+parts))
	ProvideRequire(t, "ValueText", DefinitionBody(t, parts, words, "std::optional<hstring> ValueText(const Value& value) {"),
		"if (kind == urnet::SidecarApprovalValueDay) return DayText(value.number);")
	// before anything reads the sentence as one that has no plural
	ProvideRequireOrder(t, "NoteWords", DefinitionBody(t, parts, words, "hstring NoteWords(const Note& note) {"),
		"if (SignsOutFormOf(note.id).known) return SignsOutText(note);", "const std::wstring words = Localized(key);")
	// a note without words here is the core's own sentence, and never nothing
	ProvideRequire(t, "ApprovalNoteText", DefinitionBody(t, parts, words, "hstring ApprovalNoteText(const Note& note) {"),
		"return words.empty() ? NameText(note.text.empty() ? note.id : note.text) : words;")
}

// What an invitation is for stands on the page before the person joins with it: whose Team,
// and under its name that the name was another network's lately. The link is a secret: it is
// typed, given to the controller, and never drawn or logged.
func TestSidecarInvitationSaysTheNameChangedHandsBeforeJoin(t *testing.T) {
	const name = "TeamJoinScreen.cpp"
	page, _, _ := strings.Cut(ReadAppSource(t, "Sidecar/Areas/Account/"+name), "// ---- to look at with no account")
	page = StripComments(page)

	draw := MemberBody(t, name, page, "void Draw(const Snapshot* snapshot) override {")
	ProvideRequireOrder(t, "Draw", draw, "AddInvitation(items, *snapshot);", `Loc("bot_sessions_join")`)
	ProvideRequireOrder(t, "Draw", draw, "canJoin_ = !sending && snapshot->can_join;", ".enabled = canJoin_")

	invitation := MemberBody(t, name, page, "void AddInvitation(std::vector<kit::Item>& items, const Snapshot& snapshot) {")
	ProvideRequireOrder(t, "AddInvitation", invitation,
		`.title = Say("team_invitation_to", InSentence(invitation->team_name)),`,
		`.supporting = ChangedHands(invitation->name_changed_millis, "team_invitation_name_changed"),`)
	ProvideRequireOrder(t, "AddInvitation", invitation,
		`.supporting = ChangedHands(invitation->name_changed_millis, "team_invitation_name_changed"),`,
		".supportingTone = kit::Tone::Caution")
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/NameParts.cpp"))
	ProvideRequire(t, "ChangedHands",
		DefinitionBody(t, "NameParts.cpp", parts, "hstring ChangedHands(int64_t changedAtMillis, const char* key) {"),
		"return changedAtMillis == 0 ? hstring{} : Say(key, DateIn(changedAtMillis));")

	// where the link goes: the controller, and the page that asks to be let in with it
	for _, line := range strings.Split(page, "\n") {
		for _, secret := range []string{"invite_", "joinedWith_"} {
			if !strings.Contains(line, secret) {
				continue
			}
			for _, forbidden := range []string{"NameText", "InSentence", "Say(", "to_hstring", "Log", "Store", ".value ="} {
				if strings.Contains(line, forbidden) {
					t.Errorf("%s shows, logs or keeps the invitation: %s", name, strings.TrimSpace(line))
				}
			}
		}
	}
}

// A model off the device gets no mail before the person was asked with who can read it, and
// marking a message as spam reports nothing: what a report sends stands there first, and to
// close the question answers nothing.
func TestSidecarSaysWhoReadsMailBeforeAYes(t *testing.T) {
	const name = "SpamScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/"+name))
	if count := strings.Count(page, ".choose("); count != 1 {
		t.Errorf("%s chooses a model in %d places, and only Choose does", name, count)
	}
	choices := MemberBody(t, name, page, "void AddChoices(std::vector<kit::Item>& items, const SpamSnapshot& snapshot) {")
	ProvideRequireOrder(t, "AddChoices", choices, "if (choice.can_choose) {", "if (!asks) return Choose(id);")
	ProvideRequireOrder(t, "AddChoices", choices, "if (!asks) return Choose(id);", "DrawAsk();")
	ask := MemberBody(t, name, page, "void DrawAsk() {")
	for _, order := range [][2]string{
		{`{.key = "reads", .part = kit::Words{reads}}`, `kit::Words{Loc("burner_spam_model_ask_line")}`},
		{`kit::Words{Loc("burner_spam_model_ask_line")}`, `.label = Loc("burner_spam_model_use")`},
		{`.label = Loc("burner_spam_model_use")`, ".agrees = true"},
		{".agrees = true", "parts.asked = choice->id"},
		{"parts.asked = choice->id", "ask_.Show("},
	} {
		ProvideRequireOrder(t, "DrawAsk", ask, order[0], order[1])
	}
	reports := MemberBody(t, name, page, "void AddReports(std::vector<kit::Item>& items, const SpamSnapshot& snapshot) {")
	ProvideRequireOrder(t, "AddReports", reports, `kit::Note{Loc("burner_spam_report_notice")}`, "if (snapshot.reports_wait) {")

	const parts = "BurnerParts.cpp"
	bar := DefinitionBody(t, parts, StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/"+parts)), "void NoticeBar::Ask(const urnet::SidecarMailNotice* notice) {")
	for _, order := range [][2]string{
		{`parts.items.push_back({.key = "sends", .part = kit::Words{sends}});`, `.label = Loc("burner_spam_report_yes")`},
		{"answer(true); }, .agrees = true};", "parts.asked = "},
		{"parts.asked = ", "sheet_.Show("},
	} {
		ProvideRequireOrder(t, "NoticeBar::Ask", bar, order[0], order[1])
	}
	if _, closed, found := strings.Cut(bar, "sheet_.Show("); !found || strings.Contains(closed, "answer") {
		t.Error("closing the question about a report answers it")
	}
	// without the question, a report is offered only to who has read what one sends
	show := DefinitionBody(t, parts, StripComments(ReadAppSource(t, "Sidecar/Areas/Burner/"+parts)),
		"bool NoticeBar::Show(const std::optional<urnet::SidecarMailNotice>& notice) {")
	ProvideRequireOrder(t, "NoticeBar::Show", show,
		"const bool offers = notice && notice->asks_report && notice->report_notice_seen;", "SetShown(send_, offers);")
}

// A job that is being stopped has no second Stop, and a message that was taken back joins what
// the person has typed beside a session elsewhere.
func TestSidecarStopsAJobOnce(t *testing.T) {
	read := func(name string) string { return StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/"+name)) }
	stop := MemberBody(t, "ThreadViews.cpp", read("ThreadViews.cpp"),
		"void ShowStop(const urnet::SidecarThreadToolView& tool, bool another) {")
	ProvideRequire(t, "ShowStop", stop,
		"SetShown(stopJob_, stop == ThreadLinks::JobStop::Offered && links_.stopJob != nullptr);")
	remote := read("RemoteScreen.cpp")
	ProvideRequire(t, "RemoteScreen.cpp", remote, "urnet::sidecarReturnedDraft(")
	// the core has the same messages in one text and one by one: each is shown once
	ProvideRequireOrder(t, "RemoteScreen.cpp", remote, "if (oneByOne) break;", "AddQueued(items, shown_->queued")
	ProvideRequireOrder(t, "RunScreen.cpp", read("RunScreen.cpp"), "if (ValuesOf(thread.queued).empty()) {",
		"waits = ValuesOf(thread.steering);")
}
