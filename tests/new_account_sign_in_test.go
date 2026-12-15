// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A new account's saved sign-in (App/NewAccountSignIn.h, owner decision 10):
// the record SdkHost keeps DPAPI-protected, what each event leaves of it, and
// what the app offers for it. Its spec runs here
// (app/tools/new-account-sign-in-tests.cpp).

func TestNewAccountSignIn(t *testing.T) {
	requireApiSpecPasses(t, "new-account-sign-in-tests.cpp")
}

func TestNewAccountSignInHeaderIsInTheProject(t *testing.T) {
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="NewAccountSignIn.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="NewAccountSignIn.h" />`)
	}
}
