// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from vless_presentation_test.go, shared with sdkpresentation.

// BuildVlessPresentationTests compiles the VLESS settings spec
// (app/tools/vless-presentation-tests.cpp) with the app's own
// VlessPresentation.cpp. extra adds compiler arguments ahead of the sources.
func BuildVlessPresentationTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("vless presentation tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	appDir := filepath.Join(root, "app")
	program := filepath.Join(t.TempDir(), "vless-presentation-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(appDir, "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments,
		filepath.Join(appDir, "tools", "vless-presentation-tests.cpp"),
		filepath.Join(appDir, "src", "App", "VlessPresentation.cpp"),
		"-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build vless presentation tests: %v\n%s", err, output)
	}
	return program
}

func RunVlessPresentationTests(t *testing.T, program string) {
	t.Helper()
	appDir := filepath.Join(RepositoryRoot(t), "app")
	if output, err := exec.Command(program, appDir).CombinedOutput(); err != nil {
		t.Fatalf("vless presentation: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
