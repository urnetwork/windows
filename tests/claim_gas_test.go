// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The claim dialogs' gas (owner, 2026-12-08: "Fix now, through the SDK"; gas:
// "Hold only if one claim can't be paid"). The sdk decides when a v1 or v2
// claim dialog shows the funding hint and holds Claim, and what the hint asks
// for (sdk sn_claim_gas.go, with its tests): urnet::snClaimNeedsGas holds
// Claim only after a claim came back needs_gas or while a known balance is
// under one claim's 0.02 TAO, never on a balance that could not be read, and
// urnet::snClaimGasTopUpTao asks for 0.02 TAO for each claim still to send.
//
// Windows held Claim only at a known balance of 0 or less, so a key short of
// one claim's gas offered a Claim the sdk then refused as needs_gas, and the
// hint asked for 0.02 TAO whatever was left to claim. The page and the dialogs
// need WinUI, so they are read from the source; the dialogs' progress takes the
// sdk's word as a plain bool (tools/sn-payout-tests.cpp).

// whitespace runs made one space, so a line break in a long call can't hide it
func claimGasFlat(source string) string {
	return strings.Join(strings.Fields(source), " ")
}

func TestClaimGasDialogsOpenOnTheSdksWord(t *testing.T) {
	wallet := claimGasFlat(stripComments(readAppSource(t, "WalletPage.cpp")))
	for _, open := range []string{
		"progress = std::make_shared<ClaimAlphaProgress>( claims_, urnet::snClaimNeedsGas(false, gas.tao.has_value(), gas.tao.value_or(0.0)));",
		"progress = std::make_shared<snpayout::LedgerClaimProgress>( v2Accounts_, urnet::snClaimNeedsGas(false, gas.tao.has_value(), gas.tao.value_or(0.0)), v2Unavailable_, TransferFloorRao());",
	} {
		if !strings.Contains(wallet, open) {
			t.Errorf("WalletPage.cpp: a claim dialog does not open on the sdk's word about the gas key: %s", open)
		}
	}
	// the progress keeps no threshold of its own: no gas balance compared with
	// a number, and the old figures gone
	compare := regexp.MustCompile(`(gasTao|\.tao)[^;\n]*[<>]=?\s*[0-9]`)
	for _, file := range []string{"SnPayoutPresentation.h", "SnPayoutPresentation.cpp", "EarningsSheets.cpp", "WalletPage.cpp"} {
		code := stripComments(readAppSource(t, file))
		for _, gone := range []string{"kSuggestedGasTao", "kLedgerClaimGasTao"} {
			if strings.Contains(code, gone) {
				t.Errorf("%s still has %s", file, gone)
			}
		}
		if match := compare.FindString(code); match != "" {
			t.Errorf("%s compares the gas balance itself: %q", file, match)
		}
	}
	header := claimGasFlat(stripComments(readAppSource(t, "SnPayoutPresentation.h")))
	for _, ctor := range []string{
		"LedgerClaimProgress(const std::vector<LedgerAccount>& accounts, bool gasShort,",
		"ClaimAlphaProgress(std::vector<EpochClaim> claims, bool gasShort);",
	} {
		if !strings.Contains(header, ctor) {
			t.Errorf("SnPayoutPresentation.h: the progress does not take the sdk's word: %s", ctor)
		}
	}
}

func TestClaimGasHintAsksTheSdk(t *testing.T) {
	sheets := stripComments(readAppSource(t, "EarningsSheets.cpp"))
	for _, c := range []struct {
		apply string
		count string
	}{
		{"void ClaimAlphaSheet::ApplyState(", "progress_->ClaimableCount()"},
		{"void ClaimLedgerSheet::ApplyState(", "progress_->ClaimCount()"},
	} {
		body := claimGasFlat(functionBody(sheets, c.apply))
		if body == "" {
			t.Fatalf("EarningsSheets.cpp: no %s", c.apply)
		}
		want := `gasHint_.Text(hstring{urnw::Format( "send_tao_to_mirror", FormatTao(urnet::snClaimGasTopUpTao(static_cast<int64_t>(` + c.count + `))), urnw::Widen(gas_.mirrorSs58))});`
		if !strings.Contains(body, want) {
			t.Errorf("%s: the funding hint does not ask the sdk for the claims still to send", c.apply)
		}
	}
}
