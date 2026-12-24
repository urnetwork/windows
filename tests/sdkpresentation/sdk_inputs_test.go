// SPDX-License-Identifier: MPL-2.0

// Package sdkpresentation holds the host specs that build against the sdk's
// generated header (URNETWORK_SDK_INCLUDE) or the committed nlohmann/json:
// every test that reaches skipWithoutSdk or jsonIncludeDir. They are split
// from tests so that each package fits its own alarm in test.sh; the helpers
// both packages use are exported from tests.
package sdkpresentation

import (
	"os"
	"testing"
)

// skipWithoutSdk skips a test whose sdk input, the sdk's generated
// urnetwork_sdk.hpp or one of its Go sources, is absent or from before what
// the test checks. Under URNETWORK_WINDOWS_TESTS_STRICT=1, which test.sh sets
// by default, it fails the test instead: the suite runs beside its sdk
// checkout, and test.sh names that checkout's header (URNETWORK_SDK_INCLUDE),
// so a missing input is a defect, not a host without one.
//
// Strict mode leaves the other skips alone. The one a Linux or macOS host
// takes today is TestUrVersionScriptMatchesOracle, without pwsh or
// powershell.exe on PATH. Two more are conditional and not taken today:
// TestReleaseBuildStagesTheVCRuntimeAppLocal once urnetworkd stops linking the
// DLL CRT, and a log export negative control whose spec names another host's
// behaviour (log_export_test.go).
func skipWithoutSdk(t *testing.T, format string, args ...any) {
	t.Helper()
	if os.Getenv("URNETWORK_WINDOWS_TESTS_STRICT") == "1" {
		t.Fatalf("strict (URNETWORK_WINDOWS_TESTS_STRICT=1): "+format, args...)
	}
	t.Skipf(format, args...)
}
