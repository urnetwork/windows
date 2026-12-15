// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// What Settings says when adding or removing a sign-in method did not go
// through (App/SignInMethodChange.h): its spec runs here, and the add sheet's
// call and the remove's snackbar go through it.

func TestSignInMethodChange(t *testing.T) {
	requireApiSpecPasses(t, "sign-in-method-change-tests.cpp")
}

func TestSignInMethodChangeWiring(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	add := functionBody(sheets, "class SdkAddSignInSession")
	for _, want := range []string{
		"failure.kind = err ? apierror::FailureOf(err).kind : std::string(apierror::kFailed);",
		"failure.refusalWords = urnet::signInRefusalText(failure.refusalMessage);",
		"signinmethod::WordsFor(signinmethod::Change::Add, failure);",
	} {
		if !strings.Contains(add, want) {
			t.Errorf("SdkAddSignInSession: missing %s", want)
		}
	}
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	remove := functionBody(settings, "void SettingsPage::RemoveAuth(")
	for _, want := range []string{
		"failure.kind = apierror::FailureOf(err).kind;",
		"signinmethod::WordsFor(signinmethod::Change::Remove, failure);",
		"page.LoadNetworkUser();",
	} {
		if !strings.Contains(remove, want) {
			t.Errorf("SettingsPage::RemoveAuth: missing %s", want)
		}
	}
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="SignInMethodChange.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignInMethodChange.h" />`)
	}
}
