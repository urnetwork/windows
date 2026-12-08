// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Every sign-in path chooses its words by the sdk's one rule,
// urnet::signInErrorText (owner, 2026-12-08: "Fix now, through the SDK"): the
// server's words for a refusal, else the step's own line, never the call's own
// error. Only single sign-on had the rule (SignInRefusalWords). The password,
// code, verify, recovery phrase, create and instant account steps showed
// MapAuthErrorForDisplay's raw fallback: Go's words offline ("Post ...: dial
// tcp ..."), the raw body of a refusal by HTTP status ("400 Bad Request:
// invalid_request"), and a bare code as it came. The production bodies run
// in tests/sign_out_registration_test.go (TestSignInErrorWordsAreTheSdks);
// these hold every path to them.

// SdkHost hands each path's failure through the helpers that apply the rule.
func TestSignInErrorWordsSdkHostPaths(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	callFailed := definitionBody(t, "SdkHost.cpp", host, "AuthResult SignInCallFailed(")
	if !strings.Contains(callFailed, "r.refusalText = urnet::signInErrorText(r.error, std::string());") {
		t.Errorf("SignInCallFailed does not take its words from urnet::signInErrorText")
	}
	refused := definitionBody(t, "SdkHost.cpp", host, "AuthResult SignInRefused(")
	if !strings.Contains(refused, "r.refusalText = urnet::signInErrorText(std::string(), error);") {
		t.Errorf("SignInRefused does not take its words from urnet::signInErrorText")
	}
	relay := definitionBody(t, "SdkHost.cpp", host, "std::string RelayErrorOf(")
	if !strings.Contains(relay, "return sessionlimit::SignInRefusalKey(r.error) ? r.error : r.refusalText;") {
		t.Errorf("RelayErrorOf does not relay the tokens and the words only")
	}
	for _, signature := range []string{
		"void SdkHost::LoginWithPassword(",
		"void SdkHost::LoginWithCode(",
		"void SdkHost::VerifyCode(",
		"void SdkHost::LoginWithSeedphrase(",
		"void SdkHost::StartLogin(",
		"void SdkHost::SubmitCreateNetwork(",
		"void SdkHost::CreateInstantAccount(",
		"void SdkHost::RegisterNetworkClient(",
		"void SdkHost::AuthLoginWithWallet(",
		"void SdkHost::AuthLoginWithSso(",
	} {
		body := definitionBody(t, "SdkHost.cpp", host, signature)
		if !strings.Contains(body, `SignInCallFailed(err, "no result")`) {
			t.Errorf("%s does not hand a failed call through SignInCallFailed", signature)
		}
		for _, raw := range []string{
			`AuthResult r{false, false, err ? *err : "no result"};`,
			`routing.error = err ? *err : "no result";`,
			`out.error = err ? *err : "no result";`,
			"SetRegistrationAuthState(authEpoch, AuthState::Error, r.error);",
		} {
			if strings.Contains(body, raw) {
				t.Errorf("%s still hands on the raw error: %s", signature, raw)
			}
		}
	}
	for _, signature := range []string{
		"void SdkHost::LoginWithPassword(",
		"void SdkHost::LoginWithCode(",
		"void SdkHost::VerifyCode(",
		"void SdkHost::LoginWithSeedphrase(",
		"void SdkHost::StartLogin(",
		"void SdkHost::SubmitCreateNetwork(",
		"void SdkHost::CreateInstantAccount(",
		"void SdkHost::RegisterNetworkClient(",
		"void SdkHost::AuthLoginWithWallet(",
	} {
		if !strings.Contains(definitionBody(t, "SdkHost.cpp", host, signature), "SignInRefused(error)") {
			t.Errorf("%s does not hand a refusal through SignInRefused", signature)
		}
	}
}

// Each step shows SignInFailureLine with its own line, which never shows the
// raw error.
func TestSignInErrorWordsLoginSteps(t *testing.T) {
	page := stripComments(readAppSource(t, "LoginPage.cpp"))
	line := definitionBody(t, "LoginPage.cpp", page, "hstring LoginPage::SignInFailureLine(")
	for _, want := range []string{
		`if (error == "not_configured" || urnw::sessionlimit::SignInRefusalKey(error)) {`,
		"return MapAuthErrorForDisplay(error);",
		"return refusalText.empty() ? generic : H(refusalText);",
	} {
		if !strings.Contains(line, want) {
			t.Errorf("SignInFailureLine has no %q", want)
		}
	}
	if strings.Contains(line, "H(error)") {
		t.Errorf("SignInFailureLine shows the raw error")
	}
	for _, want := range []string{
		`SignInFailureLine(routing.error, routing.refusalText,` + "\n" + `                                          Loc("there_was_an_error_logging_in"))`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("there_was_an_error_logging_in"))`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("error_creating_network"))`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("verify_input_invalid"))`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("auth_code_error"))`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("seedphrase_login_failed"))`,
		`page.SignInFailureLine(account.error, account.refusalText,` + "\n" + `                                                      Loc("instant_account_failed"))`,
	} {
		if !strings.Contains(page, want) {
			t.Errorf("LoginPage.cpp has no %q", want)
		}
	}
	for _, raw := range []string{
		"page.MapAuthErrorForDisplay(r.error)",
		"page.MapAuthErrorForDisplay(account.error)",
		"MapAuthErrorForDisplay(routing.error)",
	} {
		if strings.Contains(page, raw) {
			t.Errorf("LoginPage.cpp still shows a step's raw error: %s", raw)
		}
	}
	wallet := definitionBody(t, "LoginPage.cpp", page, "void LoginPage::ApplyWalletSignInResult(")
	if !strings.Contains(wallet, "result.apiFailed") ||
		!strings.Contains(wallet, "? SignInFailureLine(result.error, result.refusalText,") {
		t.Errorf("ApplyWalletSignInResult does not show an api failure in the sdk's words")
	}
}

// The browser sign-in sheet's registration failure shows the server's words or
// its own line, never the raw error.
func TestSignInErrorWordsApprovalSheet(t *testing.T) {
	sheet := stripComments(readAppSource(t, "BrowserApprovalSheet.cpp"))
	confirmed := definitionBody(t, "BrowserApprovalSheet.cpp", sheet, "void BrowserApprovalSheet::OnConfirmed(")
	if !strings.Contains(confirmed, `ShowFailed(result.refusalText.empty() ? Loc("something_went_wrong") : H(result.refusalText));`) {
		t.Errorf("BrowserApprovalSheet::OnConfirmed does not show the sdk's words")
	}
	if strings.Contains(confirmed, "H(result.error)") {
		t.Errorf("BrowserApprovalSheet::OnConfirmed still shows the raw error")
	}
}
