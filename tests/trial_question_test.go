// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// One free trial per card and per account (owner, 2026-12-22). A yearly card
// checkout whose trial didn't start showed "We couldn't tell whether your payment
// went through" above the server's words; the upgrade sheet now asks whether to
// subscribe now. The sdk decides all of it (TrialQuestionViewController); what the
// page has for its state is App/TrialQuestion.h, whose spec runs here. The sheet
// and the store can't be built off Windows, so their use of it is read.

func TestTrialQuestion(t *testing.T) {
	t.Parallel()
	runAppToolTests(t, "trial-question-tests")
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="TrialQuestion.h" />`) {
		t.Error("App.vcxproj does not list TrialQuestion.h")
	}
}

// The refused report is kept with its refusal, and the sdk's controller asks from
// it: only marshalled, closed with the sheet, and only its button pays.
func TestTrialQuestionWiring(t *testing.T) {
	requireCryptoPay(t, "SubscriptionBalance.h", cryptoPayCode(StripComments(ReadAppSource(t, "SubscriptionBalance.h"))),
		"returnattempt!=0&&attempt==cardRefusalReportAttempt_&&cardRefusals_.Has()?cardRefusalReport_:std::nullopt;")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::BeginPaidAttempt",
		balanceStoreBody(t, "uint64_t SubscriptionBalanceStore::BeginPaidAttempt("),
		"BeginPurchaseAttempt(yearly,true);",
		"cardRefusals_.Credit(attempt);",
		"cardReportStoreId_=storeId;")

	requireCryptoPayOrder(t, "UpgradeSheet::AskTrialQuestion", trialCardSheetBody(t, "bool UpgradeSheet::AskTrialQuestion("),
		"report=balance_.CardRefusalReport(attempt);",
		"if(!report||!sdk_.apiReady()||!sdk_.IsLoggedIn())returnfalse;",
		"trialQuestion_.emplace(urnet::newTrialQuestionViewController(sdk_.api()));",
		"trialQuestion_->addTrialQuestionListener(",
		"queue.TryEnqueue(",
		"substate::TrialQuestionFromSdk(self->trialQuestion_->getState())",
		// a report without a question keeps the refusal's line and Try again
		"if(!trialQuestion_->open(report)){EndTrialQuestion();returnfalse;}")
	requireCryptoPayOrder(t, "UpgradeSheet::EndTrialQuestion", trialCardSheetBody(t, "void UpgradeSheet::EndTrialQuestion("),
		"trialQuestionSub_.reset();", "trialQuestion_->close();", "trialQuestion_.reset();")
	requireCryptoPayOrder(t, "UpgradeSheet::LeaveTrialQuestion", trialCardSheetBody(t, "void UpgradeSheet::LeaveTrialQuestion("),
		"if(trialquestion::ClosingSaysNo(trialView_))trialQuestion_->notNow();",
		"EndTrialQuestion();",
		"balance_.ClearCardRefusal();")
	requireCryptoPay(t, "UpgradeSheet::Build", trialCardSheetBody(t, "void UpgradeSheet::Build("),
		"self->TeardownWebView();self->LeaveTrialQuestion();")
	requireCryptoPay(t, "UpgradeSheet::~UpgradeSheet", trialCardSheetBody(t, "UpgradeSheet::~UpgradeSheet("),
		"EndTrialQuestion();")
	requireCryptoPayOrder(t, "UpgradeSheet::RunTrialCommand", trialCardSheetBody(t, "void UpgradeSheet::RunTrialCommand("),
		"if(!trialQuestion_||!trialquestion::ButtonsEnabled(trialView_))return;",
		"casetrialquestion::Command::Subscribe:trialQuestion_->subscribe();return;",
		"casetrialquestion::Command::Confirm:OpenTrialConfirmation();return;")
	if count := strings.Count(cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.cpp"))), "->subscribe()"); count != 1 {
		t.Errorf("BalanceSheets.cpp: %d places say yes, want its button alone", count)
	}
}

// The question's other way is the sdk's, and only while it is asked.
func TestTrialQuestionOtherWay(t *testing.T) {
	requireCryptoPay(t, "UpgradeSheet::Build", trialCardSheetBody(t, "void UpgradeSheet::Build("),
		"!trialquestion::OtherWayKeyFor(self->trialView_).empty()){self->trialQuestion_->takeOtherWay();}")
	requireCryptoPayOrder(t, "UpgradeSheet::RenderTrialQuestion", trialCardSheetBody(t, "void UpgradeSheet::RenderTrialQuestion("),
		"otherWay=trialquestion::OtherWayKeyFor(trialView_);",
		"trialOtherWayButton_.Content(winrt::box_value(Loc(otherWay)));",
		"trialOtherWayButton_.Visibility(otherWay.empty()?Visibility::Collapsed:Visibility::Visible);")
	reader := cryptoPayCode(StripComments(ReadAppSource(t, "SubscriptionStateSdk.h")))
	requireCryptoPayOrder(t, "TrialQuestionFromSdk", reader,
		"view.otherWayKey=state->other_way_key;", "view.skipTrial=state->skip_trial;")
}

// A yes that is paid waits for its plan like a finished checkout, as a purchase
// without free days; another plan says that nothing was charged; an answered
// question isn't asked again by the next Get Pro.
func TestTrialQuestionEnds(t *testing.T) {
	apply := trialCardSheetBody(t, "void UpgradeSheet::ApplyTrialQuestion(")
	requireCryptoPayOrder(t, "UpgradeSheet::ApplyTrialQuestion", apply,
		"if(closed_||!trialQuestion_)return;",
		"trialquestion::OpensConfirmation(trialView_,view);",
		// how long the sheet waits for the answer (dialog_dismiss_test.go)
		"if(trialquestion::Answering(view)&&!trialquestion::Answering(trialView_)){answeringSince_=std::chrono::steady_clock::now();}",
		"trialView_=std::move(view);",
		"casetrialquestion::End::Subscribed:EndTrialQuestion();cardAttempt_=balance_.BeginPaidAttempt(plans_.Yearly(),trialSubscriptionId_);",
		"withoutTrial_=true;",
		"purchaseEmitted_=false;",
		`EmitPurchase("started");`,
		"balance_.StartConfirmationPolling(true);",
		"ShowPage(Page::Waiting);",
		"casetrialquestion::End::OtherPlan:EndTrialQuestion();",
		`ShowCheckoutError(Loc("site_payment_error_already_subscribed"));`,
		// the other way is a new purchase by card, the yearly plan's
		"casetrialquestion::End::Checkout:{constboolskipTrial=trialView_.skipTrial;EndTrialQuestion();ShowPage(Page::Products);",
		"plans_.Select(true);",
		"methods_.Select(cryptopay::kMethodCard);",
		"BeginCheckout(skipTrial);return;}",
		"ShowPage(Page::TrialQuestion);",
		"RenderTrialQuestion();",
		"if(!trialquestion::Open(trialView_))balance_.ClearCardRefusal();",
		"if(confirm)OpenTrialConfirmation();")
	requireCryptoPay(t, "UpgradeSheet::RenderTrialQuestion", trialCardSheetBody(t, "void UpgradeSheet::RenderTrialQuestion("),
		"line(trialquestion::Terms{planchange::kPayKey,{*trialView_.amountDue}})",
		`dialog_.CloseButtonText(trialquestion::ShowsClose(trialView_)?Loc("close"):hstring{});`)
}

// The line about the trial stands under the yearly plan on every surface that
// sells it, never beside the monthly plan or a coin.
func TestTheTrialsRuleIsOnThePlanSurfaces(t *testing.T) {
	requireCryptoPay(t, "ComposePlanCardTexts", cryptoPayCode(StripComments(ReadAppSource(t, "OfferCard.cpp"))),
		"texts.trialNote=tier.trialNoteKey.empty()?hstring{}:Loc(tier.trialNoteKey);")
	picker := cryptoPayCode(StripComments(ReadAppSource(t, "PlanPicker.cpp")))
	requireCryptoPay(t, "PlanPicker", picker,
		"constboolshown=state.yearly&&state.cardTermsShown&&!state.texts.trialNote.empty();",
		"cards.Children().Append(state_->trialNote);")
	if count := strings.Count(picker, "ApplyTrialNote(state);"); count != 2 {
		t.Errorf("PlanPicker.cpp: the line follows %d of the selection and the texts, want both", count)
	}
	requireCryptoPay(t, "Onboarding", cryptoPayCode(StripComments(ReadAppSource(t, "Onboarding.cpp"))),
		"if(offerTrialNote_)offerTrialNote_.Text(card.trialNote);",
		"offerTrialNote_.Visibility(cardTerms&&!balance_.tier.trialNoteKey.empty()?Visibility::Visible:Visibility::Collapsed);")
	root := RepositoryRoot(t)
	for key, want := range map[string]string{
		"trial_rule_note":         "The free trial needs a card. One free trial per account and per card.",
		"trial_used_account_note": "This account already had its free trial.",
		"checkout_error_trial_used_card": "This card already had a free trial, so nothing was charged. " +
			"Try again to subscribe without the free days.",
		"checkout_error_trial_used_account": "This account already had a free trial, so nothing was charged. " +
			"Try again to subscribe without the free days.",
	} {
		if value := ReswValue(t, root, "en", key); value != want {
			t.Errorf("en %s = %q, want %q", key, value, want)
		}
	}
}
