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
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	callFailed := DefinitionBody(t, "SdkHost.cpp", host, "AuthResult SignInCallFailed(")
	if !strings.Contains(callFailed, "r.refusalText = urnet::signInErrorText(r.error, std::string());") {
		t.Errorf("SignInCallFailed does not take its words from urnet::signInErrorText")
	}
	refused := DefinitionBody(t, "SdkHost.cpp", host, "AuthResult SignInRefused(")
	if !strings.Contains(refused, "r.refusalText = urnet::signInErrorText(std::string(), error);") {
		t.Errorf("SignInRefused does not take its words from urnet::signInErrorText")
	}
	relay := DefinitionBody(t, "SdkHost.cpp", host, "std::string RelayErrorOf(")
	if !strings.Contains(relay, "return sessionlimit::SignInRefusalKey(r.error) ? r.error : r.refusalText;") {
		t.Errorf("RelayErrorOf does not relay the tokens and the words only")
	}
	for _, signature := range []string{
		"void SdkHost::LoginWithPassword(",
		"void SdkHost::LoginWithCode(",
		"void SdkHost::VerifyCode(",
		"void SdkHost::LoginWithSeedphrase(",
		"void SdkHost::StartLogin(",
		"void SdkHost::SendNetworkCreate(",
		"void SdkHost::CreateInstantAccount(",
		"void SdkHost::RegisterNetworkClient(",
		"void SdkHost::AuthLoginWithWallet(",
		"void SdkHost::AuthLoginWithSso(",
	} {
		body := DefinitionBody(t, "SdkHost.cpp", host, signature)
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
		"void SdkHost::SendNetworkCreate(",
		"void SdkHost::CreateInstantAccount(",
		"void SdkHost::RegisterNetworkClient(",
		"void SdkHost::AuthLoginWithWallet(",
	} {
		if !strings.Contains(DefinitionBody(t, "SdkHost.cpp", host, signature), "SignInRefused(error)") {
			t.Errorf("%s does not hand a refusal through SignInRefused", signature)
		}
	}
}

// Each step shows SignInFailureLine with its own line, which never shows the
// raw error.
func TestSignInErrorWordsLoginSteps(t *testing.T) {
	page := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	line := DefinitionBody(t, "LoginPage.cpp", page, "hstring LoginPage::SignInFailureLine(")
	for _, want := range []string{
		`if (error == "not_configured" || urnw::sessionlimit::SignInRefusalKey(error)) {`,
		"return MapAuthErrorForDisplay(error);",
		"if (!refusalText.empty()) return H(refusalText);",
		"if (const char* key = SignInFailureKindKey(signInFailureKind)) return Loc(key);",
		"return generic;",
	} {
		if !strings.Contains(line, want) {
			t.Errorf("SignInFailureLine has no %q", want)
		}
	}
	if strings.Contains(line, "H(error)") {
		t.Errorf("SignInFailureLine shows the raw error")
	}
	for _, want := range []string{
		`SignInFailureLine(routing.error, routing.refusalText,` + "\n" + `                                          Loc("there_was_an_error_logging_in"),` + "\n" + `                                          routing.signInFailureKind)`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("there_was_an_error_logging_in"),` + "\n" + `                                                      r.signInFailureKind)`,
		`SignInFailureLine(createAnswer_.error, createAnswer_.refusalText, generic,` + "\n" + `                                            createAnswer_.signInFailureKind)`,
		`: Loc("error_creating_network");`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("auth_code_error"),` + "\n" + `                                                      r.signInFailureKind)`,
		`page.SignInFailureLine(r.error, r.refusalText,` + "\n" + `                                                      Loc("seedphrase_login_failed"),` + "\n" + `                                                      r.signInFailureKind)`,
		`SignInFailureLine(instantAnswerError_, instantAnswerRefusalText_, generic,` + "\n" + `                                          instantAnswerSignInFailureKind_)`,
		`: Loc("instant_account_failed");`,
	} {
		if !strings.Contains(page, want) {
			t.Errorf("LoginPage.cpp has no %q", want)
		}
	}
	// the verify step maps only a token through MapAuthErrorForDisplay
	// (tests/verify_refusal_kind_test.go)
	for _, raw := range []string{
		"page.MapAuthErrorForDisplay(account.error)",
		"MapAuthErrorForDisplay(routing.error)",
	} {
		if strings.Contains(page, raw) {
			t.Errorf("LoginPage.cpp still shows a step's raw error: %s", raw)
		}
	}
	wallet := DefinitionBody(t, "LoginPage.cpp", page, "void LoginPage::ApplyWalletSignInResult(")
	if !strings.Contains(wallet, "result.apiFailed") ||
		!strings.Contains(wallet, "? SignInFailureLine(result.error, result.refusalText,") {
		t.Errorf("ApplyWalletSignInResult does not show an api failure in the sdk's words")
	}
}

// Support inbox 10236 (monitor alert 229): the api refused a password sign-in
// with its attempt limit, a 429 with Retry-After shared by the email step, the
// password step and the reset, and every step showed its generic line, since
// a failed call had no words of its own. SignInCallFailed reads the sdk's
// sign-in kind of the call's error in its callback, the routing and the
// instant account carry it, and SignInFailureLine words it when the server
// sent none: too many tries for a 429, could not connect for no answer, busy
// for a 503, in the verify step's lines. The harness checks the carried kind
// (tests/sign_out_registration_test.go).
func TestSignInFailureLineWordsTheSdksSignInKind(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	callFailed := DefinitionBody(t, "SdkHost.cpp", host, "AuthResult SignInCallFailed(")
	if !strings.Contains(callFailed, "r.signInFailureKind = urnet::signInFailureKindForError(err);") {
		t.Errorf("SignInCallFailed does not read the sdk's sign-in kind in its callback")
	}
	for _, want := range []string{
		"routing.signInFailureKind = failed.signInFailureKind;",
		"out.signInFailureKind = failed.signInFailureKind;",
	} {
		if !strings.Contains(host, want) {
			t.Errorf("SdkHost.cpp has no %q", want)
		}
	}
	page := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	key := DefinitionBody(t, "LoginPage.cpp", page, "static const char* SignInFailureKindKey(")
	for _, want := range []string{
		`if (kind == urnet::SignInFailureKindTooManyTries) return "account_too_many_tries";`,
		`if (kind == urnet::SignInFailureKindUnreachable) return "site_payment_error_network";`,
		`if (kind == urnet::SignInFailureKindBusy) return "api_error_busy";`,
	} {
		if !strings.Contains(key, want) {
			t.Errorf("SignInFailureKindKey has no %q", want)
		}
	}
	line := DefinitionBody(t, "LoginPage.cpp", page, "hstring LoginPage::SignInFailureLine(")
	if !strings.Contains(line, "SignInFailureKindKey(signInFailureKind)") {
		t.Errorf("SignInFailureLine does not word the sign-in kind")
	}
	if strings.Count(page, "SignInFailureLine(") != 1+8 {
		t.Errorf("LoginPage.cpp has %d SignInFailureLine calls, want 8 that each pass their kind", strings.Count(page, "SignInFailureLine(")-1)
	}
	for _, want := range []string{
		"page.instantAnswerSignInFailureKind_ = r.signInFailureKind;",
		"page.instantAnswerSignInFailureKind_ = account.signInFailureKind;",
	} {
		if !strings.Contains(page, want) {
			t.Errorf("LoginPage.cpp has no %q", want)
		}
	}
}
