// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The login's email or phone field reads the sdk's one rule on every app,
// urnet::classifyUserAuth (owner, 2026-12-08: "Fix now, through the SDK").
// The app kept its own, LooksLikeUserAuth: any text with an "@" (3 characters
// or more), or 7 ASCII digits anywhere. So it sent "(555) 123-4567" to
// /auth/login as typed, where Android and Apple say to check the phone
// number's format, and it enabled Get started for "abc", which then did
// nothing.
//
// LoginPage is WinUI and builds only in the nightly, so these read the source,
// with its comments blanked.

func userAuthFieldLoginPage(t *testing.T) string {
	t.Helper()
	return stripComments(readAppSource(t, "LoginPage.cpp"))
}

// The app's own rule is gone.
func TestUserAuthFieldNoAppRule(t *testing.T) {
	for _, name := range []string{"PageContext.h", "PageContext.cpp", "LoginPage.cpp"} {
		code := stripComments(readAppSource(t, name))
		if strings.Contains(code, "LooksLikeUserAuth") {
			t.Errorf("%s still has LooksLikeUserAuth", name)
		}
		if strings.Contains(code, "find('@')") {
			t.Errorf("%s still reads the field by its \"@\"", name)
		}
	}
}

// Get started is enabled by the sdk's canContinue, so "abc" leaves it
// disabled.
func TestUserAuthFieldGetStartedEnabled(t *testing.T) {
	body := functionBody(userAuthFieldLoginPage(t), "void LoginPage::UpdateGetStartedEnabled()")
	if body == "" {
		t.Fatal("LoginPage.cpp has no UpdateGetStartedEnabled")
	}
	for _, want := range []string{
		"urnet::classifyUserAuth(value)",
		"classification && classification->can_continue &&",
		"!discoveringLogin_",
	} {
		if !strings.Contains(body, want) {
			t.Errorf("UpdateGetStartedEnabled has no %q", want)
		}
	}
	if strings.Contains(body, "!value.empty()") {
		t.Errorf("UpdateGetStartedEnabled still enables Get started for any text")
	}
}

// Get started sends only what the sdk says the login sends, and shows the
// phone format message for a phone number in another format, before any
// request.
func TestUserAuthFieldGetStartedSends(t *testing.T) {
	body := functionBody(userAuthFieldLoginPage(t), "void LoginPage::OnGetStarted(")
	if body == "" {
		t.Fatal("LoginPage.cpp has no OnGetStarted")
	}
	order := []string{
		"const auto classification = urnet::classifyUserAuth(userAuth);",
		"if (discoveringLogin_ || !classification || !classification->can_continue) return;",
		"if (classification->continue_shows_phone_format) {",
		`SetInitialLoginError(Loc("user_auth_phone_format"));`,
		"return;",
		"Sdk().StartLogin(userAuth,",
	}
	at := 0
	for _, want := range order {
		next := strings.Index(body[at:], want)
		if next < 0 {
			t.Fatalf("OnGetStarted has no %q after the previous step", want)
		}
		at += next + len(want)
	}
}

// "You've got mail" or "Check your phone" reads the same rule.
func TestUserAuthFieldVerifyHeading(t *testing.T) {
	body := functionBody(userAuthFieldLoginPage(t), "void LoginPage::EnterVerifyStep(")
	if body == "" {
		t.Fatal("LoginPage.cpp has no EnterVerifyStep")
	}
	if !strings.Contains(body, "classification && classification->kind == urnet::UserAuthKindEmail") {
		t.Errorf("EnterVerifyStep does not read urnet::classifyUserAuth for the heading")
	}
}
