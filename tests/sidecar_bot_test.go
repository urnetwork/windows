// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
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
	root := repositoryRoot(t)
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
