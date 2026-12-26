// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The rules of Support's screens (App/Sidecar/Areas/Support/SupportRules.h) as a C++
// spec, with negative controls that rewrite a copy of the header.

const (
	sidecarSupportRules = "app/src/App/Sidecar/Areas/Support/SupportRules.h"
	sidecarSupportDraft = "app/src/App/Sidecar/Areas/Support/SupportDraft.h"
)

func sidecarSupportProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar support spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, sidecarSupportRules))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
	}
	dir := t.TempDir()
	copied := filepath.Join(dir, "Sidecar", "Areas", "Support")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(copied, "SupportRules.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	draft, err := os.ReadFile(filepath.Join(root, sidecarSupportDraft))
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(copied, "SupportDraft.h"), draft, 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "sidecar-support-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+dir,
		filepath.Join(root, "app", "tools", "sidecar-support-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-support-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarSupport(t *testing.T) {
	output, err := exec.Command(sidecarSupportProgram(t, nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar support: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each control breaks one rule, and the spec must say which.
func TestSidecarSupportRejects(t *testing.T) {
	for _, control := range []struct{ name, old, replacement, want string }{
		{"a day to come called yesterday", "days == 1 ? DayName::Yesterday", "days == 1 || days == -1 ? DayName::Yesterday",
			"FAIL a day to come is a date"},
		{"a picture made larger", "if (edge <= maxEdge || edge == 0) return size;", "if (edge == 0) return size;",
			"FAIL a picture within the bound keeps its size"},
		{"a side scaled away", "std::max<uint32_t>(1, ", "std::max<uint32_t>(0, ", "FAIL a side is never nothing"},
	} {
		t.Run(control.name, func(t *testing.T) {
			program := sidecarSupportProgram(t, func(source string) string {
				return replaceSlowOnce(t, "SupportRules.h", source, control.old, control.replacement)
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
