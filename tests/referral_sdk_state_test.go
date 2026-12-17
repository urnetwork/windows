// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The referral program is the sdk's ReferralCodeViewController (owner
// 2026-12-08: "Fix now, through the SDK"; the first slice of everyone onto
// Referral). The app polled GET /account/referral-code itself, twice (the
// balance store and the Account page) and once more for the account menu's
// Share, kept its own load state (ReferralCodeState.h, ReferralTotalsState.h),
// its own terms with their defaults and GiB/day conversion, and looked the
// referral network up and set it itself, where a transport failure on set read
// "Invalid referral code". The sources are read with their comments blanked,
// so prose can neither satisfy nor fail a check.

func referralCode(t *testing.T, name string) string {
	t.Helper()
	return cryptoPayCode(readAppSource(t, name))
}

func referralBody(t *testing.T, name, signature string) string {
	t.Helper()
	return cryptoPayCode(definitionBody(t, name, stripComments(readAppSource(t, name)), signature))
}

// The store opens one controller per sign-in on the session's Api (the app
// holds a device only while a session is attached), runs its poll while the
// window shows, keeps its snapshot on the UI thread for this session only, and
// closes it at sign-out.
func TestReferralStoreOpensTheSdkControllerOnTheApi(t *testing.T) {
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::StartReferral",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::StartReferral("),
		"StopReferral();",
		"if(!sdk_.apiReady()||!sdk_.IsLoggedIn())return;",
		"referralVc_=sdk_.api().openReferralCodeViewController();",
		"referralSub_=referralVc_.addSnapshotListener(",
		"queue.TryEnqueue([this,generation,snapshot=std::move(*snapshot)]{",
		"if(generation!=generation_)return;",
		"ApplyReferral(snapshot);",
		"referral_=referralVc_.getSnapshot();",
		"if(visible_)referralVc_.start();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::StopReferral",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::StopReferral("),
		"referralSub_=urnet::Sub{};",
		"referralVc_.close();",
		"referralVc_=urnet::ReferralCodeViewController{};",
		"referral_.reset();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Start",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::Start("),
		"++generation_;", "StartReferral();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Stop",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::Stop("),
		"++generation_;", "StopReferral();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::SetVisible",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::SetVisible("),
		"if(referralVc_)referralVc_.stop();", "if(referralVc_)referralVc_.start();")
	// a read that landed is celebrated against the baseline; every snapshot is
	// published to the readers
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ApplyReferral",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::ApplyReferral("),
		"referral_=snapshot;",
		"if(snapshot.load_state==urnet::ReferralLoadLoaded){MaybeCelebrateReferrals(snapshot.referral_code,snapshot.total_referrals);}",
		"Publish();")
	requireCryptoPay(t, "SubscriptionBalanceStore::RetryReferral",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::RetryReferral("),
		"referralVc_.retry();")
	requireCryptoPay(t, "SubscriptionBalanceStore::RefreshReferralNetwork",
		referralBody(t, "SubscriptionBalance.cpp", "void SubscriptionBalanceStore::RefreshReferralNetwork("),
		"referralVc_.refreshReferralNetwork();")
	// an outcome reaches its sheet on the UI thread, and not after a sign-out
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ReferralOutcomeCallback",
		referralBody(t, "SubscriptionBalance.cpp",
			"urnet::ReferralNetworkUpdateCallback SubscriptionBalanceStore::ReferralOutcomeCallback("),
		"queue.TryEnqueue(", "if(generation!=generation_)return;", "if(done)done(outcome);")
}

// No screen reads or changes the referral program through the api itself:
// the code, its counts and the referral network come from the controller.
func TestReferralApiCallsGoThroughTheController(t *testing.T) {
	root := repositoryRoot(t)
	var files []string
	for _, pattern := range []string{"*.cpp", "*.h"} {
		matches, err := filepath.Glob(filepath.Join(root, "app", "src", "App", pattern))
		if err != nil {
			t.Fatal(err)
		}
		files = append(files, matches...)
	}
	if len(files) == 0 {
		t.Fatal("no app sources found")
	}
	for _, file := range files {
		data, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		code := cryptoPayCode(string(data))
		for _, call := range []string{
			"getNetworkReferralCode(", "getReferralNetwork(", "setNetworkReferral(",
			"api().unlinkReferralNetwork(",
		} {
			if strings.Contains(code, call) {
				t.Errorf("%s calls %s itself: the sdk's ReferralCodeViewController reads and changes the referral program",
					filepath.Base(file), call)
			}
		}
	}
}

// The app's own copies of the referral rules are gone: the load state
// headers, the terms with their defaults, and the GiB/day conversion.
func TestReferralAppRulesAreGone(t *testing.T) {
	root := repositoryRoot(t)
	for _, gone := range []string{
		filepath.Join("app", "src", "App", "ReferralCodeState.h"),
		filepath.Join("app", "src", "App", "ReferralTotalsState.h"),
		filepath.Join("app", "tools", "referral-code-tests.cpp"),
		filepath.Join("app", "tools", "referral-totals-tests.cpp"),
	} {
		if _, err := os.Stat(filepath.Join(root, gone)); err == nil {
			t.Errorf("%s is back: the sdk snapshot's load state decides what a referral figure shows", gone)
		}
	}
	header := referralCode(t, "SubscriptionBalance.h")
	for _, rule := range []string{"structReferralTerms{", "PaidReferrals(int64_t", "EarnedGibPerDay(int64_t",
		"ReferralCodeFetchreferral_", "ReferralTotalsFetchtotals_"} {
		if strings.Contains(header, rule) {
			t.Errorf("SubscriptionBalance.h keeps the app's own referral rule %s", rule)
		}
	}
	source := referralCode(t, "SubscriptionBalance.cpp")
	for _, rule := range []string{"GibPerDay(", "TermsFromResult(", "referralTimer_", "URNW_SDK_REFERRAL_TERMS",
		"FetchReferral("} {
		if strings.Contains(source, rule) {
			t.Errorf("SubscriptionBalance.cpp keeps the app's own referral rule %s", rule)
		}
	}
	project := readAppSource(t, "App.vcxproj")
	for _, gone := range []string{"ReferralCodeState.h", "ReferralTotalsState.h"} {
		if strings.Contains(project, gone) {
			t.Errorf("App.vcxproj still lists %s", gone)
		}
	}
}

// A referral count is drawn only once a read landed, by the sdk's load state:
// never "0" or "0 / 20" while loading or after a failed read with nothing
// shown (audit item 18, which this card shared), and the terms, the paid
// referrals, the earned GiB/day and the cap are the snapshot's.
func TestReferralCountsDrawByTheSdkLoadState(t *testing.T) {
	apply := referralBody(t, "ReferralCard.cpp", "void ReferralCard::Apply(")
	requireCryptoPayOrder(t, "ReferralCard::Apply", apply,
		"conststd::optional<urnet::ReferralSnapshot>referral=Balance().Referral();",
		"constboolloaded=loadState==urnet::ReferralLoadLoaded;",
		"constboolcrowned=loaded&&0<total;",
		"if(loaded){",
		"}elseif(loadState==urnet::ReferralLoadFailed){",
		"Balance().RetryReferral();",
		"if(loaded){constint64_tcap=std::max<int64_t>(1,referral->max_referrals);",
		"constint64_tjoined=std::clamp<int64_t>(referral->paid_referrals,0,cap);",
		"constboolcapped=referral->capped;",
		`L"/"`,
		"referral->earned_gib_per_day",
		`Loc("referral_panel_none")`)
	page := referralBody(t, "ReferralsPage.cpp", "FieldState TotalsFieldState(")
	requireCryptoPay(t, "ReferralsPage TotalsFieldState", page,
		"referral->load_state==urnet::ReferralLoadLoaded)returnFieldState::Loaded;",
		"referral->load_state==urnet::ReferralLoadFailed)returnFieldState::Failed;")
	window := referralBody(t, "MainWindow.xaml.cpp", "void MainWindow::ApplyBalance(")
	requireCryptoPayOrder(t, "MainWindow::ApplyBalance", window,
		"conststd::optional<urnet::ReferralSnapshot>referral=Balance().Referral();",
		"if(referralLoad==urnet::ReferralLoadLoaded){",
		`urnw::Format("referral_bonus",referral->earned_gib_per_day)`,
		`Loc(referralLoad==urnet::ReferralLoadFailed?"something_went_wrong":"loading")`)
	retry := referralBody(t, "MainWindow.xaml.cpp", "void MainWindow::OnRetryReferralTotals(")
	requireCryptoPay(t, "MainWindow::OnRetryReferralTotals", retry, "Balance().RetryReferral();")
}

// The referral network row and its update sheet draw the snapshot's referral
// network (a lookup that did not answer is a failure, never "None") and change
// it through the controller, whose outcome kinds the sheet words: a code no
// network has, a used-up code, and a failed request each have their own line,
// and a failed request is never worded as an invalid code (audit item 20).
// Update is enabled by the sdk's complete-code rule.
func TestReferralNetworkSheetWordsTheSdksOutcomes(t *testing.T) {
	sheet := func(signature string) string {
		return referralBody(t, "SettingsSheets.cpp", signature)
	}
	requireCryptoPay(t, "ReferralNetworkSheet::Load", sheet("void ReferralNetworkSheet::Load("),
		"urnw::pages::Balance().RefreshReferralNetwork();")
	requireCryptoPay(t, "ReferralNetworkSheet::Submit", sheet("void ReferralNetworkSheet::Submit("),
		"urnw::pages::Balance().UpdateReferralNetwork(", "self->ApplyOutcome(outcome);")
	requireCryptoPayOrder(t, "ReferralNetworkSheet::Unlink", sheet("void ReferralNetworkSheet::Unlink("),
		"urnw::pages::Balance().UnlinkReferralNetwork(", "self->DisarmUnlink();", "self->ApplyOutcome(outcome);")
	requireCryptoPayOrder(t, "ReferralNetworkSheet::ApplyOutcome", sheet("void ReferralNetworkSheet::ApplyOutcome("),
		"if(outcome==urnet::ReferralNetworkUpdateOutcomeLinked){",
		"ShowRoyalWelcome();",
		"if(outcome==urnet::ReferralNetworkUpdateOutcomeUnlinked){",
		`if(outcome==urnet::ReferralNetworkUpdateOutcomeInvalid){ShowError(Loc("invalid_referral_code_please_try_again"));}`,
		`elseif(outcome==urnet::ReferralNetworkUpdateOutcomeCapped){ShowError(Loc("referral_code_capped"));}`,
		`else{ShowError(Loc("something_went_wrong"));}`)
	requireCryptoPayOrder(t, "ReferralNetworkSheet::ApplyCurrent", sheet("void ReferralNetworkSheet::ApplyCurrent("),
		"urnw::pages::Balance().Referral();",
		"if(network==urnet::ReferralNetworkStateLinked){state=FieldState::Loaded;",
		"elseif(network==urnet::ReferralNetworkStateNone){state=FieldState::Empty;",
		"elseif(network==urnet::ReferralNetworkStateFailed){state=FieldState::Failed;",
		"if(currentState_==state&&currentName_==name)return;")
	gate := sheet("void ReferralNetworkSheet::ApplyGate(")
	requireCryptoPay(t, "ReferralNetworkSheet::ApplyGate", gate,
		"urnet::referralCodeComplete(Narrow(codeBox_.Text().c_str()))&&!updating&&sdk_.IsLoggedIn()")
	all := referralCode(t, "SettingsSheets.cpp")
	for _, own := range []string{"6<=code.size()", "code.size()<6"} {
		if strings.Contains(all, own) {
			t.Errorf("SettingsSheets.cpp gates the referral code itself (%s)", own)
		}
	}
	if strings.Count(all, `Loc("invalid_referral_code_please_try_again")`) != 1 {
		t.Error(`SettingsSheets.cpp words more than the invalid outcome "invalid_referral_code_please_try_again"`)
	}

	settings := func(signature string) string {
		return referralBody(t, "SettingsPage.cpp", signature)
	}
	requireCryptoPay(t, "SettingsPage::LoadReferral", settings("void SettingsPage::LoadReferral("),
		"Balance().RefreshReferralNetwork();", "ApplyReferralNetwork();")
	requireCryptoPay(t, "SettingsPage::OnReferral", settings("void SettingsPage::OnReferral("),
		"ApplyReferralNetwork();", "if(referralSheet_)referralSheet_->OnReferral();")
	requireCryptoPayOrder(t, "SettingsPage::ApplyReferralNetwork", settings("void SettingsPage::ApplyReferralNetwork("),
		"if(state==urnet::ReferralNetworkStateLinked){ApplyValue(referralNetworkValue_,referral->referral_network_name);",
		"elseif(state==urnet::ReferralNetworkStateNone){ApplyValue(referralNetworkValue_,std::string());",
		"elseif(state==urnet::ReferralNetworkStateFailed){ApplyFieldState(referralNetworkValue_,FieldState::Failed);")
	requireCryptoPay(t, "MainWindow::OnBalanceChanged",
		referralBody(t, "MainWindow.xaml.cpp", "void MainWindow::OnBalanceChanged("),
		"if(settings_)settings_->OnReferral();")
}
