// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from provider_status_test.go, shared with sdkpresentation.

// Compile the provider status spec (app/tools/provider-status-tests.cpp,
// header-only). extra adds compiler arguments ahead of the source.
func BuildProviderStatusTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("provider status tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "provider-status-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "provider-status-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build provider status tests: %v\n%s", err, output)
	}
	return program
}

// Run a built spec and log what it printed.
func RunProviderStatusTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("provider status: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
