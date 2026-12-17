// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A new password's length is the sdk's one rule, urnet::passwordLongEnough:
// 12 characters counted as Unicode code points (owner 2026-12-08). The app
// counted UTF-8 bytes, so six Cyrillic letters passed here and failed on the
// mobile apps.
func TestPasswordLengthIsTheSdks(t *testing.T) {
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(login, "urnet::passwordLongEnough(password);") || strings.Contains(login, "kMinPasswordLength") {
		t.Error("LoginPage.cpp does not check the sign-up password with urnet::passwordLongEnough")
	}
	conversion := stripComments(readAppSource(t, "GuestConversion.h"))
	if strings.Contains(conversion, "password.size()") || !strings.Contains(conversion, "bool passwordLongEnough") {
		t.Error("GuestConversion.h still counts the password's bytes")
	}
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	if got := strings.Count(sheets, "urnet::passwordLongEnough(Narrow("); got != 4 {
		t.Errorf("SettingsSheets.cpp hands the guest conversion the sdk's verdict %d times, want 4", got)
	}
}
