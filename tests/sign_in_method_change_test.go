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
	t.Parallel()
	requireApiSpecPasses(t, "sign-in-method-change-tests.cpp")
}

func TestSignInMethodChangeWiring(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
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
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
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
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SignInMethodChange.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="SignInMethodChange.h" />`)
	}
}

// The negative control: words that hand a call's failure on as its text
// again are caught; and the page reads the list again before it says a
// remove couldn't be confirmed.
func TestSignInMethodChangeCatchesTheCallsText(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-in-method-change-tests.cpp", "SignInMethodChange.h", func(source string) string {
		return replaceApiOnce(t, "SignInMethodChange.h", source,
			"return Words{.text = {}, .key = kOutcomeUnknownKey, .recheck = true};",
			"return Words{.text = failure.callText, .key = nullptr, .recheck = false};")
	}, "reads the list again, and says it couldn't confirm, never the call's text")
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	load := functionBody(settings, "void SettingsPage::LoadNetworkUser()")
	for _, want := range []string{
		"if (auto unconfirmed = std::exchange(page.unconfirmedRemove_, std::nullopt)) {",
		"signinmethod::WordsAfterReread(signinmethod::Change::Remove, !failed, listed);",
		"if (words.key) page.settingsSnackbar().Show(Loc(words.key), InfoBarSeverity::Warning);",
	} {
		if !strings.Contains(load, want) {
			t.Errorf("SettingsPage::LoadNetworkUser: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(settings, "void SettingsPage::RemoveAuth("), "page.unconfirmedRemove_ = authType;") {
		t.Error("SettingsPage::RemoveAuth does not read the list again before saying a failed remove")
	}
	if strings.Contains(functionBody(settings, "void SettingsPage::RemoveAuth("), "failure.callText)") {
		t.Error("SettingsPage::RemoveAuth shows the call's text")
	}
}

// The add sheet reads the list before it says an add couldn't be confirmed,
// as the remove does; a header that says it whatever the list shows is
// caught.
func TestSignInMethodAddChecksTheListFirst(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "sign-in-method-change-tests.cpp", "SignInMethodChange.h", func(source string) string {
		return replaceApiOnce(t, "SignInMethodChange.h", source,
			"  if (listRead && ListShowsChange(change, methodListed)) return Words{};\n",
			"  if (change == Change::Remove && listRead && ListShowsChange(change, methodListed)) return Words{};\n")
	}, "FAIL an add whose call failed, the method listed after all: nothing to say, it was added")
	add := functionBody(StripComments(ReadAppSource(t, "SettingsSheets.cpp")), "class SdkAddSignInSession")
	for _, want := range []string{
		"signinmethod::AuthTypeOfAdd(",
		"if (words.recheck && sdk->apiReady()) {",
		"sdk->api().getNetworkUser(",
		"signinmethod::WordsAfterReread(signinmethod::Change::Add, read, listed);",
	} {
		if !strings.Contains(add, want) {
			t.Errorf("SdkAddSignInSession: missing %s", want)
		}
	}
}
