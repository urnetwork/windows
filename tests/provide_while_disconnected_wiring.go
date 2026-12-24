// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Helpers from provide_while_disconnected_wiring_test.go,
// shared with sdkpresentation.

// Each needle must occur in text.
func ProvideRequire(t *testing.T, where, text string, needles ...string) {
	t.Helper()
	for _, needle := range needles {
		if !strings.Contains(text, needle) {
			t.Errorf("%s is missing %q", where, needle)
		}
	}
}

// first must occur in text, and before second, which must occur too.
func ProvideRequireOrder(t *testing.T, where, text, first, second string) {
	t.Helper()
	a := strings.Index(text, first)
	b := strings.Index(text, second)
	if a < 0 || b < 0 || a >= b {
		t.Errorf("%s must have %q before %q", where, first, second)
	}
}

// The app's SdkHost.cpp, comments stripped.
func SdkHostSource(t *testing.T) string {
	return StripComments(ReadAppSource(t, "SdkHost.cpp"))
}
