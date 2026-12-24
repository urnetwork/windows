// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The codes CheckoutBridgeError.h knows are the sdk's own
// (urnet::CheckoutBridgeError*). Skipped without an sdk header that has them
// (see sdkHeaderWith).
func TestCheckoutBridgeCodesMatchTheSdkHeader(t *testing.T) {
	headerSource := sdkHeaderWith(t, "CheckoutBridgeError")
	errorSource := tests.ReadAppSource(t, "CheckoutBridgeError.h")
	for name, code := range map[string]string{
		"CheckoutBridgeErrorUnavailable":       "checkout_unavailable",
		"CheckoutBridgeErrorStripeUnavailable": "stripe_unavailable",
	} {
		if !strings.Contains(headerSource, `inline constexpr const char* `+name+` = "`+code+`";`) {
			t.Errorf("urnetwork_sdk.hpp: urnet::%s is not %q", name, code)
		}
		if !strings.Contains(errorSource, `if (code == "`+code+`")`) {
			t.Errorf("CheckoutBridgeError.h: CheckoutFailureTextFor does not know the sdk's %q", code)
		}
	}
}

// The sdk's C++ header (urnetwork_sdk.hpp) when it has `marker`, else the test
// is skipped. The header is git-ignored: fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>, and URNETWORK_SDK_INCLUDE names another
// directory, so a host without one, or with one from before the marker, skips.
func sdkHeaderWith(t *testing.T, marker string) string {
	t.Helper()
	root := tests.RepositoryRoot(t)
	headerDirs := []string{}
	if explicit := os.Getenv("URNETWORK_SDK_INCLUDE"); explicit != "" {
		headerDirs = append(headerDirs, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		headerDirs = append(headerDirs, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range headerDirs {
		header, err := readSdkHeader(dir)
		if err == nil && strings.Contains(header, marker) {
			t.Logf("against %s", filepath.Join(dir, "urnetwork_sdk.hpp"))
			return header
		}
	}
	skipWithoutSdk(t, "no urnetwork_sdk.hpp with %s (set URNETWORK_SDK_INCLUDE)", marker)
	return ""
}

// The text of the sdk's generated C++ header in dir, as a program that does not
// define URNETWORK_SDK_DECLARATIONS sees it: every function inline.
func readSdkHeader(dir string) (string, error) {
	data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
	return strings.ReplaceAll(string(data), "URNETWORK_SDK_INLINE ", "inline "), err
}
