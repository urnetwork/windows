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
	requireApiSpecPasses(t, "sign-in-calls-tests.cpp")
}

func TestSignInCallsWiring(t *testing.T) {
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(functionBody(login, "void LoginPage::OnWindowReactivated()"),
		"if (!signin::ReenableOnActivation(walletSignInInFlight_, Sdk().KeyedSignInInFlight())) return;") {
		t.Error("LoginPage::OnWindowReactivated does not ask SignInCalls.h, with the keyed call in flight")
	}
	if !strings.Contains(functionBody(login, "void LoginPage::SignInWithAuthCode("),
		"if (const char* key = signin::CodeSignInFailureKey(r.failure.kind)) {") {
		t.Error("LoginPage::SignInWithAuthCode does not word a failed call by the sdk's kind")
	}
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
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
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="SignInCalls.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignInCalls.h" />`)
	}
}

// The negative control: a header that enables the buttons whatever runs is
// caught.
func TestSignInCallsCatchAnActivationThatIgnoresTheCall(t *testing.T) {
	requireApiSpecFailure(t, "sign-in-calls-tests.cpp", "SignInCalls.h", func(source string) string {
		return replaceApiOnce(t, "SignInCalls.h", source,
			"return browserFlowArmed && !keyedCallInFlight;",
			"return browserFlowArmed || keyedCallInFlight;")
	}, "FAIL a keyed sign-in call that runs keeps the buttons off")
}
