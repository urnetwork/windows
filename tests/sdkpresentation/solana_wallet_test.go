// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Solana wallet bridge that signing in with Phantom or Solflare uses: the
// C++ spec, and the words for its failures, which are the sdk's. And the
// Earnings Solana payout wallet, which stays gone.

// The messages FailureTextFor shows are the sdk's own
// (urnet::SolanaWalletFailureMessage*), all seven of them, and the source and
// the failure WalletConnect.cpp names for what it finds itself are the sdk's.
// Skipped without an sdk header that has them (see sdkHeaderWith).
func TestSolanaWalletFailureMessagesMatchTheSdkHeader(t *testing.T) {
	headerSource := sdkHeaderWith(t, "SolanaWalletFailureMessage")
	for name, key := range map[string]string{
		"SolanaWalletFailureMessageUserRejected":      "bittensor_error_user_rejected",
		"SolanaWalletFailureMessageNoWallet":          "no_wallets_found_alert_content",
		"SolanaWalletFailureMessageWalletAppNotFound": "couldnt_open_wallet",
		"SolanaWalletFailureMessageExtensionNotFound": "bittensor_error_extension_not_found",
		"SolanaWalletFailureMessageNoAccount":         "bittensor_error_no_account",
		"SolanaWalletFailureMessageSessionNotFound":   "solana_wallet_error_session_not_found",
		"SolanaWalletFailureMessageWallet":            "bittensor_error_wallet_failed",
		"SolanaWalletFailureSourceBridge":             "bridge",
		"SolanaWalletFailureSourceApp":                "app",
		"SolanaWalletFailureWallet":                   "wallet_error",
	} {
		if !strings.Contains(headerSource, `inline constexpr const char* `+name+` = "`+key+`";`) {
			t.Errorf("urnetwork_sdk.hpp: urnet::%s is not %q", name, key)
		}
		if strings.HasPrefix(name, "SolanaWalletFailureMessage") {
			if _, ok := tests.SolanaWalletFailureMessages[key]; !ok {
				t.Errorf("SolanaWalletFailureMessages does not list the sdk's %q", key)
			}
		}
	}
	if got := strings.Count(headerSource, "inline constexpr const char* SolanaWalletFailureMessage"); got != len(tests.SolanaWalletFailureMessages) {
		t.Errorf("urnetwork_sdk.hpp names %d Solana wallet failure messages, and FailureTextFor shows %d: give a new one its row", got, len(tests.SolanaWalletFailureMessages))
	}
	if !strings.Contains(headerSource, "inline std::optional<SolanaWalletFailure> solanaWalletFailureFor(const std::string& source, const std::string& code, const std::string& wallet_name) {") {
		t.Error("urnetwork_sdk.hpp: urnet::solanaWalletFailureFor is not the (source, code, wallet_name) WalletConnect.cpp calls")
	}
}
