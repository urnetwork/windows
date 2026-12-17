// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The v1 claims total is the sdk's SnClaimsTotal (owner, 2026-12-08, through
// the coordinator: a total never read shows "-" on every app): unknown until a
// claims read answers since the coldkey was attached, the answer's after that,
// kept through a failed read, all by urnet::snClaimsTotalAfterRead, with its
// tests in the sdk. Windows already showed "-", from its own flag
// (claimsRead_) beside a bare total; the tile now draws the sdk's unknown.
func TestClaimsTotalIsTheSdks(t *testing.T) {
	page := stripComments(readAppSource(t, "WalletPage.cpp"))
	apply := functionBody(page, "void WalletPage::ApplyClaims(")
	if apply == "" {
		t.Fatal("WalletPage.cpp: no WalletPage::ApplyClaims")
	}
	for _, want := range []string{
		"claimsTotal_ = urnet::snClaimsTotalAfterRead(claimsTotal_, false, 0).value_or(urnet::SnClaimsTotal{});",
		"? urnet::snClaimsTotalAfterRead(claimsTotal_, true, totalClaimableRao)",
	} {
		if !strings.Contains(apply, want) {
			t.Errorf("ApplyClaims does not take the sdk's total: %s", want)
		}
	}
	unknown := strings.Index(apply, "if (!claimsTotal_.known) {")
	dash := strings.Index(apply, `SetStatValue(w_.UnclaimedValue(), L"-", false);`)
	if unknown < 0 || dash < unknown {
		t.Error(`ApplyClaims does not draw the sdk's unknown total as "-"`)
	}
	header := stripComments(readAppSource(t, "WalletPage.h"))
	if !strings.Contains(header, "urnet::SnClaimsTotal claimsTotal_{};") {
		t.Error("WalletPage.h does not hold the sdk's total")
	}
	for _, source := range []string{page, header} {
		for _, gone := range []string{"claimsRead_", "totalClaimableRao_"} {
			if strings.Contains(source, gone) {
				t.Errorf("the page keeps its own total or flag: %s", gone)
			}
		}
	}
}

// A claims read out keeps the last known total (owner, 2026-12-08, through the
// coordinator: no app blanks it during a re-read; the sdk's
// SnClaimsTotalReadStarted)
func TestClaimsTotalRereadKeepsTheTotal(t *testing.T) {
	page := stripComments(readAppSource(t, "WalletPage.cpp"))
	load := functionBody(page, "void WalletPage::LoadClaims(")
	started := strings.Index(load, "const uint32_t read = v1Reads_.Start();")
	kept := strings.Index(load, "claimsTotal_ = urnet::snClaimsTotalReadStarted(claimsTotal_).value_or(urnet::SnClaimsTotal{});")
	if started < 0 || kept < started {
		t.Error("WalletPage::LoadClaims does not keep the total through the sdk while the read is out")
	}
}
