// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The single sign-on stack (App/SsoStack.h): Google, Apple, Microsoft and X, in
// that order, each a button of one look (App/SsoButton.h) on the sign-in screen
// and in Settings' Add sign-in method sheet. The sign-in screen draws the sdk's
// rows (App/SignInMethods.h): the services this build runs that the server has,
// and which of them it switched off for now. The sheet draws the sdk's default
// stack and asks nothing. The stack's and the sheet's rules run
// in app/tools/add-sign-in-tests.cpp (TestAddSignInOptionsAndFlow); these hold
// the WinUI half, which only a Windows build compiles, to them.

// The sign-in screen draws exactly the sdk's rows, complete before anything is
// asked; with no controller open it draws the sdk's default stack, none of it
// off, as the sheet always does.
func TestSsoStackIsTheSdksOnBothScreens(t *testing.T) {
	host := stripLineComments(ReadAppSource(t, "SdkHost.cpp"))
	stack := functionBody(host, "std::vector<sso::Provider> SdkHost::SignInStack()")
	for _, want := range []string{"urnet::signInStack(std::nullopt, sso::BuildMethods())", "sso::StackProviders(*stack)"} {
		if !strings.Contains(stack, want) {
			t.Errorf("SdkHost::SignInStack: missing %s", want)
		}
	}

	methods := stripLineComments(ReadAppSource(t, "SignInMethods.cpp"))
	signOutRequireInOrder(t, "SignInMethods::Follow",
		functionBody(methods, "void SignInMethods::Follow("),
		regexp.QuoteMeta("sdk.space().handle() == space_) return;"),
		regexp.QuoteMeta("Close();"),
		regexp.QuoteMeta("sdk.space().openSignInMethodsViewController(sso::BuildMethods());"),
		regexp.QuoteMeta("vc.addSignInMethodsListener("))
	signOutRequireInOrder(t, "SignInMethods::Rows",
		functionBody(methods, "std::vector<sso::Row> SignInMethods::Rows() const"),
		regexp.QuoteMeta("vc_->getSnapshot();"),
		regexp.QuoteMeta("return sso::StackRows(*snapshot->Rows);"),
		regexp.QuoteMeta("SdkHost::SignInStack()"),
		regexp.QuoteMeta("rows.push_back({provider, false});"))
	signOutRequireInOrder(t, "SignInMethods::Close",
		functionBody(methods, "void SignInMethods::Close()"),
		regexp.QuoteMeta("sub_.reset();"),
		regexp.QuoteMeta("vc_->close();"),
		regexp.QuoteMeta("vc_.reset();"))

	login := stripLineComments(ReadAppSource(t, "LoginPage.cpp"))
	render := functionBody(login, "void LoginPage::RenderSsoStack()")
	for _, want := range []string{
		"signInMethods_.Rows();",
		"w_.SsoStackPanel()",
		"kit::SsoButton button(provider);",
		"self->login().StartSsoSignIn(provider);",
		"ssoButtons_[i].SetOff(rows[i].off);",
	} {
		if !strings.Contains(render, want) {
			t.Errorf("LoginPage::RenderSsoStack: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(login, "void LoginPage::ApplyStrings()"), "RenderSsoStack();") {
		t.Error("LoginPage::ApplyStrings does not draw the sign-on stack")
	}

	sheets := stripLineComments(ReadAppSource(t, "SettingsSheets.cpp"))
	offered := functionBody(sheets, "void AddAuthSheet::RenderMethods()")
	if want := "add_sign_in::SheetMethods(SdkHost::SignInStack())"; !strings.Contains(offered, want) {
		t.Errorf("AddAuthSheet::RenderMethods: missing %s", want)
	}
}

// The server is asked which services are off only when the sign-in screen shows,
// while the window presents it. An app that is signed in, or hidden, asks
// nothing, its Add sign-in method sheet included, and nothing in the app makes
// the request itself.
func TestTheServerIsAskedOnlyWhenTheSignInScreenShows(t *testing.T) {
	opens, starts := []string{}, []string{}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := StripComments(source)
		for _, call := range []string{"getSignInMethods", "GetSignInMethods", "sign-in-methods", "SignInMethodsResult"} {
			if strings.Contains(code, call) {
				t.Errorf("%s has %s: the sdk's controller asks the server, the app does not", name, call)
			}
		}
		if strings.Contains(code, "openSignInMethodsViewController(") {
			opens = append(opens, name)
		}
		if strings.Contains(code, "signInMethods_.Start(") {
			starts = append(starts, name)
		}
	}
	if !slices.Equal(opens, []string{"SignInMethods.cpp"}) {
		t.Errorf("the controller is opened by %v, not by SignInMethods.cpp alone", opens)
	}
	if !slices.Equal(starts, []string{"LoginPage.cpp"}) {
		t.Errorf("the server is asked by %v, not by the sign-in screen alone", starts)
	}

	login := stripLineComments(ReadAppSource(t, "LoginPage.cpp"))
	if count := strings.Count(login, "signInMethods_.Start("); count != 1 {
		t.Errorf("LoginPage starts the controller in %d places, want the one that shows the screen", count)
	}
	signOutRequireInOrder(t, "LoginPage::ShowSignInMethods",
		functionBody(login, "void LoginPage::ShowSignInMethods(bool shows)"),
		`if \(!shows\) \{\s*signInMethods_\.Close\(\);\s*return;`,
		regexp.QuoteMeta("signInMethods_.Follow(Sdk(),"),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("self->login().RenderSsoStack();"),
		regexp.QuoteMeta("if (presentationActive_) signInMethods_.Start();"),
		regexp.QuoteMeta("RenderSsoStack();"))
	// off the screen this opening is over, and the next one is drawn unseen
	signOutRequireInOrder(t, "LoginPage::SetPresentationActive",
		functionBody(login, "void LoginPage::SetPresentationActive(bool active)"),
		regexp.QuoteMeta("if (presentationActive_ && !active) signInMethods_.Close();"),
		regexp.QuoteMeta("presentationActive_ = active;"),
		regexp.QuoteMeta("ShowSignInMethods(signInShows_);"))
	// another server is asked for its own
	if !strings.Contains(functionBody(login, "winrt::fire_and_forget LoginPage::OnChangeNetworkServer("),
		"ShowSignInMethods(signInShows_);") {
		t.Error("LoginPage::OnChangeNetworkServer keeps the last server's sign-in services")
	}
	window := stripLineComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	// it is told where it is covered, by the signed-in app or by a deleted network's
	// page, and uncovered, by the one function that does either
	signOutRequireInOrder(t, "MainWindow::ApplyLoginRoot",
		functionBody(window, "void MainWindow::ApplyLoginRoot()"),
		regexp.QuoteMeta("const bool covered = HomeNav().Visibility() == Visibility::Visible || (deletedNetwork_ && deletedNetwork_->shows());"),
		regexp.QuoteMeta("LoginRoot().Visibility(covered ? Visibility::Collapsed : Visibility::Visible);"),
		regexp.QuoteMeta("login_->ShowSignInMethods(!covered);"))
	if count := strings.Count(window, "login_->ShowSignInMethods("); count != 1 {
		t.Errorf("MainWindow tells the sign-in screen from %d places, want ApplyLoginRoot alone", count)
	}
	signOutRequireInOrder(t, "MainWindow::ApplyAuthState",
		functionBody(window, "void MainWindow::ApplyAuthState("),
		regexp.QuoteMeta("HomeNav().Visibility(showHome && !accountSignInOpen_ ? Visibility::Visible : Visibility::Collapsed);"),
		regexp.QuoteMeta("ApplyDeletedNetwork(!showHome);"),
		regexp.QuoteMeta("ApplyLoginRoot();"))
}

// A service the server switched off keeps its place, greyed, and takes the
// click: no sign-in starts, and the sign-in screen's own error line says it is
// off and what to do instead.
func TestAServiceThatIsOffStartsNoSignIn(t *testing.T) {
	button := stripLineComments(ReadAppSource(t, "SsoButton.cpp"))
	if !strings.Contains(functionBody(button, "winrt::hstring SsoOffLine(sso::Provider provider)"),
		`Format("sign_in_method_off", Localized(sso::ServiceNameKey(provider)))`) {
		t.Error("SsoOffLine does not name the service")
	}
	off := functionBody(button, "void SsoButton::SetOff(bool off)")
	if !strings.Contains(off, "ApplyOffOpacity(root_, off);") {
		t.Error("SsoButton::SetOff does not grey the button")
	}
	for _, gone := range []string{"IsEnabled(", "Visibility("} {
		if strings.Contains(off, gone) {
			t.Errorf("SsoButton::SetOff has %s: a service that is off stays in its place and clickable", gone)
		}
	}

	login := stripLineComments(ReadAppSource(t, "LoginPage.cpp"))
	signOutRequireInOrder(t, "LoginPage::StartSsoSignIn",
		functionBody(login, "void LoginPage::StartSsoSignIn(sso::Provider provider)"),
		`if \(signInMethods_\.Off\(provider\)\) \{\s*SetInitialLoginError\(kit::SsoOffLine\(provider\)\);\s*return;`,
		regexp.QuoteMeta("SetWalletSignInEnabled(false);"),
		regexp.QuoteMeta("Sdk().SignInWithSso("))
}

// One look: the four providers are one component and one style on both
// screens, with no button of its own per provider left in the markup.
func TestSsoButtonsShareOneLook(t *testing.T) {
	markup := ReadAppSource(t, "MainWindow.xaml")
	if !strings.Contains(markup, `<StackPanel x:Name="SsoStackPanel"`) {
		t.Error("MainWindow.xaml: the sign-in screen has no single sign-on stack panel")
	}
	for _, gone := range []string{"GoogleSignInButton", "MicrosoftSignInButton", "AppleSignInButton",
		"OnSignInWithGoogle", "OnSignInWithApple", "OnSignInWithMicrosoft"} {
		if strings.Contains(markup, gone) {
			t.Errorf("MainWindow.xaml: %s is a provider button of its own; the stack's buttons are SsoButtons", gone)
		}
	}
	if !strings.Contains(ReadAppSource(t, "App.xaml"),
		`<Style x:Key="UrSsoButtonStyle" TargetType="Button" BasedOn="{StaticResource UrButtonBaseStyle}">`) {
		t.Error("App.xaml: UrSsoButtonStyle is not the pill's template")
	}
	button := stripLineComments(ReadAppSource(t, "SsoButton.cpp"))
	for _, want := range []string{
		`L"UrSsoButtonStyle"`,
		"root_.Style(SsoButtonStyle());",
		"Localized(sso::ButtonKey(provider_))",
		"Shapes::Rectangle rectangle;",
		"MakeLogoPath(kXPath, kBlack)",
		"MakeLogoPath(glyph::kDeviceApplePath, kBlack)",
	} {
		if !strings.Contains(button, want) {
			t.Errorf("SsoButton.cpp: missing %s", want)
		}
	}
	login := stripLineComments(ReadAppSource(t, "LoginPage.cpp"))
	sheets := stripLineComments(ReadAppSource(t, "SettingsSheets.cpp"))
	if !strings.Contains(login, "kit::SsoButton button(provider);") ||
		!strings.Contains(sheets, "kit::SsoButton button(provider);") {
		t.Error("the sign-in screen and the add sheet must both draw their providers with kit::SsoButton")
	}
}

// X's return goes where Microsoft's goes: the deep-link router hands it whole
// to the sdk's X attempt ahead of the Apple and Google parser (which answers an
// unknown oauth path as an error), and only an X attempt reads it.
func TestXReturnRoutesLikeMicrosofts(t *testing.T) {
	bridge := stripLineComments(ReadAppSource(t, "WalletConnect.cpp"))
	route := functionBody(bridge, "bool WalletConnect::HandleDeepLink(")
	xAt := strings.Index(route, "urnet::isXSignInReturnUrl(url)")
	oauthAt := strings.Index(route, "HandleOAuthReturn(url)")
	if xAt < 0 || oauthAt < 0 || xAt > oauthAt || !strings.Contains(route, "on_x_return(url)") {
		t.Error("WalletConnect::HandleDeepLink must hand urnetwork://oauth/x to on_x_return before the Apple / Google parser")
	}

	host := stripLineComments(ReadAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(host, "HandleBrowserSignInReturn(urnet::AuthJwtTypeX, url);") {
		t.Error("SdkHost: on_x_return does not reach the X attempt")
	}
	if !strings.Contains(functionBody(host, "void SdkHost::OpenSsoAttempt("),
		"urnet::newXSignInAttempt(urnet::OAuthPlatformWindows)") {
		t.Error("SdkHost::OpenSsoAttempt does not make the sdk's X attempt")
	}
	handle := functionBody(host, "void SdkHost::HandleBrowserSignInReturn(")
	for _, want := range []string{
		"ssoAttempt_->provider != provider",
		"ssoAttempt_->x->finish(url)",
		"urnet::browserSignInErrorCodeOf(e.what())",
		"failure == urnet::BrowserSignInErrorCodeNotThisAttempt",
		`"x_sign_in_unavailable"`,
		"urnet::browserSignInRefusalText(e.what())",
		"sso::RefusalLineKey(provider)",
	} {
		if !strings.Contains(handle, want) {
			t.Errorf("SdkHost::HandleBrowserSignInReturn: missing %s", want)
		}
	}
	for _, signature := range []string{"void SdkHost::SignInWithSso(", "void SdkHost::SsoTokenForAdd("} {
		if !strings.Contains(functionBody(host, signature), "if (!sso::ProviderFor(provider)) {") {
			t.Errorf("%s does not take the sign-on stack's providers, X among them", signature)
		}
	}
}

// A new X account's sign-up starts with the server's name for it (its handle,
// or the closest free name): the login result's network_name in the create
// step's name field, still editable and checked as a typed name is.
func TestXSignUpStartsWithTheServersName(t *testing.T) {
	host := stripLineComments(ReadAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(functionBody(host, "void SdkHost::AuthLoginWithSso("),
		"r.network_name = result->network_name.value_or(std::string());") {
		t.Error("SdkHost::AuthLoginWithSso drops the server's network name for a new account")
	}
	login := stripLineComments(ReadAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(functionBody(login, "void LoginPage::ApplyWalletSignInResult("),
		"EnterCreateStep(std::string(), CreateMode::AuthJwt, result.network_name);") {
		t.Error("LoginPage::ApplyWalletSignInResult does not start the sign-up with the server's network name")
	}
	create := functionBody(login, "void LoginPage::EnterCreateStep(")
	// checked as a typed name is, by the sdk's name check (SetCreateNetworkName)
	for _, want := range []string{"w_.CreateNameBox().Text(H(suggestedName));", "Sdk().SetCreateNetworkName(suggestedName);"} {
		if !strings.Contains(create, want) {
			t.Errorf("LoginPage::EnterCreateStep: missing %s", want)
		}
	}
}
