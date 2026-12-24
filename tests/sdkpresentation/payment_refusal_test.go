// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"regexp"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The app's own payment screens word the server's refusal by its code
// (App/PaymentRefusal.h, the rule of ur.io's src/lib/paymentFailure.js): the
// upgrade sheet's hosted checkout session and Manage subscription in Settings.
// The C++ spec runs here, alone and against the generated sdk header; the two
// screens cannot be built off Windows, so their use of it is read from their
// sources.

// The generated header's billing portal refusal with the code beside the
// message (sdk fix/app-checkout-error-codes).
var paymentRefusalPortalCodePattern = regexp.MustCompile(
	`struct StripeCreateCustomerPortalError \{\s*std::optional<std::string> code;`)

// The generated header's card payment report answer with the refusal beside
// its status (sdk feature/trial-card-check): a member line of the struct, in
// any position (each starts with a tab; the closing "};" does not).
var paymentRefusalReportErrorPattern = regexp.MustCompile(
	`struct VerifyStorePurchaseResult \{\r?\n(?:\t[^\n]*\n)*\tstd::optional<OnboardingError> error;`)

// The same spec on the generated sdk header's own refusals, parsed from the
// server's json. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without
// the header skips this (strict mode fails it), and so does a header whose
// billing portal refusal has no code yet, or whose card payment report answer
// has no refusal yet.
func TestPaymentRefusalTextAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := paymentRefusalSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp whose billing portal refusal has a code and whose card payment report has a refusal (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_PAYMENT_REFUSAL_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunPaymentRefusalTests(t, tests.BuildPaymentRefusalTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp whose billing portal refusal keeps the
// code and whose card payment report answer keeps the refusal, or "".
func paymentRefusalSdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		if !paymentRefusalPortalCodePattern.Match(header) {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnet::StripeCreateCustomerPortalError has no code", explicit)
			}
			t.Logf("%s: urnet::StripeCreateCustomerPortalError predates the code", dir)
			continue
		}
		if !paymentRefusalReportErrorPattern.Match(header) {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnet::VerifyStorePurchaseResult has no error", explicit)
			}
			t.Logf("%s: urnet::VerifyStorePurchaseResult predates the card payment report's refusal", dir)
			continue
		}
		return dir
	}
	return ""
}
