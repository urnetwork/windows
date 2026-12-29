// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Compile and execute the portable spec of what the log keeps of a text the app did
// not write (App/LogText.h, app/tools/log-text-tests.cpp).
func TestLogText(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("log text tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "log-text-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "log-text-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build log text tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("log text: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="LogText.h" />`) {
		t.Error("App.vcxproj does not list LogText.h")
	}
}

var logTextCall = regexp.MustCompile(`\bLog(?:Info|Warn|Error|Debug)\(`)

// What may stand beside such a text: the shortened one, a code, and the choice
// between a text and none. An exception's what() and a window error's message are
// not the sdk's answer.
var logTextLetBy = []*regexp.Regexp{
	regexp.MustCompile(`\b(?:result->)?error->code\.value_or\(std::string\(\)\)`),
	regexp.MustCompile(`\be\.(?:message|what)\(\)`),
	regexp.MustCompile(`\berr \? `),
}

// A text of the sdk's, a server's or a wallet's, by the names its variables have.
var logTextRaw = regexp.MustCompile(`\b(?:err|error|message|pageText)\b`)

// The log calls of code that are given such a text as it came.
func logTextRawCalls(code string) []string {
	calls := []string{}
	for _, location := range logTextCall.FindAllStringIndex(code, -1) {
		arguments := authLinkCallArguments(code, location[1]-1)
		for _, argument := range arguments[1:] {
			rest := authLinkStringLiteral.ReplaceAllString(strings.Join(strings.Fields(argument), " "), `""`)
			for {
				before, helper, found := strings.Cut(rest, "urnw::LogText(")
				if !found {
					break
				}
				inside := strings.Join(authLinkCallArguments("("+helper, 0), ",")
				rest = before + helper[len(inside)+1:]
			}
			for _, letBy := range logTextLetBy {
				rest = letBy.ReplaceAllString(rest, "")
			}
			if logTextRaw.MatchString(rest) {
				calls = append(calls, strings.TrimSpace(arguments[0])+" is given "+strings.TrimSpace(argument))
			}
		}
	}
	return calls
}

// The earnings page asks for, connects and claims to a wallet: no log line of it
// writes a text of the sdk's, a server's or a wallet's as it came. A sign-in
// provider's error is logged as its code.
func TestLogKeepsNoAccountValue(t *testing.T) {
	page := StripComments(Lf(ReadAppSource(t, "WalletPage.cpp")))
	if count := len(logTextCall.FindAllString(page, -1)); count < 50 {
		t.Fatalf("only %d log calls were read in WalletPage.cpp", count)
	}
	for _, call := range logTextRawCalls(page) {
		t.Error("WalletPage.cpp: ", call)
	}
	host := StripComments(Lf(ReadAppSource(t, "SdkHost.cpp")))
	if count := strings.Count(host, `error.empty() ? "" : "; it carried an error: " + LogCode(error));`); count != 1 {
		t.Errorf("SdkHost.cpp logs the code of a sign-in provider's error %d times, want once", count)
	}
}

// The reading above finds a raw text, and lets a shortened one and a code by.
func TestLogKeepsNoAccountValueReadsTheCalls(t *testing.T) {
	for _, raw := range []string{
		`urnw::LogError("a: {}", error);`,
		`urnw::LogError("a: {} {}", code, error);`,
		`urnw::LogWarn("a: {}", *err);`,
		`urnw::LogError("a{}", err ? (": " + *err) : std::string());`,
		"urnw::LogError(\"a {}: {}\", epoch,\n               message);",
		`urnw::LogError("a: {} {}", error->code.value_or(std::string()), error->message);`,
		`urnw::LogWarn("a: {}", result->error->message);`,
		`urnw::LogWarn("a: {}", status.error);`,
		`urnw::LogWarn("a: {} {}", urnw::LogText(error), message);`,
	} {
		if calls := logTextRawCalls(raw); len(calls) != 1 {
			t.Errorf("%s: %q, want one", raw, calls)
		}
	}
	for _, letBy := range []string{
		`urnw::LogError("a: {}", urnw::LogText(error));`,
		`urnw::LogError("a: {} {}", error->code.value_or(std::string()), urnw::LogText(error->message));`,
		`urnw::LogError("a{}", err ? (": " + urnw::LogText(*err)) : std::string());`,
		`urnw::LogError("a: {}", urnw::LogText(err ? *err : std::string("no result")));`,
		`urnw::LogError("the error message: {}", e.what());`,
		`urnw::LogError("a: {}", urnw::Narrow(std::wstring{e.message()}));`,
		`urnw::LogInfo("a {}", count);`,
	} {
		if calls := logTextRawCalls(letBy); len(calls) != 0 {
			t.Errorf("%s: %q, want none", letBy, calls)
		}
	}
}
