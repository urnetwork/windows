// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The royal welcome, shown when a referral network is linked, names both
// bonuses from the sdk's referral snapshot: "you get +A GiB/day and your
// friend gets +B GiB/day" (coordinator, 2026-12-08, under the owner's "Fix now,
// through the SDK"). It said "you and your friend each get +N" with the bonus
// per referral, one figure for two terms: the referred bonus this network gets
// and the bonus per referral its friend gets. The sources are read with their
// comments blanked, so prose can neither satisfy nor fail a check.
func TestRoyalWelcomeNamesBothBonuses(t *testing.T) {
	body := referralBody(t, "SettingsSheets.cpp", "StackPanel MakeRoyalWelcomePanel(")
	requireCryptoPayOrder(t, "MakeRoyalWelcomePanel", body,
		`urnw::Format("referral_royal_welcome_bonuses",`,
		"referral?referral->referred_bonus_gib_per_day:0,",
		"referral?referral->bonus_gib_per_day:0)",
	)
}

// The "each get" copy is retired: no source looks it up.
func TestRoyalWelcomeEachCopyIsRetired(t *testing.T) {
	for _, name := range []string{"SettingsSheets.cpp", "ReferralsPage.cpp", "SettingsPage.cpp", "AccountPage.cpp"} {
		if strings.Contains(referralCode(t, name), "referral_royal_welcome_detail") {
			t.Errorf("%s still looks up referral_royal_welcome_detail", name)
		}
	}
}
