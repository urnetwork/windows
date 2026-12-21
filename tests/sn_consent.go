// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from sn_consent_test.go, shared with sdkpresentation.

// Builds the consent spec against a copy of SnConsentPresentation.h, rewritten
// by `mutation` when it is set, with `extra` compiler arguments.
func BuildSnConsentTests(t *testing.T, mutation func(string) string, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("sn consent tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	header, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "SnConsentPresentation.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(header)
	if mutation != nil {
		content = mutation(content)
		if content == string(header) {
			t.Fatal("negative control did not change SnConsentPresentation.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "SnConsentPresentation.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "sn-consent-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "sn-consent-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build sn consent tests: %v\n%s", err, output)
	}
	return program
}
