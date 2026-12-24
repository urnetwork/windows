// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Buying Pro while Pro runs, and as a guest (owner, 2026-12-22: a user is never
// kept from paying). The sdk decides what is sold and in which words
// (SubscriptionStateTracker.GetBuyProOffer, PlanChangeViewController,
// SubscriptionState.GuestSignIn); the Account plan card has one quiet button for
// it, the change of a monthly plan to yearly its own sheet, and a guest pays
// first and is asked for a sign-in after. App/SubscriptionState.h, PlanView.h,
// GuestConversion.h and PlanChange.h are run by app/tools; C++/WinRT can't be
// compiled here, so the surfaces are read from their sources.

// Compile and execute the yearly sheet's rules (App/PlanChange.h).
func TestPlanChange(t *testing.T) {
	t.Parallel()
	runAppToolTests(t, "plan-change-tests")
}

func TestPlanChangeSheetIsInTheProject(t *testing.T) {
	project := ReadAppSource(t, "App.vcxproj")
	for _, want := range []string{
		`<ClInclude Include="PlanChange.h" />`,
		`<ClInclude Include="PlanChangeSheet.h" />`,
		`<ClCompile Include="PlanChangeSheet.cpp" />`,
	} {
		if !strings.Contains(project, want) {
			t.Errorf("App.vcxproj: missing %s", want)
		}
	}
}

// The store reads the button again at every publish, so it follows the plan, the
// balance and the details, whichever changed; the plan card draws the sdk's
// words in one quiet button beside the plan, for someone with Pro.
func TestBuyMoreProWiring(t *testing.T) {
	store := StripComments(ReadAppSource(t, "SubscriptionBalance.cpp"))
	storeBody := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", store, signature))
	}
	requireCryptoPay(t, "SubscriptionBalanceStore::ReadBuyPro",
		storeBody("std::optional<substate::BuyProView> SubscriptionBalanceStore::ReadBuyPro("),
		"if(!subscriptionState_)returnstd::nullopt;",
		"substate::BuyProFromSdk(subscriptionState_.getBuyProOffer(proTracker_.getShownPlan()));")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Publish", storeBody("void SubscriptionBalanceStore::Publish("),
		"snapshot_.buyPro=ReadBuyPro();",
		"onChange_(snapshot_,CurrentPoll());")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, signature))
	}
	requireCryptoPayOrder(t, "MainWindow::ApplyBalance", body("void MainWindow::ApplyBalance("),
		"constboolsignsInFirst=SignsInFirst();",
		"urnw::planview::OffersUpgrade(planView,signsInFirst)",
		`AccountUpgradeButton().Content(LocBox(signsInFirst?"create_an_account":"upgrade"));`,
		"AccountCreateAccountButton().Visibility(balance_.guest&&!signsInFirst?Visibility::Visible:Visibility::Collapsed);",
		"UpgradeButton().Visibility(upgradeVisibility);",
		"urnw::substate::ShowsBuyMorePro(balance_.buyPro,balance_.isPro,signsInFirst);",
		"AccountBuyMoreProButton().Content(LocBox(balance_.buyPro->labelKey));",
		"AccountBuyMoreProButton().Visibility(buyMore?Visibility::Visible:Visibility::Collapsed);",
		"AccountBuyMoreProNote().Visibility(buyMore&&!balance_.buyPro->noteKey.empty()?Visibility::Visible:Visibility::Collapsed);")
	requireCryptoPayOrder(t, "MainWindow::OnBuyMorePro", body("void MainWindow::OnBuyMorePro("),
		"switch(urnw::substate::BuyProActionFor(balance_.buyPro)){",
		"caseurnw::substate::BuyProAction::ChangeToYearly:ShowPlanChange();return;",
		"caseurnw::substate::BuyProAction::Crypto:ShowCryptoPayment(URNET_PAYWALL_ENTRY_POINT_GET_PRO);return;",
		`caseurnw::substate::BuyProAction::Plans:ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO,"");return;`)
	// the connect screen and the data notices offer nothing to people with Pro
	for _, name := range []string{"ConnectPage.cpp", "DataPlanAlerts.h"} {
		if strings.Contains(ReadAppSource(t, name), "buyPro") {
			t.Errorf("%s reads the button that sells people with Pro more: it is the Account plan card's alone", name)
		}
	}
	ids := xamlAutomationIds(t, filepath.Join(RepositoryRoot(t), "app", "src", "App", "MainWindow.xaml"))
	if got := ids["AccountBuyMoreProButton"]; got != "acceptance.buy_pro" {
		t.Errorf("MainWindow.xaml: AccountBuyMoreProButton's automation id is %q", got)
	}
}

// The sheet opens the sdk's controller with itself and closes it with itself,
// only marshals the listener, pays through the controller alone, and reads the
// balance again once it is closed, whatever became of the payment.
func TestPlanChangeSheetWiring(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "PlanChangeSheet.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "PlanChangeSheet.cpp", sheet, signature))
	}
	requireCryptoPayOrder(t, "PlanChangeSheet::Open", body("void PlanChangeSheet::Open("),
		"if(!sdk_.apiReady()||!sdk_.IsLoggedIn()){",
		"planchange::kPhaseLoadFailed",
		"planchange::kMessageNotStarted",
		"controller_.emplace(urnet::newPlanChangeViewController(sdk_.api()));",
		"controller_->addPlanChangeListener(",
		"queue.TryEnqueue(",
		"substate::PlanChangeFromSdk(self->controller_->getState())",
		"controller_->open();")
	requireCryptoPayOrder(t, "PlanChangeSheet::~PlanChangeSheet", body("PlanChangeSheet::~PlanChangeSheet("),
		"sub_.reset();", "controller_->close();", "controller_.reset();")
	requireCryptoPayOrder(t, "PlanChangeSheet::RunCommand", body("void PlanChangeSheet::RunCommand("),
		"if(!planchange::CommandEnabled(view_))return;",
		"caseplanchange::Command::Pay:if(controller_)controller_->pay();return;",
		"caseplanchange::Command::Confirm:OpenConfirmation();return;")
	requireCryptoPayOrder(t, "PlanChangeSheet::Apply", body("void PlanChangeSheet::Apply("),
		"planchange::OpensConfirmation(view_,view);",
		"left_=planchange::LeaveFor(view_);",
		"dialog_.Hide();",
		"if(confirm)OpenConfirmation();")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	requireCryptoPayOrder(t, "MainWindow::ShowPlanChange",
		cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowPlanChange(")),
		"if(sheetOpen_)co_return;",
		"self->sheetOpen_=true;",
		"urnw::PlanChangeSheet::Create(",
		"co_awaitself->planChangeSheet_->Dialog().ShowAsync();",
		"self->sheetOpen_=false;",
		"Balance().Refresh();",
		"Balance().RefreshSubscriptionState();",
		"if(left==urnw::planchange::Leave::OpenPlans){")
}

// A guest pays first where the server takes it, and is asked for a sign-in after:
// at the balance that says so, once no sheet, onboarding, refund code or
// celebration holds the window, put off for this start however the request
// closes. An address added before, whose code was never entered, opens the sheet
// on its code.
func TestGuestPaysFirstWiring(t *testing.T) {
	store := StripComments(ReadAppSource(t, "SubscriptionBalance.cpp"))
	requireCryptoPay(t, "SubscriptionBalanceStore::Apply",
		cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", store, "void SubscriptionBalanceStore::Apply(")),
		"snapshot_.guestCanPay=result.guest_can_pay.value_or(false);")
	requireCryptoPay(t, "MainWindow.xaml.h", cryptoPayCode(StripComments(ReadAppSource(t, "MainWindow.xaml.h"))),
		"boolSignsInFirst()const{returnurnw::GuestSignsInFirst(balance_.guest,balance_.guestCanPay);}")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, signature))
	}
	requireCryptoPayOrder(t, "MainWindow::OnBalanceChanged", body("void MainWindow::OnBalanceChanged("),
		"LaunchProCelebration();",
		"OfferGuestSignIn();")
	requireCryptoPayOrder(t, "MainWindow::OfferGuestSignIn", body("void MainWindow::OfferGuestSignIn("),
		"if(!balance_.subscriptionState.asksGuestSignIn||!Sdk().IsLoggedIn())return;",
		"if(!Visible())return;",
		"if(sheetOpen_||!pendingPaidRefundCode_.empty()||(onboarding_&&onboarding_->Visible())||(proCelebration_&&proCelebration_->Active())||!content||!content.XamlRoot()){",
		"guestSignInRetry_.Start();return;}",
		"ShowGuestSignIn();")
	requireCryptoPayOrder(t, "MainWindow::ShowGuestSignIn", body("winrt::fire_and_forget MainWindow::ShowGuestSignIn("),
		"if(sheetOpen_)co_return;",
		"self->sheetOpen_=true;",
		"dialog.PrimaryButtonText(Loc(urnw::substate::kGuestSignInTitle));",
		"dialog.CloseButtonText(Loc(urnw::substate::kGuestSignInPutOff));",
		"self->sheetOpen_=false;",
		"Balance().PutOffGuestSignIn();",
		"if(add)self->OpenGuestSignIn();")
	requireCryptoPayOrder(t, "MainWindow::OpenGuestSignIn", body("void MainWindow::OpenGuestSignIn("),
		"if(balance_.guest){login_->OpenGuestConversion();return;}",
		"Sdk().api().getNetworkUser(",
		"login_->OpenGuestConversion({},Balance().GuestSignInCodeUserAuth(user));")
	requireCryptoPay(t, "GuestConversionSheet::Create",
		cryptoPayCode(DefinitionBody(t, "SettingsSheets.cpp", StripComments(ReadAppSource(t, "SettingsSheets.cpp")),
			"std::shared_ptr<GuestConversionSheet> GuestConversionSheet::Create(")),
		"sheet->Build(root,balance);sheet->conversion_->ResumeCode(codeUserAuth);")
}

// A sign-out that would lose what a guest paid for is asked about first,
// wherever the user asks for it: the account menu and Settings, through
// btkeysheets::RequestSignOut, and this session on the Sessions page. "Sign out
// anyway" alone signs out; the first button adds a sign-in, and closing the
// question leaves the user signed in.
func TestGuestThatHasPaidIsAskedBeforeASignOut(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	requireCryptoPayOrder(t, "MainWindow::MaySignOut",
		cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window,
			"winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::MaySignOut(")),
		"if(!Balance().AsksBeforeSignOut())co_returntrue;",
		"if(sheetOpen_)co_returnfalse;",
		"Loc(urnw::substate::kGuestSignOutTitle)",
		"body.Text(Loc(urnw::substate::kGuestSignOutBody));",
		"dialog.PrimaryButtonText(Loc(urnw::substate::kGuestSignInTitle));",
		"dialog.SecondaryButtonText(Loc(urnw::substate::kGuestSignOutAnyway));",
		`dialog.CloseButtonText(Loc("cancel"));`,
		"if(!Sdk().IsLoggedIn())co_returnfalse;",
		"if(result==ContentDialogResult::Primary)self->OpenGuestSignIn();",
		"co_returnresult==ContentDialogResult::Secondary;")
	requireCryptoPayOrder(t, "SessionsPage::ConfirmSignOut",
		cryptoPayCode(DefinitionBody(t, "SessionsPage.cpp", StripComments(ReadAppSource(t, "SessionsPage.cpp")),
			"winrt::fire_and_forget SessionsPage::ConfirmSignOut(std::string sessionId) {")),
		"if(confirmed&&current)confirmed=co_awaitself->MaySignOut();",
		"NoteOwnSessionSignOut();",
		"SignOut(sessionId,generation);")
	requireCryptoPay(t, "SubscriptionBalanceStore::AsksBeforeSignOut",
		cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", StripComments(ReadAppSource(t, "SubscriptionBalance.cpp")),
			"bool SubscriptionBalanceStore::AsksBeforeSignOut(")),
		"returnsubscriptionState_.asksBeforeSignOut();")
}

var (
	mainWindowSection  = regexp.MustCompile(`^ (public|private|protected):`)
	mainWindowFunction = regexp.MustCompile(`^  [A-Za-z][^=;]*?\b([A-Z]\w*)\(`)
	mainWindowCall     = regexp.MustCompile(`\b(?:w_\.|window->|window_->)([A-Z]\w*)\(`)
	mainWindowSelfCall = regexp.MustCompile(`\bself->([A-Z]\w*)\(`)
	mainWindowSelf     = regexp.MustCompile(`\bself = (?:w_\.get_strong\(\)|window_\.try_as<winrt::URnetwork::implementation::MainWindow>\(\))`)
)

// The functions of MainWindow that only MainWindow may call.
func privateMainWindowFunctions(t *testing.T, header string) map[string]bool {
	t.Helper()
	const start = "struct MainWindow : MainWindowT<MainWindow> {"
	at := strings.Index(header, start)
	if at < 0 {
		t.Fatal("MainWindow.xaml.h no longer defines MainWindow; update this contract")
	}
	body := header[at+len(start):]
	if end := strings.Index(body, "\n};"); 0 <= end {
		body = body[:end]
	}
	private, public := map[string]bool{}, map[string]bool{}
	section := "public"
	for _, line := range strings.Split(body, "\n") {
		if match := mainWindowSection.FindStringSubmatch(line); match != nil {
			section = match[1]
		} else if match := mainWindowFunction.FindStringSubmatch(line); match != nil {
			if section == "public" {
				public[match[1]] = true
			} else {
				private[match[1]] = true
			}
		}
	}
	for name := range public {
		delete(private, name)
	}
	return private
}

// Where source calls one of the functions through the window.
func mainWindowCallsTo(functions map[string]bool, source string) []string {
	matches := mainWindowCall.FindAllStringSubmatch(source, -1)
	if mainWindowSelf.MatchString(source) {
		matches = append(matches, mainWindowSelfCall.FindAllStringSubmatch(source, -1)...)
	}
	calls := []string{}
	for _, match := range matches {
		if functions[match[1]] {
			calls = append(calls, match[0])
		}
	}
	return calls
}

// Pages and sheets call only what MainWindow declares public. A private one
// compiles nowhere else, and only the Windows build would say so.
func TestPagesCallOnlyPublicMainWindowFunctions(t *testing.T) {
	private := privateMainWindowFunctions(t, StripComments(ReadAppSource(t, "MainWindow.xaml.h")))
	for _, name := range []string{"OfferGuestSignIn", "ShowRedeemSheet"} {
		if !private[name] {
			t.Fatalf("%s is not read as private; update this contract", name)
		}
	}
	if private["MaySignOut"] {
		t.Error("MaySignOut is private; the Sessions page and btkeysheets::RequestSignOut call it")
	}
	// the check sees each way a page reaches the window
	for _, source := range []string{
		"w_.OfferGuestSignIn();",
		"window->OfferGuestSignIn();",
		"auto self = w_.get_strong();\nself->OfferGuestSignIn();",
	} {
		if len(mainWindowCallsTo(private, source)) != 1 {
			t.Errorf("a private call is not seen in %q", source)
		}
	}
	files, err := filepath.Glob(filepath.Join(RepositoryRoot(t), "app", "src", "App", "*.cpp"))
	if err != nil || len(files) == 0 {
		t.Fatalf("no app sources: %v", err)
	}
	for _, file := range files {
		name := filepath.Base(file)
		if name == "MainWindow.xaml.cpp" {
			continue
		}
		for _, call := range mainWindowCallsTo(private, StripComments(ReadAppSource(t, name))) {
			t.Errorf("%s: %s) is private in MainWindow", name, call)
		}
	}
}

// Under the button that buys a plan: it starts when the time already paid for
// ends. The sdk decides by the plan and the method (BuyProPlanNoteFor), so the
// line follows a tap on either, and a payment made since (ApplyPrices applies
// the methods again).
func TestPlanNoteFollowsPlanAndMethod(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, signature))
	}
	requireCryptoPayOrder(t, "UpgradeSheet::ApplyPlanNote", body("void UpgradeSheet::ApplyPlanNote("),
		"balance_.PlanNote(plans_.Yearly(),!cryptopay::IsCoin(methods_.Method()));",
		"planNote_.Text(note.empty()?hstring{}:Loc(note));",
		"planNote_.Visibility(note.empty()?Visibility::Collapsed:Visibility::Visible);")
	requireCryptoPay(t, "UpgradeSheet::ApplyMethod", body("void UpgradeSheet::ApplyMethod("), "ApplyPlanNote();")
	requireCryptoPay(t, "UpgradeSheet::ApplyPrices", body("void UpgradeSheet::ApplyPrices("), "ApplyMethods();")
	requireCryptoPay(t, "the plan cards", body("void UpgradeSheet::Build("), "self->ApplyPlanNote();")
	requireCryptoPay(t, "SubscriptionBalanceStore::PlanNote",
		cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", StripComments(ReadAppSource(t, "SubscriptionBalance.cpp")),
			"std::string SubscriptionBalanceStore::PlanNote(")),
		"returnsubscriptionState_.getPlanNote(yearly,card);")
}

// The words are the owner's of 2026-12-22, as approved.
func TestBuyProWords(t *testing.T) {
	root := RepositoryRoot(t)
	cardRenews := func(store string) string {
		return "You have two active payments for Pro. Your card payment arrived, but your " + store +
			" plan still renews. Cancel it so you aren't charged again."
	}
	for key, want := range map[string]string{
		"crypto_term_renew":             "Renew",
		"buy_pro_add_year":              "Add a year",
		"buy_pro_change_to_yearly":      "Change to yearly",
		"buy_pro_new_year_note":         "Your new year starts when your current time ends.",
		"buy_pro_difference_note":       "You pay only the difference today.",
		"buy_pro_new_plan_note":         "Your new plan starts when your current time ends.",
		"guest_paid_sign_out_title":     "Sign out and lose what you paid for?",
		"guest_paid_sign_out_body":      "You can't sign back in to this network yet, so you would lose what you paid for. Add a sign-in method first.",
		"guest_paid_sign_out_anyway":    "Sign out anyway",
		"plan_change_to_pay_today":      "To pay today: {}",
		"plan_change_credit":            "We took off {} for the unused days of your month.",
		"plan_change_year_ends":         "Your year ends on {0}, then renews at {1} a year.",
		"plan_change_pay":               "Pay {}",
		"plan_change_bank_confirm":      "Your bank wants to confirm this payment. Finish it in the browser, then come back here.",
		"add_a_sign_in_method":          "Add a sign-in method",
		"guest_paid_add_sign_in_body":   "What you paid for is tied to this device. Add a sign-in method so you don't lose it if you lose the device.",
		"not_now":                       "Not now",
		"other_plan_card_renewal_off":   "Your card payment arrived. We turned off the renewal of your other Pro plan, so you won't be charged for it again.",
		"other_plan_card_renews_apple":  cardRenews("App Store"),
		"other_plan_card_renews_google": cardRenews("Google Play"),
		"other_plan_card_renews_gamma":  cardRenews("Gamma"),
	} {
		if got := ReswValue(t, root, "en", key); got != want {
			t.Errorf("en %s = %q, want %q", key, got, want)
		}
	}
}
