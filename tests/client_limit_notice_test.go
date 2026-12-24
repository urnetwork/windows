// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"html"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The client limit hold, as the app shows it (App/ClientLimitNotice.h; owner,
// 2026-11-08). Before it, nothing in the app read the session device's
// ClientLimitStatus: a device the platform held off for its network's concurrent
// client limit sat connecting with no explanation until the service's failsafe
// stopped it, and a sign-in the limit refused showed the server's raw message, or
// with production's x402 on, "402 Payment Required" and the payment terms. The
// decisions (the prompt, the notice policy, the 402 reading) are the sdk's and are
// tested there; this pins what the app does with them: the spec of the header,
// and the wiring the spec cannot run, read with every comment blanked.

// Compile and run the spec (app/tools/client-limit-notice-tests.cpp).
func TestClientLimitNotice(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("client limit notice tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "client-limit-notice-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "client-limit-notice-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build client limit notice tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("client limit notice: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := ReadAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="ClientLimitNotice.h" />`) {
		t.Error("App.vcxproj does not list ClientLimitNotice.h")
	}
}

// The free plan's body names the free plan's limit (owner, 2026-12-21:
// client_limit_upgrade_message_count in place of client_limit_upgrade_message
// wherever the free plan is held at its limit or refused a sign-in for it). The
// sdk does not carry the count: it is the app's constant, config/all/pro.yml
// free.concurrent_clients. Pro at its limit keeps its own body (remove_client),
// and a hold whose prompt does not say the plan, from a device process too old
// to send one, keeps the old body with no number. Every surface words the body
// through MessageText, never with a plain lookup of its key, which would show
// the plural key's raw id.
func TestClientLimitBodyNamesTheFreePlansLimit(t *testing.T) {
	t.Parallel()
	root := RepositoryRoot(t)
	notice := ReadAppSource(t, "ClientLimitNotice.h")
	if !strings.Contains(strings.Join(strings.Fields(notice), " "), "config/all/pro.yml free.concurrent_clients") {
		t.Error("ClientLimitNotice.h no longer names config/all/pro.yml free.concurrent_clients beside the free plan's limit")
	}
	code := StripComments(notice)
	ProvideRequire(t, "ClientLimitNotice.h", code,
		"inline constexpr int64_t kFreePlanConcurrentClients = 2;",
		`inline constexpr const char* kFreePlanMessageKey = "client_limit_upgrade_message_count";`,
		"if (key == kFreePlanMessageKey) return Plural(kFreePlanMessageKey, kFreePlanConcurrentClients);",
		"return notice.onFreePlan ? kFreePlanMessageKey : kUpgradeMessageKey;",
		"return Notice{reading->prompt != kPromptRemoveClient, reading->prompt == kPromptUpgrade};",
		"if (error == kSignInRefusedUpgrade) return kFreePlanMessageKey;")

	// the approved English, as the app formats it with the free plan's limit
	// (the store's {count} lowers to {})
	for category, want := range map[string]struct{ count, text string }{
		"one": {"1", "Your free plan connects 1 device at once. Upgrade to UR Pro to connect more, " +
			"or disconnect URnetwork on another device."},
		"other": {"2", "Your free plan connects 2 devices at once. Upgrade to UR Pro to connect more, " +
			"or disconnect URnetwork on another device."},
	} {
		value := html.UnescapeString(ReswValue(t, root, "en", "client_limit_upgrade_message_count."+category))
		if got := strings.Replace(value, "{}", want.count, 1); got != want.text {
			t.Errorf("client_limit_upgrade_message_count.%s with %s reads %q, want %q", category, want.count, got, want.text)
		}
	}
	// every catalog's fallback form takes the count it is formatted with
	locales, err := os.ReadDir(filepath.Join(root, "app", "src", "App", "Strings"))
	if err != nil {
		t.Fatal(err)
	}
	localeCount := 0
	for _, locale := range locales {
		if !locale.IsDir() {
			continue
		}
		localeCount++
		value := ReswValue(t, root, locale.Name(), "client_limit_upgrade_message_count.other")
		if strings.Count(value, "{}") != 1 || strings.Contains(value, "{0}") {
			t.Errorf("%s: client_limit_upgrade_message_count.other is %q, want the one {} of the count", locale.Name(), value)
		}
	}
	if localeCount < 30 {
		t.Errorf("read the plural in %d catalogs; the app ships thirty", localeCount)
	}

	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequire(t, "ApplyClientLimitTray",
		DefinitionBody(t, "AppController.cpp", controller, "void AppController::ApplyClientLimitTray("),
		"clientlimit::MessageText(clientlimit::MessageKey(notice)),")
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "ApplyClientLimitNotice",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyClientLimitNotice() {"),
		"urnw::clientlimit::MessageText(urnw::clientlimit::MessageKey(*clientLimitNotice_))")
	offer := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferSignInManageDevices(")
	ProvideRequire(t, "OfferSignInManageDevices", offer,
		"urnw::clientlimit::MessageText(words)", "urnw::clientlimit::MessageText(key)")
	requireNone(t, "OfferSignInManageDevices", offer, "Loc(words)", "Loc(key)")
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	ProvideRequire(t, "MapAuthErrorForDisplay",
		DefinitionBody(t, "LoginPage.cpp", login, "hstring LoginPage::MapAuthErrorForDisplay("),
		"if (const char* key = urnw::sessionlimit::SignInRefusalKey(error)) {\n    return hstring{urnw::clientlimit::MessageText(key)};")
	files := appSourceFiles(t, ".cpp", ".h")
	for _, name := range sortedNames(files) {
		requireNone(t, name, StripComments(files[name]),
			"Loc(urnw::clientlimit::MessageKey(", "Loc(clientlimit::MessageKey(",
			"Localized(urnw::clientlimit::MessageKey(", "Localized(clientlimit::MessageKey(",
			"Loc(urnw::clientlimit::SignInRefusalMessageKey(", "Localized(clientlimit::SignInRefusalMessageKey(")
	}
}

// SdkHost's feed: the session's device, from the bootstrap to the teardown, the
// slow-internet feed's shape. Begun with the session, the listener registered and
// one read asked for, the remote's presence noted, published only over a
// connected remote (a DeviceRemote that lost the service answers with its last
// readout), ended at the teardown, and its workers stopped before the device
// goes. The retry asks the device by its handle, off the caller's thread.
func TestClientLimitFeedWiring(t *testing.T) {
	source := SdkHostSource(t)
	bootstrap := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::BootstrapSession(")
	order := []string{
		"BeginTransportDelay(generation, device_->handle());",
		"BeginClientLimit(generation, device_->handle());",
		"NoteClientLimitRemote(generation, remoteConnected);",
		"device_->addClientLimitStatusChangeListener(",
		"NoteClientLimit(generation, ClientLimitReadingOf(*status));",
		"clientLimitReader_.Request();",
	}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "BootstrapSession", bootstrap, order[i], order[i+1])
	}
	publish := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::PublishClientLimitLocked() {")
	// what the feed keeps and shows is RemoteFeed's (remote_feed_test.go)
	ProvideRequire(t, "PublishClientLimitLocked", publish,
		"if (value == clientLimitPublished_) return;",
		"onClientLimit_(std::move(value));")
	read := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::ReadClientLimitOnWorker() {")
	ProvideRequire(t, "ReadClientLimitOnWorker", read, "urnet_device_get_client_limit_status(device)",
		"urnet_free_string(json);")
	retry := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RetryClientLimitOnWorker() {")
	ProvideRequire(t, "RetryClientLimitOnWorker", retry, "urnet_device_retry_client_limit(device)",
		"if (ended) clientLimitReader_.Request();")
	// the retry after a change (a purchase): the sdk starts its floor over
	changeRetry := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RetryClientLimitAfterChangeOnWorker() {")
	ProvideRequire(t, "RetryClientLimitAfterChangeOnWorker", changeRetry,
		"urnet_device_retry_client_limit_after_change(device)",
		"if (ended) clientLimitReader_.Request();")
	requireNone(t, "the client limit feed", publish+read+retry+changeRetry, "device_->", "mutex_.lock", "std::scoped_lock lock(mutex_)")

	teardown := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::TeardownSessionLocked(")
	ProvideRequireOrder(t, "TeardownSessionLocked", teardown, "EndClientLimit();",
		"if (device_) { device_->close(); device_.reset(); }")
	if n := strings.Count(source, "clientLimitReader_.Stop();"); n != 2 {
		t.Errorf("SdkHost.cpp stops the client limit reader in %d places, want 2 (the destructor and the quit)", n)
	}
	if n := strings.Count(source, "clientLimitRetrier_.Stop();"); n != 2 {
		t.Errorf("SdkHost.cpp stops the client limit retry in %d places, want 2", n)
	}
	if n := strings.Count(source, "clientLimitChangeRetrier_.Stop();"); n != 2 {
		t.Errorf("SdkHost.cpp stops the client limit change retry in %d places, want 2", n)
	}
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", header, "void RetryClientLimit() { clientLimitRetrier_.Request(); }",
		"void RetryClientLimitAfterChange() { clientLimitChangeRetrier_.Request(); }")
}

// AppController: the window's notice and the tray's, from the feed and the
// connection request. The tray's notice is the sdk's tracker's, the
// background rule decides whether it shows, a sign-in or sign-out ends it, the
// plan turning Pro in this run ends a hold, and nothing here disconnects.
func TestClientLimitNoticeAppWiring(t *testing.T) {
	source := StripComments(ReadAppSource(t, "AppController.cpp"))
	start := DefinitionBody(t, "AppController.cpp", source, "void AppController::Start() {")
	ProvideRequireOrder(t, "Start", start, "clientLimitTracker_ = urnet::newClientLimitNoticeTracker();",
		"sdk_.SetClientLimitHandler(")
	ProvideRequire(t, "Start", start, "OnUi([this, reading] { OnClientLimit(reading); });",
		"if (tag == kBalloonClientLimit) ShowWindow(nullptr);",
		"clientlimit::UpgradeEndsHold(clientLimitBalanceLoaded_, clientLimitBalancePro_,",
		"clientlimit::Held(clientLimit_)")
	show := DefinitionBody(t, "AppController.cpp", source, "void AppController::ShowWindowImpl(")
	ProvideRequire(t, "ShowWindowImpl", show,
		"windowFocused_ = args.WindowActivationState() != WindowActivationState::Deactivated;")
	upgrade := start[strings.Index(start, "clientlimit::UpgradeEndsHold("):]
	// a purchase is a change the server confirmed: the change retry, past the
	// backoff of retries refused before it (delta review D-K1)
	ProvideRequireOrder(t, "the upgrade's retry", upgrade, "sdk_.RetryClientLimitAfterChange();", "clientLimitBalancePro_ = snapshot.isPro;")
	requireNone(t, "the upgrade's retry", upgrade[:strings.Index(upgrade, "clientLimitBalancePro_ = snapshot.isPro;")], "sdk_.RetryClientLimit();")

	stats := DefinitionBody(t, "AppController.cpp", source, "void AppController::OnStats(")
	ProvideRequireOrder(t, "OnStats", stats, "connectRequested_ = stats.connected;", "ObserveClientLimit();")

	observe := DefinitionBody(t, "AppController.cpp", source, "void AppController::ObserveClientLimit() {")
	ProvideRequire(t, "ObserveClientLimit", observe,
		"clientlimit::NoticeFor(clientLimit_, connectRequested_)",
		"PublishClientLimit();",
		"ApplyClientLimitTray(clientLimitTracker_.update(status, connectRequested_));",
		"s.Prompt = clientLimit_->prompt;")
	tray := DefinitionBody(t, "AppController.cpp", source, "void AppController::ApplyClientLimitTray(")
	ProvideRequire(t, "ApplyClientLimitTray", tray,
		"clientlimit::TrayStepFor(action, InBackground())",
		"tray_.HideBalloon(kBalloonClientLimit);",
		"Localized(clientlimit::kTitleKey)",
		"const clientlimit::Notice notice = clientLimitNotice_.value_or(clientlimit::Notice{});",
		"clientlimit::MessageText(clientlimit::MessageKey(notice)),",
		"kBalloonClientLimit, quiet);",
		`LogInfo("app: client limit notice posted{}"`)
	background := DefinitionBody(t, "AppController.cpp", source, "bool AppController::InBackground() const")
	ProvideRequire(t, "InBackground", background, "return !windowVisible_ || !windowFocused_;")
	requireNone(t, "the client limit reaction", observe+tray, "Disconnect", "StopServiceTunnel")

	auth := DefinitionBody(t, "AppController.cpp", source, "void AppController::OnAuthState(")
	ProvideRequire(t, "OnAuthState", auth, "clientLimit_.reset();",
		"ApplyClientLimitTray(clientLimitTracker_.reset());", "clientLimitNotice_.reset();")

	present := DefinitionBody(t, "AppController.cpp", source, "void AppController::ReconcileWindowPresentation() {")
	ProvideRequire(t, "ReconcileWindowPresentation", present, "self->SetClientLimitNotice(clientLimitNotice_);")
}

// The window's notice: one writer for its words and its Get Pro, Retry through
// the controller, Get Pro through the balance banner's upgrade path (the
// notices' one OpenNoticeUpgrade, which the Pro features notice's Get Pro runs
// too), and the InfoBar itself beside the balance banner.
func TestClientLimitNoticeWindowWiring(t *testing.T) {
	source := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", source, "void MainWindow::ApplyClientLimitNotice() {")
	ProvideRequire(t, "ApplyClientLimitNotice", apply,
		"bar.Title(Loc(urnw::clientlimit::kTitleKey));",
		"hstring{urnw::clientlimit::MessageText(urnw::clientlimit::MessageKey(*clientLimitNotice_))});",
		"clientLimitUpgrade_.Visibility(offersUpgrade ? Visibility::Visible : Visibility::Collapsed);",
		"bar.IsOpen(true);", "bar.IsOpen(false);")
	ProvideRequire(t, "MainWindow's constructor", source,
		"ClientLimitNotice().ActionButton(clientLimitUpgrade_);",
		"clientLimitUpgrade_.Content(LocBox(\"get_pro\"));",
		"clientLimitRetry_.Content(LocBox(\"retry\"));",
		"clientLimitRetry_.Click([](auto const&, auto const&) { urnw::App().RetryClientLimit(); });",
		"ClientLimitNotice().Content(actions);")
	upgrade := source[strings.Index(source, "clientLimitUpgrade_.Click("):]
	upgrade = upgrade[:strings.Index(upgrade, "});")]
	ProvideRequire(t, "the notice's Get Pro", upgrade,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_CLIENT_LIMIT);")
	// a guest the server refuses converts first and then gets the sheet; anyone else gets it at once
	flow := DefinitionBody(t, "MainWindow.xaml.cpp", source, "void MainWindow::OpenNoticeUpgrade(std::string entryPoint, std::string feature) {")
	ProvideRequireOrder(t, "OpenNoticeUpgrade", flow, "if (SignsInFirst()) {", "DivertGuestToConversion(")
	ProvideRequireOrder(t, "OpenNoticeUpgrade", flow, "DivertGuestToConversion(", "self->ShowUpgradeSheet(entryPoint, feature);")
	ProvideRequireOrder(t, "OpenNoticeUpgrade", flow, "return;", "ShowUpgradeSheet(entryPoint, feature);\n}")

	ids := xamlAutomationIds(t, filepath.Join(RepositoryRoot(t), "app", "src", "App", "MainWindow.xaml"))
	if got := ids["ClientLimitNotice"]; got != "acceptance.client-limit.notice" {
		t.Errorf("MainWindow.xaml: ClientLimitNotice's automation id is %q", got)
	}
}

// A sign-in the limit refused: the registration hands the page the sdk's
// decision as a token ahead of the server's message (and ahead of the session
// cap's token, which every other refusal's message is read through), and the
// page shows the words for it through the lookup of either token
// (SessionLimitNotice.h SignInRefusalKey, which the sessions spec holds to
// the client limit's words).
func TestClientLimitSignInRefusalWiring(t *testing.T) {
	source := SdkHostSource(t)
	register := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RegisterNetworkClient(")
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		"clientlimit::SignInRefusalToken(result->error->client_limit_prompt)",
		"sessionlimit::SignInErrorOf(result->error)")
	ProvideRequire(t, "RegisterNetworkClient", register, "complete(AuthResult{false, false, *token});")
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	mapped := DefinitionBody(t, "LoginPage.cpp", login, "hstring LoginPage::MapAuthErrorForDisplay(")
	ProvideRequireOrder(t, "MapAuthErrorForDisplay", mapped,
		"urnw::sessionlimit::SignInRefusalKey(error)", "return H(error);")
	lookup := StripComments(ReadAppSource(t, "SessionLimitNotice.h"))
	ProvideRequire(t, "SessionLimitNotice.h", lookup, "return clientlimit::SignInRefusalMessageKey(error);")
}
