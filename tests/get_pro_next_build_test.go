// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// No badge on any plan card (owner, 2026-12-19: "No badge at all"): no "Save
// N%" (plan_save_percent) and no "Best value" pill (best_value) on the plan
// picker the onboarding welcome page and the Get Pro sheet share, nor anywhere
// else in the app. The yearly card leads with its billed price, the monthly
// equivalent under it, and neither key is tagged windows any more.
func TestPlanCardsCarryNoBadge(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := StripComments(source)
		for _, key := range []string{`"plan_save_percent"`, `"best_value"`} {
			if strings.Contains(code, key) {
				t.Errorf("%s looks up %s: no plan card shows a badge", name, key)
			}
		}
		for _, gone := range []string{"ShowSaving(", "savingPercent"} {
			if strings.Contains(code, gone) {
				t.Errorf("%s still has %s: no plan card shows a saving", name, gone)
			}
		}
	}

	tagged, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	taggedKeys := readCatalogTaggedKeys(string(tagged))
	for _, key := range []string{"plan_save_percent", "best_value"} {
		if taggedKeys[key] {
			t.Errorf("%s is still tagged windows; localizations deprecates it for windows", key)
		}
	}

	card := StripComments(ReadAppSource(t, "OfferCard.cpp"))
	compose := cryptoPayCode(DefinitionBody(t, "OfferCard.cpp", card, "PlanCardTexts ComposePlanCardTexts("))
	// the one secondary line is the offer's renewal price
	if strings.Count(compose, "texts.yearlySecondary=") != 1 {
		t.Error("ComposePlanCardTexts: the yearly card's secondary line is set for more than the offer's renewal price")
	}
	requireCryptoPayOrder(t, "ComposePlanCardTexts", compose,
		`texts.yearlySecondary=hstring{Format("offer_then_regular_price",`,
		`}else{texts.yearlyPrice=hstring{Format("plan_price_per_year",yearly)};}`,
		`texts.yearlyEquivalent=ShowMonthlyEquivalent(tier,eq)?hstring{Format("plan_monthly_equivalent_line",`)

	picker := StripComments(ReadAppSource(t, "PlanPicker.cpp"))
	build := cryptoPayCode(DefinitionBody(t, "PlanPicker.cpp", picker, "Grid PlanPicker::Build() {"))
	requireCryptoPayOrder(t, "PlanPicker::Build", build,
		"state_->yearlyCard=BuildCard(state_,true);",
		"cards.Children().Append(state_->yearlyCard);",
		"state_->monthlyCard=BuildCard(state_,false);")
	for _, gone := range []string{"Border pill", "pillText", "kPillRim", "GoldGradient("} {
		if strings.Contains(picker, gone) {
			t.Errorf("PlanPicker.cpp still has %s: the yearly card has no Best value pill", gone)
		}
	}
}

// What UR Pro adds is on the Get Pro sheet, whatever opened it (owner,
// 2026-12-21): the benefits sentence every Get Pro sheet uses
// (pro_benefits_tooltip, "Longer, with hosted proxies", or, once the server
// reports hosted proxies as part of Pro, pro_benefits_with_extension:
// ProFeaturesNotice.h BenefitsKey), under the title and
// before the plans, a blocked connect's refresh line after it. The connect
// page's out-of-data notice keeps its own approved line
// (out_of_data_free_body).
func TestGetProSheetSaysWhatProAdds(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	build := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, "void UpgradeSheet::Build("))
	requireCryptoPayOrder(t, "UpgradeSheet::Build", build,
		`autoproTitle=MakeText(Loc("get_pro"),28,colors::TextBrush(),true);`,
		"productsPanel_.Children().Append(proTitle);",
		`autobenefits=MakeText(Loc(profeatures::BenefitsKey(pages::HostedProxiesPartOfPro())),14,colors::MutedBrush(),true);`,
		"productsPanel_.Children().Append(benefits);",
		"if(freeRefresh_){",
		"autoplans=plans_.Build();")
	if strings.Contains(build, `Loc("out_of_data_free_body")`) {
		t.Error("UpgradeSheet::Build: the sheet says the benefits sentence (pro_benefits_tooltip), not the out-of-data line")
	}

	connect := cryptoPayCode(ReadAppSource(t, "ConnectPage.cpp"))
	requireCryptoPay(t, "ConnectPage", connect, `w_.BalanceWarning().Message(Loc("out_of_data_free_body"));`)

	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"pro_benefits_tooltip", "out_of_data_free_body"} {
		if !readCatalogTaggedKeys(string(tagged))[key] {
			t.Errorf("%s is not tagged windows", key)
		}
	}
	const benefits = "UR Pro adds 10 TiB a month, the quality tier of providers, WireGuard, OpenVPN and SOCKS profiles, and more hosted proxies."
	if got := ReswValue(t, root, "en", "pro_benefits_tooltip"); got != benefits {
		t.Errorf("pro_benefits_tooltip reads %q, want the approved %q", got, benefits)
	}
	const approved = "UR Pro adds 10 TiB a month, the quality tier of providers, and WireGuard, OpenVPN and SOCKS profiles."
	if got := ReswValue(t, root, "en", "out_of_data_free_body"); got != approved {
		t.Errorf("out_of_data_free_body reads %q, want the approved %q", got, approved)
	}
}

// The funnel's entry points (sdk client_events_paywall.go): each surface that
// opens the Get Pro sheet names where it was opened from. The past due
// notice's Pay with crypto is payment_failed, as apple's and android's notices
// send it, and the Account button's year in a coin a get_pro; the device list's Get Pro is its Pro features notice's, so it is a
// proxy_protocol gate, not the client limit.
func TestPaywallEntryPointsFollowTheSchema(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	crypto := cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"winrt::fire_and_forget MainWindow::ShowCryptoPayment("))
	requireCryptoPayOrder(t, "MainWindow::ShowCryptoPayment", crypto,
		"urnw::UpgradeSheet::CreateForCrypto(",
		`if(Sdk().eventsReady()){Sdk().events().PaywallShown(entryPoint,"",self->balance_.offer.active);}`,
		"co_awaitself->upgradeSheet_->Dialog().ShowAsync();")

	requireCryptoPay(t, "MainWindow.xaml.h", cryptoPayCode(ReadAppSource(t, "MainWindow.xaml.h")),
		"ShowCryptoPayment(std::stringentryPoint=URNET_PAYWALL_ENTRY_POINT_PAYMENT_FAILED);")

	code := cryptoPayCode(window)
	requireCryptoPayOrder(t, "MainWindow client limit notice", code,
		`clientLimitUpgrade_.Content(LocBox("get_pro"));`,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE,URNET_PAYWALL_FEATURE_CLIENT_LIMIT);",
		"ClientLimitNotice().ActionButton(clientLimitUpgrade_);")
	requireCryptoPayOrder(t, "MainWindow Pro features notice", code,
		`SetAutomationId(upgrade,L"acceptance.pro-features.upgrade");`,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE,URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);",
		"ProFeaturesNotice().ActionButton(upgrade);")
	devices := cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"winrt::fire_and_forget MainWindow::ShowManageDevicesSheet("))
	requireCryptoPay(t, "MainWindow::ShowManageDevicesSheet", devices,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE,URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);")
	if strings.Contains(devices, "URNET_PAYWALL_FEATURE_CLIENT_LIMIT") {
		t.Error("MainWindow::ShowManageDevicesSheet tags the device list's Get Pro client_limit; it is the Pro features notice's")
	}

	advanced := cryptoPayCode(StripComments(ReadAppSource(t, "AdvancedSheet.cpp")))
	requireCryptoPay(t, "AdvancedSheet", advanced,
		"CloseFor(Next::GetPro,residential?std::string():std::string(URNET_PAYWALL_FEATURE_UNIQUE_EXIT));")

	// every impression names a schema entry point, by the sdk's constant or the
	// opener's own (ShowUpgradeSheet's entryPoint, the offer page's)
	for name, source := range appSourceFiles(t, ".cpp") {
		body := cryptoPayCode(StripComments(source))
		for at := strings.Index(body, ".PaywallShown("); at >= 0; {
			argument := body[at+len(".PaywallShown("):]
			if !strings.HasPrefix(argument, "URNET_PAYWALL_ENTRY_POINT_") && !strings.HasPrefix(argument, "entryPoint,") &&
				!strings.HasPrefix(argument, "standalone_?standaloneEntryPoint_:std::string(URNET_PAYWALL_ENTRY_POINT_") {
				t.Errorf("%s: a paywall impression whose entry point is not the sdk's: %.80s", name, argument)
			}
			next := strings.Index(body[at+1:], ".PaywallShown(")
			if next < 0 {
				break
			}
			at += 1 + next
		}
	}
}

// The onboarding's last page with no offer (owner 2026-12-21, "Fix desktop
// first"): it printed "Welcome offer / 25% off your first year / $30 for your
// first year" and "Start free trial with 25% off" from OfferView's defaults to
// networks with no active offer, while the purchase charged the regular $40.
// The offer's lines and button show only while the plan response or the issue
// call answered an active offer (OfferPageFor, run by tools/offer-page-tests.cpp
// on this host); with none the page is the regular year under Get Pro, its
// billed price first, with the regular trial's button and terms, as android's
// offer page and ur.io /app show it. OfferView's defaults hold no offer.
func TestOfferPageWithoutAnOffer(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("offer page tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "offer-page-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "offer-page-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build offer page tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("offer page: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	onboarding := StripComments(ReadAppSource(t, "Onboarding.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "Onboarding.cpp", onboarding, signature))
	}
	requireCryptoPayOrder(t, "Onboarding::ApplyPrices", body("void Onboarding::ApplyPrices("),
		"constOfferPagepage=OfferPageFor(offer,tier);",
		`offerEyebrow_.Visibility(page.offer?Visibility::Visible:Visibility::Collapsed);`,
		`if(page.offer){offerHeadline_.Text(hstring{Format("offer_percent_off_first_year",offer.percentOff)});}else{offerHeadline_.Text(Loc("get_pro"));}`,
		"constPlanCardTextscard=ComposePlanCardTexts(tier,page.offer?offer:OfferView{});",
		"if(offerPrice_)offerPrice_.Text(card.yearlyPrice);",
		"if(offerThen_)offerThen_.Text(page.offer?card.yearlySecondary:card.yearlyEquivalent);",
		"offerLines_.Update(offer,tier);")
	requireCryptoPayOrder(t, "Onboarding::ApplyOfferCta", body("void Onboarding::ApplyOfferCta("),
		`if(balance_.tier.yearlyTrialDays<=0){offerCta_.Content(winrt::box_value(Loc("subscribe")));return;}`,
		`if(!OfferPageFor(balance_.offer,balance_.tier).offer){offerCta_.Content(winrt::box_value(Loc("start_free_trial")));return;}`,
		`Format("offer_cta_start_trial_percent_off",offer.percentOff)`)
	requireCryptoPay(t, "Onboarding::ShowStep", body("void Onboarding::ShowStep("),
		"constOfferPageofferPage=OfferPageFor(balance_.offer,balance_.tier);",
		"balance_.tier.name,offerPage.firstCharge,offerPage.currency,offerPage.offer?OfferExpiresInSeconds(balance_.offer):0);")
	// the last page's offer numbers are read nowhere but behind page.offer
	// (the welcome page's intro event after it is its own, under showOffer)
	prices := body("void Onboarding::ApplyPrices(")
	finalPage := prices[strings.Index(prices, "constOfferPagepage="):strings.Index(prices, "offerLines_.Update(offer,tier);")]
	for _, unguarded := range []string{"offer.firstYear", "offer.regularYear", `Format("offer_first_year_price"`, `Format("offer_then_regular_price"`} {
		if strings.Contains(finalPage, unguarded) {
			t.Errorf("Onboarding::ApplyPrices prints %s on the last page outside the active offer", unguarded)
		}
	}

	card := StripComments(ReadAppSource(t, "OfferCard.cpp"))
	update := cryptoPayCode(DefinitionBody(t, "OfferCard.cpp", card, "void OfferLines::Update("))
	requireCryptoPayOrder(t, "OfferLines::Update", update,
		"constOfferPagepage=OfferPageFor(offer,tier);",
		"conststd::wstringfirst=std::wstring{Money(page.firstCharge,page.currency)};",
		"consthstringdeadline=page.offer?OfferDeadlineText(offer):hstring{};",
		`if(page.offer){terms_.Text(`,
		`}else{terms_.Text(0<trialDays?hstring{PluralFormat("plan_terms_yearly",trialDays,trialDays,first)}:PaidTodayTerms(page));}`)
	requireCryptoPay(t, "PaidTodayTerms", cryptoPayCode(DefinitionBody(t, "OfferCard.cpp", card, "hstring PaidTodayTerms(")),
		"conststd::wstringfirst=std::wstring{Money(page.firstCharge,page.currency)};",
		`if(!page.offer)returnhstring{Format("plan_terms_yearly_billed_today",first)};`)

	store := StripComments(ReadAppSource(t, "SubscriptionBalance.cpp"))
	apply := cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", store,
		"void SubscriptionBalanceStore::ApplyOffer("))
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ApplyOffer", apply,
		"OfferViewview;",
		`view.active=offer.state=="active";`,
		"view.regularYear=0<offer.regular_year_usd?offer.regular_year_usd:snapshot_.tier.yearly;",
		"snapshot_.offer=std::move(view);")
	// an issue call that answers no offer leaves the store's as it was
	requireCryptoPay(t, "Onboarding::IssueOffer", body("void Onboarding::IssueOffer("),
		"if(!result||!result->offer)return;")

	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	taggedKeys := readCatalogTaggedKeys(string(tagged))
	for _, key := range []string{"get_pro", "start_free_trial", "plan_terms_yearly", "plan_terms_yearly_billed_today"} {
		if !taggedKeys[key] {
			t.Errorf("%s is not tagged windows", key)
		}
	}
	for name, want := range map[string]string{
		"plan_terms_yearly.other":        "{0} days free, then {1}/year. Cancel anytime.",
		"plan_terms_yearly_billed_today": "{} billed today, then every year. Cancel anytime.",
	} {
		if got := ReswValue(t, root, "en", name); got != want {
			t.Errorf("en %s = %q, want %q", name, got, want)
		}
	}
}
