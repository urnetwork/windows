// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The verify step shows a translated line chosen by the sdk's kind,
// urnet::verifyRefusalKindFor (owner 2026-12-08), never the server's English:
// a refused code reads verify_input_invalid, the session cap or the client
// limit their own words, any other failure there_was_an_error_logging_in. The
// sign-in words rule showed the server's "Invalid code." here.
func TestVerifyRefusalIsTheSdksKind(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	verify := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::VerifyCode(")
	if got := strings.Count(verify, "r.verifyRefusalKind = urnet::verifyRefusalKindFor("); got != 3 {
		t.Errorf("SdkHost::VerifyCode sets the sdk's kind %d times, want 3 (failed call, refusal, no network)", got)
	}
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	submit := definitionBody(t, "LoginPage.cpp", login, "void LoginPage::SubmitVerifyCode() {")
	for _, want := range []string{
		`r.verifyRefusalKind == urnet::VerifyRefusalKindCode ? Loc("verify_input_invalid")`,
		`Loc("there_was_an_error_logging_in")`,
	} {
		if !strings.Contains(submit, want) {
			t.Errorf("LoginPage::SubmitVerifyCode has no %q", want)
		}
	}
	if !strings.Contains(submit, "token ? page.MapAuthErrorForDisplay(r.error)") ||
		strings.Count(login, "page.MapAuthErrorForDisplay(r.error)") != 1 {
		t.Error("LoginPage.cpp maps a step's error through MapAuthErrorForDisplay beyond the verify step's tokens")
	}
	if strings.Contains(submit, "r.refusalText") {
		t.Error("LoginPage::SubmitVerifyCode still shows the server's words")
	}
}
