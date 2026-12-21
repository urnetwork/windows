// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from bittensor_key_test.go, shared with sdkpresentation.

// The headers the spec builds against, copied, with `mutation` applied to the
// one named `mutated` when it is set.
func BuildBittensorKeyTests(t *testing.T, mutated string, mutation func(string) string, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("bittensor key tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	for _, name := range []string{"BittensorKeyPresentation.h", "BittensorKeyStoreFormat.h"} {
		header, err := os.ReadFile(filepath.Join(root, "app", "src", "App", name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(header)
		if mutation != nil && name == mutated {
			content = mutation(content)
			if content == string(header) {
				t.Fatalf("negative control did not change %s", name)
			}
		}
		if err := os.WriteFile(filepath.Join(includeDir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(includeDir, "bittensor-key-tests")
	// the copies first, then the app's own headers for what they include
	// (ApiErrorKind.h)
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir,
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "bittensor-key-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build bittensor key tests: %v\n%s", err, output)
	}
	return program
}
