// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The rules of a person's Go apps (App/Sidecar/Areas/GoApps/GoAppRules.h) as a C++ spec,
// with negative controls that rewrite a copy of the header.

const sidecarGoAppRules = "app/src/App/Sidecar/Areas/GoApps/GoAppRules.h"

func sidecarGoAppsProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar Go apps spec requires a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, sidecarGoAppRules))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
	}
	dir := t.TempDir()
	copied := filepath.Join(dir, "Sidecar", "Areas", "GoApps")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(copied, "GoAppRules.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "sidecar-goapps-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+dir,
		filepath.Join(root, "app", "tools", "sidecar-goapps-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-goapps-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarGoApps(t *testing.T) {
	output, err := exec.Command(sidecarGoAppsProgram(t, nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar Go apps: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each control breaks one rule, and the spec must say which.
func TestSidecarGoAppsRejects(t *testing.T) {
	for _, control := range []struct{ name, old, replacement, want string }{
		{"a place without a file", "!place.empty() && 0 < line", "0 < line", "FAIL an error of no file has no place"},
		{"a number with something after it", "&& end == id.data() + id.size() ", "", "FAIL what is no number is no line"},
		{"a line before the first", "&& 0 < line ? line : 0", "? line : 0", "FAIL lines count from 1"},
		{"a file that is only called like Go", "3 < name.size() && ", "", "FAIL a name that only ends like it doesn't"},
		{"the first lines for the last", "size_t i = rows.size() - (count < rows.size() ? count : rows.size())", "size_t i = count * 0",
			"FAIL the last lines alone"},
		{"the app's words among the Go app's", "blocks.empty() || blocks.back().app != app", "blocks.empty()",
			"FAIL lines of a kind that follow are one text"},
	} {
		t.Run(control.name, func(t *testing.T) {
			program := sidecarGoAppsProgram(t, func(source string) string {
				return replaceSlowOnce(t, "GoAppRules.h", source, control.old, control.replacement)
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
