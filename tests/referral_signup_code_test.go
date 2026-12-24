// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The sign-up form's referral code field is the sdk's ReferralCodeEntry
// (owner 2026-12-08: "Fix now, through the SDK"; audit item 19). The page
// kept its own copy of the field's rule: its own 400 ms debounce, its own
// online check, and network create carried the code only once that check had
// passed (bonusValid_ && !bonusCapped_), so a code pasted and submitted within
// the debounce, or one whose check failed, created a network with no
// referrer. The other apps sent any typed code the check had not refused.
// LoginPage.cpp is read with its comments blanked, so prose can neither
// satisfy nor fail a check.

func signUpReferralBody(t *testing.T, signature string) string {
	t.Helper()
	return cryptoPayCode(DefinitionBody(t, "LoginPage.cpp", StripComments(ReadAppSource(t, "LoginPage.cpp")), signature))
}

// Network create carries the sdk's create_code: the typed code unless its
// check said it is invalid or capped, whatever the page has drawn so far.
func TestSignUpSendsTheSdksReferralCode(t *testing.T) {
	create := signUpReferralBody(t, "void LoginPage::SubmitCreate(")
	requireCryptoPayOrder(t, "LoginPage::SubmitCreate", create,
		"if(bonusEntry_){",
		"if(constautoentry=bonusEntry_.getSnapshot();entry&&!entry->create_code.empty()){",
		"params.referralCode=entry->create_code;",
		"Sdk().CreateNetwork(params,std::move(answered));")
	for _, own := range []string{"bonusValid_", "bonusCapped_", "BonusCodeBox().Text()"} {
		if strings.Contains(create, own) {
			t.Errorf("SubmitCreate decides the referral code itself (%s): network create carries the sdk's create_code", own)
		}
	}
}

// The field is one sdk entry per create form: every edit goes to it, its
// snapshot draws the line or the chip on the UI thread for the open form
// only, and the page keeps no debounce, check or verdict of its own.
func TestSignUpReferralFieldIsTheSdksEntry(t *testing.T) {
	requireCryptoPayOrder(t, "LoginPage::OpenBonusEntry", signUpReferralBody(t, "void LoginPage::OpenBonusEntry("),
		"CloseBonusEntry();",
		"if(!Sdk().apiReady())return;",
		"bonusEntry_=urnet::newReferralCodeEntry(Sdk().api());",
		"bonusEntrySub_=bonusEntry_.addListener(",
		"queue.TryEnqueue([weak,generation,entry=std::move(*entry)]{",
		"if(generation!=page.bonusEntryGeneration_)return;",
		"page.ApplyBonusEntry(entry);")
	requireCryptoPayOrder(t, "LoginPage::CloseBonusEntry", signUpReferralBody(t, "void LoginPage::CloseBonusEntry("),
		"++bonusEntryGeneration_;",
		"bonusEntrySub_=urnet::Sub{};",
		"if(bonusEntry_)bonusEntry_.close();",
		"bonusEntry_=urnet::ReferralCodeEntry{};")
	requireCryptoPay(t, "LoginPage::OnBonusCodeChanged", signUpReferralBody(t, "void LoginPage::OnBonusCodeChanged("),
		"if(bonusEntry_)bonusEntry_.setCode(urnw::Narrow(w_.BonusCodeBox().Text().c_str()));")
	requireCryptoPayOrder(t, "LoginPage::EnterCreateStep", signUpReferralBody(t, "void LoginPage::EnterCreateStep("),
		"OpenBonusEntry();", "ShowLoginStep(LoginStep::Create);")
	requireCryptoPay(t, "LoginPage::ShowLoginStep", signUpReferralBody(t, "void LoginPage::ShowLoginStep("),
		"if(step!=LoginStep::Create)CloseBonusEntry();")
	requireCryptoPayOrder(t, "LoginPage::ApplyBonusEntry", signUpReferralBody(t, "void LoginPage::ApplyBonusEntry("),
		"if(entry.verdict==urnet::ReferralCodeVerdictValid){",
		`w_.BonusAppliedText().Text(Loc("referral_bonus_applied_2"));`,
		"if(entry.verdict==urnet::ReferralCodeVerdictCapped){",
		`Loc("referral_code_capped")`,
		"elseif(entry.verdict==urnet::ReferralCodeVerdictInvalid){",
		`Loc("invalid_referral_code")`,
		"elseif(entry.verdict==urnet::ReferralCodeVerdictCheckFailed){",
		`Loc("referral_code_check_failed")`)

	page := cryptoPayCode(ReadAppSource(t, "LoginPage.cpp"))
	header := cryptoPayCode(ReadAppSource(t, "LoginPage.h"))
	for _, own := range []string{"validateReferralCode(", "bonusCheckTimer_", "ValidateBonusCodeNow(", "ApplyBonusValidation("} {
		if strings.Contains(page, own) || strings.Contains(header, own) {
			t.Errorf("LoginPage keeps its own referral code rule (%s): the sdk's ReferralCodeEntry debounces and checks the code", own)
		}
	}
}
