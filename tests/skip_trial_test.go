// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The yearly plan by card can be paid at once, without its free trial (owner,
// 2026-12-23: "if a user wants to pay and skip the trial, we should support
// that"). Until then every yearly card purchase got the free days, so nobody who
// could get a trial could pay. Each page that starts the trial has a second
// button; its checkouts, the payment sheet first and then the sessions behind it,
// ask the server to leave the trial out, and no other checkout does. Whether the
// button stands there is the sdk's rule (sdk/stripe_skip_trial_test.go). C++/WinRT
// can't be compiled here, so the surfaces are read from their sources.

// Every checkout of an attempt carries its choice, and only the second button's (or
// the trial question's other way) is one without the trial.
func TestSkipTrialReachesEveryCheckout(t *testing.T) {
	requireCryptoPayOrder(t, "UpgradeSheet::BeginCheckout", trialCardSheetBody(t, "void UpgradeSheet::BeginCheckout("),
		"skipTrial_=skipTrial;",
		"withoutTrial_=skipTrial;",
		"skipTrialButton_.SetHeld(true);",
		`EmitPurchase("started");`)
	requireCryptoPayOrder(t, "UpgradeSheet::RequestPaymentSheet", trialCardSheetBody(t, "void UpgradeSheet::RequestPaymentSheet("),
		"if(skipTrial_)args.skip_trial=true;",
		"sdk_.api().stripePaymentSheet(")
	requireCryptoPayOrder(t, "UpgradeSheet::RequestSession", trialCardSheetBody(t, "void UpgradeSheet::RequestSession("),
		"if(skipTrial_)args.skip_trial=true;",
		"sdk_.api().createStripeCheckoutSession(")
	sheet := cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.cpp")))
	for _, once := range []string{".stripePaymentSheet(", ".createStripeCheckoutSession(", "skipTrial_=skipTrial;", "self->BeginCheckout(true);};"} {
		if count := strings.Count(sheet, once); count != 1 {
			t.Errorf("BalanceSheets.cpp: %d of %q, want 1", count, once)
		}
	}
	// a purchase affordance that comes back brings the second button with it
	if back, held := strings.Count(sheet, "methods_.SetEnabled(true);"), strings.Count(sheet, "skipTrialButton_.SetHeld(false);"); back != held {
		t.Errorf("BalanceSheets.cpp: the methods come back in %d places, the second button in %d", back, held)
	}

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	requireCryptoPayOrder(t, "MainWindow::ShowUpgradeCheckout",
		cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowUpgradeCheckout(")),
		"self->ShowUpgradeCheckout(yearly,skipTrial);",
		"urnw::UpgradeSheet::CreateForCheckout(",
		"yearly,urnw::cryptopay::kMethodCard,skipTrial);",
		"self->ShowUpgradeCheckout(yearly,skipTrial);")
}

// After a free trial that the server refused, the button asks first, with the price
// that is charged today (owner, 2026-12-29). Only the question's own button goes on,
// and whether to ask is the sdk's rule (sdk/stripe_refused_start_test.go).
func TestAfterARefusedTrialPayingWithoutItAsksFirst(t *testing.T) {
	requireCryptoPayOrder(t, "UpgradeSheet::BeginCheckout", trialCardSheetBody(t, "void UpgradeSheet::BeginCheckout("),
		"if(skipTrial&&!payNowAgreed&&AskPayNow())return;",
		"checkingOut_=true;",
		`EmitPurchase("started");`,
		"RequestPaymentSheet();")
	requireCryptoPayOrder(t, "UpgradeSheet::AskPayNow", trialCardSheetBody(t, "bool UpgradeSheet::AskPayNow("),
		"question=PayNowQuestionNow();",
		"if(!question)returnfalse;",
		"payNowAsked_=question;",
		"FormatMoney(question->price_usd,page.currency)",
		`Format("trial_refused_pay_title",today)`,
		`Format("trial_refused_pay_time",Widen(FormatLocalDateTime(question->retry_time_unix_millis)))`,
		`question->first_year?hstring{Format("trial_refused_pay_charge_offer",today,Widen(FormatMoney(question->renewal_usd,page.currency)))}`,
		`Format("trial_refused_pay_charge",today)`,
		`Format("trial_refused_pay_now",today)`,
		"ShowPage(Page::PayNowQuestion);")
	requireCryptoPayOrder(t, "UpgradeSheet::PayNowQuestionNow", trialCardSheetBody(t, "std::optional<urnet::StripePayNowQuestion> UpgradeSheet::PayNowQuestionNow("),
		"OfferPageFor(snapshot.offer,snapshot.tier);",
		"returnsdk_.api().stripePayNowQuestion(page.firstCharge,page.offer?page.renewal:page.firstCharge);")
}

// A yes to today's charge counts for one press, one price and one offer. The start gets
// it as an argument: one that doesn't happen (a checkout runs already, the sign-in ended)
// keeps none for the next press.
func TestPayNowYesCountsForOneStart(t *testing.T) {
	sheet := cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.cpp")))
	header := cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.h")))
	if strings.Contains(sheet+header, "payNowAgreed_") {
		t.Error("the sheet keeps the yes")
	}
	requireCryptoPay(t, "BalanceSheets.h", header, "voidBeginCheckout(boolskipTrial=false,boolpayNowAgreed=false);")
	requireCryptoPay(t, "UpgradeSheet::Build", sheet,
		"payNowButton_.Click([weak=weak_from_this()](autoconst&,autoconst&){if(autoself=weak.lock())self->AnswerPayNow();});")
	requireCryptoPay(t, "UpgradeSheet::AnswerPayNow", trialCardSheetBody(t, "void UpgradeSheet::AnswerPayNow("),
		// a closed sheet and a page that has moved on have no yes
		"if(closed_||page_!=Page::PayNowQuestion)return;"+
			"if(PayNowYesCounts(payNowAsked_,PayNowQuestionNow())){ShowPage(Page::Products);BeginCheckout(true,true);}"+
			"elseif(!AskPayNow()){ShowPage(Page::Products);}")
	if strings.Count(sheet, "BeginCheckout(true,true)") != 1 || strings.Count(sheet, "BeginCheckout(true)") != 1 || strings.Count(sheet, "AnswerPayNow()") != 2 {
		t.Error("BalanceSheets.cpp: another way than the question's button pays without the trial")
	}
	// whether the question is still the same is App/PricePresentation.h's PayNowYesCounts,
	// with a case in tools/offer-page-tests.cpp
}

// A trial, or any card purchase, that was started too often says when it can start
// again, at the first stage that is refused: every later one would be too.
func TestATrialStartedTooOftenSaysWhenItCanStartAgain(t *testing.T) {
	requireCryptoPayOrder(t, "UpgradeSheet::RequestPaymentSheet", trialCardSheetBody(t, "void UpgradeSheet::RequestPaymentSheet("),
		"StartLimitLine(urnet::stripePaymentSheetRefusedStart(result->error,trial))",
		"if(startLimit){self->ShowCheckoutError(*startLimit);return;}",
		"self->RequestSession(true);")
	requireCryptoPayOrder(t, "UpgradeSheet::RequestSession", trialCardSheetBody(t, "void UpgradeSheet::RequestSession("),
		"StartLimitLine(urnet::stripeCheckoutRefusedStart(result->error,trial))",
		"if(startLimit){self->ShowCheckoutError(*startLimit);return;}",
		"self->RequestSession(false);")
	sheet := cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.cpp")))
	requireCryptoPay(t, "BalanceSheets.cpp StartLimitLine", sheet,
		`if(!refused)returnstd::nullopt;if(refused->line==urnet::StripeRefusedStartLineTrial){returnhstring{Format("trial_refused_try_after",Widen(FormatLocalDateTime(refused->retry_time_unix_millis)))};}`,
		`if(refused->line==urnet::StripeRefusedStartLineGeneral){returnhstring{Format("purchase_refused_try_after",Widen(FormatLocalDateTime(refused->retry_time_unix_millis)))};}returnstd::nullopt;`)
}

// The button follows the plan, the method and the server's prices on every page.
func TestSkipTrialButtonFollowsThePage(t *testing.T) {
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::FetchStripeTrial",
		balanceStoreBody(t, "void SubscriptionBalanceStore::FetchStripeTrial("),
		"stripePrices_=std::move(result);", "Publish();")
	requireCryptoPay(t, "SubscriptionBalanceStore::SkipTrialButtonFor",
		balanceStoreBody(t, "std::string SubscriptionBalanceStore::SkipTrialButtonFor("),
		"returnurnet::stripeSkipTrialButton(stripePrices_,PlanName(yearly),card);")

	requireCryptoPay(t, "UpgradeSheet::ApplySkipTrial", trialCardSheetBody(t, "void UpgradeSheet::ApplySkipTrial("),
		"balance_.SkipTrialButtonFor(plans_.Yearly(),!cryptopay::IsCoin(methods_.Method()))")
	for _, signature := range []string{
		"void UpgradeSheet::Build(", // the plan cards' onSelect
		"void UpgradeSheet::ApplyMethod(",
		"std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForCheckout(",
	} {
		requireCryptoPay(t, signature, trialCardSheetBody(t, signature), "ApplySkipTrial();")
	}

	onboarding := StripComments(ReadAppSource(t, "Onboarding.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "Onboarding.cpp", onboarding, signature))
	}
	requireCryptoPayOrder(t, "Onboarding::ApplySkipTrial", body("void Onboarding::ApplySkipTrial("),
		"pickerOffer.active=offerEnabled_&&balance_.offer.active;",
		"welcomeSkipTrial_.Update(Balance().SkipTrialButtonFor(plans_.Yearly(),card),balance_.tier,pickerOffer);",
		"offerSkipTrial_.Update(Balance().SkipTrialButtonFor(true,card),balance_.tier,balance_.offer);")
	requireCryptoPay(t, "Onboarding::ApplyMethod", body("void Onboarding::ApplyMethod("), "ApplySkipTrial();")
	requireCryptoPayOrder(t, "Onboarding::BuildWelcome", body("StackPanel Onboarding::BuildWelcome("),
		"self->ApplySkipTrial();",
		"welcomeSkipTrial_.onClick=[weak=weak_from_this()]{if(autoself=weak.lock())self->StartCheckout(true,true);};")
	requireCryptoPay(t, "Onboarding::BuildOffer", body("StackPanel Onboarding::BuildOffer("),
		"offerSkipTrial_.onClick=[weak=weak_from_this()]{if(autoself=weak.lock())self->StartCheckout(true,true);};")
}

// Without the button its room stays, invisible to everyone; with no trial to skip
// there is none. The line under it is today's charge.
func TestSkipTrialRoomStaysEmpty(t *testing.T) {
	source := StripComments(ReadAppSource(t, "SkipTrialButton.cpp"))
	requireCryptoPayOrder(t, "SkipTrialButton::Apply",
		cryptoPayCode(DefinitionBody(t, "SkipTrialButton.cpp", source, "void SkipTrialButton::Apply(")),
		"constboolshown=button_==urnet::StripeSkipTrialButtonShown;",
		"root_.Visibility(button_==urnet::StripeSkipTrialButtonNone?Visibility::Collapsed:Visibility::Visible);",
		"root_.Opacity(shown?1.0:0.0);",
		"pay_.IsEnabled(shown&&!held_);",
		"AccessibilityView::Raw")
	requireCryptoPay(t, "SkipTrialButton::Update",
		cryptoPayCode(DefinitionBody(t, "SkipTrialButton.cpp", source, "void SkipTrialButton::Update(")),
		"PaidTodayTerms(OfferPageFor(offer,tier))")
	project := ReadAppSource(t, "App.vcxproj")
	for _, want := range []string{`<ClInclude Include="SkipTrialButton.h" />`, `<ClCompile Include="SkipTrialButton.cpp" />`} {
		if !strings.Contains(project, want) {
			t.Errorf("App.vcxproj: missing %s", want)
		}
	}

	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	for key, english := range map[string]string{
		"plan_skip_trial_pay_now": "Skip the trial and pay now",
		"trial_start_with_card":   "Start the free trial with a card",
		"trial_rule_note":         "The free trial needs a card. One free trial per account and per card.",
	} {
		if !readCatalogTaggedKeys(string(tagged))[key] {
			t.Errorf("%s is not tagged windows", key)
		}
		if value := ReswValue(t, root, "en", key); value != english {
			t.Errorf("en %s = %q, want %q", key, value, english)
		}
	}
}
