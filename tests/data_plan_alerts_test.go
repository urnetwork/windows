// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The out-of-data upsell and the data and plan alerts (App/DataPlanAlerts.h;
// owner 2026-12-15, the monetize spec's D1 to D4). The decisions are the
// header's and run in its spec; this pins the wiring the spec cannot run, read
// with every comment blanked.

// Build the spec against the header, or a rewritten copy of it.
func dataPlanAlertsProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("data and plan alert tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "DataPlanAlerts.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production DataPlanAlerts.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "DataPlanAlerts.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "data-plan-alerts-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		filepath.Join(root, "app", "tools", "data-plan-alerts-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build data and plan alert tests: %v\n%s", err, output)
	}
	return program
}

// Run the spec against a rewritten header and require that it fails, naming want.
// The header builds with -Werror -Wextra, so a rewrite that stops reading a
// parameter keeps it read ("(void)issued;"): the control fails the spec, not
// the build.
func requireDataPlanAlertsFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := dataPlanAlertsProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("negative control expects exactly one %q in DataPlanAlerts.h", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

func TestDataPlanAlerts(t *testing.T) {
	t.Parallel()
	program := dataPlanAlertsProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("data and plan alerts: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := readAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="DataPlanAlerts.h" />`) {
		t.Error("App.vcxproj does not list DataPlanAlerts.h")
	}
}

// An offer issued once is never issued again (the server refuses an expired
// one; a second ask is a second call for nothing).
func TestDataPlanAlertsRejectsIssuingAgain(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (!issued && !issueTried) return UpsellRoute::IssueOffer;",
		"(void)issued; if (!issueTried) return UpsellRoute::IssueOffer;",
		"route: an offer issued once and no longer eligible is the trial, never issued again")
}

// Low data is a free plan's alone (D4).
func TestDataPlanAlertsRejectsLowDataForPro(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"return loaded && !pro && 0 < start",
		"(void)pro; return loaded && 0 < start",
		"low: never a Pro plan's")
}

// A closed Pro ending notice stays closed for the rest of the UTC day (P10).
func TestDataPlanAlertsRejectsAProEndingCloseThatDoesNotHold(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"return due && closedDay != today;",
		"(void)closedDay; (void)today; return due;",
		"ending: closed today stays closed")
}

// A coin's year never posts the Pro ending notification (SPEC cross-app rules, P7).
func TestDataPlanAlertsRejectsACoinYearsNotification(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		`store == "gamma";`,
		`store == "gamma" || CoinStore(store);`,
		"notify: never zcash")
}

// x402 posts no Pro ending notification (P7).
func TestDataPlanAlertsRejectsX402sNotification(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		`store == "gamma";`,
		`store == "gamma" || store == "x402";`,
		"notify: never x402")
}

// A crypto renewal is never asked for before the paid term ends, and with no
// term read never (P8).
func TestDataPlanAlertsRejectsACryptoPromptBeforeTheTermEnds(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"return !coinYear || (termEnd.has_value() && *termEnd <= nowUnix);",
		"(void)coinYear; (void)termEnd; return true;",
		"ending: never before a coin's paid term ends")
}

// Any current window that renews keeps Pro on: never a gift's end beside a
// renewing subscription (P21).
func TestDataPlanAlertsRejectsTheLastWindowDeciding(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (WindowRenews(window) || window.inTrial) return std::nullopt;",
		"if (window.inTrial) return std::nullopt;",
		"renew: a gift year beside a renewing subscription is not the end of Pro")
}

// An ended window holds nothing back (P21: current windows).
func TestDataPlanAlertsRejectsAnEndedWindowHoldingBack(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (window.endUnix && *window.endUnix <= nowUnix) continue;",
		"",
		"renew: a renewing window that already ended does not hide a current gift's end")
}

// A monthly plan's end is not "your year of Pro" (P6).
func TestDataPlanAlertsRejectsAMonthlyPlansEnd(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (!yearly) return std::nullopt;",
		"(void)yearly;",
		"renew: a monthly plan switched off is not a year that ends")
}

// A store's free trial is the trial's line, never Pro ending (P6).
func TestDataPlanAlertsRejectsATrialsEnd(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (WindowRenews(window) || window.inTrial) return std::nullopt;",
		"if (WindowRenews(window)) return std::nullopt;",
		"renew: a store's free trial is the trial's line, never Pro ending")
}

// The upsell waits 4 s on the offer's issue, as on every app (P2).
func TestDataPlanAlertsRejectsAnotherOfferWait(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"kOfferIssueWaitMillis = 4'000;",
		"kOfferIssueWaitMillis = 5'000;",
		"route: the upsell waits 4 s on the issue, then the trial")
}

// Each notice's shown event counts once a UTC day (P14).
func TestDataPlanAlertsRejectsAShownEventPerShowing(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"constexpr bool AlertShownCounts(std::optional<int64_t> countedDay, int64_t today) { return countedDay != today; }",
		"constexpr bool AlertShownCounts(std::optional<int64_t> countedDay, int64_t today) { (void)countedDay; (void)today; return true; }",
		"event: once a UTC day")
}

// Gamma's Renew buys again; only Stripe, the App Store and Google Play are
// managed in the store (P9).
func TestDataPlanAlertsRejectsGammaManagedInAStore(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		`return store == "stripe" || store == "apple" || store == "google";`,
		`return store == "stripe" || store == "apple" || store == "google" || store == "gamma";`,
		"renew: bought again: gamma")
}

// Buy data with a tunnel up disconnects first (the D3 addendum): the page
// cannot load through a tunnel that holds all traffic.
func TestDataPlanAlertsRejectsBuyDataThroughAHeldTunnel(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"constexpr bool BuyDataDisconnectsFirst(bool tunnelUp) { return tunnelUp; }",
		"constexpr bool BuyDataDisconnectsFirst(bool tunnelUp) { (void)tunnelUp; return false; }",
		"buy data: disconnects first while a tunnel is up")
}

// On a tie the window that is not a coin's decides (as on Linux): a gift that
// ends with a coin's year keeps its notification.
func TestDataPlanAlertsRejectsACoinWinningATie(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"if (!CoinStore(window.store)) return false;",
		"if (!CoinStore(window.store)) continue;",
		"whose: a gift that ends with a coin's year is the gift's")
}

// An unknown renewal is renewing for every store, gamma included (P5): never
// told its Pro ends.
func TestDataPlanAlertsRejectsAnUnknownRenewalAsEnding(t *testing.T) {
	t.Parallel()
	requireDataPlanAlertsFailure(t,
		"return !window.autoRenewKnown || window.autoRenew;",
		"return window.autoRenew;",
		"renew: a store lookup that failed is taken to renew")
}

// The window: the out-of-balance banner's Get Pro and the connect button's
// upgrade action go through the upsell; a data limit's banner carries Buy data
// and Redeem; the welcome offer is issued from out_of_data; the notices follow
// the balance.
func TestDataPlanAlertsWindowWiring(t *testing.T) {
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	// the argument comments are blanked with the rest
	quitRequireSequence(t, "MainWindow.xaml.cpp", window,
		`balanceUpgrade_ = getPro;`)
	if !regexp.MustCompile(`getPro\.Click\(\[weak = get_weak\(\)\]\(auto const&, auto const&\) \{\s*if \(auto self = weak\.get\(\)\) self->OpenOutOfDataUpsell\(\s*false,\s*true\);`).MatchString(window) {
		t.Error("MainWindow.xaml.cpp: the out-of-balance banner's Get Pro does not open the out-of-data upsell")
	}
	if !regexp.MustCompile(`dataLowUpgrade_\.Click\(\[weak = get_weak\(\)\]\(auto const&, auto const&\) \{\s*if \(auto self = weak\.get\(\)\) self->OpenOutOfDataUpsell\(\s*false,\s*false\);`).MatchString(window) {
		t.Error("MainWindow.xaml.cpp: the low data notice's Get Pro does not open the out-of-data upsell")
	}
	provideRequire(t, "MainWindow.xaml.cpp", window,
		`balanceBuyData_.Content(LocBox("out_of_data_buy_data"));`,
		`balanceRedeem_.Content(LocBox("redeem_balance_code"));`,
		"self->BuyData();",
		"self->ShowRedeemSheet();",
		"links.Children().Append(balanceBuyData_);",
		"links.Children().Append(balanceRedeem_);",
		"urnw::App().CloseDataLowNotice();",
		"urnw::App().CloseProEndingNotice();")
	// Renew (P9): a Pro paid once and gamma buy again; a store's is managed there
	if !regexp.MustCompile(`if \(urnw::planalerts::RenewBuysAgain\(self->balance_\.proWindows\)\) \{\s*` +
		`self->ShowUpgradeSheet\(URNET_PAYWALL_ENTRY_POINT_GET_PRO, ""\);\s*\} else \{\s*self->OpenAccountPlan\(\);`).
		MatchString(window) {
		t.Error("MainWindow.xaml.cpp: Renew does not buy again for a Pro paid once and open the plan pane for a store's")
	}
	// Buy data with a tunnel up: disconnect, the note, then the page once
	// nothing is up or at the cap
	buy := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::BuyData() {")
	quitRequireSequence(t, "MainWindow::BuyData", buy,
		regexp.QuoteMeta("const bool tunnelUp = connect_ && connect_->TunnelHoldsTraffic();"),
		regexp.QuoteMeta("if (!urnw::planalerts::BuyDataDisconnectsFirst(tunnelUp)) {"),
		regexp.QuoteMeta("OpenBuyData();"),
		regexp.QuoteMeta(`bar.Message(Loc("out_of_data_buy_data_disconnect_note"));`),
		regexp.QuoteMeta("bar.IsOpen(true);"),
		regexp.QuoteMeta("Sdk().Disconnect();"),
		regexp.QuoteMeta("const bool up = self->connect_ && self->connect_->TunnelHoldsTraffic();"),
		regexp.QuoteMeta("if (!urnw::planalerts::BuyDataOpensNow(up, self->buyDataWaitedMillis_)) return;"),
		regexp.QuoteMeta("self->OpenBuyData();"),
		regexp.QuoteMeta("buyDataTimer_.Start();"))
	connectPage := stripComments(readAppSource(t, "ConnectPage.h"))
	provideRequire(t, "ConnectPage.h", connectPage,
		"bool TunnelHoldsTraffic() const { return ConnectActionIsDisconnect(); }")
	markup := readAppSource(t, "MainWindow.xaml")
	if !strings.Contains(markup, `<InfoBar x:Name="BuyDataNotice"`) {
		t.Error("MainWindow.xaml has no BuyDataNotice")
	}
	open := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnOpenUpgrade(")
	quitRequireSequence(t, "MainWindow::OnOpenUpgrade", open,
		regexp.QuoteMeta("if (upgradeForBlockedConnect_) {"),
		`OpenOutOfDataUpsell\(\s*true,\s*true\);`,
		regexp.QuoteMeta("ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, \"\");"))
	route := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenOutOfDataUpsell(")
	provideRequire(t, "MainWindow::OpenOutOfDataUpsell", route,
		"DivertGuestToConversion(",
		"urnw::planalerts::OutOfDataRoute(current.offerIssued, eligible, current.offerIssueTried)",
		"IssueOutOfDataOffer();",
		"onboarding_->ShowOffer(URNET_PAYWALL_ENTRY_POINT_OUT_OF_DATA, urnw::planalerts::kOfferSurfaceOutOfData);",
		"OpenOutOfDataTrial(blockedConnect, upsellTap);")
	openTrial := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenOutOfDataTrial(")
	quitRequireSequence(t, "MainWindow::OpenOutOfDataTrial", openTrial,
		regexp.QuoteMeta("if (upsellTap && Sdk().eventsReady()) {"),
		regexp.QuoteMeta("Sdk().events().UpsellOutOfDataTapped(urnw::planalerts::kPlanFree, urnw::planalerts::kOfferTrial);"),
		regexp.QuoteMeta("ShowOutOfDataTrial(blockedConnect);"))
	trial := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ShowOutOfDataTrial(bool blockedConnect)")
	quitRequireSequence(t, "MainWindow::ShowOutOfDataTrial", trial,
		regexp.QuoteMeta("upgradeForBlockedConnect_ = blockedConnect;"),
		regexp.QuoteMeta("ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_OUT_OF_DATA, \"\");"),
		regexp.QuoteMeta("upgradeForBlockedConnect_ = marked;"))
	issue := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::IssueOutOfDataOffer()")
	// P2: the upsell asked for waits on the answer 4 s at most from the ask,
	// then the trial; the answer stops the wait
	wait := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::WaitForOfferIssue()")
	quitRequireSequence(t, "MainWindow::WaitForOfferIssue", wait,
		regexp.QuoteMeta("offerIssueWaitTimer_.Interval(std::chrono::milliseconds(urnw::planalerts::kOfferIssueWaitMillis));"),
		regexp.QuoteMeta("offerIssueWaitTimer_.IsRepeating(false);"),
		regexp.QuoteMeta("std::exchange(self->outOfDataOpenAfterIssue_, std::nullopt)"),
		regexp.QuoteMeta("self->OpenOutOfDataTrial(opening->blockedConnect, opening->upsellTap);"),
		`offerIssueWaitTimer_\.Stop\(\);\s*offerIssueWaitTimer_\.Start\(\);`)
	quitRequireSequence(t, "MainWindow::OpenOutOfDataUpsell", route,
		regexp.QuoteMeta("if (outOfDataIssuing_) {"),
		regexp.QuoteMeta("WaitForOfferIssue();"),
		regexp.QuoteMeta("IssueOutOfDataOffer();"),
		regexp.QuoteMeta("if (outOfDataOpenAfterIssue_) WaitForOfferIssue();"))
	quitRequireSequence(t, "MainWindow::IssueOutOfDataOffer", issue,
		regexp.QuoteMeta("Balance().NoteOfferIssueTried();"),
		regexp.QuoteMeta("args.surface = urnw::planalerts::kOfferSurfaceOutOfData;"),
		regexp.QuoteMeta("Sdk().api().onboardingOfferIssue("),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("if (self->offerIssueWaitTimer_) self->offerIssueWaitTimer_.Stop();"),
		regexp.QuoteMeta("if (result && result->offer) Balance().SetOffer(*result->offer);"),
		regexp.QuoteMeta("self->ObserveOutOfDataUpsell();"))
	update := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::UpdateBalanceWarning()")
	provideRequire(t, "UpdateBalanceWarning", update,
		"urnw::planalerts::BannerOffersData(dataLimit_)",
		"balanceBuyData_.Visibility(data);",
		"balanceRedeem_.Visibility(data);",
		"ObserveOutOfDataUpsell();")
	changed := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnBalanceChanged(")
	provideRequire(t, "MainWindow::OnBalanceChanged", changed, "ApplyDataPlanNotices();")
	notices := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyDataPlanNotices()")
	provideRequire(t, "MainWindow::ApplyDataPlanNotices", notices,
		"urnw::planalerts::DataLow(balance_.loaded, balance_.isPro,",
		"urnw::App().DataLowNoticeClosedToday()",
		`bar.Title(Loc("data_low_title"));`,
		// the notice keeps the body with its Get Pro line (decision 12)
		"bar.Message(hstring{urnw::DataLowBodyText(balance_)});",
		"const std::optional<int64_t> end = urnw::ProEndingEnd(balance_, now);",
		"const bool due = urnw::ProEndingDueAt(balance_, now);",
		`bar.Message(Loc("pro_ending_body"));`)
	// P10: the Pro ending close holds for the UTC day, across restarts; P15:
	// the crypto year's notice is on Account's plan pane, never here
	quitRequireSequence(t, "MainWindow::ApplyDataPlanNotices", notices,
		regexp.QuoteMeta("if (!urnw::planalerts::ProEndingShows(due, urnw::App().ProEndingNoticeClosedDay(),"),
		regexp.QuoteMeta("urnw::planalerts::UtcDay(now))) {"))
	requireNone(t, "MainWindow::ApplyDataPlanNotices", notices, "CryptoTermNoticeShows", "proEndingClosed_")
	// P14: each shown event once a UTC day per kind, counted only when sent
	quitRequireSequence(t, "MainWindow::ApplyDataPlanNotices", notices,
		regexp.QuoteMeta("if (Visible() && Sdk().eventsReady() && urnw::App().CountDataLowShown()) {"),
		regexp.QuoteMeta("Sdk().events().DataLowAlertShown();"),
		regexp.QuoteMeta("if (Visible() && Sdk().eventsReady() && urnw::App().CountProEndingShown()) {"),
		regexp.QuoteMeta("Sdk().events().ProEndingAlertShown();"))

	xaml, err := os.ReadFile(filepath.Join(repositoryRoot(t), "app", "src", "App", "MainWindow.xaml"))
	if err != nil {
		t.Fatal(err)
	}
	for _, bar := range []string{`<InfoBar x:Name="DataLowNotice"`, `<InfoBar x:Name="ProEndingNotice"`} {
		if !strings.Contains(string(xaml), bar) {
			t.Errorf("MainWindow.xaml: missing %s", bar)
		}
	}
}

// The tray: each alert's one notification under its once-key, read only with
// the switch on and Windows letting the app's notifications show; the sdk's
// low-data warning is a Pro plan's alone; the switch is a local preference,
// on by default.
func TestDataPlanAlertsControllerWiring(t *testing.T) {
	app := stripComments(readAppSource(t, "AppController.cpp"))
	provideRequire(t, "AppController.cpp", app,
		"constexpr int kBalloonDataLow = 7;",
		"constexpr int kBalloonProEnding = 8;",
		"if (tag == kBalloonDataLow) ShowWindow(nullptr);",
		"if (tag == kBalloonProEnding) OpenAccountPlan();",
		"dataPlanAlertsOn_ = prefs.value(kDataPlanAlertsPrefKey, true);",
		"ObserveDataPlanAlerts(snapshot);")
	observe := definitionBody(t, "AppController.cpp", app, "void AppController::ObserveDataPlanAlerts(")
	provideRequire(t, "AppController::ObserveDataPlanAlerts", observe,
		"const int64_t today = planalerts::UtcDay(now);",
		"planalerts::DataLowNotifies(low, dataPlanAlertsOn_, true, InBackground(), today,",
		"ReengageNotificationsPermitted()",
		// owner decision 12 (2026-12-16): the tray's own body, with no Pro line
		`tray_.ShowBalloon(Localized("data_low_title"), DataLowNotificationBodyText(snapshot), kBalloonDataLow);`,
		"SaveAppPref(kDataLowNotifiedDayPrefKey, today);",
		"planalerts::ProEndingNotifies(ending, ProEndingNotifiesFor(snapshot, now), dataPlanAlertsOn_, true,",
		"const std::optional<int64_t> end = ProEndingEnd(snapshot, now);",
		"SaveAppPref(kProEndingNotifiedEndPrefKey, *end);")
	requireNone(t, "AppController::ObserveDataPlanAlerts", observe, "DataLowBodyText(")
	// P12: renewed or over, the Pro ending notification is taken down
	quitRequireSequence(t, "AppController::ObserveDataPlanAlerts", observe,
		regexp.QuoteMeta("const bool ending = ProEndingDueAt(snapshot, now);"),
		regexp.QuoteMeta("if (!ending) {"),
		regexp.QuoteMeta("tray_.HideBalloon(kBalloonProEnding);"),
		regexp.QuoteMeta("} else if (planalerts::ProEndingNotifies("))
	// P12: and at sign-out; P13: switched off, both go, and sign-out keeps the switch
	auth := definitionBody(t, "AppController.cpp", app, "void AppController::OnAuthState(")
	quitRequireSequence(t, "AppController::OnAuthState", auth,
		regexp.QuoteMeta("if (state == AuthState::LoggedOut && wasLoggedIn) {"),
		regexp.QuoteMeta("tray_.HideBalloon(kBalloonProEnding);"))
	requireNone(t, "AppController::OnAuthState", auth, "dataPlanAlertsOn_", "kDataPlanAlertsPrefKey")
	switchOff := definitionBody(t, "AppController.cpp", app, "void AppController::SetDataPlanAlertsOn(bool on)")
	quitRequireSequence(t, "AppController::SetDataPlanAlertsOn", switchOff,
		regexp.QuoteMeta("SaveAppPref(kDataPlanAlertsPrefKey, on);"),
		regexp.QuoteMeta("if (!on) {"),
		regexp.QuoteMeta("tray_.HideBalloon(kBalloonDataLow);"),
		regexp.QuoteMeta("tray_.HideBalloon(kBalloonProEnding);"))
	// P10: UTC days, and the Pro ending close kept across restarts; P14: each
	// kind's shown day kept the same way
	provideRequire(t, "AppController.cpp", app,
		`constexpr char kProEndingClosedDayPrefKey[] = "pro_ending_closed_day";`,
		`constexpr char kDataLowShownDayPrefKey[] = "data_low_shown_day";`,
		`constexpr char kProEndingShownDayPrefKey[] = "pro_ending_shown_day";`,
		"proEndingClosedDay_ = PrefInt(prefs, kProEndingClosedDayPrefKey);",
		"dataLowShownDay_ = PrefInt(prefs, kDataLowShownDayPrefKey);",
		"proEndingShownDay_ = PrefInt(prefs, kProEndingShownDayPrefKey);")
	for signature, needles := range map[string][]string{
		"bool AppController::DataLowNoticeClosedToday() const": {"planalerts::UtcDay(NowUnixSeconds())"},
		"void AppController::CloseDataLowNotice()": {"planalerts::UtcDay(NowUnixSeconds())",
			"SaveAppPref(kDataLowClosedDayPrefKey, today);"},
		"void AppController::CloseProEndingNotice()": {"planalerts::UtcDay(NowUnixSeconds())",
			"SaveAppPref(kProEndingClosedDayPrefKey, today);"},
		"bool AppController::CountDataLowShown()": {"planalerts::AlertShownCounts(dataLowShownDay_, today)",
			"SaveAppPref(kDataLowShownDayPrefKey, today);"},
		"bool AppController::CountProEndingShown()": {"planalerts::AlertShownCounts(proEndingShownDay_, today)",
			"SaveAppPref(kProEndingShownDayPrefKey, today);"},
	} {
		body := definitionBody(t, "AppController.cpp", app, signature)
		provideRequire(t, signature, body, needles...)
		requireNone(t, signature, body, "ReengageUtcOffsetSeconds", "LocalDay")
	}
	warning := definitionBody(t, "AppController.cpp", app, "void AppController::OnLowDataWarning(")
	quitRequireSequence(t, "AppController::OnLowDataWarning", warning,
		regexp.QuoteMeta("if (!planalerts::SdkLowDataWarningShows(balance_.Current().isPro)) {"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("lowDataWarningMessage_ = "))

	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	general := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {")
	quitRequireSequence(t, "SettingsPage::BuildGeneralSection", general,
		regexp.QuoteMeta(`dataPlanAlerts_ = ToggleRow(card, Loc("settings_data_plan_alerts"),`),
		regexp.QuoteMeta(`Loc("settings_data_plan_alerts_description"));`),
		regexp.QuoteMeta("dataPlanAlerts_.IsOn(urnw::pages::DataPlanAlertsOn());"),
		regexp.QuoteMeta("urnw::pages::SetDataPlanAlertsOn(dataPlanAlerts_.IsOn());"))

	balance := stripComments(readAppSource(t, "SubscriptionBalance.cpp"))
	apply := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {")
	provideRequire(t, "SubscriptionBalanceStore::Apply", apply,
		"snapshot_.offerIssued = true;",
		"planalerts::DetailsDue(snapshot_.isPro, snapshot_.guest, detailsReadAtMillis_, NowMillis())")
	// a coin's year ends with its grace, never its paid year (owner 2026-12-15)
	grace := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"std::optional<int64_t> CryptoGraceEndFor(BalanceSnapshot const& snapshot)")
	provideRequire(t, "CryptoGraceEndFor", grace, "cryptopay::ParseRfc3339(snapshot.cryptoTerm.graceEndTime)")
	requireNone(t, "CryptoGraceEndFor", grace, "termEndTime")
	end := definitionBody(t, "SubscriptionBalance.cpp", balance, "std::optional<int64_t> ProEndingEnd(")
	provideRequire(t, "ProEndingEnd", end, "planalerts::NonRenewingProEnd(ProWindowsFor(snapshot), CryptoGraceEndFor(snapshot), nowUnix)")
	coinYear := definitionBody(t, "SubscriptionBalance.cpp", balance, "bool ProEndingIsCoinYear(")
	provideRequire(t, "ProEndingIsCoinYear", coinYear,
		"planalerts::NonRenewingProEnd(windows, cryptoGraceEnd, nowUnix)")
	// P8: never asked to renew before the paid term the balance names ends
	due := definitionBody(t, "SubscriptionBalance.cpp", balance, "bool ProEndingDueAt(")
	provideRequire(t, "ProEndingDueAt", due,
		"planalerts::ProEndingDue(snapshot.isPro, snapshot.guest, ProEndingEnd(snapshot, nowUnix),",
		"ProEndingIsCoinYear(snapshot, nowUnix),",
		"cryptopay::ParseRfc3339(snapshot.cryptoTerm.termEndTime), nowUnix);")
	// P7: whose end it is decides the notification
	notifies := definitionBody(t, "SubscriptionBalance.cpp", balance, "bool ProEndingNotifiesFor(")
	provideRequire(t, "ProEndingNotifiesFor", notifies,
		"planalerts::ProEndNotifies(ProWindowsFor(snapshot), ProEndingEnd(snapshot, nowUnix))")
	// P6: each window's cadence and trial
	details := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"void SubscriptionBalanceStore::FetchSubscriptionDetails() {")
	provideRequire(t, "FetchSubscriptionDetails", details,
		".cadence = detail.cadence,", ".inTrial = detail.trial.has_value()});")
	// P16: the medium date, never the short one
	title := definitionBody(t, "SubscriptionBalance.cpp", balance, "std::wstring ProEndingTitleText(int64_t endUnix) {")
	provideRequire(t, "ProEndingTitleText", title, `DateTimeFormatter formatter(L"month.abbreviated day year");`)
	requireNone(t, "ProEndingTitleText", title, "shortdate")
}

// The new events go through the sdk's queue as JSON, name and props, until the
// sdk has constructors for them: never a request of the app's own.
func TestDataPlanAlertsEventsGoThroughTheQueue(t *testing.T) {
	events := stripComments(readAppSource(t, "ClientEvents.cpp"))
	named := definitionBody(t, "ClientEvents.cpp", events, "void ClientEventQueue::AddNamed(")
	provideRequire(t, "ClientEventQueue::AddNamed", named,
		"if (!handle_ || name.empty()) return;",
		"urnet_client_event_queue_add(handle_, json.c_str());")
	header := readAppSource(t, "DataPlanAlerts.h")
	for _, name := range []string{
		`"upsell.out_of_data.shown"`, `"upsell.out_of_data.tapped"`,
		`"alert.data_low.shown"`, `"alert.pro_ending.shown"`,
	} {
		if !strings.Contains(header, name) {
			t.Errorf("DataPlanAlerts.h: missing the event %s", name)
		}
	}
}
