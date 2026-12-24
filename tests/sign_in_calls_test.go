// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// What the sign-in screen does around a keyed sign-in call
// (App/SignInCalls.h): its spec runs here, the screen's window activation and
// code sign-in go through it, and SdkHost counts the keyed sign-in calls that
// run.

func TestSignInCalls(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "sign-in-calls-tests.cpp")
}

func TestSignInCallsWiring(t *testing.T) {
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(functionBody(login, "void LoginPage::OnWindowReactivated()"),
		"if (!signin::ReenableOnActivation(walletSignInInFlight_, Sdk().KeyedSignInInFlight())) return;") {
		t.Error("LoginPage::OnWindowReactivated does not ask SignInCalls.h, with the keyed call in flight")
	}
	if !strings.Contains(functionBody(login, "void LoginPage::SignInWithAuthCode("),
		"if (const char* key = signin::CodeSignInFailureKey(r.failure.kind)) {") {
		t.Error("LoginPage::SignInWithAuthCode does not word a failed call by the sdk's kind")
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, signature := range []string{
		"void SdkHost::LoginWithCode(", "void SdkHost::AuthLoginWithSso(", "void SdkHost::AuthLoginWithWallet(",
	} {
		body := functionBody(host, signature)
		add := strings.Index(body, "keyedSignIns_.fetch_add(1, std::memory_order_acq_rel);")
		sub := strings.Index(body, "keyedSignIns_.fetch_sub(1, std::memory_order_acq_rel);")
		if add < 0 || sub < add {
			t.Errorf("%s does not count its keyed sign-in call while it runs", signature)
		}
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SignInCalls.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignInCalls.h" />`)
	}
}

// The negative control: a header that enables the buttons whatever runs is
// caught.
func TestSignInCallsCatchAnActivationThatIgnoresTheCall(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-in-calls-tests.cpp", "SignInCalls.h", func(source string) string {
		return replaceApiOnce(t, "SignInCalls.h", source,
			"return browserFlowArmed && !keyedCallInFlight;",
			"return browserFlowArmed || keyedCallInFlight;")
	}, "FAIL a keyed sign-in call that runs keeps the buttons off")
}

// The negative control: a wallet challenge that hands the call's text on
// again is caught; and the challenge's callback never hands err itself on.
func TestWalletChallengeCatchesTheCallsTextHandedOn(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-in-calls-tests.cpp", "SignInCalls.h", func(source string) string {
		return replaceApiOnce(t, "SignInCalls.h", source,
			"  (void)callText;  // for the log only, never handed on\n  return std::string(kWalletChallengeFailed)",
			"  return callText + std::string(kWalletChallengeFailed)")
	}, "never hands on the call's text")
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	challenge := functionBody(host, "void SdkHost::RequestWalletChallenge(")
	if !strings.Contains(challenge, "signin::WalletChallengeError(*err, apierror::FailureOf(err).kind)") ||
		strings.Contains(challenge, "done(std::nullopt, *err);") {
		t.Error("SdkHost::RequestWalletChallenge hands the call's text on")
	}
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(functionBody(login, "hstring LoginPage::MapAuthErrorForDisplay("),
		"if (const char* key = signin::WalletChallengeFailureKey(error)) {") {
		t.Error("LoginPage::MapAuthErrorForDisplay does not word a wallet challenge's failure")
	}
	if !strings.Contains(functionBody(host, "void SdkHost::SignSolanaForAdd("),
		"const char* key = signin::WalletChallengeFailureKey(error);") {
		t.Error("SdkHost::SignSolanaForAdd hands the add sheet a wallet challenge's token as it is")
	}
}
