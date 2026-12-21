// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// Earnings' payout consent (v2/CONSENT.md): the C++ spec of its decisions
// (App/SnConsentPresentation.h, tools/sn-consent-tests.cpp) with negative
// controls that rewrite a copy of the header, the spec against the generated
// SDK header when one is at hand, the WinRT wiring (WalletPage, the coldkey
// dialog, SdkHost, the window) with a negative control for each assertion, and
// the strings.

// The boundary templates against the generated SDK header: WalletPage and
// SdkHost instantiate snconsent::StatusFrom with urnet::SnNetworkConsentStatus
// and snconsent::ChallengeFrom with urnet::SnNetworkConsentChallengeResult, so
// the spec builds both with the header's own types, reads each from the json
// shapes of CONSENT.md §9 through the header's conversions, and compares the
// refusal codes with the header's. The calls the app makes are the header's, as
// the app makes them, and its consent purpose is the SDK's. The header is
// git-ignored (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a copy from before the consent.
func TestSnConsentAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "SnNetworkConsentStatus")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the network consent (set URNETWORK_SDK_INCLUDE)")
	}
	header, err := os.ReadFile(filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{
		"void snNetworkConsentChallenge(const std::string& coldkey_ss58, SnNetworkConsentChallengeCallback callback) const;",
		"void snNetworkConsentSubmit(const std::string& coldkey_ss58, const std::string& message, const std::string& signature_hex, SnSetWalletCallback callback) const;",
		"void snNetworkConsentStatus(SnNetworkConsentStatusCallback callback) const;",
		"void setNetworkConsentChallenge(const std::optional<SnNetworkConsentChallengeResult>& result, int64_t now_millis) const;",
		"using SnNetworkConsentChallengeCallback = std::function<void(std::optional<SnNetworkConsentChallengeResult> result, std::optional<std::string> err_param)>;",
		"using SnNetworkConsentStatusCallback = std::function<void(std::optional<SnNetworkConsentStatus> result, std::optional<std::string> err_param)>;",
		`inline constexpr const char* BittensorWalletPurposeConsent = "consent";`,
		"inline bool validateSs58(const std::string& address) {",
	} {
		if !strings.Contains(string(header), want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
	if !strings.Contains(tests.ReadAppSource(t, "BittensorWalletFlow.h"), `inline constexpr std::string_view kPurposeConsent = "consent";`) {
		t.Error("BittensorWalletFlow.h: the consent purpose is not the sdk's")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_SN_CONSENT_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	program := tests.BuildSnConsentTests(t, nil, extra...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("sn consent against the sdk header: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
