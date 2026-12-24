// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// Helpers from test_script_budget_test.go, shared with sdkpresentation.

// What each part of target, a package test.sh runs in parts, leaves out, as
// test.sh spells it.
func HostPartSkips(t *testing.T, target string, wantCount int) []string {
	t.Helper()
	source, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "test.sh"))
	if err != nil {
		t.Fatal(err)
	}
	var skips []string
	for _, match := range regexp.MustCompile(`-skip '([^']+)' -v "\$@" `+regexp.QuoteMeta(target)+`\)`).FindAllStringSubmatch(string(source), -1) {
		skips = append(skips, match[1])
	}
	if len(skips) != wantCount {
		t.Fatalf("test.sh runs %s in %d parts, want %d: %q", target, len(skips), wantCount, skips)
	}
	return skips
}

// Each test the calling package's binary lists runs in one part of target, and
// so does each of newNames, which no test has yet.
func RequireHostPartsRunEachTestOnce(t *testing.T, target string, skips []string, newNames ...string) {
	t.Helper()
	output, err := exec.Command(os.Args[0], "-test.list", ".").Output()
	if err != nil {
		t.Fatalf("list the package's tests: %v", err)
	}
	names := strings.Fields(string(output))
	if !slices.Contains(names, t.Name()) {
		t.Fatalf("the test binary's list of %d tests lacks %s", len(names), t.Name())
	}
	for _, name := range append(names, newNames...) {
		partCount := 0
		for _, skip := range skips {
			if !regexp.MustCompile(skip).MatchString(name) {
				partCount += 1
			}
		}
		if partCount != 1 {
			t.Errorf("%s runs in %d parts of %s, want 1", name, partCount, target)
		}
	}
}
