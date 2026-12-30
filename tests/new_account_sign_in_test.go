// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A new account's saved sign-in (App/NewAccountSignIn.h, owner decision 10):
// the record SdkHost keeps DPAPI-protected, what each event leaves of it, and
// what the app offers for it. Its spec runs here
// (app/tools/new-account-sign-in-tests.cpp).

func TestNewAccountSignIn(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "new-account-sign-in-tests.cpp")
}

func TestNewAccountSignInHeaderIsInTheProject(t *testing.T) {
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="NewAccountSignIn.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="NewAccountSignIn.h" />`)
	}
}

// The negative controls: a client step's success that drops the phrase's
// mark (no Show recovery phrase after a restart), and an offer of Finish
// signing in that waits for a client already stored (none after a restart),
// are each caught.
func TestNewAccountSignInCatchesAMarkDroppedBySignIn(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "new-account-sign-in-tests.cpp", "NewAccountSignIn.h", func(source string) string {
		return replaceApiOnce(t, "NewAccountSignIn.h", source,
			"  return current->phraseUnconfirmed ? current : std::nullopt;",
			"  return std::nullopt;")
	}, "FAIL the client step went through: the token goes, the mark stays",
		"FAIL after a restart, the signed-in account offers Show recovery phrase")
}

func TestNewAccountSignInCatchesNoFinishAfterARestart(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "new-account-sign-in-tests.cpp", "NewAccountSignIn.h", func(source string) string {
		return replaceApiOnce(t, "NewAccountSignIn.h", source,
			"  offer.finishSigningIn = !clientStored && !record->byJwt.empty();",
			"  offer.finishSigningIn = clientStored && !record->byJwt.empty();")
	}, "FAIL after a restart with no device client, the sign-in page offers Finish signing in")
}

// SdkHost keeps the record DPAPI-protected and moves it at each event: saved
// as a sign-up answers a network (an instant account's marked, before its
// phrase shows), its token gone at the client step's success, its mark at the
// phrase's confirm, all of it at a sign-out or a network switch; a launch's
// saved token with no client is the unregistered sign-in. The production
// bodies run in tests/sign_out_registration_test.go
// (TestANewAccountsSignInIsSavedAsItIsCreated there).
func TestNewAccountSignInSdkHostWiring(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, check := range []struct {
		signature string
		wants     []string
	}{
		{"void SdkHost::CreateInstantAccount(", []string{"SaveNewAccountSignIn(*result->network->by_jwt, true);"}},
		{"void SdkHost::SendNetworkCreate(", []string{"SaveNewAccountSignIn(*result->network->by_jwt, false);"}},
		{"void SdkHost::VerifyCode(", []string{"SaveNewAccountSignIn(result->network->by_jwt, false);"}},
		{"void SdkHost::RegisterNetworkClient(", []string{"NoteNewAccountSignedIn(byJwt);"}},
		{"void SdkHost::ConfirmInstantAccount(", []string{"NoteRecoveryPhraseConfirmed(jwt);"}},
		{"void SdkHost::Logout() {", []string{"ClearNewAccountSignIn();"}},
		{"bool SdkHost::Initialize() {", []string{"LoadNewAccountSignInLocked(networkSpace_->getHostName(), !stored.byClientJwt.empty(),"}},
		{"void SdkHost::LoadNewAccountSignInLocked(", []string{
			"std::optional<newaccount::Record> record = ReadNewAccountFile();",
			"if (record && record->hostName != hostName) record.reset();",
			"offer = newaccount::OfferFor(newAccount_, hostName, clientStored, std::string_view());",
			"unregisteredSignIn_ = UnregisteredSignIn{byJwt, signOutRun_.Epoch()};",
		}},
		{"void SdkHost::SaveNewAccountSignIn(", []string{"NoteSignIn(byJwt);"}},
		{"bool SdkHost::ApplyNetworkServer(", []string{"if (loggedIn) NoteSignIn(stored.claimsJwt());"}},
		{"void SdkHost::StoreNewAccountLocked(", []string{"RemoveNewAccountFile();", "WriteNewAccountFile(*newAccount_)"}},
		{"bool WriteNewAccountFile(", []string{"::CryptProtectData(", "std::string bytes(newaccount::kFileMagic);", "MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH"}},
		{"std::optional<newaccount::Record> ReadNewAccountFile(", []string{"::CryptUnprotectData(", "newaccount::Parse(plaintext)"}},
		{"bool SdkHost::RecoveryPhraseUnconfirmed(", []string{"newaccount::OfferFor(newAccount_, newAccountHostName_, true, networkId).showPhrase"}},
		{"void SdkHost::RegenerateSeedphrase(", []string{"NoteSignIn(StoredClaimsJwt());", "api_->regenerateSeedphrase(", "done(std::string(), apierror::FailureOf(err));"}},
		{"void SdkHost::ConfirmRegeneratedPhrase(", []string{"NoteRecoveryPhraseConfirmed(StoredClaimsJwt());"}},
	} {
		body := functionBody(host, check.signature)
		if body == "" {
			t.Errorf("SdkHost.cpp no longer defines %s", check.signature)
			continue
		}
		for _, want := range check.wants {
			if !strings.Contains(body, want) {
				t.Errorf("%s: missing %s", check.signature, want)
			}
		}
	}
	// a network switch drops it, and the new space's name comes with its read
	if strings.Count(host, "ClearNewAccountSignIn();") != 2 || strings.Count(host, "LoadNewAccountSignInLocked(") != 3 {
		t.Error("SdkHost.cpp: a sign-out and a network switch each clear the saved sign-in, and a launch and a switch each read it")
	}
	if !strings.Contains(readCommonSource(t, "Paths.cpp"), `L"new_account_sign_in"`) {
		t.Error("Common/Paths.cpp: the saved sign-in has no file of its own beside the RPC session's")
	}
}

// The sign-in page offers Finish signing in while SdkHost keeps a token whose
// client step never went through, and it runs that step alone; the home
// column offers Show recovery phrase, which warns, regenerates and shows the
// phrase once, its words by kind.
func TestNewAccountSignInPageWiring(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	for _, check := range []struct{ signature, want string }{
		{"void LoginPage::RenderFinishSignIn(", "newaccount::OffersFinishSigningIn(Sdk().HasUnregisteredSignIn(), Sdk().IsLoggedIn());"},
		{"void LoginPage::RenderFinishSignIn(", "Loc(newaccount::kFinishSigningInNoticeKey)"},
		{"void LoginPage::OnFinishSignIn(", "Sdk().RetryRegistration("},
		{"void LoginPage::OnFinishSignIn(", "newaccount::FinishLineKey(r.failure.kind);"},
		{"void LoginPage::OnFinishSignIn(", "page.SignInFailureLine(r.error, r.refusalText, Loc(newaccount::kClientFailedKey),\n                                          r.signInFailureKind)"},
		{"void LoginPage::ShowLoginStep(", "if (step == LoginStep::Initial) RenderFinishSignIn();"},
		{"void LoginPage::Initialize() {", "RenderFinishSignIn();"},
	} {
		if !strings.Contains(functionBody(login, check.signature), check.want) {
			t.Errorf("%s: missing %s", check.signature, check.want)
		}
	}
	if strings.Contains(functionBody(login, "void LoginPage::OnFinishSignIn("), "CreateNetwork(") {
		t.Error("LoginPage::OnFinishSignIn creates the account again")
	}
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	for _, check := range []struct{ signature, want string }{
		{"void MainWindow::ApplyAuthState(", "ApplyPhraseUnconfirmedNotice();"},
		{"void MainWindow::ApplyPhraseUnconfirmedNotice(", "if (!Sdk().RecoveryPhraseUnconfirmed()) {"},
		{"winrt::fire_and_forget MainWindow::ShowRecoveryPhrase(", "body.Text(Loc(urnw::newaccount::kShowPhraseWarningKey));"},
		{"winrt::fire_and_forget MainWindow::ShowRecoveryPhrase(", "Sdk().RegenerateSeedphrase("},
		{"winrt::fire_and_forget MainWindow::ShowRecoveryPhrase(", "Loc(urnw::newaccount::RegenerateLineKey(failure.kind))"},
		{"winrt::fire_and_forget MainWindow::ShowRegeneratedPhrase(", "urnw::SeedphraseDisplaySheet::Create("},
		{"winrt::fire_and_forget MainWindow::ShowRegeneratedPhrase(", "Sdk().ConfirmRegeneratedPhrase();"},
		{"void MainWindow::EndNewPhrase(", "newPhrase_.assign(newPhrase_.size(), '\\0');"},
		{"void MainWindow::OnFinishSignIn(", "login_->OnFinishSignIn(s, e);"},
	} {
		if !strings.Contains(functionBody(window, check.signature), check.want) {
			t.Errorf("%s: missing %s", check.signature, check.want)
		}
	}
	markup := ReadAppSource(t, "MainWindow.xaml")
	notice := strings.Index(markup, `x:Name="LoginNotice"`)
	finish := strings.Index(markup, `x:Name="FinishSignInPanel"`)
	carousel := strings.Index(markup, `x:Name="LoginCarouselHost"`)
	if !(notice >= 0 && notice < finish && finish < carousel) {
		t.Error("MainWindow.xaml: Finish signing in is not under the signed-out notice, above the carousel")
	}
	if !strings.Contains(markup, `Click="OnFinishSignIn"`) {
		t.Error("MainWindow.xaml: the Finish signing in button runs nothing")
	}
	if !strings.Contains(markup, `<InfoBar x:Name="PhraseUnconfirmedNotice" IsOpen="False" IsClosable="False"`) {
		t.Error("MainWindow.xaml: no PhraseUnconfirmedNotice in the home column")
	}
}

// The server ends the old phrase as it makes the new one, so Show recovery
// phrase's answer is the only copy of the way back in. While another sheet
// holds the window it waits, and Show recovery phrase with it; it goes when the
// person says that it is saved, or another network has signed in. It was wiped
// under another sheet, and the notice offered to make one more.
func TestANewRecoveryPhraseWaitsForTheWindow(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ask := functionBody(window, "winrt::fire_and_forget MainWindow::ShowRecoveryPhrase()")
	ProvideRequireOrder(t, "MainWindow::ShowRecoveryPhrase", ask,
		"if (regeneratingPhrase_) co_return;",
		"asked = Sdk().SignedInNetworkId()",
		"self->newPhrase_ = std::move(phrase);",
		"self->newPhraseNetworkId_ = asked;",
		"self->ShowPendingNewPhrase();")
	pending := functionBody(window, "void MainWindow::ShowPendingNewPhrase()")
	ProvideRequireOrder(t, "MainWindow::ShowPendingNewPhrase", pending,
		"if (!urnw::newaccount::ShowsNewPhrase(newPhraseNetworkId_, Sdk().LastSignInNetworkId())) {",
		"if (sheetOpen_ || !content || !content.XamlRoot()) {",
		"RetryNewPhrase();",
		"ShowRegeneratedPhrase();")
	if !strings.Contains(functionBody(window, "void MainWindow::RetryNewPhrase()"), "self->ShowPendingNewPhrase();") {
		t.Error("MainWindow::RetryNewPhrase does not show the phrase that waits")
	}
	show := functionBody(window, "winrt::fire_and_forget MainWindow::ShowRegeneratedPhrase()")
	ProvideRequireOrder(t, "MainWindow::ShowRegeneratedPhrase", show,
		"urnw::SeedphraseDisplaySheet::Create(",
		"if (*confirmed) {",
		"EndNewPhrase();",
		"} else {",
		"RetryNewPhrase();")
	if got := strings.Count(window, "EndNewPhrase();"); got != 2 {
		t.Errorf("MainWindow.xaml.cpp wipes a new phrase in %d places, want 2: saved, and another network signed in", got)
	}
}

// Decision 10's follow-ups go through NewAccountSignIn.h: the regenerate's
// re-read of the account, Finish signing in's onboarding, and the verify's
// save.
func TestNewAccountSignInFollowUpsWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	if !strings.Contains(functionBody(window, "winrt::fire_and_forget MainWindow::ShowRecoveryPhrase()"),
		"if (urnw::newaccount::RereadBeforeOfferingAgain(failure.kind)) self->RereadAccountForPhrase();") {
		t.Error("MainWindow::ShowRecoveryPhrase does not ask NewAccountSignIn.h whether to read the account again")
	}
	reread := functionBody(window, "void MainWindow::RereadAccountForPhrase()")
	for _, want := range []string{"phraseRereading_ = true;", "Sdk().api().getNetworkUser(", "self->phraseRereading_ = false;"} {
		if !strings.Contains(reread, want) {
			t.Errorf("MainWindow::RereadAccountForPhrase: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(window, "void MainWindow::ApplyPhraseUnconfirmedNotice()"),
		"phraseShowButton_.IsEnabled(!regeneratingPhrase_ && !phraseRereading_);") {
		t.Error("MainWindow::ApplyPhraseUnconfirmedNotice offers Show recovery phrase while the account is read again")
	}
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	finish := functionBody(login, "void LoginPage::OnFinishSignIn(")
	for _, want := range []string{
		"const bool onboards = newaccount::OnboardsAfterFinish(Sdk().UnregisteredSignInIsNewAccount());",
		"if (onboards) newNetworkPending_ = true;",
		"if (!r.ok && onboards) page.newNetworkPending_ = false;",
	} {
		if !strings.Contains(finish, want) {
			t.Errorf("LoginPage::OnFinishSignIn: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(login, "void LoginPage::SubmitVerify("), "const bool newAccount = verifyIsNewNetwork_;") {
		t.Error("LoginPage::SubmitVerify does not tell SdkHost whether the code verifies a new account")
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(functionBody(host, "void SdkHost::VerifyCode("),
		"if (newaccount::SavesOnVerify(newAccount)) SaveNewAccountSignIn(result->network->by_jwt, false);") {
		t.Error("SdkHost::VerifyCode does not ask NewAccountSignIn.h whether to save the verified account")
	}
}

// The negative control: a header that saves every verify, an existing
// account's included, is caught.
func TestNewAccountSignInCatchesAVerifySavedForAnExistingAccount(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "new-account-sign-in-tests.cpp", "NewAccountSignIn.h", func(source string) string {
		return replaceApiOnce(t, "NewAccountSignIn.h", source,
			"constexpr bool SavesOnVerify(bool newAccount) { return newAccount; }",
			"constexpr bool SavesOnVerify(bool newAccount) { return newAccount || true; }")
	}, "FAIL a verify of an existing unverified account saves nothing")
}
