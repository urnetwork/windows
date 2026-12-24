// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Helpers from crypto_pay_test.go, shared with sdkpresentation.

// The labels the sdk hands out with each tab and coin, a store key with its
// English (CryptoPayViews.cpp PaymentLabel looks each up): the coins'
// (cryptoAssetCoins) and More coins' (cryptoPaymentTabLayouts) in the sdk's
// crypto_pay.go.
var CryptoPaySdkLabelKeys = []string{
	"pay_method_usdc_solana", "pay_method_zcash", "pay_method_monero", "pay_method_more_coins",
	"pay_method_tao", "pay_method_bitcoin", "pay_method_eth", "pay_method_sol",
}

// Each coin's own lines, which the sdk hands out as a store key with its
// English (urnet::cryptoAssetLinesFor; CryptoPayViews.cpp PaymentLabel looks
// each up): its network (the invoice's first line, and the line under it in
// the More coins list), its network's warning beside the address, TAO's note
// under its address-only QR, and Bitcoin's two of its confirmation grace
// (mmm/BTCPAY.md §16.8), the note with the countdown and the line in place of
// the expired copy, as cryptoAssetCoins in the sdk's crypto_pay.go spells
// them.
var CryptoPaySdkLineKeys = []string{
	"crypto_network_usdc", "crypto_network_zcash", "crypto_network_monero", "crypto_network_tao",
	"crypto_network_bitcoin", "crypto_network_eth", "crypto_network_sol",
	"usdc_solana_network_only", "crypto_invoice_tao_network_only", "crypto_invoice_bitcoin_network_only",
	"crypto_invoice_eth_network_only", "crypto_invoice_sol_network_only",
	"crypto_invoice_tao_no_payment_link",
	"crypto_invoice_bitcoin_confirmation_time", "crypto_invoice_bitcoin_awaiting_confirmation",
}

// The four marks of More coins, by the sdk's icon keys (CryptoIconKey*).
var CryptoPayMoreCoinsMarks = []string{"coin_tao", "coin_btc", "coin_eth", "coin_sol"}

// Compile the crypto pay spec (app/tools/crypto-pay-tests.cpp, header-only,
// with the vendored QR encoder). extra adds compiler arguments ahead of the
// sources.
func BuildCryptoPayTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("crypto pay tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	appDir := filepath.Join(root, "app")
	program := filepath.Join(t.TempDir(), "crypto-pay-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(appDir, "src", "App"),
		"-I" + filepath.Join(appDir, "third_party", "qrcodegen")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(appDir, "tools", "crypto-pay-tests.cpp"),
		filepath.Join(appDir, "third_party", "qrcodegen", "qrcodegen.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build crypto pay tests: %v\n%s", err, output)
	}
	return program
}

func RunCryptoPayTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("crypto pay: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}
