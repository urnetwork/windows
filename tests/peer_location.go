// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from peer_location_test.go, shared with sdkpresentation.

// Compile the network peer location spec (app/tools/peer-location-tests.cpp).
// extra adds compiler arguments ahead of the source.
func BuildPeerLocationTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("peer location tests require a C++20 compiler: ", err)
	}
	appDir := filepath.Join(RepositoryRoot(t), "app")
	program := filepath.Join(t.TempDir(), "peer-location-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(appDir, "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(appDir, "tools", "peer-location-tests.cpp"),
		"-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build peer location tests: %v\n%s", err, output)
	}
	return program
}

// Run a built spec on the app directory and log what it printed.
func RunPeerLocationTests(t *testing.T, program string) {
	t.Helper()
	appDir := filepath.Join(RepositoryRoot(t), "app")
	if output, err := exec.Command(program, appDir).CombinedOutput(); err != nil {
		t.Fatalf("peer location: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
