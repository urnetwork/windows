// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The network's Pro features in use, as the app shows them
// (App/ProFeaturesNotice.h; owner, 2026-11-11): SOCKS and WireGuard hosted
// proxies are part of Pro (pro.yml), and a network without Pro whose proxies
// hold them is told so above the device list and in a notice on the main
// window, before the server's enforce_features switch turns on and after it.
// The decisions (the prompt, when the main window's notice shows, the
// dismissal) are the sdk's ProFeaturesViewController's and are tested there;
// this pins what the app does with them: the spec of the header, and the wiring
// the spec cannot run, read with every comment blanked.

// Compile and run the spec (app/tools/pro-features-notice-tests.cpp): the words
// for each prompt and for none, the device list's notice and its Get Pro, and
// the purchase that reads the proxies again.
func TestProFeaturesNotice(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("pro features notice tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "pro-features-notice-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "pro-features-notice-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build pro features notice tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("pro features notice: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="ProFeaturesNotice.h" />`,
		`<ClInclude Include="ProFeaturesNoticeText.h" />`, `<ClCompile Include="ProFeaturesNoticeText.cpp" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// The words, each looked up through the header and nowhere else: the main
// window and the device list both word a prompt with WordsFor.
func TestProFeaturesNoticeWordsAreTheHeaders(t *testing.T) {
	notice := StripComments(ReadAppSource(t, "ProFeaturesNotice.h"))
	for _, want := range []string{
		`inline constexpr const char* kUpgradeTitleKey = "pro_features_in_use";`,
		`inline constexpr const char* kUpgradeMessageKey = "pro_features_upgrade_message";`,
		`inline constexpr const char* kStoppedTitleKey = "pro_features_stopped";`,
		`inline constexpr const char* kStoppedMessageKey = "pro_features_stopped_message";`,
		`inline constexpr const char* kStoppedGraceMessageKey = "pro_features_stopped_grace_message";`,
		`inline constexpr const char* kHostedTitleKey = "hosted_proxies";`,
		`inline constexpr const char* kHostedGraceMessageKey = "hosted_proxies_grace";`,
		`inline constexpr const char* kHostedProRequiredMessageKey = "hosted_proxies_pro_required_message";`,
		`inline constexpr const char* kHostedProRequiredNoteKey = "hosted_proxies_pro_required";`,
		`inline constexpr const char* kProxyNeedsKey = "special_proxy_needs";`,
	} {
		if !strings.Contains(notice, want) {
			t.Errorf("ProFeaturesNotice.h: missing %s", want)
		}
	}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "ProFeaturesNotice.h" {
			continue
		}
		code := StripComments(source)
		if name == "SessionsPresentation.h" {
			// the sdk's kind of a session group, not a text's key
			kind := `inline constexpr const char* kGroupHostedProxies = "hosted_proxies";`
			if strings.Count(code, kind) != 1 {
				t.Errorf("%s: want the sdk's kind of the hosted proxies' group once", name)
			}
			code = strings.Replace(code, kind, "", 1)
		}
		for _, key := range []string{`"pro_features_in_use"`, `"pro_features_upgrade_message"`,
			`"pro_features_stopped"`, `"pro_features_stopped_message"`,
			`"pro_features_stopped_grace_message"`, `"hosted_proxies"`, `"hosted_proxies_grace"`,
			`"hosted_proxies_pro_required"`, `"hosted_proxies_pro_required_message"`,
			`"special_proxy_needs"`} {
			if strings.Contains(code, key) {
				t.Errorf("%s spells %s: the words are ProFeaturesNotice.h's (WordsFor)", name, key)
			}
		}
	}
}

// AppController: one controller per sign-in, opened on the Api at each sign-in
// push (a repeated one replaces it) and closed at sign-out and at quit, its
// notice with it; its listener only hops to the UI thread, where a closed
// controller's snapshot is dropped; the window's notice follows MainPrompt and
// is replayed on show; Close is the sdk's dismissal; the proxies are read again
// when the window comes to the front and when the plan turns Pro; and nothing
// here posts a tray notification, disconnects, stops the tunnel or changes the
// provide mode.
func TestProFeaturesNoticeAppWiring(t *testing.T) {
	source := appControllerSource(t)

	// one controller, opened in one place, on the Api
	if n := strings.Count(source, "openProFeaturesViewController()"); n != 1 {
		t.Errorf("AppController.cpp opens the Pro features controller in %d places, want 1", n)
	}
	for name, file := range appSourceFiles(t, ".cpp", ".h") {
		if name != "AppController.cpp" && strings.Contains(StripComments(file), "openProFeaturesViewController(") {
			t.Errorf("%s opens a Pro features controller: AppController owns the sign-in's one", name)
		}
	}
	open := DefinitionBody(t, "AppController.cpp", source, "void AppController::OpenProFeatures() {")
	ProvideRequireOrder(t, "OpenProFeatures", open, "CloseProFeatures();",
		"proFeatures_.emplace(sdk_.api().openProFeaturesViewController());")
	ProvideRequireOrder(t, "OpenProFeatures", open, "if (!sdk_.apiReady() || !sdk_.IsLoggedIn()) return;",
		"proFeatures_.emplace(sdk_.api().openProFeaturesViewController());")
	ProvideRequireOrder(t, "OpenProFeatures", open, "const std::uint64_t generation = proFeaturesGeneration_;",
		"addProFeaturesListener(")
	ProvideRequireOrder(t, "OpenProFeatures", open, "addProFeaturesListener(", "proFeatures_->start();")
	listener := clientLimitBlock(t, "OpenProFeatures", open, "addProFeaturesListener(", "proFeatures_->start();")
	ProvideRequire(t, "the Pro features listener", listener,
		"OnUi([this, generation, snapshot = std::move(*snapshot)] {",
		"OnProFeatures(generation, snapshot);")
	requireNone(t, "the Pro features listener", listener, "SetProFeaturesNotice(", "proFeaturesNotice_",
		"SetHostedProxies(", "window_")

	// open at every sign-in push and nowhere else; closed at sign-out
	if n := strings.Count(source, "OpenProFeatures();"); n != 1 {
		t.Errorf("AppController.cpp opens the Pro features in %d places, want 1 (the sign-in)", n)
	}
	auth := cryptoPayCode(DefinitionBody(t, "AppController.cpp", source,
		"void AppController::OnAuthState(AuthState state, const std::string& error) {"))
	ProvideRequire(t, "OnAuthState", auth,
		"if(state==AuthState::LoggedIn){OpenProFeatures();}elseif(state==AuthState::LoggedOut&&wasLoggedIn){CloseProFeatures();}")

	// the close: no snapshot after it, the listener before the controller, and
	// the notice gone with it
	closing := DefinitionBody(t, "AppController.cpp", source, "void AppController::CloseProFeatures() {")
	order := []string{"++proFeaturesGeneration_;", "proFeaturesSub_.reset();", "proFeatures_->close();",
		"proFeatures_.reset();", "SetProFeaturesNotice({});", "SetHostedProxies({});"}
	for i := 0; i+1 < len(order); i++ {
		ProvideRequireOrder(t, "CloseProFeatures", closing, order[i], order[i+1])
	}
	shutdown := DefinitionBody(t, "AppController.cpp", source, "void AppController::Shutdown(lifetime::Ending ending) {")
	ProvideRequireOrder(t, "Shutdown", shutdown, "cryptoInvoice_.Stop(", "CloseProFeatures();")
	ProvideRequireOrder(t, "Shutdown", shutdown, "CloseProFeatures();", "tray_.Destroy();")
	if n := strings.Count(source, "CloseProFeatures();"); n != 3 {
		t.Errorf("AppController.cpp closes the Pro features in %d places, want 3 (a new sign-in, the sign-out, the quit)", n)
	}

	// a snapshot: dropped for a closed controller, else its MainPrompt with the
	// date its words name, in one write, and what the Settings row follows
	snapshot := DefinitionBody(t, "AppController.cpp", source, "void AppController::OnProFeatures(")
	ProvideRequireOrder(t, "OnProFeatures", snapshot, "if (generation != proFeaturesGeneration_) return;",
		"SetProFeaturesNotice({snapshot.MainPrompt, hostedProxies.EndTime});")
	ProvideRequire(t, "OnProFeatures", snapshot,
		"status.HostedProxies.value_or(urnet::HostedProxiesStatus{});",
		"SetHostedProxies({hostedProxies.Entry, hostedProxies.PartOfPro});")
	notice := DefinitionBody(t, "AppController.cpp", source, "void AppController::SetProFeaturesNotice(profeatures::Notice notice) {")
	ProvideRequire(t, "SetProFeaturesNotice", notice, "if (notice == proFeaturesNotice_) return;",
		"if (!windowVisible_ || !window_) return;", "self->SetProFeaturesNotice(proFeaturesNotice_);")
	hosted := DefinitionBody(t, "AppController.cpp", source, "void AppController::SetHostedProxies(")
	ProvideRequire(t, "SetHostedProxies", hosted, "if (hostedProxies == hostedProxies_) return;",
		"if (!windowVisible_ || !window_) return;", "self->SetHostedProxies(hostedProxies_);")
	present := DefinitionBody(t, "AppController.cpp", source, "void AppController::ReconcileWindowPresentation() {")
	ProvideRequire(t, "ReconcileWindowPresentation", present, "self->SetProFeaturesNotice(proFeaturesNotice_);",
		"self->SetHostedProxies(hostedProxies_);")

	// Close is the sdk's dismissal; a refresh is the sdk's read
	dismiss := DefinitionBody(t, "AppController.cpp", source, "void AppController::DismissProFeaturesNotice() {")
	ProvideRequireOrder(t, "DismissProFeaturesNotice", dismiss, "if (!proFeatures_) return;",
		"proFeatures_->dismissMainNotice();")
	refresh := DefinitionBody(t, "AppController.cpp", source, "void AppController::RefreshProFeatures() {")
	ProvideRequireOrder(t, "RefreshProFeatures", refresh, "if (!proFeatures_) return;", "proFeatures_->refresh();")
	if n := strings.Count(source, "proFeatures_->dismissMainNotice();"); n != 1 {
		t.Errorf("AppController.cpp dismisses the Pro features notice in %d places, want 1", n)
	}

	// read again when the window comes to the front, and when the plan turns Pro
	activated := handlerSource(t, "AppController.cpp", source, "window_.Activated(")
	ProvideRequireOrder(t, "the window's Activated handler", activated,
		"windowFocused_ = args.WindowActivationState() != WindowActivationState::Deactivated;",
		"if (windowFocused_) RefreshProFeatures();")
	start := DefinitionBody(t, "AppController.cpp", source, "void AppController::Start() {")
	purchase := clientLimitBlock(t, "Start", start, "profeatures::PlanTurnedPro(", "clientLimitBalancePro_ = snapshot.isPro;")
	ProvideRequire(t, "the purchase's read", purchase,
		"profeatures::PlanTurnedPro(clientLimitBalanceLoaded_, clientLimitBalancePro_,",
		"snapshot.loaded, snapshot.isPro)", "RefreshProFeatures();")

	// the notice is the window's alone: no tray notification, and nothing that
	// disconnects, stops the tunnel or changes the provide mode
	for _, signature := range []string{"void AppController::OpenProFeatures() {",
		"void AppController::CloseProFeatures() {", "void AppController::OnProFeatures(",
		"void AppController::SetProFeaturesNotice(profeatures::Notice notice) {",
		"void AppController::SetHostedProxies(",
		"void AppController::RefreshProFeatures() {", "void AppController::DismissProFeaturesNotice() {"} {
		body := DefinitionBody(t, "AppController.cpp", source, signature)
		requireNone(t, signature, body, "ShowBalloon(", "Disconnect(", "StopServiceTunnel(",
			"SetProvideControlMode(", "Logout(")
	}
}

// The window's notice: one writer for its words, Get Pro through the client
// limit notice's OpenNoticeUpgrade, Manage devices through the device list,
// Close through the controller's dismissal, the InfoBar under the client limit
// notice with no close button of its own; and the device list's close reads
// the proxies again, its Get Pro running OpenNoticeUpgrade once the sheet is
// down.
func TestProFeaturesNoticeWindowWiring(t *testing.T) {
	source := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", source, "void MainWindow::ApplyProFeaturesNotice() {")
	ProvideRequire(t, "ApplyProFeaturesNotice", apply,
		"urnw::profeatures::WordsFor(proFeaturesNotice_.prompt);",
		"bar.Title(Loc(words->titleKey));",
		"bar.Message(urnw::profeatures::MessageText(*words, proFeaturesNotice_.endTimeMillis));",
		"proFeaturesProxyNeeds_.Visibility(words->asksProxyNeeds ? Visibility::Visible",
		"bar.IsOpen(true);", "bar.IsOpen(false);",
		"bar.Visibility(Visibility::Visible);", "bar.Visibility(Visibility::Collapsed);")
	set := DefinitionBody(t, "MainWindow.xaml.cpp", source, "void MainWindow::SetProFeaturesNotice(urnw::profeatures::Notice const& notice) {")
	ProvideRequireOrder(t, "SetProFeaturesNotice", set, "if (notice == proFeaturesNotice_) return;",
		"ApplyProFeaturesNotice();")
	if n := strings.Count(source, "ApplyProFeaturesNotice();"); n != 1 {
		t.Errorf("MainWindow.xaml.cpp writes the Pro features notice from %d places, want 1 (SetProFeaturesNotice)", n)
	}

	block := clientLimitBlock(t, "MainWindow's constructor", source, "solidBannerAction(upgrade);",
		"ProFeaturesNotice().Content(below);")
	ProvideRequire(t, "the Pro features notice's buttons", block,
		`upgrade.Content(LocBox("get_pro"));`,
		`L"acceptance.pro-features.upgrade"`,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);",
		"ProFeaturesNotice().ActionButton(upgrade);",
		`manage.Content(LocBox("manage_devices"));`,
		"self->ShowManageDevicesSheet(false);",
		`dismiss.Content(LocBox("close"));`,
		`L"acceptance.pro-features.close"`,
		"urnw::App().DismissProFeaturesNotice();",
		`proFeaturesProxyNeeds_ = urnw::profeatures::MakeProxyNeedsLink(L"acceptance.pro-features.proxy-needs");`,
		"below.Children().Append(proFeaturesProxyNeeds_);", "below.Children().Append(actions);")
	requireNone(t, "the Pro features notice's buttons", block, "Disconnect(", "SetProvideControlMode(")
	// the client limit notice's Get Pro and this one are the same function
	limit := source[strings.Index(source, "clientLimitUpgrade_.Click("):]
	limit = limit[:strings.Index(limit, "});")]
	ProvideRequire(t, "the client limit notice's Get Pro", limit,
		"self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_CLIENT_LIMIT);")

	ids := xamlAutomationIds(t, filepath.Join(RepositoryRoot(t), "app", "src", "App", "MainWindow.xaml"))
	if got := ids["ProFeaturesNotice"]; got != "acceptance.pro-features.notice" {
		t.Errorf("MainWindow.xaml: ProFeaturesNotice's automation id is %q", got)
	}
	xaml := ReadAppSource(t, "MainWindow.xaml")
	limitBar := strings.Index(xaml, `<InfoBar x:Name="ClientLimitNotice"`)
	bar := strings.Index(xaml, `<InfoBar x:Name="ProFeaturesNotice" IsOpen="False" IsClosable="False"`)
	setup := strings.Index(xaml, `<InfoBar x:Name="ServiceSetupBar"`)
	if limitBar < 0 || bar < 0 || setup < 0 || !(limitBar < bar && bar < setup) {
		t.Error("MainWindow.xaml: the Pro features notice is not an unclosable InfoBar right under the client limit notice")
	}

	// the device list: it reads the proxies again when it closes, and its
	// notice's Get Pro opens the upgrade once no sheet is open
	show := DefinitionBody(t, "MainWindow.xaml.cpp", source, "winrt::fire_and_forget MainWindow::ShowManageDevicesSheet(")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, ".ShowAsync();",
		"upgrade = self->manageDevicesSheet_->UpgradeRequested();")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, "self->sheetOpen_ = false;",
		"urnw::App().RefreshProFeatures();")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, "self->sheetOpen_ = false;",
		"if (upgrade)\n    self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);")
}

// The device list: its snapshot's ProFeatures.Prompt, worded by the header,
// above the rows and only beside them, with Get Pro unless the list is a
// refused sign-in's; Get Pro closes the sheet for the window's upgrade flow;
// there is no close control.
func TestProFeaturesDeviceListWiring(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "ManageDevicesSheet.cpp"))
	plain := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "managedevices::Snapshot PlainOf(")
	ProvideRequire(t, "PlainOf", plain,
		"plain.proFeaturesPrompt = snapshot.ProFeatures ? snapshot.ProFeatures->Prompt : std::string();",
		"plain.hostedProxiesEndMillis = snapshot.ProFeatures->HostedProxies->EndTime;")
	build := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::Build(")
	ProvideRequire(t, "ManageDevicesSheet::Build", build,
		"proFeaturesNotice_.IsClosable(false);",
		`proFeaturesUpgrade_.Content(winrt::box_value(Loc("get_pro")));`,
		"self->RequestUpgrade();",
		"proFeaturesNotice_.ActionButton(proFeaturesUpgrade_);",
		"proFeaturesNotice_.Content(proFeaturesProxyNeeds_);")
	ProvideRequireOrder(t, "ManageDevicesSheet::Build", build, "listPanel_.Children().Append(proFeaturesNotice_);",
		"listPanel_.Children().Append(MakeLine(Loc(managedevices::kHelpKey)")
	render := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::Render() {")
	ProvideRequire(t, "ManageDevicesSheet::Render", render,
		"status.showsRows ? profeatures::ListNoticeFor(snapshot_.proFeaturesPrompt, forSignIn_)",
		"proFeaturesNotice_.Title(Loc(notice->words.titleKey));",
		"profeatures::MessageText(notice->words, snapshot_.hostedProxiesEndMillis));",
		"proFeaturesProxyNeeds_.Visibility(notice->words.asksProxyNeeds ? Visibility::Visible",
		"proFeaturesUpgrade_.Visibility(notice->offersUpgrade ? Visibility::Visible",
		"proFeaturesNotice_.IsOpen(notice.has_value());",
		"proFeaturesNotice_.Visibility(notice ? Visibility::Visible : Visibility::Collapsed);")
	request := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::RequestUpgrade() {")
	ProvideRequireOrder(t, "ManageDevicesSheet::RequestUpgrade", request, "upgradeRequested_ = true;", "dialog_.Hide();")
	requireNone(t, "ManageDevicesSheet.cpp", sheet, "DismissProFeaturesNotice", "dismissMainNotice",
		"proFeaturesNotice_.IsClosable(true)", `Loc("close")`, "ShowUpgradeSheet")
	header := StripComments(ReadAppSource(t, "ManageDevicesSheet.h"))
	ProvideRequire(t, "ManageDevicesSheet.h", header, "bool UpgradeRequested() const { return upgradeRequested_; }")
	presentation := StripComments(ReadAppSource(t, "ManageDevicesPresentation.h"))
	ProvideRequire(t, "ManageDevicesPresentation.h", presentation, "std::string proFeaturesPrompt;")
}

// The date in the words is the app's medium date, filled in only where they
// name one, and the line for special proxy needs is a mail link to the support
// address. Both notices use the one helper.
func TestProFeaturesNoticeTextFillsTheDateAndLinksTheMail(t *testing.T) {
	text := StripComments(ReadAppSource(t, "ProFeaturesNoticeText.cpp"))
	message := DefinitionBody(t, "ProFeaturesNoticeText.cpp", text, "winrt::hstring MessageText(")
	ProvideRequireOrder(t, "MessageText", message,
		"if (!words.dated) return winrt::hstring{Localized(words.messageKey)};",
		"Format(words.messageKey, substate::TrialEndDateText(endTimeMillis))")
	link := text[strings.Index(text, "MakeProxyNeedsLink("):]
	ProvideRequire(t, "MakeProxyNeedsLink", link,
		"Format(kProxyNeedsKey, std::wstring{support::kSupportEmail})",
		"link.NavigateUri(winrt::Windows::Foundation::Uri(winrt::hstring{support::kSupportEmailUrl}));",
		"link.Visibility(Visibility::Collapsed);")
}

// The Settings row that leads to hosted proxies and the Get Pro sheet follow the
// server's word: the row's note and what its click opens, again after the rows
// are rebuilt, and the sheet's benefits sentence. Until the server reports it,
// all three are as before (the header's spec runs the values).
func TestHostedProxiesRowAndBenefitsWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	set := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetHostedProxies(")
	ProvideRequireOrder(t, "MainWindow::SetHostedProxies", set, "hostedProxies_ = hostedProxies;",
		"if (settings_) settings_->ApplyHostedProxies(hostedProxies_);")
	ProvideRequireOrder(t, "MainWindow.xaml.cpp", window, "settings_->ApplyStrings();",
		"settings_->ApplyHostedProxies(hostedProxies_);")

	page := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	section := cryptoPayCode(DefinitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::BuildConnectionsSection("))
	requireCryptoPayOrder(t, "SettingsPage::BuildConnectionsSection", section,
		`cloudProxiesRow_=kit::MakePaneTwoLineRowButton(Loc("use_on_tv_console_router"),Loc(profeatures::EntryNoteKey(hostedProxiesEntry_)));`,
		"cloudProxiesRow_.root.Click(",
		"if(profeatures::EntryOpensUpgrade(hostedProxiesEntry_)){w_.OpenProFeatureUpgrade(URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);return;}",
		"OpenCloudProxies();")
	apply := DefinitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::ApplyHostedProxies(")
	ProvideRequireOrder(t, "SettingsPage::ApplyHostedProxies", apply, "hostedProxiesEntry_ = hostedProxies.entry;",
		"if (!cloudProxiesRow_.note) return;")
	ProvideRequireOrder(t, "SettingsPage::ApplyHostedProxies", apply,
		"const hstring note = Loc(profeatures::EntryNoteKey(hostedProxiesEntry_));", "cloudProxiesRow_.note.Text(note);")

	context := StripComments(ReadAppSource(t, "PageContext.cpp"))
	ProvideRequire(t, "PageContext.cpp", context,
		"bool HostedProxiesPartOfPro() { return urnw::App().HostedProxies().partOfPro; }")
	sheets := cryptoPayCode(StripComments(ReadAppSource(t, "BalanceSheets.cpp")))
	requireCryptoPay(t, "BalanceSheets.cpp", sheets,
		"Loc(profeatures::BenefitsKey(pages::HostedProxiesPartOfPro()))")
}

// Once hosted proxies are part of Pro, no text the app then shows says that the
// free plan has one.
func TestHostedProxiesWordsClaimNoFreeProxy(t *testing.T) {
	root := RepositoryRoot(t)
	for key, want := range map[string]string{
		"hosted_proxies":                      "Hosted proxies",
		"hosted_proxies_pro_required":         "Get hosted proxies with UR Pro.",
		"hosted_proxies_pro_required_message": "Use hosted proxies again with UR Pro: HTTPS, SOCKS, WireGuard and OpenVPN.",
		"hosted_proxies_grace":                "Your hosted proxies work until {}. Keep them with UR Pro.",
		"opens_ur_io_in_browser":              "Opens ur.io in your browser.",
		"special_proxy_needs":                 "Special proxy needs? Tell us about your use case: {}",
	} {
		if got := ReswValue(t, root, "en", key); got != want {
			t.Errorf("%s reads %q, want %q", key, got, want)
		}
	}
	// WireGuard and OpenVPN take a while to come back after an upgrade, as the
	// text of before says
	if got := ReswValue(t, root, "en", "pro_features_stopped_grace_message"); !strings.HasSuffix(got,
		"WireGuard can take up to 30 minutes to reconnect, and OpenVPN devices need to connect again.") {
		t.Errorf("pro_features_stopped_grace_message reads %q, without the hint", got)
	}
	for _, key := range []string{"hosted_proxies_pro_required", "hosted_proxies_pro_required_message", "hosted_proxies_grace",
		"pro_features_stopped_grace_message", "pro_benefits_with_extension", "opens_ur_io_in_browser"} {
		text := strings.ToLower(ReswValue(t, root, "en", key))
		for _, claim := range []string{"free", "doesn't", "still work", "more hosted proxies"} {
			if strings.Contains(text, claim) {
				t.Errorf("%s reads %q: it says %q", key, text, claim)
			}
		}
	}
}
