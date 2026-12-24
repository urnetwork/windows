// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The payment failed notice: while a store retries a payment that did not go
// through (a renewal, or a free trial's first charge), the Account plan pane
// shows the sdk's words ("Your UR Pro payment didn't go through..." for a
// renewal) with its actions, Update payment method among them. Whether it
// shows, and its words, are the sdk's subscription state
// (subscription_state_test.go), never the raw balance. Update payment method
// opens ur.io's Manage Subscription signed in with a one-time auth code: the
// rules are App/PaymentPastDue.h, run here by
// app/tools/payment-past-due-tests.cpp, and the sdk adapter
// App/PaymentPastDueSdk.h is built against a generated header wherever one is.
// The WinRT surfaces, which only a Windows build compiles, are read from their
// sources.

// The same spec with App/PaymentPastDueSdk.h built against a generated
// urnetwork_sdk.hpp: the action's code request and the auth code's answers
// read through the adapter. The header is URNETWORK_SDK_INCLUDE, the vendored
// sdk (app/third_party/urnetwork-sdk/<arch>, git-ignored), or the sdk checkout
// beside this repository. A host with none of them, or only headers from
// before payment_past_due, skips.
func TestPaymentPastDueAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := paymentPastDueSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with payment_past_due (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	extra := []string{"-DURNW_PAYMENT_PAST_DUE_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunPaymentPastDueTests(t, tests.BuildPaymentPastDueTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp that declares urnet::PaymentPastDue,
// or "".
func paymentPastDueSdkHeaderDir(t *testing.T, root string) string {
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
		if !strings.Contains(string(header), "struct PaymentPastDue {") {
			if dir == explicit {
				t.Logf("URNETWORK_SDK_INCLUDE=%s: urnet::PaymentPastDue is not declared", explicit)
				continue
			}
			t.Logf("%s: predates payment_past_due", dir)
			continue
		}
		return dir
	}
	return ""
}
