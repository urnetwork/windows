// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// A section's top in a longer scrolling sheet (App/SectionAtTop.h; owner,
// 2026-12-03) as a C++ spec with negative controls that rewrite a copy of the
// header. The DNS editor's lines that ask it are in dns_lookups_test.go.

func sectionAtTopProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("section at top tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "SectionAtTop.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production SectionAtTop.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "SectionAtTop.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "section-at-top-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		filepath.Join(root, "app", "tools", "section-at-top-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build section at top tests: %v\n%s", err, output)
	}
	return program
}

func TestSectionAtTop(t *testing.T) {
	t.Parallel()
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SectionAtTop.h" />`) {
		t.Error("App.vcxproj does not list SectionAtTop.h")
	}
	if output, err := exec.Command(sectionAtTopProgram(t, nil)).CombinedOutput(); err != nil {
		t.Fatalf("section at top: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

func requireSectionAtTopFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := sectionAtTopProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("SectionAtTop.h no longer has exactly one %q; update this control", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// A section below the visible area has not been scrolled past.
func TestSectionAtTopRejectsAwayBeforeTheSectionIsReached(t *testing.T) {
	t.Parallel()
	requireSectionAtTopFailure(t, "return offset < titleTop + titleHeight;",
		"return titleTop <= offset && offset < titleTop + titleHeight;",
		"the sheet just opened, the section below the visible area: at the top")
}

// A title only partly scrolled out is still in view.
func TestSectionAtTopRejectsAwayWhileTheTitleIsInView(t *testing.T) {
	t.Parallel()
	requireSectionAtTopFailure(t, "return offset < titleTop + titleHeight;",
		"return offset <= titleTop && 0 < titleHeight;",
		"half of the title in view: at the top")
}

// A title that is not laid out has no place to be scrolled past.
func TestSectionAtTopRejectsAwayBeforeTheLayout(t *testing.T) {
	t.Parallel()
	requireSectionAtTopFailure(t, "if (titleHeight <= 0) return true;", "",
		"a title not laid out, never away: at the top")
}
