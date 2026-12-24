// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"testing"
)

// Helpers from kill_switch_exception_copy_test.go, shared with sdkpresentation.

func ReswValue(t *testing.T, root string, locale string, name string) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", locale, "Resources.resw"))
	if err != nil {
		t.Fatal(err)
	}
	pattern := regexp.MustCompile(`(?s)<data name="` + regexp.QuoteMeta(name) + `" xml:space="preserve">\s*<value>(.*?)</value>`)
	match := pattern.FindSubmatch(data)
	if match == nil {
		return ""
	}
	return string(match[1])
}
