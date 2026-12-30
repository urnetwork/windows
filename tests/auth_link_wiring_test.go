// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"sync"
	"testing"
)

// How the app handles the urnetwork:// links that come back to it (App/AuthLink.h,
// run by auth_link_test.go, finds and redacts them). A browser round trip comes
// back as a link, and anything on the machine can fire one at the app, so a link
// signs no one in, and neither a link nor a value in one reaches the log.
// AppController, Startup and WalletConnect need Windows and WinRT, so these read
// their sources with every comment blanked.

var (
	authLinkSourcesOnce  sync.Once
	authLinkSourcesCache map[string]string
)

// The sources of app/src (the app, the shared headers, the service and the
// updater) with every comment blanked, keyed by their slash-separated path under
// app/src. Build output is not source. Read once for all the tests here.
func authLinkSourceFiles(t *testing.T) map[string]string {
	t.Helper()
	authLinkSourcesOnce.Do(func() { authLinkSourcesCache = readAuthLinkSourceFiles(t) })
	if authLinkSourcesCache == nil {
		t.Fatal("the sources of app/src could not be read")
	}
	return authLinkSourcesCache
}

func readAuthLinkSourceFiles(t *testing.T) map[string]string {
	t.Helper()
	root := filepath.Join(RepositoryRoot(t), "app", "src")
	skipped := map[string]bool{"Generated Files": true, "x64": true, "ARM64": true, "bin": true, "obj": true}
	files := map[string]string{}
	err := filepath.WalkDir(root, func(path string, entry os.DirEntry, walkErr error) error {
		if walkErr != nil {
			return walkErr
		}
		if entry.IsDir() {
			if path != root && skipped[entry.Name()] {
				return filepath.SkipDir
			}
			return nil
		}
		if ext := strings.ToLower(filepath.Ext(path)); ext != ".cpp" && ext != ".h" {
			return nil
		}
		data, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		relative, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		files[filepath.ToSlash(relative)] = StripComments(Lf(string(data)))
		return nil
	})
	if err != nil {
		t.Error(err)
		return nil
	}
	return files
}

// The 1-based line of offset `at` in code.
func authLinkLine(code string, at int) int { return strings.Count(code[:at], "\n") + 1 }

// Every link is routed one way. HandleDeepLink logs that a link arrived, brings
// the window forward for the result, and hands the link to its host: the campaign
// emails' links, the Hotspot proxy's, the Top 200 sign link, and the sdk for the
// rest. There is no auth host any more: the browser approval that answered on
// urnetwork://auth was removed (owner, 2026-12-09), and nothing reads a value out
// of a link to sign anyone in. The stateless path it replaced, which signed in with
// a code out of any urnetwork://auth link, does not come back.
func TestDeepLinkRoutesEveryLinkAndSignsNoOneIn(t *testing.T) {
	source := StripComments(Lf(ReadAppSource(t, "AppController.cpp")))

	handle := DefinitionBody(t, "AppController.cpp", source, "void AppController::HandleDeepLink(")
	body := strings.TrimSpace(handle[strings.Index(handle, "{")+1:])
	if !strings.HasPrefix(body, `LogInfo("app: deep link received");`) {
		t.Error(`HandleDeepLink must start with LogInfo("app: deep link received"): the live-desktop probes key on that line, and nothing may run before it`)
	}
	signOutRequireInOrder(t, "AppController::HandleDeepLink", handle,
		regexp.QuoteMeta(`LogInfo("app: deep link received");`),
		regexp.QuoteMeta("ShowWindow(nullptr);"),
		regexp.QuoteMeta(`url.rfind("urnetwork://onboarding/", 0) == 0`),
		`try \{\s*sdk_\.HandleDeepLink\(url\);\s*\} catch \(const std::exception&\)`)
	if count := strings.Count(handle, "ShowWindow("); count != 1 {
		t.Errorf("HandleDeepLink raises the window %d times; once, for every link, before it is handed on", count)
	}

	// no auth gate, no parser and nothing of the stateless path in the controller
	for _, gone := range []string{
		"IsAuthHost(", "HandleAuthLink(", "authlink::Parse(", "IsAuthDeepLink(", "DeepLinkQueryParam(", "SignInWithAuthCode(",
		"JudgeAuthLink(", "AuthVerdict", "urnetwork://auth",
	} {
		if strings.Contains(source, gone) {
			t.Errorf("AppController.cpp has %s: no link signs anyone in, and the old path read a code out of any auth link and signed in with it", gone)
		}
	}
	// and the router is reached only through the launch the instance serves
	if count := strings.Count(source, "HandleDeepLink("); count != 3 { // ServeLaunch's call, the definition, sdk_.HandleDeepLink
		t.Errorf("AppController.cpp names HandleDeepLink %d times; ServeLaunch calls it once, it is defined once, and it hands the other hosts to the sdk", count)
	}
}

// What the sdk throws, and what a link may bring it to throw, is caught where the link arrived. HandleDeepLink
// hands the hosts it does not route itself to the sdk, whose crypto throws on a malformed wallet link; nothing
// may leave the handler, and the log gets a message that holds neither the link nor what the exception says.
func TestDeepLinkDropsALinkTheSdkCannotHandle(t *testing.T) {
	source := StripComments(Lf(ReadAppSource(t, "AppController.cpp")))
	handle := DefinitionBody(t, "AppController.cpp", source, "void AppController::HandleDeepLink(")
	caught := regexp.MustCompile(`try \{\s*sdk_\.HandleDeepLink\(url\);\s*\} catch \(const std::exception&\) \{([^{}]*)\}`).FindStringSubmatch(handle)
	if caught == nil {
		t.Fatal("HandleDeepLink must call sdk_.HandleDeepLink(url) inside try { } catch (const std::exception&) { }: the wallet bridge's crypto throws on a malformed link, and an exception that leaves the handler ends the app")
	}
	if leak := regexp.MustCompile(`\burl\b|\bwhat\s*\(|\bNarrow\s*\(|\be\b`).FindString(caught[1]); leak != "" {
		t.Errorf("the catch in HandleDeepLink uses %q: the log gets a closed message, because a link is a secret and what an exception says can quote it", leak)
	}
	if !strings.Contains(caught[1], "LogWarn(") {
		t.Error("the catch in HandleDeepLink drops the link without a line in the log")
	}
}

// A one-time code is signed in with only where the person put it: the auth-code sheet and the
// browser sign-in sheet's field. LoginPage::SignInWithAuthCode resets the screen to the initial
// step before anything else, and a link nobody asked for must not do that. The browser sign-in
// sheet signs no one in itself: it hands the code its password box held to the page that hosts
// it, which signs in once the sheet is gone.
func TestAuthLinkCodeLoginIsOnlyReachedFromTheSheets(t *testing.T) {
	page := map[string]bool{"App/LoginPage.cpp": true, "App/LoginPage.h": true}
	host := map[string]bool{"App/SdkHost.cpp": true, "App/SdkHost.h": true}
	for name, code := range authLinkSourceFiles(t) {
		if !page[name] && strings.Contains(code, "SignInWithAuthCode(") {
			t.Errorf("%s calls SignInWithAuthCode: only the login page's sheets do, with a code the person entered", name)
		}
		if !page[name] && !host[name] && strings.Contains(code, "LoginWithCode(") {
			t.Errorf("%s calls LoginWithCode: only the login page signs in with a code, and only one the person entered", name)
		}
	}
	login := StripComments(Lf(ReadAppSource(t, "LoginPage.cpp")))
	if count := strings.Count(login, "SignInWithAuthCode("); count != 3 {
		t.Errorf("LoginPage.cpp has %d mentions of SignInWithAuthCode(; want the definition and the two sheets' calls", count)
	}
	// the auth-code sheet signs in with the code in its own field; the browser sign-in sheet hands the
	// code its password box held to the page that hosts it, which signs in once the sheet is gone
	for sheet, call := range map[string]string{
		"LoginPage::OnUseCode(":              "SignInWithAuthCode(urnw::Narrow(field.Text().c_str()));",
		"LoginPage::ShowBrowserSignInSheet(": "SignInWithAuthCode(std::move(pasted));",
	} {
		if !strings.Contains(functionBody(login, sheet), call) {
			t.Errorf("%s no longer signs in with the code the person put in its own field (%s)", sheet, call)
		}
	}
	hosting := DefinitionBody(t, "LoginPage.cpp", login, "winrt::fire_and_forget LoginPage::ShowBrowserSignInSheet(")
	signOutRequireInOrder(t, "LoginPage::ShowBrowserSignInSheet", hosting,
		regexp.QuoteMeta("pasted = browserSignInSheet_->TakePastedCode();"),
		regexp.QuoteMeta("w_.SetSheetOpen(false);"),
		regexp.QuoteMeta("SignInWithAuthCode(std::move(pasted));"))
	if count := strings.Count(login, "LoginWithCode("); count != 1 {
		t.Errorf("LoginPage.cpp calls LoginWithCode %d times; SignInWithAuthCode does, once", count)
	}
}

// The text the raw command line may be handed to. A sign-in return rides on the
// command line of the process the browser starts, and anything else done with it
// can end in a log line.
var authLinkCommandLineConsumers = map[string]bool{
	"HasArgument":             true, // looks for a flag and keeps nothing
	"DeepLinkFromCommandLine": true, // cuts the link out; its result is never logged
	"CommandLineToArgvW":      true, // splits it for the flags
	"RedactCommandLine":       true, // authlink::RedactCommandLine: what the log gets
}

var authLinkCommandLineSource = regexp.MustCompile(`(?:::)?GetCommandLine[AW]?\s*\(\s*\)|\b[A-Za-z_]\w*\.Arguments\s*\(\s*\)`)

// The places in code where the process's command line, or an activation's
// arguments, goes anywhere but to one of the consumers above.
func authLinkRawCommandLineUses(code string) []string {
	var problems []string
	for _, location := range authLinkCommandLineSource.FindAllStringIndex(code, -1) {
		before := strings.TrimRight(code[:location[0]], " \t\r\n")
		callee := ""
		if strings.HasSuffix(before, "(") {
			if match := regexp.MustCompile(`([A-Za-z_]\w*)\s*$`).FindStringSubmatch(before[:len(before)-1]); match != nil {
				callee = match[1]
			}
		}
		if !authLinkCommandLineConsumers[callee] {
			problems = append(problems, "line "+strconv.Itoa(authLinkLine(code, location[0]))+": "+
				strings.TrimSpace(code[location[0]:location[1]])+" goes to "+strconv.Quote(callee))
		}
	}
	return problems
}

// The process's command line never reaches a log: a protocol launch puts the
// whole link on it, and the startup diagnostics (urnetwork-app.log, and
// --diagnose) used to print it as it was. The diagnostics line prints
// authlink::RedactCommandLine of it, and nothing else in the sources hands the
// raw line, or an activation's arguments, to anything that could log it.
func TestCommandLineIsNeverLoggedRaw(t *testing.T) {
	for name, code := range authLinkSourceFiles(t) {
		for _, problem := range authLinkRawCommandLineUses(code) {
			t.Errorf("%s %s: the raw command line may go only to %s", name, problem,
				"HasArgument, DeepLinkFromCommandLine, CommandLineToArgvW or RedactCommandLine")
		}
	}

	diagnostics := authLinkSourceFiles(t)["App/Startup.cpp"]
	collect := DefinitionBody(t, "Startup.cpp", diagnostics, "std::vector<std::wstring> CollectDiagnostics() {")
	ProvideRequire(t, "CollectDiagnostics", collect,
		`std::format(L"  command line     : {}",`, "authlink::RedactCommandLine(::GetCommandLineW())")

	// the router cuts the link out with the parser's own finder, which ignores the case of the scheme
	controller := authLinkSourceFiles(t)["App/AppController.cpp"]
	ProvideRequire(t, "DeepLinkFromCommandLine", DefinitionBody(t, "AppController.cpp", controller, "std::wstring DeepLinkFromCommandLine(std::wstring_view commandLine) {"),
		"return std::wstring(authlink::LinkInCommandLine(commandLine));")

	// the check itself: it flags the line that was there, and passes the ones that are
	for _, bad := range []string{
		`lines.push_back(std::format(L"  command line     : {}", ::GetCommandLineW()));`,
		`const std::wstring line = ::GetCommandLineW();`,
		`LogInfo("launched with {}", Narrow(launchArgs.Arguments()));`,
	} {
		if len(authLinkRawCommandLineUses(bad)) != 1 {
			t.Errorf("the check does not flag %q", bad)
		}
	}
	for _, good := range []string{
		`lines.push_back(std::format(L"{}", authlink::RedactCommandLine(::GetCommandLineW())));`,
		`return instance::HasArgument(::GetCommandLineW(), instance::kAutostartArgument);`,
		`wchar_t** argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);`,
		`return Narrow(DeepLinkFromCommandLine(launchArgs.Arguments()));`,
	} {
		if problems := authLinkRawCommandLineUses(good); len(problems) != 0 {
			t.Errorf("the check flags %q: %v", good, problems)
		}
	}
}

// What a log call, a debugger line or the wallet bridge's error callbacks may not be given.
// A value that came from a link is a secret until the sign-in it answers consumes it, and the
// url, the Return, a key of an attempt and the link's query identify one. The Solana error
// callback is given the bridge page's own English (pageText) next to the message the person
// sees: SdkHost logs it as one bounded line only when a Solana flow takes the answer, as the
// sso callback logs its error's code once it matched (solana_wallet_test.go, log_text_test.go).
var authLinkLogSink = regexp.MustCompile(`\b(?:Log(?:Info|Warn|Error|Debug)|OutputDebugString[AW]?|on_error|on_solana_error)\s*\(`)

// Names that hold a link, or a value taken from one, wherever they stand alone.
var authLinkSecretNames = map[string]bool{
	"url": true, "uri": true, "deepLink": true, "link": true, "code": true, "state": true, "data": true,
	"epk": true, "nonce": true, "publicKey": true, "secretKey": true, "byJwt": true, "authCode": true,
}

// Names that hold a link's text only in the file of the host they belong to: the query of a wallet
// bridge's return. (SdkHost has a `query` of its own, a search of locations.)
var authLinkFileSecretNames = map[string][]string{
	"App/WalletConnect.cpp": {"query", "params"},
}

// A member of an object that holds a link, a key of an attempt or a launch request. The member of
// anything else (a tunnel's `status.state`) is not what this guards.
var authLinkSecretMember = regexp.MustCompile(
	`\b(?:link|request|view|keys|params|pair|answer|attempt|opened|launch)\s*(?:\.|->)\s*` +
		`(?:state|code|data|epk|nonce|publicKey|secretKey|deepLink)\b`)

// The arguments of the call whose '(' is at open, split at the commas of its own
// level; string and character literals are one piece.
func authLinkCallArguments(code string, open int) []string {
	var arguments []string
	depth, start := 0, open+1
	for at := open; at < len(code); at++ {
		switch character := code[at]; {
		case character == '"' || character == '\'':
			for at++; at < len(code) && code[at] != character && code[at] != '\n'; at++ {
				if code[at] == '\\' {
					at++
				}
			}
		case character == '(' || character == '[' || character == '{':
			depth++
		case character == ')' || character == ']' || character == '}':
			depth--
			if depth == 0 {
				return append(arguments, code[start:at])
			}
		case character == ',' && depth == 1:
			arguments = append(arguments, code[start:at])
			start = at + 1
		}
	}
	return append(arguments, code[start:])
}

var (
	authLinkStringLiteral = regexp.MustCompile(`L?"(?:\\.|[^"\\\n])*"`)
	authLinkIdentifier    = regexp.MustCompile(`[A-Za-z_]\w*`)
)

// The secrets in one argument (its string literals blanked): a link-bearing name standing alone, or
// a member that is one of a link-bearing object. A name that is called (e.code()) is a function,
// a name or a member after '.', '->' or '::' belongs to something else, and the length of a secret
// (url.size()) is not the secret.
func authLinkArgumentLeaks(argument string, extra ...string) []string {
	var leaks []string
	secretNames := authLinkSecretNames
	if len(extra) > 0 {
		secretNames = map[string]bool{}
		for name := range authLinkSecretNames {
			secretNames[name] = true
		}
		for _, name := range extra {
			secretNames[name] = true
		}
	}
	for _, member := range authLinkSecretMember.FindAllString(argument, -1) {
		leaks = append(leaks, strings.Join(strings.Fields(member), ""))
	}
	for _, location := range authLinkIdentifier.FindAllStringIndex(argument, -1) {
		name := argument[location[0]:location[1]]
		if !secretNames[name] {
			continue
		}
		before := strings.TrimRight(argument[:location[0]], " \t\r\n")
		if strings.HasSuffix(before, ".") || strings.HasSuffix(before, "->") || strings.HasSuffix(before, "::") {
			continue
		}
		after := strings.TrimLeft(argument[location[1]:], " \t\r\n")
		if strings.HasPrefix(after, "(") {
			continue
		}
		if member := regexp.MustCompile(`^(?:\.|->)\s*(\w+)`).FindStringSubmatch(after); member != nil {
			switch member[1] {
			case "size", "length", "empty":
				continue
			}
		}
		leaks = append(leaks, name)
	}
	return leaks
}

// The sinks in code that are given a secret: after the format string for a log call, in any
// argument for the others.
func authLinkLogLeaks(code string, extra ...string) []string {
	var leaks []string
	for _, location := range authLinkLogSink.FindAllStringIndex(code, -1) {
		arguments := authLinkCallArguments(code, location[1]-1)
		if strings.HasPrefix(code[location[0]:], "Log") && len(arguments) > 0 {
			arguments = arguments[1:]
		}
		for _, argument := range arguments {
			for _, leak := range authLinkArgumentLeaks(authLinkStringLiteral.ReplaceAllString(argument, `""`), extra...) {
				leaks = append(leaks, "line "+strconv.Itoa(authLinkLine(code, location[0]))+" passes "+leak)
			}
		}
	}
	return leaks
}

// The files that receive, route, hand over or open a link, or hold a code the person pasted, log
// only closed words: the controller, the launch, the sdk host, the wallet bridges, the registrar,
// the login page and the browser sign-in sheet.
func TestNoLogCallReceivesALinkOrASecret(t *testing.T) {
	files := authLinkSourceFiles(t)
	checked := 0
	for _, name := range []string{
		"App/AppController.cpp", "App/main.cpp", "App/SingleInstance.cpp", "App/Startup.cpp", "App/WalletConnect.cpp",
		"App/LoginPage.cpp", "App/SdkHost.cpp", "App/ProtocolHandler.cpp", "App/BrowserSignInSheet.cpp",
	} {
		code, ok := files[name]
		if !ok {
			t.Errorf("%s was not found: it is one of the files that must log closed words only", name)
			continue
		}
		checked++
		for _, leak := range authLinkLogLeaks(code, authLinkFileSecretNames[name]...) {
			t.Errorf("%s %s: a link and the values in it are secrets; log a closed word instead", name, leak)
		}
	}
	if checked < 9 {
		t.Fatalf("only %d of the link-handling sources were found; update this contract", checked)
	}

	// the check itself
	for _, bad := range []string{
		`LogInfo("app: deep link {}", url);`,
		"LogWarn(\"app: {}\",\n         request.deepLink);",
		`LogInfo("x {} {}", ToString(verdict), link.state);`,
		`urnw::LogError("x {}", Narrow(code));`,
		`LogDebug("sealed {}", view.publicKey);`,
		`LogWarn("keys {}", keys->secretKey);`,
		`OutputDebugStringA(url.c_str());`,
		`on_error(err + url);`,
	} {
		if len(authLinkLogLeaks(bad)) == 0 {
			t.Errorf("the check does not flag %q", bad)
		}
	}
	for _, bad := range []string{
		`LogInfo("q {}", Narrow(query));`,
		`if (on_error) on_error("failed: " + query);`,
		`LogWarn("p {}", params["data"]);`,
		// the page's code or text reaches neither error callback: the sdk reads the code, and
		// the text goes only to the Solana callback, held in a name of its own
		`on_error(LocalizedBridgeError(p, params["errorCode"], pageText));`,
		`on_solana_error(std::move(message), params["errorMessage"]);`,
	} {
		if len(authLinkLogLeaks(bad, authLinkFileSecretNames["App/WalletConnect.cpp"]...)) == 0 {
			t.Errorf("the check does not flag %q in the wallet bridge's file", bad)
		}
	}
	if len(authLinkLogLeaks(`LogWarn("search {}", query);`)) != 0 {
		t.Error("the check flags a `query` in a file whose query is not a link's")
	}
	for _, good := range []string{
		`LogInfo("protocol: a browser launch of urnetwork:// {} this exe", ours ? "starts" : "does not start");`,
		`LogInfo("the code and the url are never logged");`,
		`LogError("x: {} (0x{:08x})", Narrow(std::wstring{e.message()}), static_cast<uint32_t>(e.code()));`,
		`LogWarn("startup: {}", Narrow(line));`,
		`LogInfo("tunnel {}", status.state);`,
		`LogInfo("a {} b {}", data.size(), url.length());`,
		`LogInfo("app: launch{}: {}", request.autostart ? " (autostart)" : "", instance::ToString(action));`,
		`on_error("failed to derive shared secret");`,
		`on_solana_error(std::move(message), pageText);`,
		`LogWarn("browser sign-in sheet: the browser could not be opened");`,
	} {
		if leaks := authLinkLogLeaks(good); len(leaks) != 0 {
			t.Errorf("the check flags %q: %v", good, leaks)
		}
	}
}

// Where a percent-decoder or a query parser may be, and why: each of these decodes
// the links of its own host. UrlQuery.h's decoder keeps malformed escapes, turns
// '+' into a space and lets the last duplicate win, and the hand-rolled one
// AppController.cpp once had took the first duplicate, decoded %00 and read a code
// out of any urnetwork://auth link to sign in with it. No source reads the auth
// host at all: nothing answers there since the browser approval was removed.
var authLinkDecoders = map[string]string{
	"App/UrlQuery.h":          "the shared decoder of the wallet bridges and the pay hand-back",
	"App/WalletConnect.cpp":   "the wallet bridges' returns",
	"App/BalanceSheets.cpp":   "the pay hand-back",
	"App/MainWindow.xaml.cpp": "the campaign emails' links (HandleOnboardingLink)",
}

var authLinkDecoderUse = regexp.MustCompile(`\bhexv\b|\bPercentDecode\s*\(|\bParseQueryString\s*\(|\bParseUrlQuery\s*\(|WwwFormUrlDecoder|\bQueryParsed\b|\bUrlUnescape`)

func TestNoSourceDecodesDeepLinkValuesOutsideTheirHosts(t *testing.T) {
	files := authLinkSourceFiles(t)
	names := make([]string, 0, len(files))
	for name := range files {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		code := files[name]
		if _, allowed := authLinkDecoders[name]; !allowed && authLinkDecoderUse.MatchString(code) {
			t.Errorf("%s decodes link values itself (%s): add a file here only for the links of its own host",
				name, authLinkDecoderUse.FindString(code))
		}
		if strings.Contains(code, "urnetwork://auth") {
			t.Errorf("%s names the urnetwork://auth host: nothing answers there, and a link there must not be read for a code", name)
		}
	}
	controller := files["App/AppController.cpp"]
	if authLinkDecoderUse.MatchString(controller) || strings.Contains(controller, "'%'") {
		t.Error("AppController.cpp decodes link values: the router hands each link to its host and reads nothing out of it")
	}
	// nor does AuthLink.h: it finds and redacts links, and decodes nothing
	if links := files["App/AuthLink.h"]; authLinkDecoderUse.MatchString(links) {
		t.Error("AuthLink.h decodes link values: it finds and redacts links, and reads nothing out of one")
	}

	// the check itself: it flags the decoder this replaced
	removed := `std::string DeepLinkQueryParam(const std::string& url, std::string_view name) {
  auto hexv = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    return -1;
  };
  if (value[k] == '%' && k + 2 < value.size()) {}
}`
	if !authLinkDecoderUse.MatchString(removed) {
		t.Error("the check does not flag the hand-rolled decoder that AppController.cpp used to have")
	}
}

// AuthLink.h is a header of the App project, and the project lists the headers
// it owns.
func TestAuthLinkHeaderIsListedInTheProject(t *testing.T) {
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="AuthLink.h" />`) {
		t.Error("App.vcxproj does not list AuthLink.h")
	}
}

// Exporting the log copies it, and a build before the redaction wrote the whole command line of
// every protocol launch to it, which carries a sign-in return (an Apple identity token).
// The copy is made line by line through authlink::RedactLogText (LogExport.h, run by log_export_test.go
// against real files), and the log itself is not touched: nothing in the export opens it for writing,
// removes it or copies it as it is, and saving over the log itself is refused before anything is opened
// for writing (the picker suggests the log's own name, and a file opened to be written is emptied first).
func TestExportedLogsHaveNoLinks(t *testing.T) {
	settings := StripComments(Lf(ReadAppSource(t, "SettingsPage.cpp")))
	save := DefinitionBody(t, "SettingsPage.cpp", settings, "winrt::fire_and_forget SettingsPage::SaveLogsToFile() {")
	signOutRequireInOrder(t, "SettingsPage::SaveLogsToFile", save,
		regexp.QuoteMeta("PickSaveFileAsync()"),
		regexp.QuoteMeta("self = nullptr;"),
		regexp.QuoteMeta("co_await winrt::resume_background();"),
		regexp.QuoteMeta("saved = logexport::CopyMasked(source, destination,"),
		regexp.QuoteMeta("[](const std::string& text) { return urnet::maskLogText(text); });"),
		regexp.QuoteMeta("queue.TryEnqueue([weak, saved] {"),
		regexp.QuoteMeta(`Loc(saved ? "save_logs" : "something_went_wrong")`))
	quitForbid(t, "SettingsPage::SaveLogsToFile", save, "the exported log is the redacted copy, and a copy that was refused is not reported as saved",
		"copy_file(", "std::ofstream", "std::ifstream")
	ProvideRequire(t, "SettingsPage.cpp", settings, `#include "LogExport.h"`)
	// the function that copies lives in the header, where its spec can run it; it is not written a second time here
	if strings.Contains(settings, "CopyLogWithoutLinks") || strings.Contains(settings, "std::ofstream") {
		t.Error("SettingsPage.cpp copies the log itself: the copy is logexport::CopyMasked (LogExport.h), whose spec writes real files")
	}
	// the log is exported nowhere else as it is
	for name, code := range authLinkSourceFiles(t) {
		if name != "App/SettingsPage.cpp" && strings.Contains(code, "LogFilePath()") && strings.Contains(code, "copy_file(") {
			t.Errorf("%s copies the log file: an export goes through logexport::CopyMasked", name)
		}
		if name != "App/SettingsPage.cpp" && name != "App/LogExport.h" && strings.Contains(code, "CopyMasked(") {
			t.Errorf("%s calls CopyMasked: Export logs (SettingsPage) is the one export", name)
		}
	}
}

// The wallet bridge's returns carry the wallet's key, a nonce and a box, off a link that any
// program can fire at the app. The SDK's crypto throws
// (urnet::Error) for a key or a nonce of the wrong length and for a failed decryption, and the
// handlers run on the UI thread under ServeLaunch, which catches nothing: every call sits in a try
// that catches std::exception, so a malformed link is an error message and not the end of the app.
func TestAuthLinkWalletBridgeFailuresStayInsideTheHandler(t *testing.T) {
	files := authLinkSourceFiles(t)
	// the file that calls them has to be found calling them; no other file may call one unguarded
	mustCall := map[string]bool{"App/WalletConnect.cpp": true}
	for name, code := range files {
		if problems := authLinkUnguardedThrowers(t, code, mustCall[name]); len(problems) != 0 {
			t.Errorf("%s: %s", name, strings.Join(problems, "; "))
		}
	}
	// the router never opens a box: the wallet bridge that the link answers does
	if controller := files["App/AppController.cpp"]; strings.Contains(controller, "urnet::decryptData(") || strings.Contains(controller, "urnet::generateSharedSecret(") {
		t.Error("AppController.cpp opens a box itself: the wallet bridge (WalletConnect.cpp) is the one place that does")
	}
	// the wallet bridges decrypt through TryDecrypt, and a decryption that failed (an empty answer, or none) is an error and not
	// a document: without the check the handler reads the beginning of a vector that is not there, which is the crash a
	// malformed link used to be able to cause.
	wallet := files["App/WalletConnect.cpp"]
	for handler, failure := range map[string]string{
		"void WalletConnect::HandleConnect(":     "failed to decrypt wallet connection",
		"void WalletConnect::HandleSignMessage(": "failed to decrypt wallet signature",
	} {
		body := DefinitionBody(t, "WalletConnect.cpp", wallet, handler)
		guard := `const auto decrypted = TryDecrypt\(params\["data"\], params\["nonce"\], \*sharedB58\);\s*` +
			`if \(!decrypted \|\| decrypted->empty\(\)\) \{\s*FailSolana\(p, urnet::SolanaWalletFailureSourceApp, urnet::SolanaWalletFailureWallet,\s*"` +
			regexp.QuoteMeta(failure) + `"\);\s*return;\s*\}`
		signOutRequireInOrder(t, handler, body, guard, regexp.QuoteMeta("decrypted->begin()"))
		if strings.Contains(body, "urnet::decryptData(") {
			t.Errorf("%s decrypts without TryDecrypt, which catches what the SDK throws", handler)
		}
	}
	if !strings.Contains(DefinitionBody(t, "WalletConnect.cpp", wallet, "std::optional<std::string> WalletConnect::SharedSecretBase58() const {"), "catch (const std::exception&)") {
		t.Error("SharedSecretBase58 no longer catches what generateSharedSecret throws for a key of the wrong length")
	}

	// the check itself
	unguarded := "void F() {\n  auto d = urnet::decryptData(a, b, c);\n  g(d);\n}\n"
	if len(authLinkUnguardedThrowers(t, unguarded, true)) != 1 {
		t.Error("the check does not flag a decryptData call outside a try")
	}
	guarded := "void F() {\n  try {\n    auto d = urnet::decryptData(a, b, c);\n  } catch (const std::exception&) {\n    return;\n  }\n}\n"
	if problems := authLinkUnguardedThrowers(t, guarded, true); len(problems) != 0 {
		t.Errorf("the check flags a decryptData call inside a try: %v", problems)
	}
	wrongCatch := "void F() {\n  try {\n    auto d = urnet::decryptData(a, b, c);\n  } catch (const nlohmann::json::exception&) {\n  }\n}\n"
	if len(authLinkUnguardedThrowers(t, wrongCatch, true)) != 1 {
		t.Error("the check passes a decryptData call whose try catches something else")
	}
	nested := "void F() {\n  try {\n    if (x) {\n      auto d = urnet::generateSharedSecret(a, b);\n    }\n  } catch (const std::exception&) {\n  }\n}\n"
	if len(authLinkUnguardedThrowers(t, nested, true)) != 1 {
		t.Error("the check passes a call that sits in a block of its own inside the try")
	}
}

// The SDK calls that throw urnet::Error, in code, that are not the whole of a try
// block catching std::exception. `mustFind` makes a file with none an error.
func authLinkUnguardedThrowers(t *testing.T, code string, mustFind bool) []string {
	t.Helper()
	blanked := []byte(code)
	for i := 0; i < len(blanked); i++ {
		if blanked[i] != '"' {
			continue
		}
		for i++; i < len(blanked) && blanked[i] != '"' && blanked[i] != '\n'; i++ {
			if blanked[i] == '\\' && i+1 < len(blanked) {
				blanked[i] = ' '
				i++
			}
			blanked[i] = ' '
		}
	}
	text := string(blanked)
	var problems []string
	found := 0
	for _, call := range []string{"urnet::decryptData(", "urnet::generateSharedSecret("} {
		for from := 0; ; {
			at := strings.Index(text[from:], call)
			if at < 0 {
				break
			}
			at += from
			from = at + len(call)
			found++
			start, depth := -1, 0
			for i := at; i >= 0 && start < 0; i-- {
				switch text[i] {
				case '}':
					depth++
				case '{':
					if depth == 0 {
						start = i
					} else {
						depth--
					}
				}
			}
			guarded := false
			if start >= 0 && strings.HasSuffix(strings.TrimRight(text[:start], " \t\r\n"), "try") {
				depth = 0
				for i := start; i < len(text) && !guarded; i++ {
					switch text[i] {
					case '{':
						depth++
					case '}':
						depth--
						if depth == 0 {
							guarded = strings.HasPrefix(strings.TrimLeft(text[i+1:], " \t\r\n"), "catch (const std::exception&")
							i = len(text)
						}
					}
				}
			}
			if !guarded {
				problems = append(problems, strings.TrimSuffix(call, "(")+" on line "+strconv.Itoa(authLinkLine(text, at))+" is not inside a try that catches std::exception")
			}
		}
	}
	if found == 0 && mustFind {
		t.Fatal("no SDK crypto call found; update this contract")
	}
	return problems
}
