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

// Each must occur in text, and before the one that follows it.
func ProvideRequireOrder(t *testing.T, where, text string, needles ...string) {
	t.Helper()
	for i := 1; i < len(needles); i++ {
		a := strings.Index(text, needles[i-1])
		b := strings.Index(text, needles[i])
		if a < 0 || b < 0 || a >= b {
			t.Errorf("%s must have %q before %q", where, needles[i-1], needles[i])
		}
	}
}

// How SdkHost::TeardownSessionLocked ends its device: closed, then let go of. What the
// shared host is told after that, still under the same condition, is no part of it.
const TeardownClosesDevice = "if (device_) {\n    device_->close();\n    device_.reset();\n"

// The app's SdkHost.cpp, comments stripped.
func SdkHostSource(t *testing.T) string {
	return StripComments(ReadAppSource(t, "SdkHost.cpp"))
}
