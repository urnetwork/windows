// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Helpers from provide_lifecycle_test.go, shared with sdkpresentation.

// Compile one of the provide-while-disconnected harnesses against the shared
// headers (Common/ProvideLifecycle.h, and Common/Protocol.h for the wire
// spec). The headers are copied into an isolated include dir, so
// `headerMutations`, when set, can rewrite one of them by name for a negative
// control and the copy of the other picks the rewritten one up. `extra` adds
// compiler flags (the json include for the protocol spec).
func ProvideTestProgram(t *testing.T, harness string, headerMutations map[string]func(string) string,
	extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("provide tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	commonDir := filepath.Join(root, "app", "src", "Common")
	for _, name := range []string{"ProvideLifecycle.h", "Protocol.h"} {
		source, err := os.ReadFile(filepath.Join(commonDir, name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if change := headerMutations[name]; change != nil {
			content = change(content)
			if content == string(source) {
				t.Fatalf("negative control did not change the production %s", name)
			}
		}
		if err := os.WriteFile(filepath.Join(includeDir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(includeDir, strings.TrimSuffix(harness, ".cpp"))
	args := append([]string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir},
		extra...)
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

// Run a mutated copy of the lifecycle and require that it fails, naming `want`.
func RequireProvideFailure(t *testing.T, harness string, headerMutations map[string]func(string) string,
	want string, extra ...string) {
	t.Helper()
	program := ProvideTestProgram(t, harness, headerMutations, extra...)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}
