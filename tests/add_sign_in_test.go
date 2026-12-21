// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Settings' "Add sign-in method" sheet offered only an email or phone, while
// ur.io and the other apps offer Apple, Google, a Solana or Bittensor wallet,
// and an email or phone. The option set, the single sign-on stack that gates
// the providers (Google, Apple, Microsoft, X; App/SsoStack.h) and the add flow
// are App/AddSignIn.h, compiled and run here (app/tools/add-sign-in-tests.cpp).
func TestAddSignInOptionsAndFlow(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("add sign-in tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	spec := filepath.Join(root, "app", "tools", "add-sign-in-tests.cpp")
	if _, err := os.Stat(spec); err != nil {
		t.Fatalf("the add sign-in spec is missing: %v", err)
	}
	program := filepath.Join(t.TempDir(), "add-sign-in-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"), spec, "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build add sign-in tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("add sign-in: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The negative control: a sheet that shows addAuth's refusal as the server
// sent it, a bare code included, is caught (owner 2026-12-06, Question 90: the
// server's words, else the generic line).
func TestAddSignInRefusalRejectsTheMessageAsSent(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("add sign-in tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	header, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "AddSignIn.h"))
	if err != nil {
		t.Fatal(err)
	}
	const fixed = "Fail(session_.RefusalText(error));"
	if strings.Count(string(header), fixed) != 1 {
		t.Fatalf("AddSignIn.h no longer has exactly one %q; update this control", fixed)
	}
	dir := t.TempDir()
	mutated := strings.Replace(string(header), fixed, "Fail(error);", 1)
	if err := os.WriteFile(filepath.Join(dir, "AddSignIn.h"), []byte(mutated), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "add-sign-in-tests")
	// -iquote: the spec's quoted include finds the mutated header ahead of the app's -I
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-iquote", dir,
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "add-sign-in-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the control: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "FAIL addAuth refused X with a code: the generic line") {
		t.Fatalf("a refusal shown as sent was not caught: %v\n%s", err, output)
	}
}

// The sheet lists the shared option set, its providers the ones the sign-on
// stack lists for the api's answer (asked as the sheet opens), each on the
// sign-in screen's single sign-on button, and its provider and wallet legs go
// through the add flow.
func TestAddAuthSheetOffersEveryMethod(t *testing.T) {
	sheets := stripLineComments(ReadAppSource(t, "SettingsSheets.cpp"))
	build := functionBody(sheets, "void AddAuthSheet::Build(XamlRoot const& root)")
	for _, want := range []string{
		"self->SelectMethod(self->methods_[index]);",
		"for (sso::Provider provider : sso::kProviders)",
		"kit::SsoButton button(provider);",
		"add_sign_in::kWalletChains[c]",
		"bittensor::kChooserWallets[i]",
		"std::make_unique<add_sign_in::AddSignInFlow>(*addSession_)",
		"self->add_->StartProvider(self->method_)",
		"RenderMethods();",
	} {
		if !strings.Contains(build, want) {
			t.Errorf("AddAuthSheet::Build: missing %s", want)
		}
	}
	if strings.Contains(build, `Lookup(L"UrPrimaryButtonStyle")`) {
		t.Error("AddAuthSheet::Build: a provider's button has its own look again; it is the sign-in screen's SsoButton")
	}
	methods := functionBody(sheets, "void AddAuthSheet::RenderMethods()")
	for _, want := range []string{
		"add_sign_in::SheetMethods(SdkHost::SignInStack())",
		"method_ = add_sign_in::kDefaultMethod;",
	} {
		if !strings.Contains(methods, want) {
			t.Errorf("AddAuthSheet::RenderMethods: missing %s", want)
		}
	}
	if !strings.Contains(functionBody(sheets, "void AddAuthSheet::StartWallet("), "add_->StartWallet(chain, walletId)") {
		t.Error("AddAuthSheet::StartWallet: the wallet leg does not go through the add flow")
	}
	// the credential is posted to addAuth and nothing else
	session := functionBody(sheets, "class SdkAddSignInSession")
	for _, want := range []string{
		"sdk_.SsoTokenForAdd(",
		"sdk_.SignSolanaForAdd(",
		"sdk_.SignBittensorForAdd(",
		"sdk_.api().addAuth(",
		"sdk_.CancelAddSignIn()",
	} {
		if !strings.Contains(session, want) {
			t.Errorf("SdkAddSignInSession: missing %s", want)
		}
	}
	for _, unwanted := range []string{"authLogin", "SignInWith", "RefreshJwt", "Logout", "VerifyCode", "SetAuthState"} {
		if strings.Contains(session, unwanted) {
			t.Errorf("SdkAddSignInSession: adding a method must not sign in or move the session (%s)", unwanted)
		}
	}
}

// An add-owned Google / Apple return goes to addAuth and never to authLogin,
// and the add paths never move the auth state or touch the pending sign-in.
func TestAddSignInNeverSignsIn(t *testing.T) {
	host := stripLineComments(ReadAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(host, "switch (add_sign_in::RouteSsoReturn(attempt.purpose))") {
		t.Error("SdkHost.cpp: the sso return is not routed by who started the attempt")
	}
	add := functionBody(host, "void SdkHost::SsoTokenForAdd(")
	if !strings.Contains(add, "OpenSsoAttempt(provider, add_sign_in::SsoPurpose::Add)") {
		t.Error("SdkHost::SsoTokenForAdd: the attempt is not owned by the add sheet")
	}
	if !strings.Contains(functionBody(host, "void SdkHost::SignInWithSso("), "OpenSsoAttempt(provider, add_sign_in::SsoPurpose::SignIn)") {
		t.Error("SdkHost::SignInWithSso: the login attempt is not marked as a sign-in")
	}
	if !strings.Contains(functionBody(host, "void SdkHost::SignBittensorForAdd("), "bittensor::kPurposeAdd") {
		t.Error("SdkHost::SignBittensorForAdd: the proof is not under the add purpose")
	}
	for _, name := range []string{
		"void SdkHost::SsoTokenForAdd(",
		"void SdkHost::SignSolanaForAdd(",
		"void SdkHost::SignBittensorForAdd(",
		"void SdkHost::CancelAddSignIn(",
	} {
		body := functionBody(host, name)
		if body == "" {
			t.Errorf("SdkHost.cpp: %s is missing", name)
			continue
		}
		for _, unwanted := range []string{
			"SetAuthState", "AuthLoginWithSso", "AuthLoginWithWallet", "RegisterNetworkClient",
			"walletAuthDone_", "pendingAuthJwt_", "pendingWalletAuth_",
		} {
			if strings.Contains(body, unwanted) {
				t.Errorf("%s: adding a method must not sign in or move the session (%s)", name, unwanted)
			}
		}
	}
	// a superseded or failed add attempt is answered, not left busy
	if !strings.Contains(functionBody(host, "uint64_t SdkHost::CancelPendingWalletFlows("), "std::exchange(ssoAddDone_, nullptr)") {
		t.Error("SdkHost::CancelPendingWalletFlows: an add attempt is not answered when superseded")
	}
}

// A Solana wallet being added asks for its challenge under the add purpose
// (the sdk's BittensorWalletPurposeAdd, as the Bittensor add does): the server
// issues an add challenge only to the network whose credential asks, and
// add-auth takes no other, so a sign-in challenge is refused there. A sign-in
// and a network creation still ask for a sign-in challenge.
func TestSolanaAddAsksForTheAddChallenge(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	if !strings.Contains(functionBody(host, "void SdkHost::RequestWalletChallenge("), "args.purpose = purpose;") {
		t.Error("SdkHost::RequestWalletChallenge does not send the purpose")
	}
	// each call's arguments up to its callback's capture list, less the definition
	calls := func(source string) []string {
		var out []string
		for rest := source; ; {
			at := strings.Index(rest, "RequestWalletChallenge(")
			if at < 0 {
				return out
			}
			definition := strings.HasSuffix(rest[:at], "SdkHost::")
			rest = rest[at+len("RequestWalletChallenge("):]
			if definition {
				continue
			}
			args := rest
			if end := strings.Index(args, "["); end >= 0 {
				args = args[:end]
			}
			out = append(out, args)
		}
	}
	add := calls(functionBody(host, "void SdkHost::SignSolanaForAdd("))
	if len(add) != 1 || !strings.Contains(add[0], "bittensor::kPurposeAdd") {
		t.Error("SdkHost::SignSolanaForAdd does not ask for the add challenge")
	}
	all := calls(host)
	adds := 0
	for _, args := range all {
		if strings.Contains(args, "kPurposeAdd") {
			adds++
		}
	}
	if len(all) < 3 || adds != 1 {
		t.Errorf("SdkHost.cpp: %d of %d wallet challenges ask for the add purpose; only adding a sign-in may", adds, len(all))
	}
}
