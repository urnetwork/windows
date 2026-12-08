// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A sign-up referral code whose check failed (the sdk ReferralCodeEntry's
// check_failed) shows a neutral note, not a red error: the code still goes
// with network create, and the server checks it there (coordinator,
// 2026-12-08, under the owner's "Fix now, through the SDK"). The field drew
// "Something went wrong." as Invalid. Enter in the field checks the code now,
// as Done does on the other apps; the box had no Enter hook, so the entry's
// CheckNow was never called. The sources are read with their comments blanked.
func TestReferralCheckFailedIsANeutralNote(t *testing.T) {
	body := referralBody(t, "LoginPage.cpp", "void LoginPage::ApplyBonusEntry(")
	requireCryptoPayOrder(t, "LoginPage::ApplyBonusEntry", body,
		"elseif(entry.verdict==urnet::ReferralCodeVerdictCheckFailed){",
		`kit::ApplySupportingText(line,Loc("referral_code_check_failed"),kit::ValidationState::NotChecked);`,
	)
	if strings.Contains(body, `Loc("something_went_wrong")`) {
		t.Error("LoginPage::ApplyBonusEntry still words a failed check as an error")
	}
}

func TestReferralCodeEnterChecksNow(t *testing.T) {
	requireCryptoPayOrder(t, "LoginPage::OnBonusCodeKeyDown",
		referralBody(t, "LoginPage.cpp", "void LoginPage::OnBonusCodeKeyDown("),
		"if(args.Key()==winrt::Windows::System::VirtualKey::Enter&&bonusEntry_){",
		"bonusEntry_.checkNow();",
	)
	requireCryptoPayOrder(t, "MainWindow::OnBonusCodeKeyDown",
		referralBody(t, "MainWindow.xaml.cpp", "void MainWindow::OnBonusCodeKeyDown("),
		"login_->OnBonusCodeKeyDown(s,e);",
	)
	// the markup with its white space removed (not through the C comment
	// stripper: an ms-appx:/// value reads as a comment there)
	xaml := strings.Join(strings.Fields(readAppSource(t, "MainWindow.xaml")), "")
	if !strings.Contains(xaml, `<TextBoxx:Name="BonusCodeBox"Style="{StaticResourceUrTextInputStyle}"TextChanged="OnBonusCodeChanged"KeyDown="OnBonusCodeKeyDown"/>`) {
		t.Error("MainWindow.xaml: BonusCodeBox does not hook KeyDown to OnBonusCodeKeyDown")
	}
}
