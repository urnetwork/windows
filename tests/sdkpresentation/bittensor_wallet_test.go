// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The bridge codes BridgeErrorTextFor knows are the sdk's own
// (urnet::BittensorWalletBridgeError*), and the sdk result carries the
// page's code. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory), so a host without one, or with one from before the codes,
// skips this.
func TestBittensorBridgeCodesMatchTheSdkHeader(t *testing.T) {
	root := tests.RepositoryRoot(t)
	headerDirs := []string{}
	if explicit := os.Getenv("URNETWORK_SDK_INCLUDE"); explicit != "" {
		headerDirs = append(headerDirs, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		headerDirs = append(headerDirs, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	headerSource := ""
	for _, dir := range headerDirs {
		data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err == nil && strings.Contains(string(data), "BittensorWalletBridgeError") {
			headerSource = string(data)
			t.Logf("against %s", filepath.Join(dir, "urnetwork_sdk.hpp"))
			break
		}
	}
	if headerSource == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the Bittensor bridge codes (set URNETWORK_SDK_INCLUDE)")
	}
	if !strings.Contains(headerSource, "std::string BridgeErrorCode{};") {
		t.Error("urnetwork_sdk.hpp: BittensorWalletResult has no BridgeErrorCode")
	}
	flowSource := tests.ReadAppSource(t, "BittensorWalletFlow.h")
	for name, code := range map[string]string{
		"BittensorWalletBridgeErrorAddressNotInWallet":       "address_not_in_wallet",
		"BittensorWalletBridgeErrorAddressMismatch":          "address_mismatch",
		"BittensorWalletBridgeErrorExtensionNotFound":        "extension_not_found",
		"BittensorWalletBridgeErrorNoAccount":                "no_account",
		"BittensorWalletBridgeErrorUserRejected":             "user_rejected",
		"BittensorWalletBridgeErrorWalletConnectExpired":     "walletconnect_expired",
		"BittensorWalletBridgeErrorWalletConnectUnavailable": "walletconnect_unavailable",
	} {
		if !strings.Contains(headerSource, `inline constexpr const char* `+name+` = "`+code+`";`) {
			t.Errorf("urnetwork_sdk.hpp: urnet::%s is not %q", name, code)
		}
		if !strings.Contains(flowSource, `if (bridgeCode == "`+code+`")`) {
			t.Errorf("BittensorWalletFlow.h: BridgeErrorTextFor does not know the sdk's %q", code)
		}
	}
}
