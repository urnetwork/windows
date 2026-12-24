// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Compile and execute the portable device clock spec: the prompt's turns and
// the banner, the skew's parts and sign, the message's words from the
// generated catalogs, and the wiring of the connect page, the window, the
// formatter and the selftest (owner 2026-12-18: tell the user the device clock
// is wrong). `urnetworkd selftest` checks the same turns against the SDK's
// own rule, and Windows' words for the skew, on Windows.
func TestDeviceClock(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("device clock tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	appDir := filepath.Join(root, "app")
	program := filepath.Join(t.TempDir(), "device-clock-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(appDir, "src", "App"),
		"-I"+filepath.Join(appDir, "src", "Common"),
		filepath.Join(appDir, "tools", "device-clock-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build device clock tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program, appDir).CombinedOutput(); err != nil {
		t.Fatalf("device clock: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
