// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// What Burner's screens work out for themselves (App/Sidecar/Areas/Burner/BurnerRules.h)
// as a C++ spec, and the parts of its files that no compiler reads.

const sidecarBurnerDir = "Sidecar/Areas/Burner/"

func TestSidecarBurnerRules(t *testing.T) {
	root := repositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar burner spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-burner-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-burner-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-burner-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar burner: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Every place that Burner names has a screen, for a route to one that has none opens
// nothing.
func TestSidecarBurnerPlaces(t *testing.T) {
	rules := stripComments(readAppSource(t, sidecarBurnerDir+"BurnerRules.h"))
	area := stripComments(readAppSource(t, sidecarBurnerDir+"BurnerArea.cpp"))
	places := regexp.MustCompile(`inline constexpr const char\* (k\w+) = "`).FindAllStringSubmatch(rules, -1)
	if len(places) == 0 {
		t.Fatal("BurnerRules.h names no places")
	}
	for _, place := range places {
		if !strings.Contains(area, "place::"+place[1]) {
			t.Errorf("BurnerArea.cpp registers no screen for place::%s", place[1])
		}
	}
}

// Every word key that the rules give is in the app's strings: these are read by a
// name in a variable, which no other check can follow.
func TestSidecarBurnerWords(t *testing.T) {
	rules := stripComments(readAppSource(t, sidecarBurnerDir+"BurnerRules.h"))
	words := readAppSource(t, "Strings/en/Resources.resw")
	keys := regexp.MustCompile(`(?:return \{?|\? |: )"([a-z]+_\w+|available|blocked|delete|guest)"`).FindAllStringSubmatch(rules, -1)
	if len(keys) < 100 {
		t.Fatalf("read only %d word keys from BurnerRules.h", len(keys))
	}
	for _, key := range keys {
		if !strings.Contains(words, `<data name="`+key[1]+`"`) {
			t.Errorf("the strings have no %s", key[1])
		}
	}
}

// Each style that Burner looks up by its key is in Burner.xaml, and none there is idle.
func TestSidecarBurnerStyleKeys(t *testing.T) {
	look := stripXamlComments(readAppSource(t, sidecarBurnerDir+"Burner.xaml"))
	defined := map[string]bool{}
	for _, match := range regexp.MustCompile(`x:Key="(\w+)"`).FindAllStringSubmatch(look, -1) {
		if match[1] != "Default" && match[1] != "Light" && match[1] != "HighContrast" {
			defined[match[1]] = true
		}
	}
	sources, err := filepath.Glob(filepath.Join(repositoryRoot(t), "app", "src", "App", sidecarBurnerDir, "*.*"))
	if err != nil || len(sources) == 0 {
		t.Fatalf("no sources of Burner: %v", err)
	}
	used := map[string]bool{}
	for _, source := range sources {
		if filepath.Ext(source) == ".xaml" {
			continue
		}
		name := filepath.Base(source)
		code := stripComments(readAppSource(t, sidecarBurnerDir+name))
		for _, match := range regexp.MustCompile(`L"(Burner[A-Z]\w*(?:Style|Brush))"`).FindAllStringSubmatch(code, -1) {
			used[match[1]] = true
			if !defined[match[1]] {
				t.Errorf("%s names %s, which Burner.xaml has not", name, match[1])
			}
		}
	}
	for key := range defined {
		if !used[key] && !strings.Contains(look, "Resource "+key+"}") {
			t.Errorf("Burner.xaml's %s is used nowhere", key)
		}
	}
}
