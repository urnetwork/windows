// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os/exec"
	"path/filepath"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The release note the app bundles (App/ReleaseNotes.h), run as its C++ spec
// against the asset the localization store generates; and the call sites that
// need Windows, read from their sources with every comment blanked: the asset
// ships beside the exe, and Settings' App version row opens it.

// Compile and execute the spec (app/tools/release-notes-tests.cpp), whose last
// case reads the shipped Assets/ReleaseNotes.json. It builds with the
// committed nlohmann/json, as the other readers of JSON do.
func TestReleaseNotes(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("release notes tests require a C++20 compiler: ", err)
	}
	jsonFlags := provideJsonFlags(t)
	root := tests.RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "release-notes-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App")}
	args = append(args, jsonFlags...)
	args = append(args, filepath.Join(root, "app", "tools", "release-notes-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build release notes tests: %v\n%s", err, output)
	}
	asset := filepath.Join(root, "app", "src", "App", "Assets", "ReleaseNotes.json")
	if output, err := exec.Command(program, asset).CombinedOutput(); err != nil {
		t.Fatalf("release notes: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
