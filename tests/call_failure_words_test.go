// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// What a sheet shows for an api call that did not succeed
// (App/CallFailureWords.h): the Settings sheets (the device name, the guest
// conversion and adding a sign-in method, the sign-in code with
// App/AuthCodeSheetStatus.h), the Account page's network name and the upgrade
// sheet's hosted checkout session. The spec runs here, and each call site
// reads its failure through the header.

func TestCallFailureWords(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "call-failure-words-tests.cpp")
}

// The negative controls: words that show the call's own text again (the
// raw-text finding, owner decision 5), and a refusal without words read as a
// success again, are each caught.
func TestCallFailureWordsCatchTheCallsText(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "call-failure-words-tests.cpp", "CallFailureWords.h", func(source string) string {
		return replaceApiOnce(t, "CallFailureWords.h", source,
			`return Words{.failed = true, .key = shared ? shared : ""};`,
			`return Words{.failed = true, .text = answer.callText, .key = shared ? shared : ""};`)
	}, "FAIL retry_shortly: the service is busy, never the call's text",
		"FAIL failed: the sheet's own line, never the call's text")
}

func TestCallFailureWordsCatchARefusalReadAsASuccess(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "call-failure-words-tests.cpp", "CallFailureWords.h", func(source string) string {
		return replaceApiOnce(t, "CallFailureWords.h", source,
			"if (answer.refused) return Words{.failed = true, .text = answer.refusalMessage};",
			"if (answer.refused) return Words{.failed = !answer.refusalMessage.empty(), .text = answer.refusalMessage};")
	}, "FAIL a refusal the server wrote no words for: the sheet's line, not a success")
}

// The negative control for the sign-in code sheet: a create whose outcome is
// unknown read as a plain failure, which hides that a code may exist, is
// caught.
func TestAuthCodeLineCatchesAnUnknownOutcomeReadAsAFailure(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "call-failure-words-tests.cpp", "AuthCodeSheetStatus.h", func(source string) string {
		return replaceApiOnce(t, "AuthCodeSheetStatus.h", source,
			"return callwords::Words{.failed = true, .key = kOutcomeUnknownKey};",
			"return callwords::Words{.failed = true};")
	}, "FAIL outcome_unknown: couldn't confirm a code was made; make another")
}

// The sign-in code sheet reads the create's kind as its callback runs, and
// draws only the line StatusFor chose: never the call's text.
func TestAuthCodeSheetReadsTheKind(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	create := functionBody(sheets, "void AuthCodeSheet::Create(")
	if !strings.Contains(create, "callwords::AnswerOf(result, err, apierror::FailureOf(err))") {
		t.Error("AuthCodeSheet::Create does not read the create's kind")
	}
	apply := functionBody(sheets, "void AuthCodeSheet::ApplyResult(")
	for _, want := range []string{"if (status.failed) {", "Loc(callwords::KeyOr(status, authcode::kScreenKey))"} {
		if !strings.Contains(apply, want) {
			t.Errorf("AuthCodeSheet::ApplyResult: missing %s", want)
		}
	}
	for _, unwanted := range []string{"H(message)", "H(err)", "H(*err)", "ServerError("} {
		if strings.Contains(create+apply, unwanted) {
			t.Errorf("AuthCodeSheet: has %s", unwanted)
		}
	}
}

// Each site reads its call's own failure by the sdk's kind as its callback
// runs (ApiErrorKindSdk.h), and none puts the call's text on screen.
func TestCallFailureWordsReadTheKind(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	message := functionBody(sheets, "std::string CallFailureMessage(")
	if !strings.Contains(message, "callwords::AnswerOf(result, err, apierror::FailureOf(err))") {
		t.Error("CallFailureMessage does not read the call's kind")
	}
	if strings.Contains(message, "return *err") || strings.Contains(message, "words.text = *err") {
		t.Error("CallFailureMessage hands on the call's text")
	}
	device := functionBody(sheets, "void DeviceNameSheet::ApplyResult(")
	if !strings.Contains(device, `Loc("error_updating_device_name")`) {
		t.Error("DeviceNameSheet::ApplyResult: the sheet's own line is gone")
	}
	account := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	save := functionBody(account, "void AccountPage::OnSaveNetworkName(")
	if strings.Count(save, "callwords::AnswerOf(result, err, apierror::FailureOf(err))") != 2 {
		t.Error("AccountPage::OnSaveNetworkName: the claim and the change do not both read the call's kind")
	}
	for _, unwanted := range []string{"H(error)", "error = *err", "H(*err)"} {
		if strings.Contains(save, unwanted) {
			t.Errorf("AccountPage::OnSaveNetworkName: has %s", unwanted)
		}
	}
	balance := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	session := functionBody(balance, "void UpgradeSheet::RequestSession(")
	if !strings.Contains(session, "callwords::AnswerOf(result, err, apierror::FailureOf(err))") {
		t.Error("UpgradeSheet::RequestSession does not read the call's kind")
	}
	for _, unwanted := range []string{"transportError", "H(callFailure.text)", "H(*err)"} {
		if strings.Contains(session, unwanted) {
			t.Errorf("UpgradeSheet::RequestSession: has %s", unwanted)
		}
	}
	for name, source := range map[string]string{"SettingsSheets.cpp": sheets, "AccountPage.cpp": account, "BalanceSheets.cpp": balance} {
		if !strings.Contains(source, `#include "ApiErrorKindSdk.h"`) {
			t.Errorf("%s does not include ApiErrorKindSdk.h", name)
		}
	}
}

// Each site's failure goes through CallFailureWords.h, and the headers are in
// the project.
func TestCallFailureWordsSites(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	if strings.Contains(sheets, "ServerError(") {
		t.Error("SettingsSheets.cpp still words a call's failure with ServerError")
	}
	for _, site := range []struct{ signature, want string }{
		{"void DeviceNameSheet::Submit(", `CallFailureMessage(result, err, "error_updating_device_name")`},
		{"void AuthCodeSheet::Create(", "authcode::StatusFor("},
		{"class SdkGuestConversionSession", `CallFailureMessage(result, err, "something_went_wrong")`},
		// an added sign-in method's failure is SignInMethodChange.h's
		// (tests/sign_in_method_change_test.go)
		{"class SdkAddSignInSession", "signinmethod::WordsFor(signinmethod::Change::Add, failure);"},
	} {
		body := functionBody(sheets, site.signature)
		if body == "" {
			t.Errorf("SettingsSheets.cpp no longer defines %s", site.signature)
			continue
		}
		if !strings.Contains(body, site.want) {
			t.Errorf("%s: missing %s", site.signature, site.want)
		}
	}
	account := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	save := functionBody(account, "void AccountPage::OnSaveNetworkName(")
	if strings.Count(save, "callwords::WordsFor(callwords::AnswerOf(result, err,") != 2 {
		t.Error("AccountPage::OnSaveNetworkName: the claim and the change do not both word their failure through CallFailureWords.h")
	}
	balance := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	session := functionBody(balance, "void UpgradeSheet::RequestSession(")
	if !strings.Contains(session, "callwords::WordsFor(callwords::AnswerOf(result, err,") {
		t.Error("UpgradeSheet::RequestSession: the hosted session's failure is not worded through CallFailureWords.h")
	}
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="CallFailureWords.h" />`, `<ClInclude Include="AuthCodeSheetStatus.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj: missing %s", item)
		}
	}
}
