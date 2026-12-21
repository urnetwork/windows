// SPDX-License-Identifier: MPL-2.0

package tests

// Helpers from solana_wallet_test.go, shared with sdkpresentation.

// The sdk's seven messages for a failed Solana wallet sign-in
// (urnet::SolanaWalletFailureMessage*), each with whether its string takes the
// wallet's name. Owner 2026-11-13: Solana sign-in failures are specific and
// consistent on every app, with the classification in the sdk.
var SolanaWalletFailureMessages = map[string]bool{
	"bittensor_error_user_rejected":         false,
	"no_wallets_found_alert_content":        false,
	"couldnt_open_wallet":                   false,
	"bittensor_error_extension_not_found":   true,
	"bittensor_error_no_account":            true,
	"solana_wallet_error_session_not_found": false,
	"bittensor_error_wallet_failed":         true,
}
