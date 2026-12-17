// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Resend stays off for the sdk's hold after a code was sent again, the same on
// every app (owner 2026-12-08): urnet::defaultVerifyResendSettings, 15 s.
// Android held it 30 s; this app kept its own 15 s.
func TestResendHoldIsTheSdks(t *testing.T) {
	login := stripComments(readAppSource(t, "LoginPage.cpp"))
	if !strings.Contains(login, "const auto resend = urnet::defaultVerifyResendSettings();") ||
		!strings.Contains(login, "std::chrono::milliseconds(resend ? resend->resend_hold_millis : 0)") {
		t.Error("LoginPage.cpp does not hold Resend for the sdk's time")
	}
	if strings.Contains(login, "resendCooldownTimer_.Interval(std::chrono::seconds(15));") {
		t.Error("LoginPage.cpp still holds Resend its own 15 s")
	}
}
