// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// How the app reads a failed api call (App/ApiErrorKind.h): only by the sdk's
// kind, which a callback reads from its own err as it runs (ApiErrorKindSdk.h,
// apierror::FailureOf), never by the call's text (owner 2026-12-14). The spec
// runs here with a negative control; the kinds have one copy in the app; and
// every keyed call site listed below classifies its failure and puts no call
// text on screen.

// When an sdk header is at hand (URNETWORK_SDK_INCLUDE, or the vendored one),
// it declares the classifier the app calls: a header from before the sdk's
// feat/api-error-kinds-1214 cannot build the app.
func TestApiErrorKindSdkHeaderDeclaresTheClassifier(t *testing.T) {
	root := tests.RepositoryRoot(t)
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	checked := 0
	for _, dir := range candidates {
		cHeader, cErr := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h"))
		hpp, hppErr := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if cErr != nil || hppErr != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v %v", explicit, cErr, hppErr)
			}
			continue
		}
		checked++
		for _, want := range []string{"urnet_api_error_kind_for", "urnet_api_error_retry_after_millis_for"} {
			if !strings.Contains(string(cHeader), want) {
				t.Errorf("%s/urnetwork_sdk.h does not declare %s", dir, want)
			}
		}
		for _, want := range []string{"apiErrorKindFor(", "apiErrorRetryAfterMillisFor(", "ApiErrorKindOutcomeUnknown",
			"RecheckOutcomeDone"} {
			if !strings.Contains(string(hpp), want) {
				t.Errorf("%s/urnetwork_sdk.hpp does not declare %s", dir, want)
			}
		}
	}
	if checked == 0 {
		skipWithoutSdk(t, "no sdk header at hand (set URNETWORK_SDK_INCLUDE)")
	}
}
