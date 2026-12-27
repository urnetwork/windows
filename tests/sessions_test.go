// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"html"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The Account > Sessions page (server session/REVOKE-UI-FINAL.md): the C++
// spec of its presentation (App/SessionsPresentation.h) and of the relative
// time it shares (App/RelativeTimeSpan.h), alone and through the generated sdk
// header's own classes; negative controls on both; and, for what needs
// Windows to build, the wiring read from the sources: the page's controller
// lifecycle, the client info and the app's version, and the Account rows'
// leading marks.

// The code of a source without its comments and whitespace, so a statement
// reads the same however it is wrapped and whatever its argument comments say
// (/*bulk=*/true).
func sessionsCode(source string) string {
	return strings.Join(strings.Fields(StripComments(source)), "")
}

// Compile and execute the sessions spec: relative time across seconds,
// minutes, hours, days and the 7-day date cut-over; every device label and
// logo, every sign-in method and the omitted legacy kinds; the country
// circle's colour and its empty-code fallback; the rows' three lines, their
// spoken forms and the 8-character id; never loaded, loading, empty, failed,
// refresh-failed, unsupported and sign-in required; the pending, failed and
// bulk states; the confirmations; and the fence that drops an old
// controller's snapshots.
func TestSessionsPresentation(t *testing.T) {
	t.Parallel()
	RunSessionsTests(t, BuildSessionsTests(t))
}

// Run the spec against a rewritten copy of one of its headers and require
// that it fails, naming want. The rest of the includes still come from the app.
func requireSessionsFailure(t *testing.T, header string, mutate func(string) string, want string) {
	t.Helper()
	runSessionsMutation(t, header, func(t *testing.T) {
		RequireSessionsFailureWith(t, nil, header, mutate, want)
	})
}

// Each mutation owns its temporary header and executable. The package's
// existing parallel limit governs when its compiler can start.
func runSessionsMutation(t *testing.T, name string, run func(*testing.T)) bool {
	t.Helper()
	selected := false
	t.Run(name, func(t *testing.T) {
		selected = true
		t.Parallel()
		run(t)
	})
	return selected
}

func TestSessionsMutationWorkWaitsForCaseRegistration(t *testing.T) {
	registered := make(chan struct{})
	completed := make(chan struct{}, 2)
	selected := 0
	for _, name := range []string{"first", "second"} {
		if runSessionsMutation(t, name, func(t *testing.T) {
			select {
			case <-registered:
			default:
				t.Error("session mutation began before the full group was registered")
			}
			select {
			case completed <- struct{}{}:
			default:
				t.Error("session mutation ran more than once")
			}
		}) {
			selected++
		}
	}
	close(registered)
	t.Cleanup(func() {
		if len(completed) != selected {
			t.Fatalf("session mutation group completed %d of %d selected cases", len(completed), selected)
		}
	})
}

// The spec catches each way the page could misread a session: a relative time
// that stops at hours (what RelativeTime did before days) or turns into a date
// a day late, a last use read as milliseconds, a legacy kind given a method, a
// bulk sign-out offered without a current session, an empty country coloured
// as a real one, and a pending revoke that offers Sign out again. And each
// way the three messages could go wrong: a failed bulk sign-out worded as the
// generic error or as a row's, sign-in required in the app's generic login
// words, the controller's trusted remote sign-out unread or ignored, a notice
// for a cause that is not the trusted one or in the wrong words. And each way
// the sessions at scale could: the bulk sign-out offered by the rows on screen
// instead of the controller's count, a truncated count without its "+", a
// hosted proxy's confirmation in a device's words, a bulk body that says
// nothing of the hosted proxies it keeps, a group's row named for its device, a
// collapsed group's rows shown, a list of groups alone called empty, and a Show
// more lost; and the session cap's sign-in refusal read as the server's
// English, or the client limit's token left without its words.
func TestSessionsPresentationRejectsBrokenReadings(t *testing.T) {
	t.Parallel()
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			`return bulk ? "sessions_sign_out_others_failed" : "sessions_action_failed";`,
			`return bulk ? "something_went_wrong" : "sessions_action_failed";`, 1)
	}, "a failed bulk sign-out says so under its button")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			`return bulk ? "sessions_sign_out_others_failed" : "sessions_action_failed";`,
			`return bulk ? "sessions_action_failed" : "sessions_action_failed";`, 1)
	}, "a failed bulk sign-out says so under its button")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			`return signedOutRemotely ? "sessions_signed_out_remotely" : "sessions_sign_in_required";`,
			`return signedOutRemotely ? "sessions_signed_out_remotely" : "please_login_to_urnetwork";`, 1)
	}, "sign-in required shows the sessions screen's sign-in words")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "    view.signedOutRemotely = snapshot.error->sessionRevoked;\n", "", 1)
	}, "the controller's trusted cause: signed out from another device")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "  out.sessionRevoked = error.getSessionRevoked();\n", "", 1)
	}, "the error's trusted session-revoked cause is read")
	requireSessionsFailure(t, "RelativeTimeSpan.h", func(source string) string {
		return strings.Replace(source,
			"  if (seconds < kDateDays * kDay) return {Unit::Days, seconds / kDay};\n", "", 1)
	}, "24h is 1d")
	requireSessionsFailure(t, "RelativeTimeSpan.h", func(source string) string {
		return strings.Replace(source, "inline constexpr int64_t kDateDays = 7;",
			"inline constexpr int64_t kDateDays = 8;", 1)
	}, "a week is a date")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "session.lastUsed->unixTime * 1000;", "session.lastUsed->unixTime;", 1)
	}, "in milliseconds")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			"  if (kind == \"api_key_client\") return \"sessions_kind_api_key_client\";\n  return \"\";",
			"  if (kind == \"api_key_client\") return \"sessions_kind_api_key_client\";\n  return \"sessions_kind_password\";", 1)
	}, "kind \"legacy\"")
	// a session signed in with X names its method, as one with Microsoft does
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "  if (kind == \"x\") return \"sessions_kind_x\";\n", "", 1)
	}, "kind \"x\": method label")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "view.bulkShown = current && snapshot.otherSessionCount > 0;",
			"view.bulkShown = snapshot.otherSessionCount > 0 || current;", 1)
	}, "no current session: no bulk")
	// the 10-09 rule, a current row and another row on screen
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "view.bulkShown = current && snapshot.otherSessionCount > 0;",
			"view.bulkShown = current && view.rows.size() > 1;", 1)
	}, "this session and API clients: bulk, though no other row is shown")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, `if (truncated) out += "+";`, `if (truncated) out += "";`, 1)
	}, "a truncated list's count is a lower bound: 10,000+")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "  } else if (row.group == kGroupHostedProxies) {\n"+
			"    confirmation.body = text.localized(\"sessions_confirm_body_hosted_proxy\");\n", "", 1)
	}, "the hosted proxy's confirmation body")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, `view.bulkKeepsProxies ? "sessions_confirm_others_body_keeps_proxies"`,
			`view.bulkKeepsProxies ? "sessions_confirm_others_body"`, 1)
	}, "the bulk body says hosted proxies stay")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "    if (group.kind == kGroupHostedProxies) view.bulkKeepsProxies = true;\n", "", 1)
	}, "the bulk keeps the hosted proxies")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			"text.localized(group.empty() ? DeviceLabelKey(deviceType) : GroupRowLabelKey(group));",
			"text.localized(DeviceLabelKey(deviceType));", 1)
	}, "the row's label in place of the device's")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "    if (group.expanded) {\n      for (const auto& session : group.sessions) {",
			"    if (true) {\n      for (const auto& session : group.sessions) {", 1)
	}, "a collapsed group shows no rows")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source,
			"if (snapshot.sessionCount == 0 && snapshot.sessions.empty() && snapshot.groups.empty()) {",
			"if (snapshot.sessions.empty()) {", 1)
	}, "no device sign-in but a group: the group, not No active sessions")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "view.showMore = snapshot.sessionsHasMore;", "view.showMore = false;", 1)
	}, "more sign-ins than shown: Show more")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "groupView.showMore = group.hasMore;", "groupView.showMore = false;", 1)
	}, "an open group: its rows and Show more")
	requireSessionsFailure(t, "SessionLimitNotice.h", func(source string) string {
		return strings.Replace(source, "  if (LimitReached(error->code)) return std::string(kSignInRefused);\n", "", 1)
	}, "the session cap's refusal: the token, never the sdk's English")
	requireSessionsFailure(t, "SessionLimitNotice.h", func(source string) string {
		return strings.Replace(source, "  return clientlimit::SignInRefusalMessageKey(error);\n", "  return nullptr;\n", 1)
	}, "the client limit's token, a plan an upgrade lifts")
	// a sign-in that ended and one that the account asks for again: another device named for a cause that isn't it
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, `return id == "signed_out_remotely" ? "sessions_signed_out_remotely" : "";`,
			`return !id.empty() ? "sessions_signed_out_remotely" : "";`, 1)
	}, "the window's words for any other cause")
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, `if (id == "erase_failed") return "deleted_network_failed";`,
			`if (id == "erase_failed") return "deleted_network_either";`, 1)
	}, "something of it is still here")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "  if (countryCode.empty()) return kUnknownCountryRgb;\n", "", 1)
	}, "an empty code is the unknown-country colour")
	requireSessionsFailure(t, "SessionsPresentation.h", func(source string) string {
		return strings.Replace(source, "if (action->loading || action->pending) return ActionState::Pending;",
			"if (action->loading) return ActionState::Pending;", 1)
	}, "a 202 stays pending")
}

// The spec's English is the catalog's: every key it reads, word for word, so
// its cases read what the app shows.
func TestSessionsSpecEnglishIsTheCatalogs(t *testing.T) {
	root := RepositoryRoot(t)
	spec, err := os.ReadFile(filepath.Join(root, "app", "tools", "sessions-tests.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	table := regexp.MustCompile(`(?s)kEnglish = \{(.*?)\n\};`).FindSubmatch(spec)
	if table == nil {
		t.Fatal("sessions-tests.cpp no longer has its kEnglish table; update this contract")
	}
	entry := regexp.MustCompile(`(?s)\{"([a-z0-9_]+)",\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}`)
	literal := regexp.MustCompile(`"((?:[^"\\]|\\.)*)"`)
	entries := entry.FindAllSubmatch(table[1], -1)
	if len(entries) < 38 {
		t.Fatalf("read only %d English entries from sessions-tests.cpp; update this contract", len(entries))
	}
	for _, match := range entries {
		key := string(match[1])
		english := ""
		for _, part := range literal.FindAllSubmatch(match[2], -1) {
			english += strings.ReplaceAll(string(part[1]), `\"`, `"`)
		}
		if got := html.UnescapeString(ReswValue(t, root, "en", key)); got != english {
			t.Errorf("sessions-tests.cpp's English for %s is %q; Strings/en/Resources.resw has %q", key, english, got)
		}
	}
}

// Every key the sessions sources read is in the catalog, in English and in
// every locale the store translates the page into.
func TestSessionsStringsExist(t *testing.T) {
	root := RepositoryRoot(t)
	keyPattern := regexp.MustCompile(`"((?:sessions|days_ago|hours_ago|minutes_ago|seconds_ago)[a-z0-9_]*)"`)
	keys := map[string]bool{}
	for _, name := range []string{"SessionsPresentation.h", "SessionsPage.cpp", "RelativeTimeSpan.h", "AccountPage.cpp",
		"AuthLogoutNotice.h", "SessionLimitNotice.h"} {
		for _, match := range keyPattern.FindAllStringSubmatch(StripComments(ReadAppSource(t, name)), -1) {
			keys[match[1]] = true
		}
	}
	if len(keys) < 60 {
		t.Errorf("found only %d sessions keys in the sources; update this contract", len(keys))
	}
	// the three messages' own keys, the sessions at scale's (the groups'
	// headings and row labels, Show more, the hosted proxy's and the kept
	// proxies' confirmations) and the session cap's sign-in line
	for _, key := range []string{"sessions_sign_out_others_failed", "sessions_sign_in_required", "sessions_signed_out_remotely",
		"sessions_group_hosted_proxies", "sessions_group_api_clients", "sessions_group_paired_devices",
		"sessions_group_other_clients", "sessions_client_api_key", "sessions_client_device", "sessions_client_other",
		"sessions_show_more", "sessions_confirm_body_hosted_proxy", "sessions_confirm_others_body_keeps_proxies",
		"sessions_limit_reached_sign_in"} {
		if !keys[key] {
			t.Errorf("the sessions sources no longer read %s", key)
		}
	}
	// a hosted proxy's row is named as the device list names one
	if !strings.Contains(StripComments(ReadAppSource(t, "SessionsPresentation.h")), `return "manage_devices_proxy";`) {
		t.Error("SessionsPresentation.h no longer names a hosted proxy's row manage_devices_proxy")
	}
	if !strings.Contains(StripComments(ReadAppSource(t, "SessionsPage.cpp")), `Loc("sessions_show_more")`) {
		t.Error("SessionsPage.cpp no longer reads sessions_show_more")
	}
	for key := range keys {
		for _, locale := range []string{"en", "de", "ja", "ar", "zh-Hans"} {
			if ReswValue(t, root, locale, key) == "" {
				t.Errorf("the sessions page reads %q, which %s/Resources.resw does not define", key, locale)
			}
		}
	}
	// the reused keys the page reads by name
	page := StripComments(ReadAppSource(t, "SessionsPage.cpp"))
	for _, key := range []string{"refresh", "try_again", "sign_out", "cancel", "copied", "loading", "account"} {
		if !strings.Contains(page, `Loc("`+key+`")`) {
			t.Errorf("SessionsPage.cpp no longer reads %s", key)
		}
	}
	// and none of the stand-ins the screen's own words replaced: the generic
	// error under a failed bulk sign-out, the app's login prompt for sign-in
	// required
	for _, key := range []string{"something_went_wrong", "please_login_to_urnetwork"} {
		for _, name := range []string{"SessionsPage.cpp", "SessionsPresentation.h"} {
			if strings.Contains(StripComments(ReadAppSource(t, name)), `"`+key+`"`) {
				t.Errorf("%s still shows %s, which the sessions screen's own words replace", name, key)
			}
		}
	}
}

// The page's controller: opened on the in-process Api when the page opens,
// its listener reading the snapshot on the sdk's thread and marshalling the
// value through the DispatcherQueue behind the window's weak reference, the
// page's alive_ guard and the open fence; visible while the page shows and the
// window presents, foreground from the presentation; and closed with the page:
// the listener dropped, then the controller.
func TestSessionsPageControllerLifecycle(t *testing.T) {
	page := StripComments(ReadAppSource(t, "SessionsPage.cpp"))
	body := func(signature string) string {
		return DefinitionBody(t, "SessionsPage.cpp", page, signature)
	}
	requireAll := func(name, source string, wants ...string) {
		t.Helper()
		for _, want := range wants {
			if !strings.Contains(source, want) {
				t.Errorf("%s: missing %s", name, want)
			}
		}
	}
	requireOrder := func(name, source string, ordered ...string) {
		t.Helper()
		from := 0
		for _, want := range ordered {
			at := strings.Index(source[from:], want)
			if at < 0 {
				t.Errorf("%s: %s is missing or out of order", name, want)
				return
			}
			from += at + len(want)
		}
	}

	open := body("void SessionsPage::OpenController() {")
	requireOrder("SessionsPage::OpenController", open,
		"controller_.emplace(Sdk().api().openClientSessionViewController());",
		"if (!*controller_) {",
		"const uint64_t generation = fence_.Open();",
		"sub_.emplace(controller_->addClientSessionListener(",
		"read = sessions::SnapshotFrom(snapshot);",
		"queue.TryEnqueue([weak, alive, generation, read = std::move(read)]",
		"if (!*alive) return;",
		"self->sessions().ApplySnapshot(generation, std::move(read));",
		"ApplyVisibility();",
		"controller_->start();")
	if strings.Contains(open, "device()") {
		t.Error("SessionsPage::OpenController opens the controller on the device; it belongs to the in-process Api")
	}

	closer := body("void SessionsPage::CloseController() {")
	requireOrder("SessionsPage::CloseController", closer,
		"fence_.Close();", "sub_.reset();", "controller_->close();", "controller_.reset();")
	requireOrder("SessionsPage::~SessionsPage", body("SessionsPage::~SessionsPage() {"),
		"*alive_ = false;", "CloseController();")
	requireAll("SessionsPage::Close", body("void SessionsPage::Close() {"), "open_ = false;", "CloseController();")
	requireAll("SessionsPage::Open", body("void SessionsPage::Open() {"),
		"CloseController();", "open_ = true;",
		"!w_.previewUi() && Sdk().apiReady() && Sdk().IsLoggedIn()", "OpenController();")

	requireAll("SessionsPage::ApplyVisibility", body("void SessionsPage::ApplyVisibility() {"),
		"const bool visible = open_ && presentationActive_;", "controller_->setVisible(visible);")
	requireOrder("SessionsPage::SetPresentationActive", body("void SessionsPage::SetPresentationActive(bool active) {"),
		"presentationActive_ = active;", "ApplyVisibility();", "controller_->setForeground(active);")
	requireAll("SessionsPage::ApplySnapshot", body("void SessionsPage::ApplySnapshot(uint64_t generation, sessions::Snapshot snapshot) {"),
		"if (!fence_.Admits(generation)) return;")
	requireAll("SessionsPage::Refresh", body("void SessionsPage::Refresh() {"), "controller_->refresh();")
	requireAll("SessionsPage::Build", body("void SessionsPage::Build() {"),
		"w_.SessionsBackButton().Click(", "w_.CloseSessions();",
		"w_.SessionsRefreshButton().Click(", "Refresh();")

	// every sign-out confirms first, Cancel the default, and revokes only on the
	// explicit button, through the controller the dialog opened over
	for _, signature := range []string{
		"winrt::fire_and_forget SessionsPage::ConfirmSignOut(std::string sessionId) {",
		"winrt::fire_and_forget SessionsPage::ConfirmSignOutOthers() {",
	} {
		confirm := body(signature)
		requireOrder(signature, confirm,
			"w_.sheetOpen()", "const uint64_t generation = fence_.Current();", "w_.SetSheetOpen(true);",
			`dialog.PrimaryButtonText(Loc("sign_out"));`, `dialog.CloseButtonText(Loc("cancel"));`,
			"dialog.DefaultButton(ContentDialogButton::Close);",
			"confirmed = co_await dialog.ShowAsync() == ContentDialogResult::Primary;",
			"w_.SetSheetOpen(false);", "if (confirmed)", "RestoreFocus(")
	}
	requireOrder("SessionsPage::SignOut", body("void SessionsPage::SignOut(std::string const& sessionId, uint64_t generation) {"),
		"if (!controller_ || !fence_.Admits(generation)) return;", "controller_->revokeSession(sessionId);")
	requireOrder("SessionsPage::SignOutOthers", body("void SessionsPage::SignOutOthers(uint64_t generation) {"),
		"if (!controller_ || !fence_.Admits(generation)) return;", "controller_->revokeOtherSessions();")
	if strings.Count(page, "->revokeSession(") != 1 || strings.Count(page, "->revokeOtherSessions(") != 1 {
		t.Error("SessionsPage.cpp revokes outside SignOut and SignOutOthers, which only a confirmation reaches")
	}

	// the row: Sign out disabled while the revoke runs, named for a screen
	// reader by its device, and the copy of the whole id
	row := body("void SessionsPage::AppendRow(Panel const& host, sessions::Row const& row) {")
	requireAll("SessionsPage::AppendRow", row,
		"MakeCountryCircle(row)",
		"signOut.IsEnabled(!pending);",
		`Loc("sessions_signing_out")`,
		"Automation::AutomationProperties::SetName(signOut, H(row.signOutName));",
		"ConfirmSignOut(sessionId);",
		`Loc("sessions_copy_id")`,
		"CopyId(sessionId);",
		"row.line1Spoken", "row.line2Spoken", "row.line3Spoken",
		"Automation::AutomationProperties::SetFullDescription(copy, H(row.idText));")
	requireAll("SessionsPage::CopyId", body("void SessionsPage::CopyId(std::string const& sessionId) {"),
		"rows::CopyToClipboard(sessionId);", `Loc("copied")`)
	requireAll("MakeCountryCircle", body("Grid MakeCountryCircle(sessions::Row const& row) {"),
		"sessions::CircleColorFor(", "urnet::getColorHex(code)", "shapes::Ellipse dot;",
		"kit::MakeRowPathIcon(sessions::GlyphPath(row.glyph)", "255, 255, 255, 255")
	// a row's failure keeps its words (§5)
	requireOrder("SessionsPage::AppendRow", sessionsCode(row),
		"if(row.action==sessions::ActionState::Failed){",
		"failed.Text(Loc(sessions::ActionFailedKey(false)));")
	// a failed bulk sign-out: its own words under the button, which stays
	// enabled (only a pending one is not), so a retry confirms again and goes
	// through the controller
	bulk := body("void SessionsPage::AppendBulk(Panel const& host, sessions::View const& view) {")
	requireAll("SessionsPage::AppendBulk", bulk,
		"if (!view.bulkShown) return;", `Loc("sessions_sign_out_all_others")`, "ConfirmSignOutOthers();")
	requireOrder("SessionsPage::AppendBulk", sessionsCode(bulk),
		"constboolpending=view.bulk==sessions::ActionState::Pending;",
		"bulkButton_.IsEnabled(!pending);",
		"host.Children().Append(bulkButton_);",
		"if(view.bulk==sessions::ActionState::Failed){",
		"AppendProse(host,Loc(sessions::ActionFailedKey(true)),colors::DangerBrush());")
	render := body("void SessionsPage::RenderBody(sessions::View const& view) {")
	requireAll("SessionsPage::RenderBody", render,
		`Loc("sessions_load_failed")`, `Loc("try_again")`, `Loc("sessions_unsupported")`,
		`Loc("sessions_empty")`, `Loc("sessions_refresh_failed")`,
		`Loc("sessions_last_used_help")`, `Loc("sessions_legacy_note")`, "RestoreFocus(focused);")
	// sign-in required: the screen's own words, or the remote sign-out's for
	// the controller's trusted cause; and with no controller, the same words
	requireOrder("SessionsPage::RenderBody", sessionsCode(render),
		"casesessions::Body::SignInRequired:",
		"AppendProse(host,Loc(sessions::SignInRequiredKey(view.signedOutRemotely)),colors::MutedBrush());",
		"break;")
	requireAll("SessionsPage::Render", body("void SessionsPage::Render(bool force) {"),
		"w_.SessionsRefreshRing().IsActive(view.refreshing);")
	requireOrder("SessionsPage::Render", sessionsCode(body("void SessionsPage::Render(bool force) {")),
		"if(!controller_){",
		"AppendProse(host,Loc(sessions::SignInRequiredKey(false)),colors::FaintBrush());",
		"return;")

	// the sessions at scale: the device sign-ins, their Show more, the client
	// groups below them and the bulk sign-out, in that order; a group's
	// heading, a named disclosure row and a heading of the page, opens and
	// closes it through the controller, and its rows and Show more show only
	// while it is open; both are presentation only, and nothing else asks the
	// controller for either
	requireOrder("SessionsPage::RenderBody", render,
		"for (auto const& row : view.rows) AppendRow(host, row);",
		"if (view.showMore) AppendShowMore(host, sessions::kGroupSignIns, hstring{});",
		"for (auto const& group : view.groups) AppendGroup(host, group);",
		"AppendBulk(host, view);")
	group := body("void SessionsPage::AppendGroup(Panel const& host, sessions::GroupView const& group) {")
	requireAll("SessionsPage::AppendGroup", group,
		`header.Style(rows::Lookup(L"UrPaneRowButtonStyle"));`,
		"Automation::AutomationProperties::SetName(header, H(group.label));",
		"Automation::AutomationProperties::SetHeadingLevel(",
		"chevron.Glyph(group.expanded ? kChevronUpGlyph : kChevronDownGlyph);",
		// Narrator reads whether the group is open from the heading's item status
		`header, group.expanded ? Loc("expanded") : Loc("collapsed"));`,
		"SetGroupExpanded(kind, !expanded);")
	requireOrder("SessionsPage::AppendGroup", group,
		"host.Children().Append(header);",
		"if (!group.expanded) return;",
		"for (auto const& row : group.rows) AppendRow(host, row);",
		"if (group.showMore) AppendShowMore(host, kind, H(group.label));")
	requireAll("SessionsPage::AppendShowMore", body("void SessionsPage::AppendShowMore("),
		`Loc("sessions_show_more")`, `Automation::AutomationProperties::SetName(more, Loc("sessions_show_more"));`,
		"ShowMore(kind);")
	requireAll("SessionsPage::SetGroupExpanded",
		body("void SessionsPage::SetGroupExpanded(std::string const& kind, bool expanded) {"),
		"if (controller_) controller_->setGroupExpanded(kind, expanded);")
	requireAll("SessionsPage::ShowMore", body("void SessionsPage::ShowMore(std::string const& kind) {"),
		"if (controller_) controller_->showMoreSessions(kind);")
	if strings.Count(page, "->setGroupExpanded(") != 1 || strings.Count(page, "->showMoreSessions(") != 1 {
		t.Error("SessionsPage.cpp opens a group or shows more outside SetGroupExpanded and ShowMore")
	}
	// the confirmations: a group's row is found as a sign-in's, and the bulk
	// body knows whether hosted proxies stay
	requireAll("SessionsPage::ConfirmSignOut",
		body("winrt::fire_and_forget SessionsPage::ConfirmSignOut(std::string sessionId) {"),
		"sessions::FindRow(*rendered_, sessionId)", "sessions::ConfirmationFor(*row, SessionsText(NowMillis()))")
	requireAll("SessionsPage::ConfirmSignOutOthers", body("winrt::fire_and_forget SessionsPage::ConfirmSignOutOthers() {"),
		"sessions::BulkConfirmationFor(*rendered_, SessionsText(NowMillis()))")
	// a group's count in the user's digit grouping
	requireAll("SessionsText", body("sessions::Text SessionsText(int64_t nowMillis) {"),
		"text.count = [](int64_t count) { return FormatLocalCount(count); };")

	// the window: open from the Account row, closed by its back button, by any
	// rail navigation and by a sign-out, polled with the presentation
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	windowBody := func(signature string) string {
		return DefinitionBody(t, "MainWindow.xaml.cpp", window, signature)
	}
	requireOrder("MainWindow::OpenSessions", windowBody("void MainWindow::OpenSessions() {"),
		"sessionsOpen_ = true;", "AccountView().Visibility(Visibility::Collapsed);",
		"SessionsView().Visibility(Visibility::Visible);", "sessions_->Open();")
	requireOrder("MainWindow::CloseSessions", windowBody("void MainWindow::CloseSessions() {"),
		"sessionsOpen_ = false;", "sessions_->Close();", "SessionsView().Visibility(Visibility::Collapsed);",
		"AccountView().Visibility(Visibility::Visible);", "account_->FocusSessionsNav();")
	requireAll("MainWindow::ShowDestination", windowBody("void MainWindow::ShowDestination("),
		"sessions_->Close();", "SessionsView().Visibility(Visibility::Collapsed);")
	requireAll("MainWindow::ApplyAuthState", windowBody("void MainWindow::ApplyAuthState("),
		"sessions_->ResetForSignOut();", "if (sessionsOpen_) CloseSessions();")
	requireAll("MainWindow::SetPresentationActive", windowBody("void MainWindow::SetPresentationActive(bool active) {"),
		"sessions_->SetPresentationActive(active);")
	requireAll("MainWindow::~MainWindow", windowBody("MainWindow::~MainWindow() {"), "sessions_.reset();")
	requireAll("MainWindow::ApplyStrings", window, "sessions_->ApplyStrings();")
	requireAll("MainWindow::MainWindow", windowBody("MainWindow::MainWindow() {"),
		"sessions_ = std::make_unique<urnw::SessionsPage>(*this);")
	account := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	requireAll("AccountPage::BuildSessionsNav",
		DefinitionBody(t, "AccountPage.cpp", account, "void AccountPage::BuildSessionsNav() {"),
		"w_.AccountSessionsNavHost()", `Loc("sessions_title")`, "w_.OpenSessions();")

	// the markup: the page in Account's place, and the row's host right after
	// the profile, ahead of the security rows
	markup := ReadAppSource(t, "MainWindow.xaml")
	for _, name := range []string{"SessionsView", "SessionsPane", "SessionsBackButton", "SessionsPaneTitle",
		"SessionsRefreshRing", "SessionsRefreshButton", "SessionsRefreshText", "SessionsHost", "SessionsInfo"} {
		if !strings.Contains(markup, `x:Name="`+name+`"`) {
			t.Errorf("MainWindow.xaml: missing %s", name)
		}
	}
	profile := strings.Index(markup, `<StackPanel x:Name="AccountProfileExtra" />`)
	sessions := strings.Index(markup, `<StackPanel x:Name="AccountSessionsNavHost" />`)
	security := strings.Index(markup, `<StackPanel x:Name="AccountSecurityHost" />`)
	if profile < 0 || sessions < 0 || security < 0 || !(profile < sessions && sessions < security) {
		t.Error("MainWindow.xaml: the Sessions row's host must sit directly after the profile, ahead of the security rows")
	} else if strings.Contains(markup[profile+1:sessions], "<StackPanel") || strings.Contains(markup[profile+1:sessions], "<Border") {
		t.Error("MainWindow.xaml: nothing may sit between the profile and the Sessions row")
	}

	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="SessionsPage.cpp" />`, `<ClInclude Include="SessionsPage.h" />`,
		`<ClInclude Include="SessionsPresentation.h" />`, `<ClInclude Include="SessionGlyphs.h" />`,
		`<ClInclude Include="RelativeTimeSpan.h" />`, `<ClInclude Include="SessionLimitNotice.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// RelativeTime reaches days and a date through RelativeTimeSpan.h's buckets,
// the date the user's short date and the spoken form the long date and time,
// both in the user's time zone.
func TestRelativeTimeReachesDaysAndADate(t *testing.T) {
	stats := StripComments(ReadAppSource(t, "StatsFormat.cpp"))
	relative := DefinitionBody(t, "StatsFormat.cpp", stats, "std::string RelativeTime(int64_t thenMillis, int64_t nowMillis) {")
	for _, want := range []string{"relativetime::SpanFor(thenMillis, nowMillis)", "relativetime::KeyFor(span.unit)",
		"case relativetime::Unit::Date:", "return FormatLocalDate(thenMillis);"} {
		if !strings.Contains(relative, want) {
			t.Errorf("RelativeTime: missing %s", want)
		}
	}
	if regexp.MustCompile(`"(?:now|seconds_ago_abbrev|minutes_ago_abbrev|hours_ago_abbrev)"`).MatchString(relative) {
		t.Error("RelativeTime names its keys itself; they are RelativeTimeSpan.h's KeyFor")
	}
	date := DefinitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalDate(int64_t unixMillis) {")
	for _, want := range []string{"LocalSystemTime(unixMillis, local)", "GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE"} {
		if !strings.Contains(date, want) {
			t.Errorf("FormatLocalDate: missing %s", want)
		}
	}
	dateTime := DefinitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalDateTime(int64_t unixMillis) {")
	for _, want := range []string{"DATE_LONGDATE", "GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS"} {
		if !strings.Contains(dateTime, want) {
			t.Errorf("FormatLocalDateTime: missing %s", want)
		}
	}
	local := DefinitionBody(t, "StatsFormat.cpp", stats, "bool LocalSystemTime(int64_t unixMillis, SYSTEMTIME& local) {")
	if !strings.Contains(local, "SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)") {
		t.Error("LocalSystemTime no longer converts to the user's time zone")
	}
}

// Every Api the app creates or replaces reports "windows", this build's
// version and the Windows distribution, and so does the service's Api for
// each space it imports; the
// hard-coded "0.0.1" is gone from everything that reported it (the sdk's
// client info, the service's devices, the product events and the log
// uploads); and the Api's confirmed rejection of the account credential (a
// 401, or this session signed out from the Sessions page) runs the app's
// sign-out, as the device's does.
func TestSessionsClientInfoAndAppVersion(t *testing.T) {
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	if !strings.Contains(header, "std::string appVersion_ = urnw::version::kString;") {
		t.Error("SdkHost.h: appVersion_ must be this build's version (urnw::version::kString)")
	}
	if !strings.Contains(header, "#include \"Version.h\"") {
		t.Error("SdkHost.h must include Version.h for urnw::version::kString")
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	bind := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::BindApiLocked() {")
	for _, want := range []string{
		"api_->setClientInfo(urnet::newClientInfoWithDistribution(kClientDeviceType, appVersion_, kClientDistribution));",
		"apiLogoutSub_.reset();",
		"apiLogoutSub_.emplace(api_->addAuthLogoutListener([this] { ReadStoredSignIn(); }));",
	} {
		if !strings.Contains(bind, want) {
			t.Errorf("SdkHost::BindApiLocked: missing %s", want)
		}
	}
	if !strings.Contains(host, `constexpr const char* kClientDeviceType = "windows";`) {
		t.Error(`SdkHost.cpp: the client info's device type must be "windows"`)
	}
	// the distribution the server tells the platforms' billing apart by (sdk
	// ClientDistribution*): the one Windows build, which Stripe bills
	if !strings.Contains(host, `constexpr const char* kClientDistribution = urnet::ClientDistributionWindows;`) {
		t.Error("SdkHost.cpp: the client info's distribution must be the sdk's ClientDistributionWindows")
	}
	// every Api the host takes is bound at once: Initialize's and
	// ApplyNetworkServer's, and any later one
	assignments := regexp.MustCompile(`api_ = networkSpace_->getApi\(\);\s*BindApiLocked\(\);`).FindAllString(host, -1)
	if len(assignments) != 2 || strings.Count(host, "api_ = ") != 2 {
		t.Errorf("SdkHost.cpp binds %d of its %d Api assignments; every one must call BindApiLocked straight after",
			len(assignments), strings.Count(host, "api_ = "))
	}
	for _, signature := range []string{"bool SdkHost::Initialize() {", "bool SdkHost::ApplyNetworkServer("} {
		if !strings.Contains(DefinitionBody(t, "SdkHost.cpp", host, signature), "BindApiLocked();") {
			t.Errorf("%s does not bind the Api it creates", signature)
		}
	}
	if !strings.Contains(DefinitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost() {"), "apiLogoutSub_.reset();") {
		t.Error("SdkHost's destructor leaves the Api's logout listener subscribed")
	}
	// what the app version reaches
	for _, want := range []string{"cfg.app_version = appVersion_;", "request.app_version = appVersion_;",
		"std::make_unique<ClientEventQueue>(networkSpace_->handle(), appVersion_,"} {
		if !strings.Contains(host, want) {
			t.Errorf("SdkHost.cpp no longer sends %s", want)
		}
	}

	// the service's Api, which the app's SetClientInfo does not reach
	service := StripComments(ReadServiceSource(t, "TunnelController.cpp"))
	imported := DefinitionBody(t, "TunnelController.cpp", service, "urnet::NetworkSpace TunnelController::ImportNetworkSpaceLocked(")
	serviceClientInfo := regexp.MustCompile(`space\.getApi\(\)\.setClientInfo\(\s*urnet::newClientInfoWithDistribution\("windows", version::kString, urnet::ClientDistributionWindows\)\);`)
	if !serviceClientInfo.MatchString(imported) {
		t.Error("TunnelController::ImportNetworkSpaceLocked must set the imported space's Api client info to windows, this build's version and the Windows distribution")
	}

	// no source sends the old placeholder version
	for _, file := range []string{"SdkHost.h", "SdkHost.cpp"} {
		if strings.Contains(StripComments(ReadAppSource(t, file)), `"0.0.1"`) {
			t.Errorf("%s still carries the placeholder version 0.0.1", file)
		}
	}
	for _, file := range []string{"TunnelController.cpp", "main.cpp"} {
		if strings.Contains(StripComments(ReadServiceSource(t, file)), `"0.0.1"`) {
			t.Errorf("Service/%s carries the placeholder version 0.0.1", file)
		}
	}
}

// Every row of the Account list leads with a mark, as android's and apple's
// do: a Segoe Fluent glyph, the closest meaning to the other apps' mark for
// the same row, and the Sessions row's head-outline path. Each builder of a
// row in that list passes one, so a row added without a mark fails here.
func TestAccountRowsLeadWithAMark(t *testing.T) {
	// the marks, by row
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	account := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	for _, constant := range []struct{ source, name, glyph string }{
		{settings, "kSignInMethodGlyph", `\uE8D7`},  // Permissions, a key: login methods and each method
		{settings, "kAuthCodeGlyph", `\uE75F`},      // Dialpad: the auth code
		{settings, "kClientIdGlyph", `\uE8EC`},      // Tag: the client id
		{settings, "kSignOutGlyph", `\uF3B1`},       // SignOut
		{settings, "kDeleteAccountGlyph", `\uE74D`}, // Delete
		{account, "kPasswordGlyph", `\uE72E`},       // Lock: the password
		{account, "kReferralsGlyph", `\uEB51`},      // Heart: android's and apple's referrals mark
		{account, "kApiKeysGlyph", `\uE943`},        // Code: the API keys row
	} {
		if !strings.Contains(constant.source, "constexpr wchar_t "+constant.name+`[] = L"`+constant.glyph+`";`) {
			t.Errorf("%s must be %s", constant.name, constant.glyph)
		}
	}

	// every row-kit call in the Account list's builders passes a mark: the
	// rows kit's as its second argument (after the host), the pane kit's as its
	// first
	rowCall := regexp.MustCompile(`\b(Row|ButtonRow|NavRow|ValueActionRow|MakePaneTwoLineRow|MakePaneTwoLineRowButton)\(`)
	builders := []struct{ name, source, signature string }{
		{"SettingsPage.cpp", settings, "void SettingsPage::BuildSecuritySection(Panel const& host) {"},
		{"SettingsPage.cpp", settings, "void SettingsPage::RenderAuthMethods(rows::FieldState state) {"},
		{"SettingsPage.cpp", settings, "void SettingsPage::BuildDangerSection() {"},
		{"AccountPage.cpp", account, "void AccountPage::BuildProfileExtra() {"},
		{"AccountPage.cpp", account, "void AccountPage::BuildSessionsNav() {"},
		{"AccountPage.cpp", account, "void AccountPage::BuildApiKeysNav() {"},
		{"AccountPage.cpp", account, "void AccountPage::BuildReferralsNav() {"},
	}
	calls := 0
	for _, builder := range builders {
		body := DefinitionBody(t, builder.name, builder.source, builder.signature)
		for _, match := range rowCall.FindAllStringSubmatchIndex(body, -1) {
			calls++
			name := body[match[2]:match[3]]
			arguments := sessionsCallArguments(body, match[1]-1)
			index := 1
			if strings.HasPrefix(name, "MakePaneTwoLineRow") {
				index = 0
			}
			mark := ""
			if index < len(arguments) {
				mark = arguments[index]
			}
			if !strings.HasPrefix(mark, "kit::MakeRowGlyph(") && !strings.HasPrefix(mark, "kit::MakeRowPathIcon(") {
				t.Errorf("%s: %s(...) builds an Account row with no leading mark (%q)", builder.signature, name, mark)
			}
		}
	}
	if calls < 9 {
		t.Errorf("found only %d Account row builders' calls; update this contract", calls)
	}
	sessionsNav := DefinitionBody(t, "AccountPage.cpp", account, "void AccountPage::BuildSessionsNav() {")
	if !strings.Contains(sessionsNav, "kit::MakeRowPathIcon(glyph::kSessionFaceProfilePath, glyph::kSessionGlyphViewBox)") {
		t.Error("the Sessions row must lead with the head-outline path (SessionGlyphs.h)")
	}

	// a load renders the sign-in methods long after the section was built: as
	// pane rows, with their mark, whatever the row kit's mode is then
	render := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::RenderAuthMethods(rows::FieldState state) {")
	scope := strings.Index(render, "const PaneModeScope paneMode;")
	clear := strings.Index(render, "authMethodsPanel_.Children().Clear();")
	if scope < 0 || clear < 0 || scope > clear {
		t.Error("SettingsPage::RenderAuthMethods must render in pane mode from its first row (PaneModeScope)")
	}
	if strings.Contains(render, "rows::PaneMode()") {
		t.Error("SettingsPage::RenderAuthMethods still branches on the caller's row mode")
	}

	// the markup rows: the profile's name (Contact, the person android's and
	// apple's Profile rows show) and the sign-in it is reached by (ContactInfo)
	markup := ReadAppSource(t, "MainWindow.xaml")
	for _, row := range []struct{ name, glyph string }{
		{`<Button x:Name="NetworkNameRow"`, "&#xE77B;"},
		{`<Border x:Name="AccountAuthRow"`, "&#xE779;"},
	} {
		at := strings.Index(markup, row.name)
		if at < 0 {
			t.Fatalf("MainWindow.xaml: %s is gone; update this contract", row.name)
		}
		firstIcon := regexp.MustCompile(`<FontIcon Glyph="([^"]+)"\s+Style="\{StaticResource UrRowIconStyle\}"`).FindStringSubmatch(markup[at:])
		firstText := strings.Index(markup[at:], "<TextBlock")
		iconAt := strings.Index(markup[at:], "<FontIcon")
		if firstIcon == nil || firstIcon[1] != row.glyph || iconAt < 0 || iconAt > firstText {
			t.Errorf("MainWindow.xaml: %s must lead with the row mark %s", row.name, row.glyph)
		}
	}

	// the kit: a mark is the row icon's look, Raw for automation; a path fills
	// nonzero as its SVG does and is scaled from its box
	kit := StripComments(ReadAppSource(t, "UrComponents.cpp"))
	glyph := DefinitionBody(t, "UrComponents.cpp", kit, "IconElement MakeRowGlyph(winrt::hstring const& glyph) {")
	for _, want := range []string{`StyleByKey(L"UrRowIconStyle")`, "AccessibilityView::Raw"} {
		if !strings.Contains(glyph, want) {
			t.Errorf("kit::MakeRowGlyph: missing %s", want)
		}
	}
	path := DefinitionBody(t, "UrComponents.cpp", kit, "PathIcon MakeRowPathIcon(")
	for _, want := range []string{"Data='F1 ", "scale.ScaleX(size / viewBox);", "icon.Data().Transform(scale);",
		"urnw::colors::MutedBrush()", "AccessibilityView::Raw"} {
		if !strings.Contains(path, want) {
			t.Errorf("kit::MakeRowPathIcon: missing %s", want)
		}
	}
}

// The top-level arguments of the call whose "(" is at `open`, trimmed; string
// and character literals are read whole, so a "," or ")" in one splits nothing.
func sessionsCallArguments(code string, open int) []string {
	arguments := []string{}
	depth := 0
	start := open + 1
	for at := open; at < len(code); at++ {
		switch character := code[at]; {
		case character == '"' || character == '\'' && opensCharacterLiteral(code, at):
			for at++; at < len(code) && code[at] != character; at++ {
				if code[at] == '\\' {
					at++
				}
			}
		case character == '(' || character == '[' || character == '{':
			depth++
		case character == ')' || character == ']' || character == '}':
			depth--
			if depth == 0 {
				return append(arguments, strings.TrimSpace(code[start:at]))
			}
		case character == ',' && depth == 1:
			arguments = append(arguments, strings.TrimSpace(code[start:at]))
			start = at + 1
		}
	}
	return arguments
}

// A session with no country takes the colour this app already gives an
// unknown country: the provider globe's.
func TestSessionsUnknownCountryColourIsTheGlobes(t *testing.T) {
	globe := ReadAppSource(t, "ProviderGlobe.cpp")
	globeColour := regexp.MustCompile(`kUnknownCountryColor\{255, (0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2})\}`).FindStringSubmatch(globe)
	sessions := ReadAppSource(t, "SessionsPresentation.h")
	sessionsColour := regexp.MustCompile(`kUnknownCountryRgb\{(0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2})\}`).FindStringSubmatch(sessions)
	if globeColour == nil || sessionsColour == nil {
		t.Fatal("cannot read the unknown-country colours; update this contract")
	}
	for i := 1; i <= 3; i++ {
		if !strings.EqualFold(globeColour[i], sessionsColour[i]) {
			t.Errorf("the sessions' unknown-country colour %v is not the globe's %v", sessionsColour[1:], globeColour[1:])
			break
		}
	}
}

// The icons the Sessions screen draws are Material Design Icons, Apache-2.0:
// the notices the MSI installs carry their license.
func TestSessionsIconsLicenseNotice(t *testing.T) {
	root := RepositoryRoot(t)
	notices, err := os.ReadFile(filepath.Join(root, "app", "THIRD-PARTY-NOTICES.txt"))
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{"Material Design Icons 7.4.47 - Pictogrammers", "Pictogrammers Free License",
		"Apache License", "TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION", "SessionGlyphs.h"} {
		if !strings.Contains(string(notices), want) {
			t.Errorf("THIRD-PARTY-NOTICES.txt is missing %q", want)
		}
	}
	glyphs := ReadAppSource(t, "SessionGlyphs.h")
	if count := strings.Count(glyphs, "inline constexpr const wchar_t* k"); count != 9 {
		t.Errorf("SessionGlyphs.h carries %d paths; the notice names nine", count)
	}
}

// Require that source holds each of ordered, in that order.
func requireSessionsOrder(t *testing.T, name, source string, ordered ...string) {
	t.Helper()
	from := 0
	for _, want := range ordered {
		at := strings.Index(source[from:], want)
		if at < 0 {
			t.Errorf("%s: %s is missing or out of order", name, want)
			return
		}
		from += at + len(want)
	}
}

// "This session was signed out from another device." (server
// session/REVOKE-UI-FINAL.md §5), on the sign-in page: whenever the page shows,
// after its reset, and gone signed in. When it is said, and once, is the shared
// host's (sidecar_ended_sign_in_test.go).
func TestSignedOutRemotelyReachesTheSignInPage(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	requireSessionsOrder(t, "MainWindow::ApplyAuthState",
		sessionsCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAuthState(urnw::AuthState state, std::string const& error) {")),
		"constboolshowHome=loggedIn||previewUi_;",
		"if(!loggedIn&&wasVisible){",
		"login_->ResetToInitialStep();",
		"if(showHome){login_->HideSignedOutNotice();}",
		"else{settings_->CloseDeleteSheet();ApplySignedOutNotice();}")
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	loginBody := func(signature string) string {
		return sessionsCode(DefinitionBody(t, "LoginPage.cpp", login, signature))
	}
	requireSessionsOrder(t, "LoginPage::ShowSignedOutNotice", loginBody("void LoginPage::ShowSignedOutNotice(hstring const& message) {"),
		"autonotice=w_.LoginNotice();", "notice.Severity(InfoBarSeverity::Informational);", "notice.Message(message);",
		"notice.Visibility(Visibility::Visible);", "notice.IsOpen(true);")
	requireSessionsOrder(t, "LoginPage::HideSignedOutNotice", loginBody("void LoginPage::HideSignedOutNotice() {"),
		"autonotice=w_.LoginNotice();", "notice.IsOpen(false);", "notice.Visibility(Visibility::Collapsed);")
	requireSessionsOrder(t, "LoginPage::ResetToInitialStep", loginBody("void LoginPage::ResetToInitialStep() {"),
		"HideSignedOutNotice();", "ShowLoginStep(LoginStep::Initial);")
	requireSessionsOrder(t, "LoginPage::Initialize", loginBody("void LoginPage::Initialize() {"),
		"w_.LoginNotice().Closed(", "self->LoginNotice().Visibility(Visibility::Collapsed);")
	loginHeader := sessionsCode(ReadAppSource(t, "LoginPage.h"))
	for _, want := range []string{"voidShowSignedOutNotice(winrt::hstringconst&message);", "voidHideSignedOutNotice();"} {
		if !strings.Contains(loginHeader, want) {
			t.Errorf("LoginPage.h: missing %s", want)
		}
	}

	// the notice is the initial step's first row, an Informational InfoBar the
	// user can close, collapsed until it says something
	markup := ReadAppSource(t, "MainWindow.xaml")
	panel := strings.Index(markup, `<StackPanel x:Name="LoginPanel"`)
	notice := strings.Index(markup, `<muxc:InfoBar x:Name="LoginNotice"`)
	carousel := strings.Index(markup, `x:Name="LoginCarouselHost"`)
	if panel < 0 || notice < 0 || carousel < 0 || !(panel < notice && notice < carousel) {
		t.Fatal("MainWindow.xaml: the LoginNotice InfoBar must open the initial step's LoginPanel, ahead of the carousel")
	}
	element := markup[notice : notice+strings.Index(markup[notice:], "/>")]
	for _, want := range []string{`Severity="Informational"`, `IsOpen="False"`, `IsClosable="True"`, `Visibility="Collapsed"`} {
		if !strings.Contains(element, want) {
			t.Errorf("MainWindow.xaml: LoginNotice is missing %s", want)
		}
	}
	if strings.Contains(markup[panel:notice], "<muxc:") || strings.Contains(markup[panel:notice], "<Grid") {
		t.Error("MainWindow.xaml: nothing may sit above the LoginNotice in the LoginPanel")
	}

	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="AuthLogoutNotice.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// A sign-in the account's cap of active sessions refused
// (App/SessionLimitNotice.h; the sdk reads the server's refusal as each
// route's result, with the error code SessionErrorCodeLimitReached). Every
// route a sign-in calls reads its result's error through SignInErrorOf, which
// hands the screens the session cap's token in place of the server's English:
// the password, an auth code, the account discovery, a new network and an
// instant account, a verify code, a recovery phrase, Google and Apple, a
// wallet, and the device's registration after any of them. Every sign-in
// screen shows its errors through the lookup of either refusal token (the
// relay showed a registration's refusal on the step first, and the step's own
// answer lands after it), the verify step shows a refusal's words instead of
// "invalid code", and a refused sign-in's device list shows the words, never
// the token.
// Read from the sources with comments blanked; the decisions are the spec's
// (TestSessionsPresentation, TestSessionLimitSignIn there).
func TestSessionLimitSignInWiring(t *testing.T) {
	host := SdkHostSource(t)
	for _, route := range []struct{ signature, call string }{
		{"void SdkHost::LoginWithPassword(", "api_->authLoginWithPassword("},
		{"void SdkHost::LoginWithCode(", "api_->authCodeLogin("},
		{"void SdkHost::StartLogin(", "api_->authLogin("},
		{"void SdkHost::SendNetworkCreate(", "api_->networkCreate("},
		{"void SdkHost::VerifyCode(", "api_->authVerify("},
		{"void SdkHost::LoginWithSeedphrase(", "api_->authLogin("},
		{"void SdkHost::CreateInstantAccount(", "api_->networkCreate("},
		{"void SdkHost::RegisterNetworkClient(", "AuthNetworkClientWithLocale(args,"},
		{"void SdkHost::AuthLoginWithSso(", "api_->authLogin("},
		{"void SdkHost::AuthLoginWithWallet(", "api_->authLogin("},
	} {
		body := DefinitionBody(t, "SdkHost.cpp", host, route.signature)
		ProvideRequire(t, route.signature, body, route.call, "sessionlimit::SignInErrorOf(result->error)")
		if strings.Contains(body, "result->error->message") {
			t.Errorf("%s reads the server's message itself: sessionlimit::SignInErrorOf reads it, with the session cap's token in its place", route.signature)
		}
	}
	// those are every call of the routes that can start a session
	for call, want := range map[string]int{
		"api_->authLoginWithPassword(": 1, "api_->authCodeLogin(": 1, "api_->authLogin(": 4,
		"api_->networkCreate(": 2, "api_->authVerify(": 1, "AuthNetworkClientWithLocale(args,": 1,
	} {
		if got := strings.Count(host, call); got != want {
			t.Errorf("SdkHost.cpp calls %s %d times, want %d: a new call of a route that can start a session reads its error through sessionlimit::SignInErrorOf and is listed here", call, got, want)
		}
	}

	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	page := func(signature string) string { return DefinitionBody(t, "LoginPage.cpp", login, signature) }
	for _, step := range []struct{ signature, want string }{
		{"void LoginPage::ShowErrorOnCurrentStep(", "MapAuthErrorForDisplay(error)"},
		// the steps show their failures through SignInFailureLine, which words
		// the tokens through MapAuthErrorForDisplay first (below)
		{"void LoginPage::ApplyLoginRouting(", "SignInFailureLine(routing.error, routing.refusalText,"},
		{"void LoginPage::OnSignIn(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::RenderCreateStep(", "SignInFailureLine(createAnswer_.error, createAnswer_.refusalText,"},
		{"void LoginPage::SignInWithAuthCode(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::ApplyWalletSignInResult(", "MapAuthErrorForDisplay(result.error)"},
		{"void LoginPage::OnSeedphraseSubmit(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::RenderInstantStep(", "SignInFailureLine(instantAnswerError_, instantAnswerRefusalText_,"},
	} {
		ProvideRequire(t, step.signature, page(step.signature), step.want)
	}
	if strings.Contains(login, "H(r.error)") || strings.Contains(login, "H(routing.error)") ||
		strings.Contains(login, "H(account.error)") {
		t.Error("LoginPage.cpp shows a sign-in's error as it came: a refusal token would show as it is")
	}
	verify := page("void LoginPage::RenderVerifyStep() {")
	ProvideRequireOrder(t, "LoginPage::RenderVerifyStep", verify,
		"const bool token = urnw::sessionlimit::SignInRefusalKey(r.error) != nullptr;",
		"token ? MapAuthErrorForDisplay(r.error)")
	ProvideRequireOrder(t, "LoginPage::SignInFailureLine", page("hstring LoginPage::SignInFailureLine("),
		"urnw::sessionlimit::SignInRefusalKey(error)", "return MapAuthErrorForDisplay(error);")
	ProvideRequireOrder(t, "LoginPage::MapAuthErrorForDisplay", page("hstring LoginPage::MapAuthErrorForDisplay("),
		"if (const char* key = urnw::sessionlimit::SignInRefusalKey(error)) {", "return H(error);")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "MainWindow::OfferSignInManageDevices",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferSignInManageDevices("),
		"const char* words = urnw::sessionlimit::SignInRefusalKey(error);",
		"manageDevicesSheet_->SetMessage(words ? hstring{urnw::clientlimit::MessageText(words)}",
		": hstring{urnw::Widen(error)});")
}

// The account's own sign-in refused while this device's client stays signed
// in: nothing signs out or disconnects, and the main window says that the
// account needs a sign-in again (REVOKE-UI-FINAL.md §5), as the shared host says
// it (App/Sidecar/Host/SidecarHost.h). An InfoBar above every destination,
// inside HomeNav so it shows only while signed in, in a row of its own over
// HomeContentRoot's, so it moves the destinations down rather than covering
// them; closed and collapsed until it has something to say. One writer gives it
// its words: the remote sign-out's line and a space ahead of the sign-in line
// only when the cause called for it (AuthLogoutNotice.h,
// TestSessionsPresentation). Its close button is the person's dismissal, and
// nothing else dismisses it.
func TestAccountSignInNoticeWindowWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	if count := strings.Count(window, "ApplyAccountSignInNotice();"); count != 1 {
		t.Errorf("MainWindow.xaml.cpp writes the account sign-in notice from %d places, want 1 (OnSidecarChanged)", count)
	}
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAccountSignInNotice() {")
	requireSessionsOrder(t, "MainWindow::ApplyAccountSignInNotice", sessionsCode(apply),
		"urnw::App().sidecarHost().accountNoticeId();", "if(notice==accountNoticeId_)return;", "accountNoticeId_=notice;",
		"autobar=AccountSignInNotice();",
		"constchar*lead=urnw::authlogout::AccountSignInLeadKey(accountNoticeId_);",
		"constchar*line=urnw::authlogout::AccountSignInLineKey(accountNoticeId_);",
		"if(!*line){bar.IsOpen(false);bar.Visibility(Visibility::Collapsed);return;}",
		"bar.Message(", "bar.Visibility(Visibility::Visible);", "bar.IsOpen(true);")
	// with its whitespace: the space between the two lines is part of the words
	if !strings.Contains(apply, `bar.Message(*lead ? Loc(lead) + L" " + Loc(line) : Loc(line));`) {
		t.Error("MainWindow::ApplyAccountSignInNotice no longer says the remote sign-out's line, a space, then the sign-in line")
	}
	requireSessionsOrder(t, "the account sign-in notice's close",
		sessionsCode(handlerSource(t, "MainWindow.xaml.cpp", window, "AccountSignInNotice().Closed(")),
		"sender.Visibility(Visibility::Collapsed);",
		"if(args.Reason()!=Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton)return;",
		"urnw::App().sidecarHost().DismissAccountNotice();")
	dismissals := 0
	for _, source := range appSourceFiles(t, ".cpp", ".h") {
		dismissals += strings.Count(StripComments(source), "sidecarHost().DismissAccountNotice(")
	}
	if dismissals != 1 {
		t.Errorf("the app dismisses the account sign-in notice from %d places; its close button only", dismissals)
	}

	named, err := xamlNamedElements(ReadAppSource(t, "MainWindow.xaml"))
	if err != nil {
		t.Fatalf("MainWindow.xaml does not parse: %v", err)
	}
	bar, shell, root, nav := named["AccountSignInNotice"], named["HomeContentShell"], named["HomeContentRoot"], named["HomeNav"]
	if bar == nil || shell == nil || root == nil || nav == nil {
		t.Fatal("MainWindow.xaml: AccountSignInNotice, HomeContentShell, HomeContentRoot or HomeNav is missing")
	}
	if bar.local != "InfoBar" || shell.local != "Grid" || bar.parent != shell || root.parent != shell || shell.parent != nav {
		t.Error("MainWindow.xaml: the account sign-in notice is not an InfoBar beside HomeContentRoot in the grid HomeNav shows")
	}
	if len(shell.children) != 3 || shell.children[0].local != "Grid.RowDefinitions" ||
		shell.children[1] != bar || shell.children[2] != root {
		t.Error("MainWindow.xaml: HomeContentShell holds its rows, the account sign-in notice and HomeContentRoot, and nothing else")
	} else if rows := shell.children[0].children; len(rows) != 2 || rows[0].attrs["Height"] != "Auto" ||
		rows[1].attrs["Height"] != "*" {
		t.Error("MainWindow.xaml: HomeContentShell's rows are the notice's (Auto) and the destinations' (*)")
	}
	if row := bar.attrs["Grid.Row"]; row != "" && row != "0" {
		t.Errorf("MainWindow.xaml: the account sign-in notice is in row %s, not above the destinations", row)
	}
	if root.attrs["Grid.Row"] != "1" {
		t.Error("MainWindow.xaml: HomeContentRoot is not in the row under the account sign-in notice")
	}
	for attribute, want := range map[string]string{"IsOpen": "False", "IsClosable": "True", "Visibility": "Collapsed",
		"Severity": "Warning", "AutomationProperties.AutomationId": "acceptance.account-sign-in.notice"} {
		if got := bar.attrs[attribute]; got != want {
			t.Errorf("MainWindow.xaml: AccountSignInNotice's %s is %q, want %q", attribute, got, want)
		}
	}
}

// A group's count is the user's digit grouping: Windows' own for the user's
// locale, with no fraction, and the plain digits when Windows cannot format it.
func TestSessionsCountIsTheUsersGrouping(t *testing.T) {
	stats := StripComments(ReadAppSource(t, "StatsFormat.cpp"))
	count := DefinitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalCount(int64_t count) {")
	for _, want := range []string{
		"info(LOCALE_SDECIMAL,", "info(LOCALE_STHOUSAND,", "GroupingOf(info(LOCALE_SGROUPING,",
		"LOCALE_ILZERO | LOCALE_RETURN_NUMBER", "LOCALE_INEGNUMBER | LOCALE_RETURN_NUMBER",
		"format.NumDigits = 0;",
		"::GetNumberFormatEx(LOCALE_NAME_USER_DEFAULT, 0, digits.c_str(), &format, text, 64)",
		"return Narrow(digits);",
	} {
		if !strings.Contains(count, want) {
			t.Errorf("FormatLocalCount: missing %s", want)
		}
	}
	grouping := DefinitionBody(t, "StatsFormat.cpp", stats, "UINT GroupingOf(std::wstring_view grouping) {")
	for _, want := range []string{"if (!sizes.empty() && sizes.back() == L'0') {", "sizes.pop_back();", "sizes.push_back(L'0');"} {
		if !strings.Contains(grouping, want) {
			t.Errorf("GroupingOf: missing %s", want)
		}
	}
	if !strings.Contains(StripComments(ReadAppSource(t, "StatsFormat.h")), "std::string FormatLocalCount(int64_t count);") {
		t.Error("StatsFormat.h no longer declares FormatLocalCount")
	}
}

// Adding a sign-in method and converting a guest verify the new email or
// phone with authVerify, which mints a session while this device is signed
// in, so the account's session cap can refuse it: the sheet then says the
// signed-in line (sessions_limit_reached), ahead of the server's words.
func TestSignedInVerificationShowsTheSessionCapLine(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	verify := functionBody(sheets, "void VerifyCode(std::string const& userAuth, std::string const& code,")
	refusal := strings.Index(verify, "urnw::sessionlimit::LimitReached(result->error->code)")
	line := strings.Index(verify, `Narrow(Localized("sessions_limit_reached"))`)
	server := strings.Index(verify, `CallFailureMessage(result, err, "something_went_wrong")`)
	if refusal < 0 || line < refusal || server < line {
		t.Errorf("the signed-in verification does not show the session cap's signed-in line ahead of the server's words:\n%s", verify)
	}
}
