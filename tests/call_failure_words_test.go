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
	requireApiSpecPasses(t, "call-failure-words-tests.cpp")
}

// Each site's failure goes through CallFailureWords.h, and the headers are in
// the project.
func TestCallFailureWordsSites(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	if strings.Contains(sheets, "ServerError(") {
		t.Error("SettingsSheets.cpp still words a call's failure with ServerError")
	}
	for _, site := range []struct{ signature, want string }{
		{"void DeviceNameSheet::Submit(", `CallFailureMessage(result, err, "error_updating_device_name")`},
		{"void AuthCodeSheet::Create(", "authcode::StatusFor("},
		{"class SdkGuestConversionSession", `CallFailureMessage(result, err, "something_went_wrong")`},
		{"class SdkAddSignInSession", `CallFailureMessage(result, err, "something_went_wrong")`},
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
	account := stripComments(readAppSource(t, "AccountPage.cpp"))
	save := functionBody(account, "void AccountPage::OnSaveNetworkName(")
	if strings.Count(save, "callwords::WordsFor(callwords::AnswerOf(result, err,") != 2 {
		t.Error("AccountPage::OnSaveNetworkName: the claim and the change do not both word their failure through CallFailureWords.h")
	}
	balance := stripComments(readAppSource(t, "BalanceSheets.cpp"))
	session := functionBody(balance, "void UpgradeSheet::RequestSession(")
	if !strings.Contains(session, "callwords::WordsFor(callwords::AnswerOf(result, err,") {
		t.Error("UpgradeSheet::RequestSession: the hosted session's failure is not worded through CallFailureWords.h")
	}
	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="CallFailureWords.h" />`, `<ClInclude Include="AuthCodeSheetStatus.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj: missing %s", item)
		}
	}
}
