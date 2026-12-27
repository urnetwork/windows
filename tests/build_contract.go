// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"strings"
	"testing"
)

// Helpers from build_contract_test.go, shared with sdkpresentation.

func RepositoryRoot(t *testing.T) string {
	t.Helper()
	_, filename, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("cannot locate build contract test source")
	}
	return filepath.Dir(filepath.Dir(filename))
}

func ReadAppSource(t *testing.T, name string) string {
	t.Helper()
	filename := filepath.Join(RepositoryRoot(t), "app", "src", "App", name)
	data, err := os.ReadFile(filename)
	if err != nil {
		t.Fatalf("read %s: %v", filename, err)
	}
	return string(data)
}

func ReadServiceSource(t *testing.T, name string) string {
	t.Helper()
	filename := filepath.Join(RepositoryRoot(t), "app", "src", "Service", name)
	data, err := os.ReadFile(filename)
	if err != nil {
		t.Fatalf("read %s: %v", filename, err)
	}
	return string(data)
}

func isIdentifierByte(character byte) bool {
	return character == '_' ||
		'0' <= character && character <= '9' ||
		'a' <= character && character <= 'z' ||
		'A' <= character && character <= 'Z'
}

// Whether the quote at `at` opens a character literal. A quote after a word is
// a digit separator (21'600, 0xFF'FF), except after a whole encoding-prefix
// word (L'x', u'x', U'x', u8'x'), which opens a literal as a bare quote does.
func opensCharacterLiteral(code string, at int) bool {
	start := at
	for start > 0 && isIdentifierByte(code[start-1]) {
		start--
	}
	switch code[start:at] {
	case "", "L", "u", "U", "u8":
		return true
	}
	return false
}

// StripComments blanks every // and /* */ comment, as stripLineComments does
// for //, so a contract that must find a statement cannot find it in a comment.
// Line breaks are kept, so an offset still names its line, and string and
// character literals are read the same way.
func StripComments(source string) string {
	out := []byte(source)
	skipLiteral := func(at int, quote byte) int {
		for at++; at < len(out) && out[at] != quote && out[at] != '\n'; at++ {
			if out[at] == '\\' {
				at++
			}
		}
		return at
	}
	blank := func(from, to int) {
		for ; from < to && from < len(out); from++ {
			if out[from] != '\n' {
				out[from] = ' '
			}
		}
	}
	for at := 0; at < len(out); at++ {
		switch {
		case out[at] == '"':
			at = skipLiteral(at, '"')
		case out[at] == '\'' && opensCharacterLiteral(source, at):
			// a character literal; the word before a quote in code is never
			// part of a comment, so the source answers for `out`
			at = skipLiteral(at, '\'')
		case out[at] == '/' && at+1 < len(out) && out[at+1] == '/':
			end := strings.IndexByte(string(out[at:]), '\n')
			if end < 0 {
				end = len(out) - at
			}
			blank(at, at+end)
			at += end
		case out[at] == '/' && at+1 < len(out) && out[at+1] == '*':
			end := strings.Index(string(out[at+2:]), "*/")
			stop := len(out)
			if end >= 0 {
				stop = at + 2 + end + 2
			}
			blank(at, stop)
			at = stop - 1
		}
	}
	return string(out)
}

// A closing brace in the first column, then the end of its line. StripComments leaves blanks where a
// trailing comment was, so "}  // end" and "}  " end a definition too.
var definitionEnd = regexp.MustCompile(`\n\}[ \t]*\n`)

// DefinitionBody is the source of the top-level definition that starts at
// signature, through the closing brace in its first column.
func DefinitionBody(t *testing.T, name, source, signature string) string {
	t.Helper()
	start := strings.Index(source, signature)
	if start < 0 {
		t.Fatalf("%s no longer defines %s; update this contract", name, signature)
	}
	end := definitionEnd.FindStringIndex(source[start:])
	if end == nil {
		t.Fatalf("cannot find the end of %s in %s", signature, name)
	}
	return source[start : start+end[0]+2]
}

// The same of a member that a class defines in place, whose end is indented as it is.
func MemberBody(t *testing.T, name, source, signature string) string {
	t.Helper()
	_, after, found := strings.Cut(source, "\n  "+signature+"\n")
	if !found {
		t.Fatalf("%s no longer defines %s; update this contract", name, signature)
	}
	body, _, found := strings.Cut(after, "\n  }\n")
	if !found {
		t.Fatalf("cannot find the end of %s in %s", signature, name)
	}
	return body
}
