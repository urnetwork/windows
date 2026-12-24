// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the verify send notice spec (App/VerifySendNotice.h): a
// verification code the server reports it did not send (send failed, rate
// limited) must not read "code sent".
func TestVerifySendNotice(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("verify send notice tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "verify-send-notice-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "verify-send-notice-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build verify send notice tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("verify send notice: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The app carries the server's send error into the verify step: sign in and
// create read verification_required.send_error, the resend asks for
// result_errors and reads result.error, and the en resources carry the keys.
func TestVerifySendNoticeWiring(t *testing.T) {
	root := RepositoryRoot(t)
	app := filepath.Join(root, "app", "src", "App")
	read := func(name string) string {
		source, err := os.ReadFile(filepath.Join(app, name))
		if err != nil {
			t.Fatal(err)
		}
		return string(source)
	}
	sdkHost := read("SdkHost.cpp")
	if n := strings.Count(sdkHost, "VerifySendNoticeOf(result->verification_required->send_error)"); n != 2 {
		t.Errorf("SdkHost.cpp: send_error is read for %d of the 2 verification results (login with password, network create)", n)
	}
	for _, want := range []string{"args.result_errors = true;", "VerifySendNoticeOf(result->error)"} {
		if !strings.Contains(sdkHost, want) {
			t.Errorf("SdkHost.cpp: missing %s", want)
		}
	}
	loginPage := read("LoginPage.cpp")
	if n := strings.Count(loginPage, "ShowVerifySendError(r.verify_send)"); n != 3 {
		t.Errorf("LoginPage.cpp: the send error is shown after %d of the 3 verify routes (sign in, create, the create's resend)", n)
	}
	if !strings.Contains(loginPage, "ShowVerifySendError(notice)") {
		t.Error("LoginPage.cpp: the resend does not show the send error")
	}
	resources := read(filepath.Join("Strings", "en", "Resources.resw"))
	for _, want := range []string{
		`name="error_sending_verification_code"`,
		`name="verify_code_rate_limited.one"`,
		`name="verify_code_rate_limited.other"`,
	} {
		if !strings.Contains(resources, want) {
			t.Errorf("en Resources.resw: missing %s", want)
		}
	}
}

// A password reset link the server did not send must not read "sent": the
// reset asks for result_errors and reads result.error (it used to treat any
// answer as sent), both reset surfaces show the notice, a rate limit keeps
// Resend / Send off until its retry time, and the en resources carry the keys.
func TestPasswordResetSendNoticeWiring(t *testing.T) {
	root := RepositoryRoot(t)
	app := filepath.Join(root, "app", "src", "App")
	read := func(name string) string {
		source, err := os.ReadFile(filepath.Join(app, name))
		if err != nil {
			t.Fatal(err)
		}
		return string(source)
	}
	sdkHost := read("SdkHost.cpp")
	start := strings.Index(sdkHost, "void SdkHost::SendPasswordResetLink(")
	if start < 0 {
		t.Fatal("SdkHost.cpp: no SendPasswordResetLink")
	}
	reset := sdkHost[start:]
	if end := strings.Index(reset[1:], "\nvoid SdkHost::"); end >= 0 {
		reset = reset[:end+1]
	}
	for _, want := range []string{"args.result_errors = true;", "VerifySendNoticeOf(result->error)"} {
		if !strings.Contains(reset, want) {
			t.Errorf("SdkHost::SendPasswordResetLink: missing %s", want)
		}
	}
	loginPage := read("LoginPage.cpp")
	for _, want := range []string{
		"ShowPasswordResetError(notice)",
		"PasswordResetNoticeKey(notice)",
		"verifyRateLimit_.Start(notice",
		"resetRateLimit_.Start(notice",
		"RefreshRateLimits()",
	} {
		if !strings.Contains(loginPage, want) {
			t.Errorf("LoginPage.cpp: missing %s", want)
		}
	}
	accountPage := read("AccountPage.cpp")
	if strings.Contains(accountPage, "api().authPasswordReset(") {
		t.Error("AccountPage.cpp: sends the reset itself and ignores result.error")
	}
	for _, want := range []string{"SendPasswordResetLink(", "PasswordResetNoticeKey(notice)", "resetRateLimit_.Start(notice"} {
		if !strings.Contains(accountPage, want) {
			t.Errorf("AccountPage.cpp: missing %s", want)
		}
	}
	resources := read(filepath.Join("Strings", "en", "Resources.resw"))
	for _, want := range []string{
		`name="error_sending_password_reset_link"`,
		`name="reset_link_rate_limited.one"`,
		`name="reset_link_rate_limited.other"`,
	} {
		if !strings.Contains(resources, want) {
			t.Errorf("en Resources.resw: missing %s", want)
		}
	}
}

// The negative control: a header that words a code send whose outcome is
// unknown as a plain failure, inviting a resend that voids nothing but
// mails the code again, is caught.
func TestVerifySendNoticeCatchesAnUnknownSendWordedAsFailed(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "verify-send-notice-tests.cpp", "VerifySendNotice.h", func(source string) string {
		return replaceApiOnce(t, "VerifySendNotice.h", source,
			`if (apierror::MayHaveTakenEffect(notice.failureKind)) return "verify_send_outcome_unknown";`,
			`if (apierror::MayHaveTakenEffect(notice.failureKind)) return "something_went_wrong";`)
	}, "FAIL [a code send whose outcome is unknown: couldn't confirm]")
}

// SdkHost reads a send's kind in its callback, never its text.
func TestVerifySendNoticeReadsTheKindInTheCallback(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, signature := range []string{"void SdkHost::ResendVerifyCode(", "void SdkHost::SendPasswordResetLink("} {
		body := functionBody(host, signature)
		if !strings.Contains(body, "VerifySendNoticeForFailure(apierror::FailureOf(err))") {
			t.Errorf("%s does not word a failed call by the sdk's kind", signature)
		}
		if strings.Contains(body, "VerifySendNoticeFor(true,") {
			t.Errorf("%s still answers a failed call with a bare failure", signature)
		}
	}
}
