// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"html"
	"os"
	"os/exec"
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

// Compile the sessions spec (app/tools/sessions-tests.cpp, header-only).
// extra adds compiler arguments ahead of the source.
func buildSessionsTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("sessions tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	program := filepath.Join(t.TempDir(), "sessions-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "sessions-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build sessions tests: %v\n%s", err, output)
	}
	return program
}

// The code of a source without its comments and whitespace, so a statement
// reads the same however it is wrapped and whatever its argument comments say
// (/*bulk=*/true).
func sessionsCode(source string) string {
	return strings.Join(strings.Fields(stripComments(source)), "")
}

func runSessionsTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("sessions: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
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
	runSessionsTests(t, buildSessionsTests(t))
}

// The same spec with the snapshot read through the generated header's
// urnet::ClientSessionSnapshot family, over a fake of the C ABI functions
// those classes call: every field arrives, the trusted session-revoked cause
// and the groups among them, nil handles read as nothing, and every handle the
// reader takes is released once. The logout listeners' reads of the cause
// (AuthLogoutCause.h) run over the same fake: each listener reads its own
// object's cause by its handle and frees the sdk's string, and the header's
// constant is the cause the notice is for; the account sign-in listener reads
// its own report's cause, never the logout cause; the group kinds and the
// session cap's code are the header's, and the cap's refusal reads as its
// token through the header's result structs. The header is git-ignored
// (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and needs nlohmann/json, so
// a host without them skips this, and so does a header from before the
// session controller, the logout cause, the session groups or the account
// sign-in cause.
func TestSessionsPresentationAgainstSdkHeader(t *testing.T) {
	root := repositoryRoot(t)
	sdkDir := sessionsSdkHeaderDir(t, root)
	if sdkDir == "" {
		t.Skip("no urnetwork_sdk.hpp with the session view controller, its groups, the logout cause and the account sign-in cause (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir, found := jsonIncludeDir(root)
	if !found {
		t.Skip("no nlohmann/json.hpp (set URNETWORK_JSON_INCLUDE)")
	}
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_SESSIONS_TESTS_SDK", "-isystem", sdkDir}
	if jsonDir != "" {
		extra = append(extra, "-isystem", jsonDir)
	}
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	runSessionsTests(t, buildSessionsTests(t, extra...))

	// a listener that reads another object's cause, or keeps the sdk's string
	requireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "urnet_api_get_auth_logout_cause(api)", "urnet_device_get_auth_logout_cause(api)", 1)
	}, "the Api's listener reads the Api's cause")
	requireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "  urnet_free_string(cause);\n", "", 1)
	}, "and frees every one of them")
	// the account sign-in listener that reads the logout cause in place of its own report's
	requireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "urnet_api_get_account_sign_in_required_cause(api)", "urnet_api_get_auth_logout_cause(api)", 1)
	}, "the account sign-in listener reads its own report's cause")
}

// The directory of a urnetwork_sdk.hpp that has the session view controller,
// the logout cause, the session groups and the account sign-in cause, or "".
func sessionsSdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		if !strings.Contains(string(header), "class ClientSessionViewController final") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no session view controller", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the session view controller", dir)
			continue
		}
		if !strings.Contains(string(header), "AuthLogoutCauseSessionRevoked") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no logout cause", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the logout cause", dir)
			continue
		}
		if !strings.Contains(string(header), "class ClientSessionGroup final") ||
			!strings.Contains(string(header), "SessionErrorCodeLimitReached") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no session groups or session cap code", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the session groups", dir)
			continue
		}
		if !strings.Contains(string(header), "getAccountSignInRequiredCause") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no account sign-in cause", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the account sign-in cause", dir)
			continue
		}
		return dir
	}
	return ""
}

// Run the spec against a rewritten copy of one of its headers and require
// that it fails, naming want. The rest of the includes still come from the app.
func requireSessionsFailure(t *testing.T, header string, mutate func(string) string, want string) {
	t.Helper()
	runSessionsMutation(t, header, func(t *testing.T) {
		requireSessionsFailureWith(t, nil, header, mutate, want)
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

// requireSessionsFailure, with the spec built with extra arguments ahead of
// the rewritten header's directory (the sdk header build's).
func requireSessionsFailureWith(t *testing.T, extra []string, header string, mutate func(string) string, want string) {
	t.Helper()
	root := repositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", header))
	if err != nil {
		t.Fatal(err)
	}
	changed := mutate(string(source))
	if changed == string(source) {
		t.Fatalf("negative control did not change the production %s", header)
	}
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, header), []byte(changed), 0600); err != nil {
		t.Fatal(err)
	}
	// -iquote: searched for the spec's quoted include ahead of the app's -I
	program := buildSessionsTests(t, append(append([]string{}, extra...), "-iquote", dir)...)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control on %s was not detected (want %q): %v\n%s", header, want, err, output)
	}
}

// The spec catches each way the page could misread a session: a relative time
// that stops at hours (what RelativeTime did before days) or turns into a date
// a day late, a last use read as milliseconds, a legacy kind given a method, a
// bulk sign-out offered without a current session, an empty country coloured
// as a real one, and a pending revoke that offers Sign out again. And each
// way the three messages could go wrong: a failed bulk sign-out worded as the
// generic error or as a row's, sign-in required in the app's generic login
// words, the controller's trusted remote sign-out unread or ignored, a notice
// for a cause that is not the trusted one or in the wrong words, a second
// sign-out for the device's report of the same rejection, a notice shown
// again, and an unshown notice outliving a sign-in. And each way the sessions
// at scale could: the bulk sign-out offered by the rows on screen instead of
// the controller's count, a truncated count without its "+", a hosted proxy's
// confirmation in a device's words, a bulk body that says nothing of the
// hosted proxies it keeps, a group's row named for its device, a collapsed
// group's rows shown, a list of groups alone called empty, and a Show more
// lost; and the session cap's sign-in refusal read as the server's English,
// or the client limit's token left without its words. And the account's
// sign-in refused while the device stays: this app's own sign-out from
// Sessions not followed, a refusal from elsewhere signing the app out, and the
// window's notice saying another device signed it out for a cause that is not
// the trusted one, or for every notice.
func TestSessionsPresentationRejectsBrokenReadings(t *testing.T) {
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
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, "return cause == kCauseSessionRevoked ? Notice::SignedOutRemotely",
			"return !cause.empty() ? Notice::SignedOutRemotely", 1)
	}, `the cause "Session_Revoked" shows nothing new`)
	// every report signs out, as each listener's did before
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, "    if (!signedIn) return false;\n", "    (void)signedIn;\n", 1)
	}, "the Api's and the device's reports of one rejection sign out once")
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, "return std::exchange(pending_, Notice::None);", "return pending_;", 1)
	}, "once: the sign-in page shown again says nothing new")
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, "void Clear() { pending_ = Notice::None; }", "void Clear() {}", 1)
	}, "a sign-in forgets an unshown notice")
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, `"sessions_signed_out_remotely" : ""`, `"sessions_sign_in_required" : ""`, 1)
	}, "the sign-in page's notice")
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
	// the account's sign-in refused while the device stays: this app's own
	// session signed out from Sessions still signs the app out, and a refusal
	// from elsewhere does not
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source,
			"return ownSessionSignOut ? AccountSignInStep::SignOut : AccountSignInStep::Notice;",
			"return ownSessionSignOut ? AccountSignInStep::Notice : AccountSignInStep::Notice;", 1)
	}, "this app signed its own session out from Sessions: its sign-out follows")
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source,
			"return ownSessionSignOut ? AccountSignInStep::SignOut : AccountSignInStep::Notice;",
			"return ownSessionSignOut ? AccountSignInStep::SignOut : AccountSignInStep::SignOut;", 1)
	}, "the account was signed out from elsewhere: this device stays signed in")
	// and the window's words: another device's sign-out said only for the
	// trusted cause, and only for it
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source, "return cause == kCauseSessionRevoked ? AccountSignInNotice::SignedOutRemotely",
			"return !cause.empty() ? AccountSignInNotice::SignedOutRemotely", 1)
	}, `the cause "Session_Revoked" says only to sign in again`)
	requireSessionsFailure(t, "AuthLogoutNotice.h", func(source string) string {
		return strings.Replace(source,
			`return notice == AccountSignInNotice::SignedOutRemotely ? "sessions_signed_out_remotely" : "";`,
			`return notice != AccountSignInNotice::None ? "sessions_signed_out_remotely" : "";`, 1)
	}, "the window's words for any other cause")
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
	root := repositoryRoot(t)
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
		if got := html.UnescapeString(reswValue(t, root, "en", key)); got != english {
			t.Errorf("sessions-tests.cpp's English for %s is %q; Strings/en/Resources.resw has %q", key, english, got)
		}
	}
}

// Every key the sessions sources read is in the catalog, in English and in
// every locale the store translates the page into.
func TestSessionsStringsExist(t *testing.T) {
	root := repositoryRoot(t)
	keyPattern := regexp.MustCompile(`"((?:sessions|days_ago|hours_ago|minutes_ago|seconds_ago)[a-z0-9_]*)"`)
	keys := map[string]bool{}
	for _, name := range []string{"SessionsPresentation.h", "SessionsPage.cpp", "RelativeTimeSpan.h", "AccountPage.cpp",
		"AuthLogoutNotice.h", "SessionLimitNotice.h"} {
		for _, match := range keyPattern.FindAllStringSubmatch(stripComments(readAppSource(t, name)), -1) {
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
	if !strings.Contains(stripComments(readAppSource(t, "SessionsPresentation.h")), `return "manage_devices_proxy";`) {
		t.Error("SessionsPresentation.h no longer names a hosted proxy's row manage_devices_proxy")
	}
	if !strings.Contains(stripComments(readAppSource(t, "SessionsPage.cpp")), `Loc("sessions_show_more")`) {
		t.Error("SessionsPage.cpp no longer reads sessions_show_more")
	}
	for key := range keys {
		for _, locale := range []string{"en", "de", "ja", "ar", "zh-Hans"} {
			if reswValue(t, root, locale, key) == "" {
				t.Errorf("the sessions page reads %q, which %s/Resources.resw does not define", key, locale)
			}
		}
	}
	// the reused keys the page reads by name
	page := stripComments(readAppSource(t, "SessionsPage.cpp"))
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
			if strings.Contains(stripComments(readAppSource(t, name)), `"`+key+`"`) {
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
	page := stripComments(readAppSource(t, "SessionsPage.cpp"))
	body := func(signature string) string {
		return definitionBody(t, "SessionsPage.cpp", page, signature)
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
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	windowBody := func(signature string) string {
		return definitionBody(t, "MainWindow.xaml.cpp", window, signature)
	}
	requireOrder("MainWindow::OpenSessions", windowBody("void MainWindow::OpenSessions() {"),
		"sessionsOpen_ = true;", "AccountView().Visibility(Visibility::Collapsed);",
		"SessionsView().Visibility(Visibility::Visible);", "sessions_->Open();")
	requireOrder("MainWindow::CloseSessions", windowBody("void MainWindow::CloseSessions() {"),
		"sessionsOpen_ = false;", "sessions_->Close();", "SessionsView().Visibility(Visibility::Collapsed);",
		"AccountView().Visibility(Visibility::Visible);", "account_->FocusSessionsNav();")
	requireAll("MainWindow::OnNavSelectionChanged", windowBody("void MainWindow::OnNavSelectionChanged("),
		"sessions_->Close();", "SessionsView().Visibility(Visibility::Collapsed);")
	requireAll("MainWindow::ApplyAuthState", windowBody("void MainWindow::ApplyAuthState("),
		"sessions_->ResetForSignOut();", "if (sessionsOpen_) CloseSessions();")
	requireAll("MainWindow::SetPresentationActive", windowBody("void MainWindow::SetPresentationActive(bool active) {"),
		"sessions_->SetPresentationActive(active);")
	requireAll("MainWindow::~MainWindow", windowBody("MainWindow::~MainWindow() {"), "sessions_.reset();")
	requireAll("MainWindow::ApplyStrings", window, "sessions_->ApplyStrings();")
	requireAll("MainWindow::MainWindow", windowBody("MainWindow::MainWindow() {"),
		"sessions_ = std::make_unique<urnw::SessionsPage>(*this);")
	account := stripComments(readAppSource(t, "AccountPage.cpp"))
	requireAll("AccountPage::BuildSessionsNav",
		definitionBody(t, "AccountPage.cpp", account, "void AccountPage::BuildSessionsNav() {"),
		"w_.AccountSessionsNavHost()", `Loc("sessions_title")`, "w_.OpenSessions();")

	// the markup: the page in Account's place, and the row's host right after
	// the profile, ahead of the security rows
	markup := readAppSource(t, "MainWindow.xaml")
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

	project := readAppSource(t, "App.vcxproj")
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
	stats := stripComments(readAppSource(t, "StatsFormat.cpp"))
	relative := definitionBody(t, "StatsFormat.cpp", stats, "std::string RelativeTime(int64_t thenMillis, int64_t nowMillis) {")
	for _, want := range []string{"relativetime::SpanFor(thenMillis, nowMillis)", "relativetime::KeyFor(span.unit)",
		"case relativetime::Unit::Date:", "return FormatLocalDate(thenMillis);"} {
		if !strings.Contains(relative, want) {
			t.Errorf("RelativeTime: missing %s", want)
		}
	}
	if regexp.MustCompile(`"(?:now|seconds_ago_abbrev|minutes_ago_abbrev|hours_ago_abbrev)"`).MatchString(relative) {
		t.Error("RelativeTime names its keys itself; they are RelativeTimeSpan.h's KeyFor")
	}
	date := definitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalDate(int64_t unixMillis) {")
	for _, want := range []string{"LocalSystemTime(unixMillis, local)", "GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE"} {
		if !strings.Contains(date, want) {
			t.Errorf("FormatLocalDate: missing %s", want)
		}
	}
	dateTime := definitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalDateTime(int64_t unixMillis) {")
	for _, want := range []string{"DATE_LONGDATE", "GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS"} {
		if !strings.Contains(dateTime, want) {
			t.Errorf("FormatLocalDateTime: missing %s", want)
		}
	}
	local := definitionBody(t, "StatsFormat.cpp", stats, "bool LocalSystemTime(int64_t unixMillis, SYSTEMTIME& local) {")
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
	header := stripComments(readAppSource(t, "SdkHost.h"))
	if !strings.Contains(header, "std::string appVersion_ = urnw::version::kString;") {
		t.Error("SdkHost.h: appVersion_ must be this build's version (urnw::version::kString)")
	}
	if !strings.Contains(header, "#include \"Version.h\"") {
		t.Error("SdkHost.h must include Version.h for urnw::version::kString")
	}
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	bind := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::BindApiLocked() {")
	for _, want := range []string{
		"api_->setClientInfo(urnet::newClientInfoWithDistribution(kClientDeviceType, appVersion_, kClientDistribution));",
		"apiLogoutSub_.reset();",
		"apiLogoutSub_.emplace(api_->addAuthLogoutListener(",
		"if (!loggedIn_.load(std::memory_order_acquire) || !onAuthInvalid_) return;",
		"onAuthInvalid_(authlogout::ApiCause(api));",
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
		if !strings.Contains(definitionBody(t, "SdkHost.cpp", host, signature), "BindApiLocked();") {
			t.Errorf("%s does not bind the Api it creates", signature)
		}
	}
	if !strings.Contains(definitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost() {"), "apiLogoutSub_.reset();") {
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
	service := stripComments(readServiceSource(t, "TunnelController.cpp"))
	imported := definitionBody(t, "TunnelController.cpp", service, "urnet::NetworkSpace TunnelController::ImportNetworkSpaceLocked(")
	serviceClientInfo := regexp.MustCompile(`space\.getApi\(\)\.setClientInfo\(\s*urnet::newClientInfoWithDistribution\("windows", version::kString, urnet::ClientDistributionWindows\)\);`)
	if !serviceClientInfo.MatchString(imported) {
		t.Error("TunnelController::ImportNetworkSpaceLocked must set the imported space's Api client info to windows, this build's version and the Windows distribution")
	}

	// no source sends the old placeholder version
	for _, file := range []string{"SdkHost.h", "SdkHost.cpp"} {
		if strings.Contains(stripComments(readAppSource(t, file)), `"0.0.1"`) {
			t.Errorf("%s still carries the placeholder version 0.0.1", file)
		}
	}
	for _, file := range []string{"TunnelController.cpp", "main.cpp"} {
		if strings.Contains(stripComments(readServiceSource(t, file)), `"0.0.1"`) {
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
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	account := stripComments(readAppSource(t, "AccountPage.cpp"))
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
		body := definitionBody(t, builder.name, builder.source, builder.signature)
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
	sessionsNav := definitionBody(t, "AccountPage.cpp", account, "void AccountPage::BuildSessionsNav() {")
	if !strings.Contains(sessionsNav, "kit::MakeRowPathIcon(glyph::kSessionFaceProfilePath, glyph::kSessionGlyphViewBox)") {
		t.Error("the Sessions row must lead with the head-outline path (SessionGlyphs.h)")
	}

	// a load renders the sign-in methods long after the section was built: as
	// pane rows, with their mark, whatever the row kit's mode is then
	render := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::RenderAuthMethods(rows::FieldState state) {")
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
	markup := readAppSource(t, "MainWindow.xaml")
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
	kit := stripComments(readAppSource(t, "UrComponents.cpp"))
	glyph := definitionBody(t, "UrComponents.cpp", kit, "IconElement MakeRowGlyph(winrt::hstring const& glyph) {")
	for _, want := range []string{`StyleByKey(L"UrRowIconStyle")`, "AccessibilityView::Raw"} {
		if !strings.Contains(glyph, want) {
			t.Errorf("kit::MakeRowGlyph: missing %s", want)
		}
	}
	path := definitionBody(t, "UrComponents.cpp", kit, "PathIcon MakeRowPathIcon(")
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
	globe := readAppSource(t, "ProviderGlobe.cpp")
	globeColour := regexp.MustCompile(`kUnknownCountryColor\{255, (0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2}), (0x[0-9A-Fa-f]{2})\}`).FindStringSubmatch(globe)
	sessions := readAppSource(t, "SessionsPresentation.h")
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
	root := repositoryRoot(t)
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
	glyphs := readAppSource(t, "SessionGlyphs.h")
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
// session/REVOKE-UI-FINAL.md §5), the app-wide half, which needs Windows to
// build and is read here from the sources; its decisions are the spec's
// (AuthLogoutNotice.h, TestSessionsPresentation). Each logout listener reads
// its rejection's cause inside the listener, by the handle it was added on,
// before it marshals; the Api's report and the device's (built on that Api,
// so a 401 that came back over the rpc reaches both) arrive at one UI-thread
// decision, which signs out once and keeps the notice; nothing else asks it,
// so the app's own Sign out leaves none; a sign-in forgets it; and the
// sign-in page shows it once, in its own notice, whenever the page shows.
func TestSignedOutRemotelyReachesTheSignInPage(t *testing.T) {
	// the handler carries the cause
	if !strings.Contains(stripComments(readAppSource(t, "SdkHost.h")),
		"using AuthInvalidHandler = std::function<void(std::string cause)>;") {
		t.Error("SdkHost.h: the auth-invalid handler must carry the logout's cause")
	}

	// both listeners read their own object's cause, synchronously, as the
	// argument of the one call that marshals; before it they read the stored
	// sign-in again, which the rejection changed (ReadStoredSignIn,
	// stored_sign_in_reads_test.go), and nothing else of SdkHost
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	requireSessionsOrder(t, "SdkHost::BindApiLocked",
		sessionsCode(definitionBody(t, "SdkHost.cpp", host, "void SdkHost::BindApiLocked() {")),
		"apiLogoutSub_.reset();",
		"apiLogoutSub_.emplace(api_->addAuthLogoutListener([this,api=api_->handle()]{"+
			"ReadStoredSignIn();"+
			"if(!loggedIn_.load(std::memory_order_acquire)||!onAuthInvalid_)return;"+
			"onAuthInvalid_(authlogout::ApiCause(api));}));")
	requireSessionsOrder(t, "SdkHost::BootstrapSession",
		sessionsCode(definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {")),
		"device_=urnet::newDeviceRemoteWithDefaults(*networkSpace_,clientJwt,instanceId);",
		"subs_.push_back(device_->addAuthLogoutListener([this,device=device_->handle()]{"+
			"ReadStoredSignIn();"+
			"if(onAuthInvalid_)onAuthInvalid_(authlogout::DeviceCause(device));}));")
	if count := strings.Count(host, "onAuthInvalid_("); count != 2 {
		t.Errorf("SdkHost.cpp reports a rejection from %d places; only the Api's and the device's logout listeners may, each with the cause it read", count)
	}
	// by handle, through the c abi, the sdk's string freed
	cause := sessionsCode(readAppSource(t, "AuthLogoutCause.h"))
	for _, want := range []string{
		"inlinestd::stringTakeCause(char*cause){if(cause==nullptr)return{};std::stringvalue(cause);urnet_free_string(cause);returnvalue;}",
		"inlinestd::stringApiCause(uint64_tapi){returnTakeCause(urnet_api_get_auth_logout_cause(api));}",
		"inlinestd::stringDeviceCause(uint64_tdevice){returnTakeCause(urnet_device_get_auth_logout_cause(device));}",
	} {
		if !strings.Contains(cause, want) {
			t.Errorf("AuthLogoutCause.h: missing %s", want)
		}
	}

	// one decision on the UI thread: a report signs out only a signed-in app,
	// so the second report of one rejection, or one behind the user's own
	// sign-out, changes nothing
	controller := stripComments(readAppSource(t, "AppController.cpp"))
	requireSessionsOrder(t, "AppController::Start",
		sessionsCode(handlerSource(t, "AppController.cpp", controller, "sdk_.SetAuthInvalidHandler(")),
		"sdk_.SetAuthInvalidHandler([this](std::stringcause){OnUi([this,cause]{OnAuthInvalid(cause);});")
	requireSessionsOrder(t, "AppController::OnAuthInvalid",
		sessionsCode(definitionBody(t, "AppController.cpp", controller, "void AppController::OnAuthInvalid(const std::string& cause) {")),
		"if(!signedOutNotice_.Rejected(sdk_.IsLoggedIn(),cause))return;",
		"sdk_.Logout();")
	requireSessionsOrder(t, "AppController::OnAuthState",
		sessionsCode(definitionBody(t, "AppController.cpp", controller, "void AppController::OnAuthState(AuthState state, const std::string& error) {")),
		"if(state==AuthState::LoggedIn){balance_.Start();signedOutNotice_.Clear();}")
	header := sessionsCode(readAppSource(t, "AppController.h"))
	for _, want := range []string{
		"authlogout::NoticeTakeSignedOutNotice(){returnsignedOutNotice_.Take();}",
		"authlogout::SignedOutNoticesignedOutNotice_;",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("AppController.h: missing %s", want)
		}
	}
	// nothing else reports a rejection or takes the notice: the user's own
	// sign-outs (Settings, the account menu, delete account) call Logout alone
	reports, takes, decisions := 0, 0, 0
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		decisions += strings.Count(code, "signedOutNotice_.Rejected(")
		reports += strings.Count(code, "OnAuthInvalid(cause)")
		if strings.Contains(code, "TakeSignedOutNotice()") && name != "AppController.h" && name != "MainWindow.xaml.cpp" {
			t.Errorf("%s takes the signed-out notice; only the window's sign-in page does", name)
		}
		takes += strings.Count(code, "App().TakeSignedOutNotice()")
	}
	if decisions != 1 || reports != 1 || takes != 1 {
		t.Errorf("the signed-out notice is decided %d times, reported to %d times and taken %d times; once each (OnAuthInvalid, the auth-invalid handler, MainWindow::ApplyAuthState)",
			decisions, reports, takes)
	}

	// the sign-in page: after the sign-out's reset the window takes the
	// notice and shows it; signed in, the notice goes
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	requireSessionsOrder(t, "MainWindow::ApplyAuthState",
		sessionsCode(definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAuthState(urnw::AuthState state, std::string const& error) {")),
		"constboolshowHome=loggedIn||previewUi_;",
		"if(!loggedIn&&wasVisible){",
		"login_->ResetToInitialStep();",
		"if(showHome){login_->HideSignedOutNotice();}",
		"elseif(constchar*notice=urnw::authlogout::NoticeKey(urnw::App().TakeSignedOutNotice());*notice){"+
			"login_->ShowSignedOutNotice(Loc(notice));}")
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	loginBody := func(signature string) string {
		return sessionsCode(definitionBody(t, "LoginPage.cpp", login, signature))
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
	loginHeader := sessionsCode(readAppSource(t, "LoginPage.h"))
	for _, want := range []string{"voidShowSignedOutNotice(winrt::hstringconst&message);", "voidHideSignedOutNotice();"} {
		if !strings.Contains(loginHeader, want) {
			t.Errorf("LoginPage.h: missing %s", want)
		}
	}

	// the notice is the initial step's first row, an Informational InfoBar the
	// user can close, collapsed until it says something
	markup := readAppSource(t, "MainWindow.xaml")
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

	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="AuthLogoutNotice.h" />`, `<ClInclude Include="AuthLogoutCause.h" />`} {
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
// instant account, a verify code, a recovery phrase, the browser sign-in's
// approval, Google and Apple, a wallet, and the device's registration after
// any of them. Every sign-in screen shows its errors through the lookup of
// either refusal token (the relay showed a registration's refusal on the
// step first, and the step's own answer lands after it), the verify step
// shows a refusal's words instead of "invalid code", and the browser sign-in
// sheet and a refused sign-in's device list show the words, never the token.
// Read from the sources with comments blanked; the decisions are the spec's
// (TestSessionsPresentation, TestSessionLimitSignIn there).
func TestSessionLimitSignInWiring(t *testing.T) {
	host := sdkHostSource(t)
	for _, route := range []struct{ signature, call string }{
		{"void SdkHost::LoginWithPassword(", "api_->authLoginWithPassword("},
		{"void SdkHost::LoginWithCode(", "api_->authCodeLogin("},
		{"void SdkHost::StartLogin(", "api_->authLogin("},
		{"void SdkHost::SubmitCreateNetwork(", "api_->networkCreate("},
		{"void SdkHost::VerifyCode(", "api_->authVerify("},
		{"void SdkHost::LoginWithSeedphrase(", "api_->authLogin("},
		{"void SdkHost::CreateInstantAccount(", "api_->networkCreate("},
		{"void SdkHost::RedeemApprovedCode(", "api_->authCodeLogin("},
		{"void SdkHost::RegisterNetworkClient(", "AuthNetworkClientWithLocale(args,"},
		{"void SdkHost::AuthLoginWithSso(", "api_->authLogin("},
		{"void SdkHost::AuthLoginWithWallet(", "api_->authLogin("},
	} {
		body := definitionBody(t, "SdkHost.cpp", host, route.signature)
		provideRequire(t, route.signature, body, route.call, "sessionlimit::SignInErrorOf(result->error)")
		if strings.Contains(body, "result->error->message") {
			t.Errorf("%s reads the server's message itself: sessionlimit::SignInErrorOf reads it, with the session cap's token in its place", route.signature)
		}
	}
	// those are every call of the routes that can start a session
	for call, want := range map[string]int{
		"api_->authLoginWithPassword(": 1, "api_->authCodeLogin(": 2, "api_->authLogin(": 4,
		"api_->networkCreate(": 2, "api_->authVerify(": 1, "AuthNetworkClientWithLocale(args,": 1,
	} {
		if got := strings.Count(host, call); got != want {
			t.Errorf("SdkHost.cpp calls %s %d times, want %d: a new call of a route that can start a session reads its error through sessionlimit::SignInErrorOf and is listed here", call, got, want)
		}
	}

	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	page := func(signature string) string { return definitionBody(t, "LoginPage.cpp", login, signature) }
	for _, step := range []struct{ signature, want string }{
		{"void LoginPage::ShowErrorOnCurrentStep(", "MapAuthErrorForDisplay(error)"},
		// the steps show their failures through SignInFailureLine, which words
		// the tokens through MapAuthErrorForDisplay first (below)
		{"void LoginPage::ApplyLoginRouting(", "SignInFailureLine(routing.error, routing.refusalText,"},
		{"void LoginPage::OnSignIn(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::OnCreateNetwork(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::SignInWithAuthCode(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::ApplyWalletSignInResult(", "MapAuthErrorForDisplay(result.error)"},
		{"void LoginPage::OnSeedphraseSubmit(", "page.SignInFailureLine(r.error, r.refusalText,"},
		{"void LoginPage::OnCreateInstantSubmit(", "page.SignInFailureLine(account.error, account.refusalText,"},
	} {
		provideRequire(t, step.signature, page(step.signature), step.want)
	}
	if strings.Contains(login, "H(r.error)") || strings.Contains(login, "H(routing.error)") ||
		strings.Contains(login, "H(account.error)") {
		t.Error("LoginPage.cpp shows a sign-in's error as it came: a refusal token would show as it is")
	}
	verify := page("void LoginPage::SubmitVerifyCode() {")
	provideRequireOrder(t, "LoginPage::SubmitVerifyCode", verify,
		"const bool token = urnw::sessionlimit::SignInRefusalKey(r.error) != nullptr;",
		"token ? page.MapAuthErrorForDisplay(r.error)")
	provideRequireOrder(t, "LoginPage::SignInFailureLine", page("hstring LoginPage::SignInFailureLine("),
		"urnw::sessionlimit::SignInRefusalKey(error)", "return MapAuthErrorForDisplay(error);")
	provideRequireOrder(t, "LoginPage::MapAuthErrorForDisplay", page("hstring LoginPage::MapAuthErrorForDisplay("),
		"if (const char* key = urnw::sessionlimit::SignInRefusalKey(error)) {", "return H(error);")

	sheet := stripComments(readAppSource(t, "BrowserApprovalSheet.cpp"))
	provideRequireOrder(t, "BrowserApprovalSheet::OnRedeemed",
		definitionBody(t, "BrowserApprovalSheet.cpp", sheet, "void BrowserApprovalSheet::OnRedeemed("),
		"sessionlimit::SignInRefusalMessageKey(answer.error)", `Loc("auth_code_error")`)
	provideRequireOrder(t, "BrowserApprovalSheet::OnConfirmed",
		definitionBody(t, "BrowserApprovalSheet.cpp", sheet, "void BrowserApprovalSheet::OnConfirmed("),
		"sessionlimit::SignInRefusalKey(result.error)", "H(result.refusalText)")

	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	provideRequire(t, "MainWindow::OfferSignInManageDevices",
		definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferSignInManageDevices("),
		"const char* words = urnw::sessionlimit::SignInRefusalKey(error);",
		"manageDevicesSheet_->SetMessage(words ? Loc(words) : hstring{urnw::Widen(error)});")
}

// The account's own sign-in refused while this device's client stays signed
// in: the sdk's AccountSignInRequired, which the Api reports in place of an
// AuthLogout when the client is not of that sign-in's session, once it has
// cleared the account's credential and kept the device (server
// session/REVOKE-FINAL.md §10). Nothing signs out or disconnects: the main
// window says the account needs a sign-in again, in the words the report's
// cause calls for (REVOKE-UI-FINAL.md §5), until the notice is closed, or the
// next sign-in or sign-out (TestAccountSignInNoticeWindowWiring). Every Api
// the host binds subscribes, replacing the last one's subscription and
// dropped with the host; its listener reads the report's cause by the Api's
// handle before it marshals (a new sign-in clears the cause, so nothing reads
// it later), and reports on its own handler (never the auth-invalid one,
// which signs out whatever it hears). The one sign-out is this app's own
// session signed out from Sessions, which its confirmation promised ("This
// app will be signed out", REVOKE-UI-FINAL.md §4) and which shows no notice:
// the controller signs out only when the Sessions page noted that confirmed
// sign-out (AuthLogoutNotice.h AccountSignInStepFor, TestSessionsPresentation),
// and a sign-in or a sign-out forgets the note and the notice.
func TestAccountSignInRequiredKeepsTheDeviceAndShowsTheNotice(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	requireSessionsOrder(t, "SdkHost::BindApiLocked",
		sessionsCode(definitionBody(t, "SdkHost.cpp", host, "void SdkHost::BindApiLocked() {")),
		"apiLogoutSub_.emplace(",
		"apiAccountSignInSub_.reset();",
		"apiAccountSignInSub_.emplace(api_->addAccountSignInRequiredListener([this,api=api_->handle()]{"+
			"ReadStoredSignIn();"+
			"if(!onAccountSignInRequired_)return;"+
			"onAccountSignInRequired_(authlogout::AccountSignInCause(api));}));")
	// the sdk's report of a notice kept across a restart comes as the listener
	// is added, before Initialize reads whether the app is signed in: the
	// controller decides on the UI thread (AccountSignInStepFor), not this
	// listener
	bind := sessionsCode(definitionBody(t, "SdkHost.cpp", host, "void SdkHost::BindApiLocked() {"))
	if at := strings.Index(bind, "apiAccountSignInSub_.emplace("); at < 0 || strings.Contains(bind[at:], "loggedIn_") {
		t.Error("SdkHost::BindApiLocked drops an account sign-in report by its own reading of the sign-in")
	}
	if count := strings.Count(host, "addAccountSignInRequiredListener("); count != 1 {
		t.Errorf("SdkHost.cpp subscribes to the account sign-in %d times; BindApiLocked does, for every Api", count)
	}
	if count := strings.Count(host, "onAccountSignInRequired_("); count != 1 {
		t.Errorf("SdkHost.cpp reports the account sign-in from %d places; only the Api's listener may", count)
	}
	requireSessionsOrder(t, "SdkHost::~SdkHost", definitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost() {"),
		"apiLogoutSub_.reset();", "apiAccountSignInSub_.reset();")
	header := sessionsCode(readAppSource(t, "SdkHost.h"))
	for _, want := range []string{"usingAccountSignInRequiredHandler=std::function<void(std::stringcause)>;",
		"voidSetAccountSignInRequiredHandler(AccountSignInRequiredHandlerh){onAccountSignInRequired_=std::move(h);}",
		"std::optional<urnet::Sub>apiAccountSignInSub_;", "AccountSignInRequiredHandleronAccountSignInRequired_;"} {
		if !strings.Contains(header, want) {
			t.Errorf("SdkHost.h: missing %s", want)
		}
	}
	// the report's own cause, through the c abi by the listener's handle
	// (TestSessionsPresentationAgainstSdkHeader), and never through the
	// wrapper later
	if !strings.Contains(sessionsCode(readAppSource(t, "AuthLogoutCause.h")),
		"inlinestd::stringAccountSignInCause(uint64_tapi){returnTakeCause(urnet_api_get_account_sign_in_required_cause(api));}") {
		t.Error("AuthLogoutCause.h: AccountSignInCause no longer reads the Api's account sign-in cause by its handle")
	}
	reads := 0
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		reads += strings.Count(code, "urnet_api_get_account_sign_in_required_cause(")
		if strings.Contains(code, "getAccountSignInRequiredCause(") {
			t.Errorf("%s reads the account sign-in cause through the wrapper; the listener reads its report's, by its handle", name)
		}
	}
	if reads != 1 {
		t.Errorf("the app reads the account sign-in cause from %d places; AccountSignInCause only", reads)
	}

	controller := stripComments(readAppSource(t, "AppController.cpp"))
	requireSessionsOrder(t, "AppController::Start",
		sessionsCode(handlerSource(t, "AppController.cpp", controller, "sdk_.SetAccountSignInRequiredHandler(")),
		"sdk_.SetAccountSignInRequiredHandler([this](std::stringcause){OnUi([this,cause]{OnAccountSignInRequired(cause);});")
	on := sessionsCode(definitionBody(t, "AppController.cpp", controller,
		"void AppController::OnAccountSignInRequired(const std::string& cause) {"))
	requireSessionsOrder(t, "AppController::OnAccountSignInRequired", on,
		"switch(authlogout::AccountSignInStepFor(sdk_.IsLoggedIn(),ownSessionSignOut_)){",
		"caseauthlogout::AccountSignInStep::None:", "return;",
		"caseauthlogout::AccountSignInStep::SignOut:", "ownSessionSignOut_=false;", "sdk_.Logout();", "return;",
		"caseauthlogout::AccountSignInStep::Notice:",
		"SetAccountSignInNotice(authlogout::AccountSignInNoticeFor(cause));", "return;")
	signOut := strings.Index(on, "caseauthlogout::AccountSignInStep::SignOut:")
	notice := strings.Index(on, "caseauthlogout::AccountSignInStep::Notice:")
	if signOut >= 0 && notice > signOut {
		if strings.Contains(on[signOut:notice], "SetAccountSignInNotice(") {
			t.Error("AppController::OnAccountSignInRequired shows the notice for this app's own sign-out from Sessions")
		}
		requireNone(t, "AppController::OnAccountSignInRequired, for a sign-in refused elsewhere", on[notice:],
			"Logout(", "Disconnect", "StopServiceTunnel(", "SetProvideControlMode(", "signedOutNotice_")
	}
	if count := strings.Count(controller, "AccountSignInNoticeFor("); count != 1 {
		t.Errorf("AppController.cpp words the account sign-in notice from %d places; OnAccountSignInRequired only", count)
	}
	requireSessionsOrder(t, "AppController::SetAccountSignInNotice",
		sessionsCode(definitionBody(t, "AppController.cpp", controller,
			"void AppController::SetAccountSignInNotice(authlogout::AccountSignInNotice notice) {")),
		"if(notice==accountSignInNotice_)return;", "accountSignInNotice_=notice;",
		"if(!windowVisible_||!window_)return;", "self->SetAccountSignInNotice(accountSignInNotice_);")
	if count := strings.Count(sessionsCode(controller), "accountSignInNotice_="); count != 1 {
		t.Errorf("AppController.cpp sets the account sign-in notice from %d places; SetAccountSignInNotice only", count)
	}
	// the close also ends the notice the sdk keeps across restarts
	requireSessionsOrder(t, "AppController::DismissAccountSignInNotice",
		sessionsCode(definitionBody(t, "AppController.cpp", controller, "void AppController::DismissAccountSignInNotice() {")),
		"SetAccountSignInNotice(authlogout::AccountSignInNotice::None);", "sdk_.DismissAccountSignInNotice();")
	requireSessionsOrder(t, "SdkHost::DismissAccountSignInNotice",
		sessionsCode(definitionBody(t, "SdkHost.cpp", stripComments(readAppSource(t, "SdkHost.cpp")), "void SdkHost::DismissAccountSignInNotice() {")),
		"std::lock_guard<std::mutex>lock(mutex_);", "if(api_)api_->dismissAccountSignInNotice();")
	// a sign-in starting or a sign-out ends the notice; LoggedIn does not, so
	// the notice the sdk reports again at a start from the stored sign-in stays
	onAuthState := sessionsCode(definitionBody(t, "AppController.cpp", controller, "void AppController::OnAuthState(AuthState state, const std::string& error) {"))
	requireSessionsOrder(t, "AppController::OnAuthState", onAuthState,
		"if(state==AuthState::LoggedIn||state==AuthState::LoggedOut){ownSessionSignOut_=false;}",
		"if(state==AuthState::Authenticating||state==AuthState::LoggedOut){"+
			"SetAccountSignInNotice(authlogout::AccountSignInNotice::None);}")
	// a refusal while the window was hidden shows on the next show, and a
	// closed notice does not come back
	requireSessionsOrder(t, "AppController::ReconcileWindowPresentation",
		sessionsCode(definitionBody(t, "AppController.cpp", controller, "void AppController::ReconcileWindowPresentation() {")),
		"if(!active)return;", "self->SetProFeaturesNotice(proFeaturesPrompt_);",
		"self->SetAccountSignInNotice(accountSignInNotice_);")
	controllerHeader := sessionsCode(readAppSource(t, "AppController.h"))
	public := controllerHeader
	if at := strings.Index(controllerHeader, "private:"); at >= 0 {
		public = controllerHeader[:at]
	}
	for _, want := range []string{"voidNoteOwnSessionSignOut(){ownSessionSignOut_=true;}", "voidDismissAccountSignInNotice();"} {
		if !strings.Contains(public, want) {
			t.Errorf("AppController.h: the public interface is missing %s", want)
		}
	}
	if !strings.Contains(controllerHeader,
		"authlogout::AccountSignInNoticeaccountSignInNotice_=authlogout::AccountSignInNotice::None;") {
		t.Error("AppController.h: the account sign-in notice no longer starts with nothing to say")
	}

	// the page notes it for a confirmed sign-out of its current session, by the
	// controller that signs it out, before the revoke; and nothing else does
	page := stripComments(readAppSource(t, "SessionsPage.cpp"))
	requireSessionsOrder(t, "SessionsPage::ConfirmSignOut",
		sessionsCode(definitionBody(t, "SessionsPage.cpp", page, "winrt::fire_and_forget SessionsPage::ConfirmSignOut(std::string sessionId) {")),
		"if(confirmed){",
		"if(current&&controller_&&fence_.Admits(generation))urnw::App().NoteOwnSessionSignOut();",
		"SignOut(sessionId,generation);")
	notes := 0
	for _, source := range appSourceFiles(t, ".cpp", ".h") {
		notes += strings.Count(stripComments(source), "NoteOwnSessionSignOut(")
	}
	if notes != 2 {
		t.Errorf("the app names NoteOwnSessionSignOut %d times; its definition and the Sessions page's confirmed sign-out of this session, once each", notes)
	}
}

// The window's account sign-in notice (TestAccountSignInRequiredKeepsTheDeviceAndShowsTheNotice):
// an InfoBar above every destination, inside HomeNav so it shows only while
// signed in, in a row of its own over HomeContentRoot's, so it moves the
// destinations down rather than covering them; closed and collapsed until it
// has something to say. One writer gives it its words: the remote sign-out's
// line and a space ahead of the sign-in line only when the cause called for
// it (AuthLogoutNotice.h, TestSessionsPresentation). Its close button is the
// controller's dismissal, and nothing else dismisses it.
func TestAccountSignInNoticeWindowWiring(t *testing.T) {
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	requireSessionsOrder(t, "MainWindow::SetAccountSignInNotice",
		sessionsCode(definitionBody(t, "MainWindow.xaml.cpp", window,
			"void MainWindow::SetAccountSignInNotice(urnw::authlogout::AccountSignInNotice notice) {")),
		"if(notice==accountSignInNotice_)return;", "accountSignInNotice_=notice;", "ApplyAccountSignInNotice();")
	if count := strings.Count(window, "ApplyAccountSignInNotice();"); count != 1 {
		t.Errorf("MainWindow.xaml.cpp writes the account sign-in notice from %d places, want 1 (SetAccountSignInNotice)", count)
	}
	apply := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAccountSignInNotice() {")
	requireSessionsOrder(t, "MainWindow::ApplyAccountSignInNotice", sessionsCode(apply),
		"autobar=AccountSignInNotice();",
		"constchar*lead=urnw::authlogout::AccountSignInLeadKey(accountSignInNotice_);",
		"constchar*line=urnw::authlogout::AccountSignInLineKey(accountSignInNotice_);",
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
		"urnw::App().DismissAccountSignInNotice();")
	dismissals := 0
	for _, source := range appSourceFiles(t, ".cpp", ".h") {
		dismissals += strings.Count(stripComments(source), "App().DismissAccountSignInNotice(")
	}
	if dismissals != 1 {
		t.Errorf("the app dismisses the account sign-in notice from %d places; its close button only", dismissals)
	}
	if !strings.Contains(sessionsCode(readAppSource(t, "MainWindow.xaml.h")),
		"urnw::authlogout::AccountSignInNoticeaccountSignInNotice_=urnw::authlogout::AccountSignInNotice::None;") {
		t.Error("MainWindow.xaml.h: the window's account sign-in notice no longer starts with nothing to say")
	}

	named, err := xamlNamedElements(readAppSource(t, "MainWindow.xaml"))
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

// The session cap's code and the group kinds the app spells itself are the
// sdk's (cgo urnetwork_sdk.hpp). Skipped with no header that has them.
func TestSessionsSpellTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "SessionErrorCodeLimitReached")
	limit := readAppSource(t, "SessionLimitNotice.h")
	if sdkValue, appValue := constantValue(t, "urnetwork_sdk.hpp", header, "SessionErrorCodeLimitReached"),
		constantValue(t, "SessionLimitNotice.h", limit, "kErrorCodeLimitReached"); sdkValue != appValue {
		t.Errorf("SessionLimitNotice.h: kErrorCodeLimitReached is %q, the sdk's SessionErrorCodeLimitReached is %q", appValue, sdkValue)
	}
	presentation := readAppSource(t, "SessionsPresentation.h")
	for _, pair := range [][2]string{
		{"ClientSessionGroupSignIns", "kGroupSignIns"},
		{"ClientSessionGroupHostedProxies", "kGroupHostedProxies"},
		{"ClientSessionGroupApiClients", "kGroupApiClients"},
		{"ClientSessionGroupPairedDevices", "kGroupPairedDevices"},
		{"ClientSessionGroupOtherClients", "kGroupOtherClients"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "SessionsPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("SessionsPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"void setGroupExpanded(const std::string& kind, bool expanded) const;",
		"void showMoreSessions(const std::string& kind) const;", "ClientSessionGroupList getGroups() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}

// A group's count is the user's digit grouping: Windows' own for the user's
// locale, with no fraction, and the plain digits when Windows cannot format it.
func TestSessionsCountIsTheUsersGrouping(t *testing.T) {
	stats := stripComments(readAppSource(t, "StatsFormat.cpp"))
	count := definitionBody(t, "StatsFormat.cpp", stats, "std::string FormatLocalCount(int64_t count) {")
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
	grouping := definitionBody(t, "StatsFormat.cpp", stats, "UINT GroupingOf(std::wstring_view grouping) {")
	for _, want := range []string{"if (!sizes.empty() && sizes.back() == L'0') {", "sizes.pop_back();", "sizes.push_back(L'0');"} {
		if !strings.Contains(grouping, want) {
			t.Errorf("GroupingOf: missing %s", want)
		}
	}
	if !strings.Contains(stripComments(readAppSource(t, "StatsFormat.h")), "std::string FormatLocalCount(int64_t count);") {
		t.Error("StatsFormat.h no longer declares FormatLocalCount")
	}
}

// Adding a sign-in method and converting a guest verify the new email or
// phone with authVerify, which mints a session while this device is signed
// in, so the account's session cap can refuse it: the sheet then says the
// signed-in line (sessions_limit_reached), ahead of the server's words.
func TestSignedInVerificationShowsTheSessionCapLine(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	verify := functionBody(sheets, "void VerifyCode(std::string const& userAuth, std::string const& code,")
	refusal := strings.Index(verify, "urnw::sessionlimit::LimitReached(result->error->code)")
	line := strings.Index(verify, `Narrow(Localized("sessions_limit_reached"))`)
	server := strings.Index(verify, "ServerError(result, err)")
	if refusal < 0 || line < refusal || server < line {
		t.Errorf("the signed-in verification does not show the session cap's signed-in line ahead of the server's words:\n%s", verify)
	}
}
