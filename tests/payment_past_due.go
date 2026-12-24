// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from payment_past_due_test.go, shared with sdkpresentation.

// Compile the past-due spec (app/tools/payment-past-due-tests.cpp,
// header-only). extra adds compiler arguments ahead of the source.
func BuildPaymentPastDueTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("payment past due tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	appDir := filepath.Join(root, "app")
	program := filepath.Join(t.TempDir(), "payment-past-due-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(appDir, "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(appDir, "tools", "payment-past-due-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build payment past due tests: %v\n%s", err, output)
	}
	return program
}

func RunPaymentPastDueTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("payment past due: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
