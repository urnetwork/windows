// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The account points (owner, 2026-12-08, through the coordinator: account
// points join the earnings work in the sdk): the Earnings page reloads them
// through the sdk's AccountPointsViewController, one per sign-in on the
// session's Api, which reads them, sums them by event and keeps a load state
// in which a failed reload keeps the figures shown, with its tests in the sdk.
// Windows read and bucketed them itself, and wiped the figures to "-" when a
// reload failed. The Refer page's referral figure is the sdk's sum too.
func TestAccountPointsAreTheSdks(t *testing.T) {
	page := stripComments(readAppSource(t, "WalletPage.cpp"))
	for _, want := range []string{
		"accountPointsVc_.emplace(Sdk().api().openAccountPointsViewController());",
		"if (accountPointsVc_) accountPointsVc_->refresh();",
		"accountPointsSub_.emplace(accountPointsVc_->addSnapshotListener(",
	} {
		if !strings.Contains(page, want) {
			t.Errorf("WalletPage.cpp does not read the points through the sdk: %s", want)
		}
	}
	load := functionBody(page, "void WalletPage::LoadPoints(")
	if strings.Contains(load, "getAccountPoints") {
		t.Error("WalletPage::LoadPoints reads the points itself")
	}
	// the figures go to "-" only while nothing is loaded: a failed reload keeps them
	apply := functionBody(page, "void WalletPage::ApplyPoints(")
	unloaded := strings.Index(apply, "if (snapshot.load_state != urnet::AccountPointsLoadLoaded) {")
	dash := strings.Index(apply, `SetStatValue(w_.PointsHeadlineValue(), L"-", false);`)
	if unloaded < 0 || dash < unloaded || strings.Contains(apply, "Fetch::Failed") {
		t.Error("WalletPage::ApplyPoints wipes the figures other than while nothing is loaded")
	}
	if !strings.Contains(functionBody(page, "void WalletPage::ResetForSignOut("), "CloseAccountPoints();") {
		t.Error("a sign-out keeps the departed account's points controller")
	}
	for _, gone := range []string{"kEventPayout", "kEventReferral", "nanoPointsToPoints(point.point_value)"} {
		if strings.Contains(page, gone) {
			t.Errorf("WalletPage.cpp keeps its own bucketing: %s", gone)
		}
	}
	referrals := stripComments(readAppSource(t, "ReferralsPage.cpp"))
	if !strings.Contains(referrals, "urnet::accountPointsSumsOf(result->network_points)") ||
		strings.Contains(referrals, "kEventReferral") {
		t.Error("ReferralsPage.cpp sums the referral points itself")
	}
}
