// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The sign-up steps' flow (App/SignUpFlow.h): what the create, verify and
// instant steps' primary button sends after each answer, what the step says,
// and when the form is held. Its spec runs here (app/tools/sign-up-flow-tests.cpp),
// and the page's steps go through it.

func TestSignUpFlow(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "sign-up-flow-tests.cpp")
}

// Each step's button, its call's answer and the phrase sheet's confirm go
// through the step's flow; the page keeps the controls and the words.
func TestSignUpStepsGoThroughTheirFlows(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	for _, step := range []struct{ signature, want string }{
		{"void LoginPage::OnCreateNetwork(", "createFlow_->Continue();"},
		{"void LoginPage::SubmitVerifyCode(", "verifyFlow_->Continue();"},
		{"void LoginPage::OnCreateInstantSubmit(", "instantFlow_->Continue();"},
		{"void LoginPage::SubmitCreate(", "Sdk().CreateNetwork(params, std::move(answered));"},
		{"void LoginPage::SubmitVerify(", "Sdk().VerifyCode(loginUserAuth_, code,"},
		{"void LoginPage::SubmitInstant(", "Sdk().CreateInstantAccount("},
		{"winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(", "self->login().instantFlow_->ConfirmPhrase();"},
		{"winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(", "instantFlow_->PhraseLost();"},
		{"void LoginPage::EnterCreateStep(", "createFlow_->Open();"},
		{"void LoginPage::OnCreateInstantAccount(", "instantFlow_->Open();"},
	} {
		body := functionBody(login, step.signature)
		if body == "" {
			t.Fatalf("LoginPage.cpp no longer defines %s", step.signature)
		}
		if !strings.Contains(body, step.want) {
			t.Errorf("%s: missing %s", step.signature, step.want)
		}
	}
	// the page's own calls are its flow's: nothing else creates or verifies
	for call, want := range map[string]int{
		"Sdk().CreateNetwork(": 1, "Sdk().VerifyCode(": 1, "Sdk().CreateInstantAccount(": 1,
	} {
		if got := strings.Count(login, call); got != want {
			t.Errorf("LoginPage.cpp calls %s %d times, want %d: only the step's flow sends it", call, got, want)
		}
	}
	reset := functionBody(login, "void LoginPage::ResetToInitialStep()")
	for _, want := range []string{"createFlow_->Reset();", "verifyFlow_->Reset();", "instantFlow_->Reset();"} {
		if !strings.Contains(reset, want) {
			t.Errorf("LoginPage::ResetToInitialStep: missing %s", want)
		}
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SignUpFlow.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignUpFlow.h" />`)
	}
}

// A new account's phrase waits while another sheet holds the window, the crash
// question's for one, and is shown as that sheet goes: the account exists, and
// the phrase is its only sign-in. It was wiped, and the step said that something
// went wrong.
func TestANewAccountsPhraseWaitsForTheWindow(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	show := functionBody(login, "winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(")
	ProvideRequireOrder(t, "LoginPage::ShowSeedphraseSheet", show,
		"if (w_.sheetOpen()) {",
		"WaitForSheet(std::move(seedphrase));",
		"co_return;",
		"w_.SetSheetOpen(true);",
		"Sdk().DiscardInstantAccount();")
	wait := functionBody(login, "void LoginPage::WaitForSheet(")
	ProvideRequireOrder(t, "LoginPage::WaitForSheet", wait,
		"waitingSeedphrase_ = std::move(seedphrase);",
		"page.ShowSeedphraseSheet(std::exchange(page.waitingSeedphrase_, std::string()));",
		"seedphraseRetry_.Start();")
	// a sign-out or another server drops it with the step, wiped
	ProvideRequire(t, "LoginPage::ResetToInitialStep", functionBody(login, "void LoginPage::ResetToInitialStep()"),
		"DropWaitingSeedphrase();")
	ProvideRequire(t, "LoginPage::DropWaitingSeedphrase", functionBody(login, "void LoginPage::DropWaitingSeedphrase()"),
		"waitingSeedphrase_.assign(waitingSeedphrase_.size(), '\\0');")
}

// The server sheet starts the sign-in over only as the server was switched. A
// sheet that was only looked at closed with the same reset, which wiped the
// phrase of an account made meanwhile. Whether it was switched is read before
// the sheet goes.
func TestTheServerSheetStartsOverOnlyAfterASwitch(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	change := functionBody(login, "winrt::fire_and_forget LoginPage::OnChangeNetworkServer(")
	ProvideRequireOrder(t, "LoginPage::OnChangeNetworkServer", change,
		"co_await networkServerSheet_->Dialog().ShowAsync();",
		"const bool switched = networkServerSheet_ && networkServerSheet_->Switched();",
		"networkServerSheet_.reset();",
		"if (switched) urnw::App().teamSignIn().Restart();",
		"w_.SetSheetOpen(false);",
		"if (switched) ResetToInitialStep();")
	if got := strings.Count(change, "ResetToInitialStep();"); got != 1 {
		t.Errorf("LoginPage::OnChangeNetworkServer starts over in %d places, want the one after a switch", got)
	}
}

// The negative controls: a flow whose Continue after a failed client step
// creates the network again (WIN-1), one whose resend builds the request from
// the form again (WIN-3), and one that never holds the form (WIN-4, owner
// decision 7) are each caught.
func TestSignUpFlowCatchesACreateAfterTheNetworkExists(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-up-flow-tests.cpp", "SignUpFlow.h", func(source string) string {
		return replaceApiOnce(t, "SignUpFlow.h", source,
			"case State::Registering: Register(); return;",
			"case State::Registering: Call(&Session::Submit); return;")
	}, "FAIL a sign-up whose device step failed registers only", "FAIL Create after it registers the account just made")
}

func TestSignUpFlowCatchesAResendBuiltFromTheForm(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-up-flow-tests.cpp", "SignUpFlow.h", func(source string) string {
		return replaceApiOnce(t, "SignUpFlow.h", source,
			"        if (session_.SignUpWaits()) {\n          Call(&Session::Resend);",
			"        if (session_.SignUpWaits()) {\n          Call(&Session::Submit);")
	}, "FAIL Continue resends the waiting request as it was sent")
}

func TestSignUpFlowCatchesAFormThatIsNeverHeld(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-up-flow-tests.cpp", "SignUpFlow.h", func(source string) string {
		return replaceApiOnce(t, "SignUpFlow.h", source,
			"  bool FormHeld() const {\n",
			"  bool FormHeld() const {\n    if (step_ != Step::Verify) return false;\n")
	}, "FAIL the instant form is held while its sign-up waits", "FAIL the form is held to what was sent")
}

// SdkHost's side: a failed client step keeps the network's token and only
// RetryRegistration runs it again; the create's request is kept as it was
// sent until an answer, and resent as it is; the kinds are read in the
// callbacks; the sdk's waiting sign-up is read through PendingSignUp. The
// production bodies run in tests/sign_out_registration_test.go
// (TestAFailedClientStepKeepsTheNetworkForItsRetry,
// TestALostCreateIsResentAsItWasSent there).
func TestSignUpSdkHostKeepsWhatAResumeNeeds(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, check := range []struct {
		signature string
		wants     []string
	}{
		{"AuthResult SignInCallFailed(", []string{"r.failure = apierror::FailureOf(err);"}},
		{"void SdkHost::RegisterNetworkClient(", []string{
			"unregisteredSignIn_ = UnregisteredSignIn{byJwt, signOutEpoch};",
			"r.registrationPending = true;",
			"unregisteredSignIn_.reset();",
		}},
		{"void SdkHost::SubmitCreateNetwork(", []string{
			"kept.walletAddress = walletAuth->wallet_address.value_or(std::string());",
			"kept.authJwt = *pendingAuthJwt_;",
			"kept.userAuth = params.userAuth;",
			"SendNetworkCreate(std::move(kept), std::move(done));",
		}},
		{"void SdkHost::SendNetworkCreate(", []string{
			"keptSignUp_ = std::move(kept);",
			"api_->networkCreate(args,",
			"if (keptSignUp_ && keptSignUp_->serial == serial) keptSignUp_.reset();",
		}},
		{"void SdkHost::ResendCreateNetwork(", []string{"SendNetworkCreate(std::move(*kept), std::move(done));"}},
		{"void SdkHost::RetryRegistration(", []string{"RegisterNetworkClient(kept->byJwt, done, kept->epoch);"}},
		{"std::optional<SdkHost::WaitingSignUp> SdkHost::WaitingSignUpOf(", []string{
			"pending = api_->pendingSignUp(seedphrase);",
			"out.productUpdates = !pending->product_updates_opt_out;",
		}},
		{"bool SdkHost::CreateWaitsFor(", []string{"return WaitingSignUpOf(false).has_value();"}},
		{"void SdkHost::DiscoverKeptSignUp(", []string{
			"decided(signup::Discovery::WalletSignInAgain);",
			"AuthLoginWithSso(kept->ssoProvider, kept->authJwt,",
			"StartLogin(kept->userAuth,",
		}},
		{"void SdkHost::CreateInstantAccount(", []string{"out.failure = failed.failure;"}},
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
	// a sign-out and a network switch forget both
	if !strings.Contains(functionBody(host, "void SdkHost::Logout() {"), "unregisteredSignIn_.reset();") ||
		!strings.Contains(functionBody(host, "void SdkHost::SignOutTailLocked() {"), "keptSignUp_.reset();") {
		t.Error("a sign-out does not forget the kept sign-up and the unregistered sign-in")
	}
	if strings.Count(host, "keptSignUp_.reset();") < 4 || strings.Count(host, "unregisteredSignIn_.reset();") < 3 {
		t.Error("SdkHost.cpp: the kept sign-up and the unregistered sign-in are not forgotten where they end")
	}
}

// The page's side: a step's client step, resend and discovery are SdkHost's
// RetryRegistration, ResendCreateNetwork and DiscoverKeptSignUp; the
// instant confirm is the first client step; a waiting sign-up's form is held
// and drawn back from the sdk; and the instant step's waiting is the sdk's
// recovery-phrase sign-up (B-5).
func TestSignUpPageUsesSdkHostsResume(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	for _, check := range []struct{ signature, want string }{
		{"void LoginPage::ResendCreate(", "Sdk().ResendCreateNetwork("},
		{"void LoginPage::RegisterDevice(", "Sdk().ConfirmInstantAccount(std::move(answered));"},
		{"void LoginPage::RegisterDevice(", "Sdk().RetryRegistration(std::move(answered));"},
		{"void LoginPage::DiscoverSignUp(", "Sdk().DiscoverKeptSignUp("},
		{"void LoginPage::ShowWaitingCreateForm(", "Sdk().WaitingSignUpOf(false)"},
		{"void LoginPage::ShowWaitingInstantForm(", "w_.InstantProductUpdatesCheck().IsChecked(waiting->productUpdates);"},
		{"void LoginPage::RefreshSignUpControls(", "w_.ProductUpdatesCheck().IsEnabled(!createHeld);"},
		{"void LoginPage::RenderInstantControls(", "w_.InstantProductUpdatesCheck().IsEnabled(!held && !flow.Running());"},
		{"void LoginPage::EnterCreateStep(", "if (createFlow_->FormHeld()) ShowWaitingCreateForm();"},
		{"void LoginPage::OnCreateInstantAccount(", "if (instantFlow_->FormHeld()) ShowWaitingInstantForm();"},
	} {
		if !strings.Contains(functionBody(login, check.signature), check.want) {
			t.Errorf("%s: missing %s", check.signature, check.want)
		}
	}
	session := functionBody(login, "class LoginPage::SignUpSession final : public signup::Session")
	for _, want := range []string{
		"case signup::Step::Create: return Sdk().CreateWaitsFor(page_.CreateIdentity());",
		"case signup::Step::Instant: return Sdk().WaitingSignUpOf(true).has_value();",
		"page_.ResendCreate(std::move(done));",
		"page_.RegisterDevice(step_, std::move(done));",
		"page_.DiscoverSignUp(std::move(done));",
	} {
		if !strings.Contains(session, want) {
			t.Errorf("LoginPage::SignUpSession: missing %s", want)
		}
	}
	answer := functionBody(login, "signup::Answer AnswerOf(urnw::AuthResult const& r)")
	for _, want := range []string{
		"answer.registrationPending = r.registrationPending;",
		"answer.failure = r.failure;",
	} {
		if !strings.Contains(answer, want) {
			t.Errorf("AnswerOf: missing %s", want)
		}
	}
	// the confirm's answer is the flow's, never dropped (WIN-2)
	if strings.Contains(login, "ConfirmInstantAccount([](urnw::AuthResult) {})") {
		t.Error("LoginPage.cpp drops the instant account's client step answer")
	}
}

// The create and instant steps show a ring while their keyed call runs, and
// "Still working" once it has run the setting's while (owner decision 8,
// windows audit WIN-13); nothing on the page ends the call.
func TestSignUpStepsShowProgressWhileTheirCallRuns(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	progress := functionBody(login, "void LoginPage::RenderSignUpProgress(")
	for _, want := range []string{
		"if (!flow.Running()) {",
		"progress.Visibility(Visibility::Visible);",
		"stillWorking.Text(apierror::ShowStillWorking(true, *startedAt, now, progressSettings_)",
		"? Loc(apierror::kStillWorkingKey)",
	} {
		if !strings.Contains(progress, want) {
			t.Errorf("LoginPage::RenderSignUpProgress: missing %s", want)
		}
	}
	refresh := functionBody(login, "void LoginPage::RefreshSignUpControls()")
	for _, want := range []string{
		"RenderSignUpProgress(*createFlow_, createCallStartedAt_, w_.CreateProgress(),",
		"RenderSignUpProgress(*instantFlow_, instantCallStartedAt_, w_.InstantProgress(),",
	} {
		if !strings.Contains(refresh, want) {
			t.Errorf("LoginPage::RefreshSignUpControls: missing %s", want)
		}
	}
	if !strings.Contains(ReadAppSource(t, "LoginPage.h"),
		"apierror::KeyedCallProgressSettings progressSettings_ = apierror::DefaultKeyedCallProgressSettings();") {
		t.Error("LoginPage.h: the progress line's delay is not the setting's")
	}
	markup := ReadAppSource(t, "MainWindow.xaml")
	for _, want := range []string{
		`<StackPanel x:Name="CreateProgress"`, `<TextBlock x:Name="CreateStillWorkingText"`,
		`<StackPanel x:Name="InstantProgress"`, `<TextBlock x:Name="InstantStillWorkingText"`,
	} {
		if !strings.Contains(markup, want) {
			t.Errorf("MainWindow.xaml: missing %s", want)
		}
	}
	// the sign-up's calls have no timer of the page's: the tick only draws
	tick := functionBody(login, "void LoginPage::StartSignUpTimer()")
	for _, forbidden := range []string{"Reset()", "Continue()", "Cancel"} {
		if strings.Contains(tick, forbidden) {
			t.Errorf("LoginPage::StartSignUpTimer: %s; a page timer must not end or repeat a keyed call", forbidden)
		}
	}
}
