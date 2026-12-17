// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A failed v1 claims read (owner, 2026-12-08: "Fix now, through the SDK"; the
// coordinator chose Android's behaviour for every app): the read keeps the
// claims last read and the Unclaimed tile says why under their figure, in a
// line chosen by the sdk's kind of the read's error
// (urnet::snClaimsReadErrorKind: unreachable, connect_wallet or other, with
// its tests in the sdk). Windows blanked the tile to "-" and showed the
// sdk's message as it came for every code. The failure takes no read's place
// (ClaimReads::Applies, tools/sn-payout-tests.cpp), so Claim still waits for
// a read after the last claim's Done. The page needs WinUI, so it is read
// from the source.

func TestClaimsReadFailureKindIsTheSdks(t *testing.T) {
	page := stripComments(readAppSource(t, "WalletPage.cpp"))
	text := functionBody(page, "hstring ClaimsReadFailureText(")
	if text == "" {
		t.Fatal("WalletPage.cpp: no ClaimsReadFailureText")
	}
	for _, want := range []string{
		"const std::string kind = urnet::snClaimsReadErrorKind(code, message);",
		`if (kind == urnet::SnClaimsReadErrorKindUnreachable) return Loc("chain_rpc_unreachable");`,
		`if (kind == urnet::SnClaimsReadErrorKindConnectWallet) return Loc("connect_wallet_first");`,
		"return H(message);",
	} {
		if !strings.Contains(text, want) {
			t.Errorf("ClaimsReadFailureText: %s", want)
		}
	}
}

func TestClaimsReadFailureKeepsTheClaims(t *testing.T) {
	page := stripComments(readAppSource(t, "WalletPage.cpp"))
	apply := functionBody(page, "void WalletPage::ApplyClaims(")
	if apply == "" {
		t.Fatal("WalletPage.cpp: no WalletPage::ApplyClaims")
	}
	keep := strings.Index(apply, "if (!v1Reads_.Applies(read)) return;")
	replace := strings.Index(apply, "claims_ = claims;")
	if keep < 0 || replace < 0 || replace < keep {
		t.Fatal("ApplyClaims: a failed read does not keep the claims")
	}
	// the kept branch changes no claims and takes no read's place
	kept := apply[keep:strings.Index(apply, "} else {")]
	for _, changed := range []string{"claims_ =", "snClaimsTotalAfterRead(claimsTotal_, true", "schedule_ =", "v1Reads_.Apply("} {
		if strings.Contains(kept, changed) {
			t.Errorf("ApplyClaims: a failed read changes what the last read listed, or takes its place: %s", changed)
		}
	}
	for _, want := range []string{
		"const bool keep = state == Fetch::Failed && Sdk().hasDevice();",
		// under the kept figure, in its note's place
		"state == Fetch::Failed ? ClaimsReadFailureText(error)",
		// no read answered yet: the line says why under "-"
		`w_.UnclaimedNote().Text(keep ? ClaimsReadFailureText(error) : Loc("earnings_claims_need_session"));`,
	} {
		if !strings.Contains(apply, want) {
			t.Errorf("ApplyClaims: %s", want)
		}
	}
	if strings.Contains(apply, "SnErrorText(error)") || strings.Contains(apply, `Loc("something_went_wrong")`) {
		t.Error("ApplyClaims: a failed read says the app's own words")
	}
	// a new coldkey or account keeps none of the last one's claims, and its
	// total is unknown again (TestClaimsTotalIsTheSdks)
	if strings.Count(page, "claimsTotal_ = {};") != 2 {
		t.Error("WalletPage.cpp: a reset does not forget that a claims read answered")
	}
}
