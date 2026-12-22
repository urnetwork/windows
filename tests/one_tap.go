// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from top200_claim_test.go and bittensor_convert_test.go, shared with
// sdkpresentation.

// BuildOneTapTests builds app/tools/<spec>.cpp against a copy of the one header
// it is of, app/src/App/<header>, with `mutation` applied when it is set.
func BuildOneTapTests(t *testing.T, spec, header string, mutation func(string) string, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal(spec, " requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", header))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutation != nil {
		content = mutation(content)
		if content == string(source) {
			t.Fatalf("negative control did not change %s", header)
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, header), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, spec)
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", spec+".cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", spec, err, output)
	}
	return program
}
