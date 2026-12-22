// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The single sign-on stack (App/SsoStack.h): Google, Apple, Microsoft and X, in
// that order, each a button of one look (App/SsoButton.h) on the sign-in screen
// and in Settings' Add sign-in method sheet, and shown while the sdk's
// SignInStack lists it: its default stack, with no api list, that this build
// runs. The stack's and the sheet's rules run in
// app/tools/add-sign-in-tests.cpp (TestAddSignInOptionsAndFlow); these hold the
// WinUI half, which only a Windows build compiles, to them.

// Both screens render exactly the sdk's SignInStack with no api list: the
// sdk's default, Google, Apple, Microsoft and X once its default lists all
// four (owner, 2026-12-07: "assume microsoft and x will be there on the next
// app release. we can't ping the api when the app opens").
func TestSsoStackIsTheSdksOnBothScreens(t *testing.T) {
	host := stripLineComments(readAppSource(t, "SdkHost.cpp"))
	stack := functionBody(host, "std::vector<sso::Provider> SdkHost::SignInStack()")
	for _, want := range []string{"urnet::signInStack(std::nullopt, sso::BuildMethods())", "sso::StackProviders(*stack)"} {
		if !strings.Contains(stack, want) {
			t.Errorf("SdkHost::SignInStack: missing %s", want)
		}
	}

	login := stripLineComments(readAppSource(t, "LoginPage.cpp"))
	render := functionBody(login, "void LoginPage::RenderSsoStack()")
	for _, want := range []string{
		"SdkHost::SignInStack();",
		"w_.SsoStackPanel()",
		"kit::SsoButton button(provider);",
		"self->login().StartSsoSignIn(provider);",
	} {
		if !strings.Contains(render, want) {
			t.Errorf("LoginPage::RenderSsoStack: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(login, "void LoginPage::ApplyStrings()"), "RenderSsoStack();") {
		t.Error("LoginPage::ApplyStrings does not draw the sign-on stack")
	}

	sheets := stripLineComments(readAppSource(t, "SettingsSheets.cpp"))
	if !strings.Contains(functionBody(sheets, "void AddAuthSheet::RenderMethods()"),
		"add_sign_in::SheetMethods(SdkHost::SignInStack())") {
		t.Error("AddAuthSheet::RenderMethods does not offer the sign-on stack's providers")
	}
}

// No api call when a sign-in screen opens: neither the sign-in screen (when it
// is built, comes back on screen, starts over or follows a Change Network API)
// nor the Add sign-in method sheet asks the api which providers it completes,
// and nothing in the app makes the GET /auth/sign-in-methods request.
func TestSignInScreensAskTheApiNothingWhenTheyOpen(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		for _, call := range []string{"getSignInMethods", "GetSignInMethods", "sign-in-methods", "SignInMethodsResult"} {
			if strings.Contains(code, call) {
				t.Errorf("%s has %s: a sign-in screen asks the api nothing when it opens", name, call)
			}
		}
	}
	login := stripLineComments(readAppSource(t, "LoginPage.cpp"))
	sheets := stripLineComments(readAppSource(t, "SettingsSheets.cpp"))
	opening := map[string]string{
		"LoginPage::Initialize":            functionBody(login, "void LoginPage::Initialize()"),
		"LoginPage::ApplyStrings":          functionBody(login, "void LoginPage::ApplyStrings()"),
		"LoginPage::SetPresentationActive": functionBody(login, "void LoginPage::SetPresentationActive(bool active)"),
		"LoginPage::ResetToInitialStep":    functionBody(login, "void LoginPage::ResetToInitialStep()"),
		"LoginPage::RenderSsoStack":        functionBody(login, "void LoginPage::RenderSsoStack()"),
		"LoginPage::OnChangeNetworkServer": functionBody(login, "winrt::fire_and_forget LoginPage::OnChangeNetworkServer("),
		"AddAuthSheet::Build":              functionBody(sheets, "void AddAuthSheet::Build(XamlRoot const& root)"),
		"AddAuthSheet::RenderMethods":      functionBody(sheets, "void AddAuthSheet::RenderMethods()"),
	}
	for name, body := range opening {
		if body == "" {
			t.Fatalf("%s is gone; update this contract", name)
		}
		for _, call := range []string{"SignInMethods", "api_->", ".api()", "SignInStack(api", "apiSignInMethods"} {
			if strings.Contains(body, call) {
				t.Errorf("%s has %s: opening a sign-in screen asks the api nothing", name, call)
			}
		}
	}
}

// One look: the four providers are one component and one style on both
// screens, with no button of its own per provider left in the markup.
func TestSsoButtonsShareOneLook(t *testing.T) {
	markup := readAppSource(t, "MainWindow.xaml")
	if !strings.Contains(markup, `<StackPanel x:Name="SsoStackPanel"`) {
		t.Error("MainWindow.xaml: the sign-in screen has no single sign-on stack panel")
	}
	for _, gone := range []string{"GoogleSignInButton", "MicrosoftSignInButton", "AppleSignInButton",
		"OnSignInWithGoogle", "OnSignInWithApple", "OnSignInWithMicrosoft"} {
		if strings.Contains(markup, gone) {
			t.Errorf("MainWindow.xaml: %s is a provider button of its own; the stack's buttons are SsoButtons", gone)
		}
	}
	if !strings.Contains(readAppSource(t, "App.xaml"),
		`<Style x:Key="UrSsoButtonStyle" TargetType="Button" BasedOn="{StaticResource UrButtonBaseStyle}">`) {
		t.Error("App.xaml: UrSsoButtonStyle is not the pill's template")
	}
	button := stripLineComments(readAppSource(t, "SsoButton.cpp"))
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
	login := stripLineComments(readAppSource(t, "LoginPage.cpp"))
	sheets := stripLineComments(readAppSource(t, "SettingsSheets.cpp"))
	if !strings.Contains(login, "kit::SsoButton button(provider);") ||
		!strings.Contains(sheets, "kit::SsoButton button(provider);") {
		t.Error("the sign-in screen and the add sheet must both draw their providers with kit::SsoButton")
	}
}

// X's return goes where Microsoft's goes: the deep-link router hands it whole
// to the sdk's X attempt ahead of the Apple and Google parser (which answers an
// unknown oauth path as an error), and only an X attempt reads it.
func TestXReturnRoutesLikeMicrosofts(t *testing.T) {
	bridge := stripLineComments(readAppSource(t, "WalletConnect.cpp"))
	route := functionBody(bridge, "bool WalletConnect::HandleDeepLink(")
	xAt := strings.Index(route, "urnet::isXSignInReturnUrl(url)")
	oauthAt := strings.Index(route, "HandleOAuthReturn(url)")
	if xAt < 0 || oauthAt < 0 || xAt > oauthAt || !strings.Contains(route, "on_x_return(url)") {
		t.Error("WalletConnect::HandleDeepLink must hand urnetwork://oauth/x to on_x_return before the Apple / Google parser")
	}

	host := stripLineComments(readAppSource(t, "SdkHost.cpp"))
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
	host := stripLineComments(readAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(functionBody(host, "void SdkHost::AuthLoginWithSso("),
		"r.network_name = result->network_name.value_or(std::string());") {
		t.Error("SdkHost::AuthLoginWithSso drops the server's network name for a new account")
	}
	login := stripLineComments(readAppSource(t, "LoginPage.cpp"))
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
