// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Helpers from api_keys_test.go, shared with sdkpresentation.

// Compile the API keys spec (app/tools/api-keys-tests.cpp, header-only).
// extra adds compiler arguments ahead of the source.
func BuildApiKeysTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("api keys tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "api-keys-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "api-keys-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build api keys tests: %v\n%s", err, output)
	}
	return program
}

func RunApiKeysTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("api keys: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// requireApiKeysFailure, with the spec built with extra arguments ahead of the
// rewritten header's directory (the sdk header build's).
func RequireApiKeysFailureWith(t *testing.T, extra []string, mutate func(string) string, want string) {
	t.Helper()
	const header = "ApiKeysPresentation.h"
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", header))
	if err != nil {
		t.Fatal(err)
	}
	changed := mutate(string(source))
	if changed == string(source) {
		t.Fatalf("negative control did not change the production %s", header)
	}
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, header), []byte(changed), 0600); err != nil {
		t.Fatal(err)
	}
	// -iquote: searched for the spec's quoted include ahead of the app's -I
	program := BuildApiKeysTests(t, append(append([]string{}, extra...), "-iquote", dir)...)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control on %s was not detected (want %q): %v\n%s", header, want, err, output)
	}
}
