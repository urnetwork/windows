// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"context"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// Helpers from ui_thread_files_test.go, shared with sdkpresentation.

// builds a fixture and runs it; the error is the program's. the context bound
// only ends a run that hangs
func RunUiWaitFixture(t *testing.T, name, source string, extra ...string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("ui thread tests require a C++20 compiler: ", err)
	}
	dir := t.TempDir()
	cpp := filepath.Join(dir, name+".cpp")
	program := filepath.Join(dir, name)
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	root := RepositoryRoot(t)
	args := []string{"-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I", filepath.Join(root, "app", "src", "App"), "-I", filepath.Join(root, "app", "src", "Common")}
	args = append(args, extra...)
	args = append(args, cpp, "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", name, err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

func FillFixture(fixture string, parts map[string]string) string {
	for placeholder, text := range parts {
		fixture = strings.Replace(fixture, placeholder, text, 1)
	}
	return fixture
}
