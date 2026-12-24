// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from hotspot_proxy_test.go, shared with sdkpresentation.

// Compile the hotspot proxy spec (app/tools/hotspot-proxy-tests.cpp,
// header-only). extra adds compiler arguments ahead of the source.
func BuildHotspotProxyTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("hotspot proxy tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "hotspot-proxy-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "hotspot-proxy-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build hotspot proxy tests: %v\n%s", err, output)
	}
	return program
}

func RunHotspotProxyTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("hotspot proxy: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
