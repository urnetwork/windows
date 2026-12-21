// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from network_space_test.go, shared with sdkpresentation.

// Ids.h needs a GUID for the tray icon and tun adapter ids; on a non-Windows
// host the tests supply the one typedef <guiddef.h> would.
const guiddefStub = `#pragma once
typedef struct _GUID {
  unsigned long Data1;
  unsigned short Data2;
  unsigned short Data3;
  unsigned char Data4[8];
} GUID;
`

// Compile and execute the bundled network space spec (Common/Ids.h,
// Common/NetworkSpaceStartup.h): the operator host, the legacy key re-keyed to
// it, the launch order, and the values the whole-values writers put over what
// a space stores. Both headers are copied into an isolated include dir so
// mutateIds, when set, can rewrite Ids.h for a negative control and the copied
// NetworkSpaceStartup.h picks the rewritten one up. extra adds compiler
// arguments ahead of the source.
func NetworkSpaceTestProgram(t *testing.T, mutateIds func(string) string, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("network space tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	commonDir := filepath.Join(root, "app", "src", "Common")
	for _, name := range []string{"Ids.h", "NetworkSpaceStartup.h"} {
		source, err := os.ReadFile(filepath.Join(commonDir, name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if name == "Ids.h" && mutateIds != nil {
			content = mutateIds(content)
			if content == string(source) {
				t.Fatal("negative control did not change the production ids")
			}
		}
		if err := os.WriteFile(filepath.Join(includeDir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "guiddef.h"), []byte(guiddefStub), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "network-space-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "network-space-tests.cpp"), "-o", program)
	build := exec.Command(compiler, arguments...)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build network space tests: %v\n%s", err, output)
	}
	return program
}
