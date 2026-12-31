// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// What only Microsoft's compiler refuses, so that clang's check on Linux passes it
// and the app's build in the Windows VM is the first to stop, an hour later.

var cppString = regexp.MustCompile(`"(?:\\.|[^"\\\n])*"`)

// Every source of the app, its service and its updater, by its path under app/src,
// without comments and without what stands in strings.
func bareSources(t *testing.T) map[string]string {
	t.Helper()
	root := filepath.Join(RepositoryRoot(t), "app", "src")
	sources := map[string]string{}
	err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h" {
			return err
		}
		name, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		data, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		sources[filepath.ToSlash(name)] = cppString.ReplaceAllString(StripComments(string(data)), `""`)
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	return sources
}

// Windows' own headers make these words something else: rpcndr.h has small as char
// and hyper as __int64, windef.h leaves near and far empty, combaseapi.h has
// interface as struct.
func TestNoNameIsAMacroOfWindowsHeaders(t *testing.T) {
	macro := regexp.MustCompile(`\b(small|hyper|near|far|interface|pascal|cdecl|IN|OUT|OPTIONAL|NEAR|FAR)\b`)
	for name, source := range bareSources(t) {
		for i, line := range strings.Split(source, "\n") {
			if word := macro.FindString(line); word != "" {
				t.Errorf("%s:%d uses %q, which Windows' headers define: %s", name, i+1, word, strings.TrimSpace(line))
			}
		}
	}
}

// The names of the fields that a braced list sets, `.name = ` or `.name{`, those of
// lists inside it left out. source begins after the list's own brace.
func designators(source string) []string {
	name := regexp.MustCompile(`^\.(\w+)\s*[={]`)
	names, depth, begins := []string{}, 0, true
	for i := 0; i < len(source); i++ {
		switch c := source[i]; {
		case begins && depth == 0 && c == '.':
			if match := name.FindStringSubmatch(source[i:]); match != nil {
				names = append(names, match[1])
			}
			begins = false
		case c == '{' || c == '(' || c == '[':
			depth++
		case c == '}' || c == ')' || c == ']':
			if depth--; depth < 0 {
				return names
			}
		case c == ',' && depth == 0:
			begins = true
		}
	}
	return names
}

// The kit's parts are filled by their fields' names. C++ takes those only in the
// order in which the struct declares them; clang warns and goes on.
func TestKitPartsAreFilledInTheirFieldsOrder(t *testing.T) {
	kit := StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.h"))
	parts := map[string][]string{}
	field := regexp.MustCompile(`(?m)^  [\w:][^=;{}()]*?(?:<[^;=]*>)? (\w+)(?: = [^;]*|\{[^;]*\})?;`)
	for _, match := range regexp.MustCompile(`(?ms)^struct (\w+) \{\n(.*?)^\};`).FindAllStringSubmatch(kit, -1) {
		for _, each := range field.FindAllStringSubmatch(match[2], -1) {
			parts[match[1]] = append(parts[match[1]], each[1])
		}
	}
	if row := parts["Row"]; !slices.Contains(row, "key") || !slices.Contains(row, "press") || !slices.Contains(row, "enabled") {
		t.Fatalf("the kit's Row was not read: %v", row)
	}
	// a row or an item begins with its key, and a part names its type
	list := regexp.MustCompile(`(?:\{|kit::\w+\{)\s*(?:\.key\b)|kit::\w+\{\s*\.\w+`)
	seen := 0
	for name, source := range bareSources(t) {
		for _, at := range list.FindAllStringIndex(source, -1) {
			begin := at[0] + strings.Index(source[at[0]:at[1]], "{") + 1
			names := designators(source[begin:])
			known, inOrder := false, false
			for _, fields := range parts {
				if slices.ContainsFunc(names, func(each string) bool { return !slices.Contains(fields, each) }) {
					continue
				}
				known = true
				inOrder = inOrder || slices.IsSortedFunc(names, func(a, b string) int { return slices.Index(fields, a) - slices.Index(fields, b) })
			}
			if known {
				seen++
			}
			if known && !inOrder {
				t.Errorf("%s:%d fills a part out of its fields' order: %s", name, strings.Count(source[:begin], "\n")+1, strings.Join(names, ", "))
			}
		}
	}
	if seen < 1000 {
		t.Errorf("only %d filled parts were found", seen)
	}
}
