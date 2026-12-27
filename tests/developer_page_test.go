// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The developer page shows measurements and changes nothing about how the
// connection picks or drops providers. A switch for that, left changed,
// weakens a person's connection with nothing on screen to say so. The app
// cannot be built off Windows, so these read its sources.

// The sdk's functions that override the connection or act on one exit.
var connectionOverrideCall = regexp.MustCompile(
	`\b(setReliabilitySettings|resetReliabilitySettings|migrateExit|dropExit|stallExit|` +
		`shuffleExits|simulateNetworkChange|startProbeSuite)\s*\(`)

// connectionOverrides lists the calls a source makes to those functions.
func connectionOverrides(source string) []string {
	return connectionOverrideCall.FindAllString(StripComments(source), -1)
}

// No source of the app or the service calls them. The service's probe of all
// exits on wake is no override.
func TestNoSourceOverridesTheConnection(t *testing.T) {
	root := filepath.Join(RepositoryRoot(t), "app", "src")
	count := 0
	err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		if extension := filepath.Ext(path); extension != ".cpp" && extension != ".h" {
			return nil
		}
		count += 1
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for _, call := range connectionOverrides(string(source)) {
			t.Errorf("%s calls %s", filepath.Base(path), call)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if count < 100 {
		t.Fatalf("read %d sources of the app", count)
	}
	// the check itself finds a call, and not one that is only named
	if len(connectionOverrides("  device_->migrateExit(id);\n")) != 1 {
		t.Error("the check misses a call")
	}
	if 0 < len(connectionOverrides("  // migrateExit(id) moves its flows\n")) {
		t.Error("the check reads comments")
	}
}

func TestDeveloperPageKeepsItsReadout(t *testing.T) {
	page := StripComments(ReadAppSource(t, "DeveloperPage.cpp"))
	for _, part := range []string{
		`"dev_measurements"`, `"dev_reset_measurements"`, `"dev_exits"`, `"dev_destinations"`,
		`"dev_refresh"`, `"dev_check_updates"`, "Sdk().ReadReliability()", "Sdk().ResetReliabilityMetrics()",
	} {
		if !strings.Contains(page, part) {
			t.Errorf("the developer page lost %s", part)
		}
	}
	for _, control := range []string{"ToggleSwitch", "NumberBox"} {
		if strings.Contains(page, control) {
			t.Errorf("the developer page has a %s", control)
		}
	}
}
