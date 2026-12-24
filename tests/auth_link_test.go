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

// The urnetwork:// links on a command line and in the log (App/AuthLink.h) as a
// C++ spec: where a command line holds a link, whatever the case of its scheme,
// and what the log gets instead of a link. Each negative control puts one defect
// back into a copy of the header and requires the spec to fail naming it. How the
// app uses the header is in auth_link_wiring_test.go.

// Compile the spec (app/tools/auth-link-tests.cpp) against App/AuthLink.h.
// `mutate`, when set, rewrites a copy of the header for a negative control.
func authLinkTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("auth link tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "AuthLink.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := Lf(string(source))
	if mutate != nil {
		content = mutate(content)
		if content == Lf(string(source)) {
			t.Fatal("negative control did not change the production AuthLink.h")
		}
	}
	includeDir := t.TempDir()
	if err := os.WriteFile(filepath.Join(includeDir, "AuthLink.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "auth-link-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		filepath.Join(root, "app", "tools", "auth-link-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build auth link tests: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: where a command line holds a link, whatever the case of its
// scheme; and the redaction of a url, of a command line and of logged text, which
// leaves the scheme, the host and a length, and takes a redaction it made for its
// own.
func TestAuthLinkFindingAndRedaction(t *testing.T) {
	t.Parallel()
	program := authLinkTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("auth link: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The header stays pure: the shared Go test compiles it with any C++20 compiler
// and the app includes it from the pch'd sources and from Startup.cpp, so it
// takes nothing from Windows, WinRT, the sdk or <format>.
func TestAuthLinkHeaderIsPlainStandardCpp(t *testing.T) {
	source := Lf(ReadAppSource(t, "AuthLink.h"))
	allowed := map[string]bool{"<cstddef>": true, "<string>": true, "<string_view>": true}
	includes := regexp.MustCompile(`(?m)^[ \t]*#[ \t]*include[ \t]*([<"][^>"]+[>"])`).FindAllStringSubmatch(source, -1)
	if len(includes) == 0 {
		t.Fatal("AuthLink.h includes nothing; it needs the standard string types")
	}
	for _, include := range includes {
		if !allowed[include[1]] {
			t.Errorf("AuthLink.h includes %s: only %s are allowed, so the header runs on any host", include[1], "<cstddef>, <string> and <string_view>")
		}
	}
	code := StripComments(source)
	for _, forbidden := range []string{"winrt::", "windows.h", "urnet::", "urnetwork_sdk", "std::format", "LogInfo", "LogWarn", "LogError", "LogDebug"} {
		if strings.Contains(code, forbidden) {
			t.Errorf("AuthLink.h mentions %q: the header is pure, and nothing in it may log", forbidden)
		}
	}
}

// The header finds a link and redacts it, and reads no value out of one. A parser,
// a decoder or a code reader coming back is a regression to the stateless reader
// that signed in with a code out of any urnetwork://auth link it was given, which the
// browser approval replaced and which went with it (owner, 2026-12-09).
func TestAuthLinkReadsNoValueOutOfALink(t *testing.T) {
	code := StripComments(Lf(ReadAppSource(t, "AuthLink.h")))
	for _, gone := range []string{
		"Parse(", "struct Return", "Kind::", "Reject::", "IsAuthHost(", "kAuthPrefix", "kApprovalV1", "StrictDecode",
		"PercentDecode", "Hex(", "IsAuthCode", "out.code", "std::string code;",
	} {
		if strings.Contains(code, gone) {
			t.Errorf("AuthLink.h has %q: it finds and redacts links, and reads nothing out of one", gone)
		}
	}
	for _, kept := range []string{
		"inline std::wstring_view LinkInCommandLine(std::wstring_view line) {",
		"inline std::string RedactUrl(std::string_view url) {",
		"inline std::wstring RedactCommandLine(std::wstring_view line) {",
		"inline std::string RedactLogText(std::string_view text) {",
	} {
		if !strings.Contains(code, kept) {
			t.Errorf("AuthLink.h is missing %q", kept)
		}
	}
}

// Run the spec against a rewritten copy of the header and require that it
// fails, naming want.
func requireAuthLinkFailure(t *testing.T, mutate func(string) string, want string) {
	t.Helper()
	program := authLinkTestProgram(t, mutate)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// The source with the one occurrence of old replaced; a control whose text no
// longer matches fails rather than passing vacuously.
func authLinkReplace(t *testing.T, source, old, replacement string) string {
	t.Helper()
	if strings.Count(source, old) != 1 {
		t.Fatalf("negative control expects exactly one %q in AuthLink.h", old)
	}
	return strings.Replace(source, old, replacement, 1)
}

// Each defect below is one a hand-written finder or redactor of a link tends to
// have. Put it back, and the spec must fail naming the check it breaks.
func TestAuthLinkSpecDetectsEachDefectPutBack(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name string
		old  string
		new  string
		want string
	}{
		{
			// the log's search stops looking at the case of the scheme
			name: "the log's search compares the case of the scheme",
			old:  "constexpr char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }",
			new:  "constexpr char Lower(char c) { return c; }",
			want: "log text: a mixed-case link, and what follows it",
		},
		{
			name: "the redaction echoes the link",
			old:  `out.append("[redacted ");`,
			new:  `out.append(url); out.append("[redacted ");`,
			want: "no value survives",
		},
		{
			name: "the redaction echoes a userinfo token as the host",
			old:  "const bool plainStop = stop == std::string_view::npos || url[stop] == '/' || url[stop] == '?' || url[stop] == '#';",
			new:  "const bool plainStop = true;",
			want: "a userinfo token never survives either",
		},
		{
			name: "the redaction looks for a lowercase scheme only",
			old:  "return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;",
			new:  "return c;",
			want: "the scheme is matched whatever its case",
		},
		{
			// the redaction waits for the slashes, so urnetwork:auth?... is logged as it is
			name: "the redaction knows only the form with the slashes",
			old:  `RedactLinks<wchar_t>(line, L"urnetwork:",`,
			new:  `RedactLinks<wchar_t>(line, L"urnetwork://",`,
			want: "urnetwork:auth?... leaves no value",
		},
		{
			// the search of a command line is case-sensitive, so a variant spelling is no link
			name: "a command line is searched for the lowercase scheme only",
			old:  `const std::size_t begin = detail::FindSchemeIgnoringCase<wchar_t>(line, L"urnetwork://", 0);`,
			new:  `const std::size_t begin = line.find(L"urnetwork://");`,
			want: "command line: an upper-case scheme is a link",
		},
		{
			// the line break after a logged link is taken for part of it
			name: "a logged link runs on past the end of its line",
			old:  `return detail::RedactLinks<char>(text, "urnetwork:", " \t\"\r\n");`,
			new:  `return detail::RedactLinks<char>(text, "urnetwork:", " \t\"");`,
			want: "a link ends at the end of its line (CRLF)",
		},
		{
			// the exported log is copied as it is
			name: "the redaction of a log changes nothing",
			old:  `return detail::RedactLinks<char>(text, "urnetwork:", " \t\"\r\n");`,
			new:  `return std::string(text);`,
			want: "log text: no value survives",
		},
		{
			// the link is not cut at the quote the shell put round it
			name: "a link runs on past its quote",
			old:  `detail::LinkEnd<wchar_t>(line, begin, L" \t\"")`,
			new:  `detail::LinkEnd<wchar_t>(line, begin, L" \t")`,
			want: "a quoted link, without its quotes",
		},
		{
			// Export logs runs the redaction over a log that already holds redacted lines: they are copied as they are
			name: "a link that was redacted at the source is redacted again",
			old:  `if (IsRedactedAlready(narrow, AsciiOnly<Char>(text.substr(end, 40)))) {`,
			new:  `if (false) {`,
			want: "again: a line redacted at the source is exported as it is",
		},
		{
			// only the exact text RedactUrl writes is taken for its own work: a link with a query that has such words after it is not
			name: "a link followed by the words of a redaction is taken for a redacted one",
			old:  `if (host != "*" && !IsPlainToken(host, 32)) return false;`,
			new:  `(void)host;`,
			want: "again: a link with its query, followed by such words, is still reduced",
		},
		{
			// the search of a command line compares every letter of the scheme, the first included
			name: "the comparison of the scheme skips its first letter",
			old:  "  for (std::size_t i = 0; i < text.size(); ++i) {\n    if (Lower(text[i]) != lower[i]) return false;",
			new:  "  for (std::size_t i = 1; i < text.size(); ++i) {\n    if (Lower(text[i]) != lower[i]) return false;",
			want: "edges: a scheme that differs in its first letter only is no link in a command line, and is left as it is",
		},
		{
			name: "a host of thirty-two letters is not echoed",
			old:  "if (plainStop && detail::IsPlainToken(host, 32)) {",
			new:  "if (plainStop && detail::IsPlainToken(host, 31)) {",
			want: "edges: a host of thirty-two letters is echoed",
		},
		{
			name: "a scheme of one letter is not echoed",
			old:  "schemeEnd > 0 && detail::IsPlainToken(url.substr(0, schemeEnd), 16)",
			new:  "schemeEnd > 1 && detail::IsPlainToken(url.substr(0, schemeEnd), 16)",
			want: "edges: a scheme of one letter is echoed",
		},
		{
			name: "a host that a '#' ends is not echoed",
			old:  "url[stop] == '?' || url[stop] == '#';",
			new:  "url[stop] == '?';",
			want: "edges: a host that a '#' ends is echoed",
		},
		{
			name: "words with a host of thirty-three letters are taken for a redaction",
			old:  `if (host != "*" && !IsPlainToken(host, 32)) return false;`,
			new:  `if (host != "*" && !IsPlainToken(host, 33)) return false;`,
			want: "edges: words after a host of thirty-three letters are no redaction of ours",
		},
		{
			name: "words with no length at all are taken for a redaction",
			old:  "return at > digits && after.substr(at, kAfter.size()) == kAfter;",
			new:  "return at >= digits && after.substr(at, kAfter.size()) == kAfter;",
			want: "edges: '' is no length",
		},
		{
			name: "the window after a link is wider than the words it holds",
			old:  "AsciiOnly<Char>(text.substr(end, 40))",
			new:  "AsciiOnly<Char>(text.substr(end, 41))",
			want: "edges: the window after a link holds twenty-two digits, and no more",
		},
		{
			// the scheme of a redaction it wrote is a plain token: a link whose scheme holds a colon is none of ours
			name: "words after a link whose scheme is not a plain token are taken for a redaction",
			old:  "if (schemeEnd == std::string_view::npos || schemeEnd == 0 || !IsPlainToken(link.substr(0, schemeEnd), 16)) return false;",
			new:  "if (schemeEnd == std::string_view::npos || schemeEnd == 0) return false;",
			want: "again: a scheme RedactUrl would not echo is not one it wrote",
		},
		{
			// and its words are exactly " [redacted ", a length and " chars]": any eleven characters in the first place do not make a redaction
			name: "any eleven characters are taken for the words that open a redaction",
			old:  "  if (after.substr(0, kBefore.size()) != kBefore) return false;\n",
			new:  "",
			want: "again: words with place 10 of ' [redacted ' off are no redaction of ours",
		},
		{
			name: "the words that open a redaction are compared without their last character",
			old:  "if (after.substr(0, kBefore.size()) != kBefore) return false;",
			new:  "if (after.substr(0, kBefore.size() - 1) != kBefore.substr(0, kBefore.size() - 1)) return false;",
			want: "again: words with place 10 of ' [redacted ' off are no redaction of ours",
		},
		{
			name: "the words that close a redaction are compared without their last character",
			old:  "return at > digits && after.substr(at, kAfter.size()) == kAfter;",
			new:  "return at > digits && after.substr(at, kAfter.size() - 1) == kAfter.substr(0, kAfter.size() - 1);",
			want: "again: words with place 6 of ' chars]' off are no redaction of ours",
		},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			t.Parallel()
			requireAuthLinkFailure(t, func(source string) string {
				return authLinkReplace(t, source, c.old, c.new)
			}, c.want)
		})
	}
}
