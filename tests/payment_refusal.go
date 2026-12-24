// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from payment_refusal_test.go, shared with sdkpresentation.

// Compile the payment refusal spec (app/tools/payment-refusal-tests.cpp,
// header-only). extra adds compiler arguments ahead of the source.
func BuildPaymentRefusalTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("payment refusal tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "payment-refusal-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "payment-refusal-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build payment refusal tests: %v\n%s", err, output)
	}
	return program
}

// Run a built spec and log what it printed.
func RunPaymentRefusalTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("payment refusal: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
