// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The free trial the plan cards promise (owner 2026-12-08: "Fix now, through
// the SDK"). The app printed kFreeTrialDays, a 14 of its own, on the yearly
// card, the button, the offer timeline and the terms, while Apple's direct
// download, reading the same server, promised none: for any account one of
// them was wrong. The server states the trial in GET
// /subscription/stripe/prices (yearly_trial_days) and the sdk reads it
// (urnet::stripeYearlyTrialDays, 0 meaning no trial words). The balance store
// asks for it and carries it on the price tier, and every surface draws the
// tier's trial: no trial line, a plain Subscribe and no timeline or terms
// while it is 0. C++/WinRT can't be compiled here, so this reads the sources.

// No source keeps a trial number of its own.
func TestNoTrialDaysOfTheAppsOwn(t *testing.T) {
	for name, code := range authLinkSourceFiles(t) {
		if strings.Contains(code, "kFreeTrialDays") {
			t.Errorf("%s still prints kFreeTrialDays, a trial of the app's own", name)
		}
	}
}

// The balance store reads the server's trial through the sdk, with each fetch
// until the server answered, and publishes it on the tier.
func TestBalanceStoreReadsTheServersTrial(t *testing.T) {
	source := ReadAppSource(t, "SubscriptionBalance.cpp")
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", source, signature))
	}
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::FetchStripeTrial", body("void SubscriptionBalanceStore::FetchStripeTrial("),
		"if(trialRead_||trialLoading_||!sdk_.IsLoggedIn())return;",
		`sdk_.api().stripePrices(""`,
		"if(generation!=generation_||read!=trialSerial_)return;",
		"trialRead_=true;",
		"snapshot_.tier.yearlyTrialDays=urnet::stripeYearlyTrialDays(result);",
		"snapshot_.tier.trialNoteKey=urnet::stripeTrialNoteKey(result);",
		"Publish();")
	// A payment changes the server's answer: a card year bought while time
	// already paid for runs is charged today. The balance's paid_time_end says
	// that there was one, and the prices are read again; the app never works the
	// trial out itself, and an answer from before it is dropped.
	requireCryptoPay(t, "SubscriptionBalanceStore::FetchStripeTrial", body("void SubscriptionBalanceStore::FetchStripeTrial("),
		"constuint64_tread=++trialSerial_;",
		"if(generation!=generation_||read!=trialSerial_)return;")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ReadTrialAgainAfterAPayment",
		body("void SubscriptionBalanceStore::ReadTrialAgainAfterAPayment("),
		"constboolchanged=paidTimeEnd_&&*paidTimeEnd_!=end;",
		"paidTimeEnd_=end;",
		"if(changed)ReadTrialAgain();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ReadTrialAgain", body("void SubscriptionBalanceStore::ReadTrialAgain("),
		"++trialSerial_;",
		"trialLoading_=false;",
		"trialRead_=false;",
		"FetchStripeTrial();")
	requireCryptoPay(t, "SubscriptionBalanceStore::Apply", body("void SubscriptionBalanceStore::Apply("),
		"ReadTrialAgainAfterAPayment(result.paid_time_end);")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Fetch", body("void SubscriptionBalanceStore::Fetch("),
		"if(!sdk_.IsLoggedIn())return;",
		"constuint64_tread=readGate_.Begin();if(read==0)return;",
		"FetchStripeTrial();",
		"sdk_.api().subscriptionBalanceForStorefront(")
	for _, signature := range []string{"void SubscriptionBalanceStore::Start(", "void SubscriptionBalanceStore::Stop("} {
		requireCryptoPay(t, signature, body(signature), "trialLoading_=false;trialRead_=false;stripePrices_.reset();paidTimeEnd_.reset();")
	}
}

// Every surface draws the tier's trial, and nothing of a trial while it is 0.
func TestPlanSurfacesDrawTheTiersTrial(t *testing.T) {
	picker := cryptoPayCode(ReadAppSource(t, "PlanPicker.cpp"))
	requireCryptoPay(t, "PlanPicker", picker,
		"state_->trialDays=tier.yearlyTrialDays;SetTexts(ComposePlanCardTexts(tier,offer));",
		`returnyearly&&0<trialDays?Loc("start_free_trial"):Loc("subscribe");`)

	card := StripComments(ReadAppSource(t, "OfferCard.cpp"))
	cardBody := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "OfferCard.cpp", card, signature))
	}
	requireCryptoPay(t, "ComposePlanCardTexts", cardBody("PlanCardTexts ComposePlanCardTexts("),
		`texts.yearlyTrial=0<tier.yearlyTrialDays?hstring{Format("includes_free_trial_days",tier.yearlyTrialDays)}:hstring{};`)
	requireCryptoPayOrder(t, "OfferLines::Update", cardBody("void OfferLines::Update("),
		"constint64_ttrialDays=tier.yearlyTrialDays;trialDays_=trialDays;",
		`reminderDay_.Text(hstring{Format("offer_timeline_day",trialDays-kReminderDaysBeforeCharge)});`,
		`chargeDay_.Text(hstring{Format("offer_timeline_day",trialDays)});`,
		`terms_.Text(0<trialDays?hstring{PluralFormat("offer_terms_first_year",trialDays,trialDays,first,regular)}:PaidTodayTerms(page));`,
		"SetCardTermsShown(cardTermsShown_);")
	requireCryptoPay(t, "OfferLines::SetCardTermsShown", cardBody("void OfferLines::SetCardTermsShown("),
		"cardTermsShown_&&0<trialDays_?Visibility::Visible:Visibility::Collapsed;")

	onboarding := StripComments(ReadAppSource(t, "Onboarding.cpp"))
	onboardingBody := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "Onboarding.cpp", onboarding, signature))
	}
	requireCryptoPay(t, "Onboarding::ApplyPrices", onboardingBody("void Onboarding::ApplyPrices("),
		"welcomeOffer_.Update(offer,tier);",
		`offerTrial_.Text(0<tier.yearlyTrialDays?hstring{Format("includes_free_trial_days",tier.yearlyTrialDays)}:hstring{});`,
		"offerLines_.Update(offer,tier);")
	requireCryptoPay(t, "Onboarding::ApplyOfferCta", onboardingBody("void Onboarding::ApplyOfferCta("),
		`if(balance_.tier.yearlyTrialDays<=0){offerCta_.Content(winrt::box_value(Loc("subscribe")));return;}`)
	requireCryptoPay(t, "Onboarding::ApplyPlanCta", onboardingBody("void Onboarding::ApplyPlanCta("),
		"PlanPicker::CtaLabel(yearly,plans_.TrialDays())")

	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	requireCryptoPay(t, "UpgradeSheet::ApplyPrices", cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, "void UpgradeSheet::ApplyPrices(")),
		"offerLine_.Update(snapshot.offer,snapshot.tier);")
}

// With no trial the offer keeps its terms line: the first year, billed today,
// then the renewal (plan_terms_first_year_billed_today, as the mobile apps' plan
// picker says it), without the trial's timeline; a coin's card still shows neither.
// Before, the line was emptied and hidden whenever the trial was 0, so a
// card offer stated no renewal price at all.
func TestOfferTermsWithoutATrial(t *testing.T) {
	card := StripComments(ReadAppSource(t, "OfferCard.cpp"))
	cardBody := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "OfferCard.cpp", card, signature))
	}
	requireCryptoPay(t, "OfferLines::Update", cardBody("void OfferLines::Update("),
		`trialDays,trialDays,first,regular)}:PaidTodayTerms(page));`)
	requireCryptoPay(t, "PaidTodayTerms", cardBody("hstring PaidTodayTerms("),
		`returnhstring{Format("plan_terms_first_year_billed_today",first,std::wstring{Money(page.renewal,page.currency)})};`)
	requireCryptoPayOrder(t, "OfferLines::SetCardTermsShown", cardBody("void OfferLines::SetCardTermsShown("),
		"constVisibilityvisibility=cardTermsShown_?Visibility::Visible:Visibility::Collapsed;",
		"constVisibilitytimelineVisibility=cardTermsShown_&&0<trialDays_?Visibility::Visible:Visibility::Collapsed;",
		"if(timeline_)timeline_.Visibility(timelineVisibility);",
		"if(terms_)terms_.Visibility(visibility);")

	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	if !readCatalogTaggedKeys(string(tagged))["plan_terms_first_year_billed_today"] {
		t.Error("plan_terms_first_year_billed_today is not tagged windows")
	}
	// two prices, in the order the line formats them
	if value := ReswValue(t, root, "en", "plan_terms_first_year_billed_today"); !strings.Contains(value, "{0}") || !strings.Contains(value, "{1}") {
		t.Errorf("en plan_terms_first_year_billed_today = %q, want {0} and {1}", value)
	}
}
