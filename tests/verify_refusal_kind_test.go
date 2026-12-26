// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The verify step shows a translated line chosen by the sdk's kind,
// urnet::verifyRefusalKindForError (owner 2026-12-08; by the call's error as
// the sdk handed it over since alert 202), never the server's English:
// a refused code reads verify_input_invalid, the session cap or the client
// limit their own words, any other failure there_was_an_error_logging_in. The
// sign-in words rule showed the server's "Invalid code." here.
func TestVerifyRefusalIsTheSdksKind(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	verify := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::VerifyCode(")
	if got := len(verifyKindByError.FindAllStringIndex(verify, -1)); got != 3 {
		t.Errorf("SdkHost::VerifyCode sets the sdk's kind by the call's error %d times, want 3 (failed call, refusal, no network)", got)
	}
	// the text-taking classifier read every failed call as "failed": a 429, no
	// answer and a 503 lost their own lines (alert 202)
	if strings.Contains(verify, "urnet::verifyRefusalKindFor(") {
		t.Error("SdkHost::VerifyCode classifies by the error's text (urnet::verifyRefusalKindFor); use urnet::verifyRefusalKindForError")
	}
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	submit := DefinitionBody(t, "LoginPage.cpp", login, "void LoginPage::RenderVerifyStep() {")
	for _, want := range []string{
		`r.verifyRefusalKind == urnet::VerifyRefusalKindCode ? Loc("verify_input_invalid")`,
		`Loc("there_was_an_error_logging_in")`,
	} {
		if !strings.Contains(submit, want) {
			t.Errorf("LoginPage::RenderVerifyStep has no %q", want)
		}
	}
	if !strings.Contains(submit, "token ? MapAuthErrorForDisplay(r.error)") ||
		strings.Count(login, "MapAuthErrorForDisplay(r.error)") != 1 {
		t.Error("LoginPage.cpp maps a step's error through MapAuthErrorForDisplay beyond the verify step's tokens")
	}
	if strings.Contains(submit, "r.refusalText") {
		t.Error("LoginPage::RenderVerifyStep still shows the server's words")
	}
}

var verifyKindByError = regexp.MustCompile(`r\.verifyRefusalKind\s*=\s*urnet::verifyRefusalKindForError\(`)

// Adding an email or phone to this account and converting a guest have the same
// code step (SdkGuestConversionSession::VerifyCode), and the sheet words a
// failed verify by the same kind. It showed the server's English for a refused
// code and one generic line for a code that was not checked.
func TestAddedSignInVerifyIsTheSdksKind(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	verify := functionBody(sheets, "void VerifyCode(std::string const& userAuth, std::string const& code,")
	if !strings.Contains(verify, "AddedSignInVerifyMessage(result, err)") {
		t.Error("the added sign-in's code does not word a failed verify by its kind (AddedSignInVerifyMessage)")
	}
	if strings.Contains(verify, "CallFailureMessage(") {
		t.Error("the added sign-in's code still shows the server's words or one generic line")
	}
	message := functionBody(sheets, "std::string AddedSignInVerifyMessage(")
	for _, want := range []string{
		"urnet::verifyRefusalKindForError(",
		"Localized(callwords::VerifyKeyFor(kind))",
	} {
		if !strings.Contains(message, want) {
			t.Errorf("AddedSignInVerifyMessage has no %q", want)
		}
	}
	if strings.Contains(message, "return result->error->message") || strings.Contains(message, "return *err") {
		t.Error("AddedSignInVerifyMessage hands on the server's words or the call's text")
	}
}
