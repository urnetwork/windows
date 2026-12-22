// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The subscription notices beside the plan (owner, 2026-11-30): the payment
// failed notice, the free trial's status line, and the trial reminder. Every
// rule is the sdk's subscription state tracker; the app feeds it every balance,
// shows its state on the Account plan pane, and runs the reminder's plan on its
// own scheduler, since Windows delivers no notification later for this app.
// App/SubscriptionState.h is run here by app/tools/subscription-state-tests.cpp,
// alone and with App/SubscriptionStateSdk.h against a generated header that has
// the tracker. The WinRT surfaces, which only a Windows build compiles, are
// read from their sources.

// The store keys the app looks up for the notices: the sdk hands out the
// notice's, the line's and the reminder's (SubscriptionState.h names them), and
// the actions and the switch are the app's own lookups.
var subscriptionStateKeys = []string{
	"payment_failed_trial_notice",
	"payment_past_due_notice",
	"payment_failed_retry",
	"payment_past_due_update_payment",
	"payment_failed_pay_with_crypto",
	"other_plan_renewal_off",
	"other_plan_renews_apple",
	"other_plan_renews_google",
	"other_plan_renews_card",
	"other_plan_renews_gamma",
	"other_plan_card_renewal_off",
	"other_plan_card_renews_apple",
	"other_plan_card_renews_google",
	"other_plan_card_renews_gamma",
	"other_plan_cancel",
	"trial_status_then_yearly",
	"trial_status_then_monthly",
	"trial_status_renews",
	"trial_status_no_renew",
	"trial_reminder_title",
	"trial_reminder_body_yearly",
	"trial_reminder_body_monthly",
	"trial_reminder_body",
	"settings_trial_reminder",
	"settings_trial_reminder_description",
}

// The notice's actions, the primary first, and the reminder kept in the app's
// one timer: it posts once, when its moment has come and the sdk's plan keeps
// it, never after a plan that cancels or replaces it, and only a shown
// reminder's id outlives the run.
func TestSubscriptionState(t *testing.T) {
	t.Parallel()
	RunSubscriptionStateTests(t, BuildSubscriptionStateTests(t))
}

// The new units are part of the app build.
func TestSubscriptionStateIsInTheProject(t *testing.T) {
	project := ReadAppSource(t, "App.vcxproj")
	for _, want := range []string{
		`<ClInclude Include="SubscriptionState.h" />`,
		`<ClInclude Include="SubscriptionStateSdk.h" />`,
		`<ClInclude Include="SubscriptionStateText.h" />`,
		`<ClCompile Include="SubscriptionStateText.cpp" />`,
	} {
		if !strings.Contains(project, want) {
			t.Errorf("App.vcxproj: missing %s", want)
		}
	}
}

// The tracker's structs are named in one place, SubscriptionStateSdk.h, so a
// change in the generated wrapper is a change there alone.
func TestSubscriptionStateSdkIsReadInOnePlace(t *testing.T) {
	structs := regexp.MustCompile(`urnet::(SubscriptionState|PaymentFailedNotice|OtherPlanNotice|TrialStatus|TrialReminderPlan|TrialReminder|BuyProOffer|PlanChangeState)\b`)
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "SubscriptionStateSdk.h" {
			continue
		}
		if found := structs.FindString(StripComments(source)); found != "" {
			t.Errorf("%s names %s: the tracker's structs are read in SubscriptionStateSdk.h alone", name, found)
		}
	}
}

// The balance store keeps one tracker per session: made at Start with the
// session's Api before the first fetch, fed every balance, closed at Stop. Its
// listener only marshals, drops a superseded session's report, and puts the
// state in the snapshot before the window and the reminder hear of it. The
// Account destination's load asks it to read the details again.
func TestSubscriptionStateTrackerWiring(t *testing.T) {
	store := StripComments(ReadAppSource(t, "SubscriptionBalance.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "SubscriptionBalance.cpp", store, signature))
	}
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Start", body("void SubscriptionBalanceStore::Start("),
		"++generation_;",
		"StartSubscriptionState();",
		"Fetch();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::Stop", body("void SubscriptionBalanceStore::Stop("),
		"++generation_;",
		"StopSubscriptionState();",
		"Publish();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::StartSubscriptionState",
		body("void SubscriptionBalanceStore::StartSubscriptionState("),
		"StopSubscriptionState();",
		"if(!sdk_.apiReady())return;",
		"subscriptionState_=urnet::newSubscriptionStateTracker(sdk_.api(),substate::kCryptoPaySupported);",
		"subscriptionStateSub_=subscriptionState_.addSubscriptionStateListener(",
		"queue.TryEnqueue([this,generation]{",
		"if(generation!=generation_)return;",
		"ApplySubscriptionState();")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::StopSubscriptionState",
		body("void SubscriptionBalanceStore::StopSubscriptionState("),
		"subscriptionStateSub_=urnet::Sub{};",
		"if(subscriptionState_)subscriptionState_.close();",
		"subscriptionState_=urnet::SubscriptionStateTracker{};")
	requireCryptoPayOrder(t, "SubscriptionBalanceStore::ApplySubscriptionState",
		body("void SubscriptionBalanceStore::ApplySubscriptionState("),
		"state=substate::StateFromSdk(subscriptionState_.getState());",
		"snapshot_.subscriptionState=state;",
		"Publish();",
		"if(onSubscriptionState_)onSubscriptionState_();")
	requireCryptoPay(t, "SubscriptionBalanceStore::RefreshSubscriptionState",
		body("void SubscriptionBalanceStore::RefreshSubscriptionState("),
		"if(subscriptionState_)subscriptionState_.refresh();")
	requireCryptoPay(t, "SubscriptionBalanceStore::CloseOtherPlanNotice",
		body("void SubscriptionBalanceStore::CloseOtherPlanNotice("),
		"if(subscriptionState_)subscriptionState_.closeOtherPlanNotice();")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	requireCryptoPayOrder(t, "MainWindow::LoadCurrentDestination",
		cryptoPayCode(DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::LoadCurrentDestination(")),
		`if(tag==L"account"){`,
		"Balance().Refresh();",
		"Balance().RefreshSubscriptionState();")
}

// The free trial's line sits in the plan pane's subscription card, above the
// notice, in a status row that hides while the line is empty, and reads the
// sdk's key with the date and the price filled in.
func TestTrialStatusLineWiring(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	requireCryptoPayOrder(t, "SettingsPage::ApplySubscriptionState",
		cryptoPayCode(DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplySubscriptionState(")),
		"if(trialStatusText_){trialStatusText_.Text(state.trial?hstring{substate::TrialStatusText(*state.trial)}:hstring{});}",
		"if(!pastDueNotice_)return;")
	text := cryptoPayCode(ReadAppSource(t, "SubscriptionStateText.cpp"))
	requireCryptoPay(t, "SubscriptionStateText.cpp", text,
		// {date}: a day in the reader's locale and time zone, the app's medium
		// style (the code has no white space, inside its literals too)
		`DateTimeFormatterformatter(L"month.abbreviateddayyear");`,
		// {price}: the currency's own form in the reader's locale
		"NumberFormatting::CurrencyFormatterformatter(winrt::to_hstring(trial.priceCurrency));",
		// the line's keys take the date, then the price; the reminder's title
		// the date, its body the price
		"returnFormat(trial.messageKey,TrialEndDateText(trial.endTimeMillis),TrialPriceText(trial));",
		"returnFormat(reminder.titleKey,TrialEndDateText(reminder.trial.endTimeMillis));",
		"returnFormat(reminder.bodyKey,TrialPriceText(reminder.trial));")
}

// The other-plan notice sits under the payment failed notice in the same shape,
// exactly while the sdk's state has it, in the sdk's words. It can be closed
// only once we turned the other plan's renewal off, and the close goes to the
// tracker, which keeps it. Its action shows while the notice has a page: ur.io's
// opens signed in from the app's own constant, any other store's as the notice
// names it.
func TestOtherPlanNoticeWiring(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "SettingsPage.cpp", settings, signature))
	}
	requireCryptoPayOrder(t, "SettingsPage::BuildSubscriptionSection", body("void SettingsPage::BuildSubscriptionSection("),
		"card.Children().Append(pastDueNotice_);",
		"otherPlanNotice_=InfoBar();",
		"otherPlanNotice_.IsOpen(false);",
		"otherPlanNotice_.Closed([](InfoBarconst&,InfoBarClosedEventArgsconst&args){if(args.Reason()!=InfoBarCloseReason::CloseButton)return;Balance().CloseOtherPlanNotice();});",
		`otherPlanCancel_.Content(winrt::box_value(Loc("other_plan_cancel")));`,
		"otherPlanCancel_.Click([this](autoconst&,autoconst&){OpenOtherPlan();});",
		"otherPlanNotice_.Content(otherPlanCancel_);",
		"otherPlanNotice_.Visibility(Visibility::Collapsed);",
		"card.Children().Append(otherPlanNotice_);",
		`manageSubscription_=NavRow(card,Loc("site_app_manage_subscription"),unused);`)
	requireCryptoPay(t, "SettingsPage::ApplySubscriptionState", body("void SettingsPage::ApplySubscriptionState("),
		"ApplyOtherPlan(state.otherPlan);")
	requireCryptoPayOrder(t, "SettingsPage::ApplyOtherPlan", body("void SettingsPage::ApplyOtherPlan("),
		"otherPlan_=notice;",
		"otherPlanNotice_.Message(Loc(notice->messageKey));",
		"otherPlanNotice_.IsClosable(notice->renewalOff);",
		"otherPlanCancel_.Visibility(notice->cancelUrl.empty()?Visibility::Collapsed:Visibility::Visible);",
		"otherPlanNotice_.IsOpen(notice.has_value());",
		"otherPlanNotice_.Visibility(notice?Visibility::Visible:Visibility::Collapsed);")
	requireCryptoPayOrder(t, "SettingsPage::OpenOtherPlan", body("winrt::fire_and_forget SettingsPage::OpenOtherPlan("),
		"if(!otherPlan_||otherPlan_->cancelUrl.empty())co_return;",
		"if(otherPlan_->cancelOnUrIo){OpenUpdatePayment();co_return;}",
		"conststd::stringurl=otherPlan_->cancelUrl;",
		"LaunchUriAsync(",
		"if(launched)co_return;",
		`accountSnackbar_.Show(Loc("something_went_wrong"),InfoBarSeverity::Error);`)
}

// The notice's words are the owner's of 2026-12-22: whole sentences, one per
// store that still renews.
func TestOtherPlanNoticeWords(t *testing.T) {
	root := RepositoryRoot(t)
	renews := func(store string) string {
		return "You have two active payments for Pro. Your crypto payment arrived, but your " + store +
			" plan still renews. Cancel it so you aren't charged again."
	}
	for key, want := range map[string]string{
		"other_plan_renewal_off":   "Your crypto payment arrived. We turned off the renewal of your other Pro plan, so you won't be charged for it again.",
		"other_plan_renews_apple":  renews("App Store"),
		"other_plan_renews_google": renews("Google Play"),
		"other_plan_renews_card":   renews("card"),
		"other_plan_renews_gamma":  renews("Gamma"),
		"other_plan_cancel":        "Cancel the other plan",
	} {
		if got := ReswValue(t, root, "en", key); got != want {
			t.Errorf("en %s = %q, want %q", key, got, want)
		}
	}
}

// The notice's Pay with crypto opens the upgrade sheet's products with a coin
// selected, which buys the year: the one this device paid with last while the
// row offers it, else the one the sdk's tab choice picks. It starts nothing
// until the buy button, and a guest the server refuses goes to the conversion
// first, as for every purchase.
func TestPayWithCryptoWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	show := DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowCryptoPayment(")
	if !strings.Contains(show, "if (SignsInFirst())") || !strings.Contains(show, "DivertGuestToConversion(") {
		t.Error("MainWindow::ShowCryptoPayment: a guest is not diverted to the conversion")
	}
	requireCryptoPayOrder(t, "MainWindow::ShowCryptoPayment", cryptoPayCode(show),
		"if(sheetOpen_)co_return;",
		"self->sheetOpen_=true;",
		"urnw::UpgradeSheet::CreateForCrypto(",
		"co_awaitself->upgradeSheet_->Dialog().ShowAsync();",
		"self->sheetOpen_=false;",
		"self->DivertGuestToConversion(")

	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	create := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets,
		"std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForCrypto("))
	requireCryptoPayOrder(t, "UpgradeSheet::CreateForCrypto", create,
		"autosheet=Make(root,sdk,balance,invoice,false);",
		"balance.ClearCardRefusal();",
		"if(cryptopay::IsCoin(remembered)&&cryptopay::MethodOffered(tabs,remembered)){coin=remembered;}",
		"coin=cryptopay::TabCoinFor(tab,std::string(),remembered);",
		"sheet->methods_.Select(coin);",
		"sheet->ApplyMethod(sheet->methods_.Method());",
		"returnsheet;")
	for _, started := range []string{"BeginCryptoInvoice(", "BeginCheckout(", "ShowInvoice"} {
		if strings.Contains(create, started) {
			t.Errorf("UpgradeSheet::CreateForCrypto calls %s: Pay with crypto starts nothing until the buy button", started)
		}
	}
}

// The trial reminder: the switch (on by default) in Settings > General, the
// sdk's plan applied at each session's start, on each state change and switch
// change, and after the reminder's moment, and kept by the connection
// reminders' timer (one scheduler for both families, no timer or record of its
// own); a due reminder posted only while the plan keeps it for a trial the
// tracker knows, kept shown only once posted, only a shown reminder's id kept
// across runs, a sign-out dropping it, and its click opening Account's plan
// pane. Nothing here disconnects.
func TestTrialReminderWiring(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	requireCryptoPayOrder(t, "SettingsPage::BuildGeneralSection",
		cryptoPayCode(DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(")),
		`trialReminder_=ToggleRow(card,Loc("settings_trial_reminder"),Loc("settings_trial_reminder_description"));`,
		"trialReminder_.IsOn(urnw::pages::TrialReminderOn());",
		"urnw::pages::SetTrialReminderOn(trialReminder_.IsOn());")

	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	body := func(signature string) string {
		return cryptoPayCode(DefinitionBody(t, "AppController.cpp", controller, signature))
	}
	start := body("void AppController::Start(")
	requireCryptoPay(t, "AppController::Start", start,
		"trialReminderOn_=prefs.value(kTrialReminderPrefKey,true);",
		"trialReminder_=TrialReminderFromPrefs(prefs);",
		"reminderCallbacks.trialDue=[this]{OnTrialReminderDue();};",
		"balance_.SetSubscriptionStateHandler([this]{ApplyTrialReminder();});",
		"if(tag==kBalloonTrialReminder)OpenAccountPlan();")
	requireCryptoPayOrder(t, "AppController::SetTrialReminderOn", body("void AppController::SetTrialReminderOn("),
		"trialReminderOn_=on;",
		"SaveAppPref(kTrialReminderPrefKey,on);",
		"ApplyTrialReminder();")
	// the plan is the sdk's at any time (none while it does not know the
	// trial), applied to the one timer as the family's notifications; a due
	// reminder posts only for a trial the tracker knows
	requireCryptoPayOrder(t, "AppController::ApplyTrialReminder", body("void AppController::ApplyTrialReminder("),
		"balance_.TrialReminderPlan(trialReminderOn_,trialReminder_.scheduledId);",
		"if(!plans)return;",
		"reminders_.ApplyPlan(plans->notifications);",
		"if(!plans->plan.cancelId.empty())tray_.HideBalloon(kBalloonTrialReminder);",
		"KeepTrialReminder(substate::KeptAfterPlan(trialReminder_,plans->plan));",
		"if(substate::ReminderPostsNow(trialReminder_,plans->plan,balance_.CurrentSubscriptionState().trialKnown)){PostTrialReminder();}")
	// its moment reads the balance first, so the plan is the account's now
	requireCryptoPayOrder(t, "AppController::OnTrialReminderDue", body("void AppController::OnTrialReminderDue("),
		"substate::KeptAtMoment(trialReminder_);",
		"if(!kept.due)return;",
		"trialReminder_=kept;",
		"balance_.FetchThen([this]{ApplyTrialReminder();});")
	requireCryptoPayOrder(t, "AppController::PostTrialReminder", body("void AppController::PostTrialReminder("),
		"tray_.ShowBalloon(substate::TrialReminderTitleText(*trialReminder_.pending),substate::TrialReminderBodyText(*trialReminder_.pending),kBalloonTrialReminder);",
		"if(!posted)return;",
		"KeepTrialReminder(substate::KeptAfterShown(trialReminder_));")
	requireCryptoPayOrder(t, "AppController::KeepTrialReminder", body("void AppController::KeepTrialReminder("),
		"substate::KeptIdAcrossRuns(trialReminder_);",
		"trialReminder_=kept;",
		"substate::KeptIdAcrossRuns(trialReminder_);",
		"if(after!=before)SaveAppPref(kTrialReminderShownIdPrefKey,after);")
	requireCryptoPayOrder(t, "AppController::OnAuthState", body("void AppController::OnAuthState("),
		"balance_.Start();",
		"if(state==AuthState::LoggedIn){ApplyTrialReminder();}elseif(state==AuthState::LoggedOut&&wasLoggedIn){tray_.HideBalloon(kBalloonTrialReminder);KeepTrialReminder(substate::TrialReminderKept{});}",
		"reminders_.Cancel();")
	// one scheduler for both families: no timer or record of the trial's own
	for _, gone := range []string{"trialReminderTimer_", "CheckTrialReminder", "ArmTrialReminder", "TrialReminderJson",
		"kTrialReminderRecordPrefKey", "ReminderSchedulerSettings"} {
		if strings.Contains(controller, gone) {
			t.Errorf("AppController.cpp still has %s: the trial reminder schedules through the connection reminders' timer", gone)
		}
	}
	for _, signature := range []string{
		"void AppController::ApplyTrialReminder(",
		"void AppController::OnTrialReminderDue(",
		"void AppController::PostTrialReminder(",
		"void AppController::OpenAccountPlan(",
	} {
		code := body(signature)
		for _, unwanted := range []string{"Disconnect", "StopConnect", "SetTunnel"} {
			if strings.Contains(code, unwanted) {
				t.Errorf("%s calls %s: the trial reminder never disconnects", signature, unwanted)
			}
		}
	}
}

// Every key is in the neutral catalog and tagged windows, and the keys with
// placeholders lower as the code fills them in every language: the line's two
// keys with a price take the date as {0} and the price as {1}, and the keys
// with one placeholder ({} for the date in the line's others and the
// reminder's title, for the price in the reminder's yearly and monthly
// bodies) take one.
func TestSubscriptionStateStrings(t *testing.T) {
	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	taggedKeys := readCatalogTaggedKeys(string(tagged))
	for _, key := range subscriptionStateKeys {
		if ReswValue(t, root, "en", key) == "" {
			t.Errorf("en/Resources.resw has no %s", key)
		}
		if !taggedKeys[key] {
			t.Errorf("%s is not tagged windows", key)
		}
	}
	twoPlaceholders := []string{"trial_status_then_yearly", "trial_status_then_monthly"}
	onePlaceholder := []string{"trial_status_renews", "trial_status_no_renew", "trial_reminder_title",
		"trial_reminder_body_yearly", "trial_reminder_body_monthly"}
	catalogs, err := filepath.Glob(filepath.Join(root, "app", "src", "App", "Strings", "*", "Resources.resw"))
	if err != nil {
		t.Fatal(err)
	}
	for _, catalog := range catalogs {
		locale := filepath.Base(filepath.Dir(catalog))
		for _, key := range twoPlaceholders {
			value := ReswValue(t, root, locale, key)
			if value == "" {
				continue
			}
			if !strings.Contains(value, "{0}") || !strings.Contains(value, "{1}") || strings.Contains(value, "{}") {
				t.Errorf("%s/Resources.resw %s does not lower {date} and {price} to {0} and {1}: %q", locale, key, value)
			}
		}
		for _, key := range onePlaceholder {
			value := ReswValue(t, root, locale, key)
			if value == "" {
				continue
			}
			if strings.Count(value, "{}") != 1 || strings.Contains(value, "{0}") || strings.Contains(value, "{1}") {
				t.Errorf("%s/Resources.resw %s does not lower its one placeholder to {}: %q", locale, key, value)
			}
		}
		if value := ReswValue(t, root, locale, "trial_reminder_body"); strings.Contains(value, "{") {
			t.Errorf("%s/Resources.resw trial_reminder_body names a placeholder: %q", locale, value)
		}
	}
}
