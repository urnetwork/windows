// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The "Signed in" notification shows only after a real sign-in (owner,
// 2026-12-04). It showed at every start of the app with a stored sign-in, at
// every Windows login. Every sign-in reports signing in first, and a refused one
// that the device list lets through again comes from the refusal's error; the
// stored sign-in a start reports, and a server switch into one, come from
// neither. Read with every comment blanked.
func TestSignedInNoticeOnlyAfterARealSignIn(t *testing.T) {
	app := appControllerSource(t)
	auth := definitionBody(t, "AppController.cpp", app,
		"void AppController::OnAuthState(AuthState state, const std::string& error) {")
	quitRequireSequence(t, "AppController::OnAuthState", auth,
		regexp.QuoteMeta("const AuthState previous = authState_;"),
		regexp.QuoteMeta("authState_ = state;"),
		regexp.QuoteMeta("if (state == AuthState::LoggedIn &&"),
		regexp.QuoteMeta("(previous == AuthState::Authenticating || previous == AuthState::Error)) {"),
		regexp.QuoteMeta(`tray_.ShowBalloon(Localized("app_name"), Localized("signed_in"));`))
	if n := strings.Count(app, `Localized("signed_in")`); n != 1 {
		t.Errorf(`AppController.cpp shows "Signed in" in %d places, want 1`, n)
	}

	// what the rule rests on: a start reports the stored sign-in as LoggedIn
	// alone, and each sign-in reports Authenticating before it registers
	host := sdkHostSource(t)
	initialize := definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::Initialize(")
	if !strings.Contains(initialize, "SetAuthState(AuthState::LoggedIn);") ||
		strings.Contains(initialize, "AuthState::Authenticating") {
		t.Error("SdkHost::Initialize no longer reports the stored sign-in as LoggedIn alone")
	}
	register := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::RegisterNetworkClient(")
	provideRequire(t, "SdkHost::RegisterNetworkClient", register,
		"SetRegistrationAuthState(signOutEpoch, r.ok ? AuthState::LoggedIn : AuthState::Error,")
	// nine since the browser approval's confirm went with the approval (owner, 2026-12-09)
	if n := strings.Count(host, "SetRegistrationAuthState(authEpoch, AuthState::Authenticating);"); n < 9 {
		t.Errorf("SdkHost.cpp reports signing in %d times, want every sign-in path (9 or more)", n)
	}
}
