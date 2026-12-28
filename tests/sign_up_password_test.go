// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A person who signs up on Wi-Fi and enters the code on mobile data keeps their
// password: the sdk sends it with the code (sdk api_sign_up_password.go, whose
// tests hold the sending), and it is gone when the step is. The server ended it
// before, and the app didn't say so. The app's part: it holds no copy, ends the
// sdk's when the step is left, and says when a password was ended.
func TestSignUpPasswordEndsWithItsCodeStep(t *testing.T) {
	t.Parallel()
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))

	drop := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::DropSignUpPassword() {")
	if !strings.Contains(drop, "api_->dropSignUpPassword();") {
		t.Error("SdkHost::DropSignUpPassword doesn't end the password that the sdk holds")
	}
	if verify := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::VerifyCode("); strings.Contains(verify, "args.password") {
		t.Error("SdkHost::VerifyCode sends a password of its own: the sdk adds the one it holds")
	}
	// back, a sign-out and a server switch all show another step
	requireSessionsOrder(t, "LoginPage::ShowLoginStep",
		sessionsCode(DefinitionBody(t, "LoginPage.cpp", login, "void LoginPage::ShowLoginStep(LoginStep step) {")),
		"if(loginStep_==LoginStep::Verify&&step!=LoginStep::Verify)Sdk().DropSignUpPassword();", "loginStep_=step;")
	// and closing the window only hides it
	if hide := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::CloseSheetsForHide() {"); !strings.Contains(hide, "Sdk().DropSignUpPassword();") {
		t.Error("MainWindow::CloseSheetsForHide leaves the password held behind the closed window")
	}
}

// A password that the code ended is said once the person is signed in,
// whichever try of this device's own step made it, and never to the next account.
func TestSignUpPasswordRetiredIsSaid(t *testing.T) {
	t.Parallel()
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))

	requireSessionsOrder(t, "SdkHost::VerifyCode",
		sessionsCode(DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::VerifyCode(")),
		"result->password_retired.value_or(false);", "r.passwordRetired=passwordRetired;",
		"LinkedFirst(result->network->by_jwt,authEpoch,signedIn)",
		"RegisterNetworkClient(result->network->by_jwt,signedIn,authEpoch);")
	requireSessionsOrder(t, "LoginPage::SubmitVerify",
		sessionsCode(DefinitionBody(t, "LoginPage.cpp", login, "void LoginPage::SubmitVerify(")),
		"page.passwordRetired_=r.passwordRetired;", "if(r.ok)self->SetSignUpPasswordRetired(page.passwordRetired_);")
	if register := sessionsCode(DefinitionBody(t, "LoginPage.cpp", login, "void LoginPage::RegisterDevice(")); !strings.Contains(register, "if(r.ok)self->SetSignUpPasswordRetired(page.passwordRetired_);") {
		t.Error("LoginPage::RegisterDevice signs in without saying that the password ended")
	}
	if notice := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::SetSignUpPasswordRetired(bool retired) {"); !strings.Contains(notice, `Loc("sign_up_password_retired")`) {
		t.Error("MainWindow::SetSignUpPasswordRetired has no words")
	}
	if auth := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAuthState("); !strings.Contains(auth, "if (!loggedIn) SetSignUpPasswordRetired(false);") {
		t.Error("MainWindow::ApplyAuthState leaves the notice to the next account")
	}
	if markup := ReadAppSource(t, "MainWindow.xaml"); !strings.Contains(markup, `<InfoBar x:Name="SignUpPasswordRetiredNotice" IsOpen="False" IsClosable="True"`) {
		t.Error("MainWindow.xaml: no SignUpPasswordRetiredNotice in the home column")
	}
}
