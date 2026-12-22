// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The subscription notices beside the plan (owner, 2026-11-30): the payment
// failed notice, the free trial's status line, and the trial reminder. Every
// rule is the sdk's subscription state tracker; the app feeds it every balance,
// shows its state on the Account plan pane, and runs the reminder's plan on its
// own scheduler, since Windows delivers no notification later for this app.
// App/SubscriptionState.h is run here by app/tools/subscription-state-tests.cpp,
// alone and with App/SubscriptionStateSdk.h against a generated header that has
// the tracker. The WinRT surfaces, which only a Windows build compiles, are
// read from their sources.

// The same spec with App/SubscriptionStateSdk.h built against a generated
// urnetwork_sdk.hpp that has the tracker: the keys and actions held to the
// sdk's constants, and the tracker's json read into the views. The header is
// URNETWORK_SDK_INCLUDE, the vendored sdk (app/third_party/urnetwork-sdk/<arch>,
// git-ignored), or the sdk checkout beside this repository. A host with none of
// them, or only headers from before the tracker, skips.
func TestSubscriptionStateAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := subscriptionStateSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the subscription state tracker (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	extra := []string{"-DURNW_SUBSCRIPTION_STATE_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunSubscriptionStateTests(t, tests.BuildSubscriptionStateTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp that declares the subscription state
// tracker, or "".
func subscriptionStateSdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	// the monoroot: the sdk's own checkout beside this repository, when there is one
	candidates = append(candidates, filepath.Join(filepath.Dir(root), "sdk", "cgo", "include"))
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		if !strings.Contains(string(header), "class SubscriptionStateTracker final") ||
			!strings.Contains(string(header), "struct OtherPlanNotice") {
			t.Logf("%s: predates the subscription state tracker or its other-plan notice", dir)
			continue
		}
		return dir
	}
	return ""
}
