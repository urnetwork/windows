// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Compile the production registration, logout and UI delivery bodies against
// controllable local fakes. Hooks force the precise lifecycle changes that a
// pure SignOutRun model missed: admission before logout, late error callbacks,
// an outstanding local-state delete, and a publication delayed behind logout.
func signOutRegistrationProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	return signOutRegistrationProgramWithUi(t, mutate, nil)
}

func signOutRegistrationProgramWithUi(t *testing.T, mutate, mutateUi func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("registration/logout tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	dir := t.TempDir()
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	if mutate != nil {
		before := host
		host = mutate(host)
		if host == before {
			t.Fatal("negative control did not change the production SdkHost.cpp")
		}
	}
	// These helpers are now part of the real tail/registration dependency graph.
	// Keep the production wait declaration rather than copying its value.
	const waitPrefix = "constexpr std::chrono::milliseconds kServerSignOutWait{"
	if strings.Count(host, waitPrefix) != 1 {
		t.Fatal("SdkHost.cpp no longer has exactly one server sign-out wait declaration")
	}
	waitStart := strings.Index(host, waitPrefix)
	waitEnd := strings.Index(host[waitStart:], ";")
	if waitEnd < 0 {
		t.Fatal("SdkHost.cpp server sign-out wait declaration has no terminator")
	}
	bodies := []string{host[waitStart : waitStart+waitEnd+1]}
	for _, signature := range []string{
		// the sign-in results' words, by the sdk's rule (SignInErrorText)
		"AuthResult SignInCallFailed(",
		"AuthResult SignInRefused(",
		"std::string RelayErrorOf(",
		"void SdkHost::BeginAccountSignIn(",
		"void SdkHost::KeepAccountSignIn(",
		"void SdkHost::RegisterNetworkClient(",
		"void SdkHost::NoteSignIn(",
		"std::string SdkHost::LastSignInNetworkId(",
		"std::string SdkHost::SignedInNetworkId(",
		"void SdkHost::ServerSignOutLocked(",
		"void SdkHost::RemoveAbandonedClientLocked(",
		"void SdkHost::Logout(",
		"void SdkHost::SignOutTail(",
		"void SdkHost::SignOutTailLocked(",
		"void SdkHost::SetAuthState(",
		"bool SdkHost::SetRegistrationAuthState(",
		"bool SdkHost::ContinueAuthAttempt(",
		"void SdkHost::LoginWithPassword(",
		"void SdkHost::LoginWithCode(",
		"void SdkHost::LoginWithSeedphrase(",
		"void SdkHost::VerifyCode(",
		"void SdkHost::StartLogin(",
		"void SdkHost::SubmitCreateNetwork(",
		"void SdkHost::SendNetworkCreate(",
		"void SdkHost::ResendCreateNetwork(",
		"void SdkHost::RetryRegistration(",
		"void SdkHost::CreateNetwork(",
		"void SdkHost::CreateInstantAccount(",
		"void SdkHost::ConfirmInstantAccount(",
		"void SdkHost::AuthLoginWithSso(",
		"void SdkHost::AuthLoginWithWallet(",
		"void SdkHost::HandleBrowserSignInReturn(",
		"std::string SdkHost::SignInRefusalWords(",
	} {
		bodies = append(bodies, DefinitionBody(t, "SdkHost.cpp", host, signature))
	}
	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	if mutateUi != nil {
		before := controller
		controller = mutateUi(controller)
		if controller == before {
			t.Fatal("negative control did not change the production AppController.cpp")
		}
	}
	for _, handler := range []struct{ prefix, method string }{
		{"sdk_.SetAuthStateHandler(", "WireAuth"},
		{"sdk_.SetSignOutProgressHandler(", "WireProgress"},
	} {
		start := strings.Index(controller, handler.prefix)
		if start < 0 {
			t.Fatalf("AppController no longer installs %s", handler.prefix)
		}
		end := strings.Index(controller[start:], "\n  });")
		if end < 0 {
			t.Fatalf("AppController's %s has no closing registration", handler.prefix)
		}
		bodies = append(bodies, "void AppController::"+handler.method+"() {\n"+
			controller[start:start+end+len("\n  });")]+"\n}")
	}
	if err := os.WriteFile(filepath.Join(dir, "sign-out-registration-source.inc"), []byte(strings.Join(bodies, "\n")), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(dir, "sign-out-registration-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread",
		"-I"+dir, "-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sign-out-registration-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("compile production registration/logout methods: %v\n%s", err, output)
	}
	return program
}

func TestSignOutRegistrationUsesTheOwningGeneration(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("production registration/logout methods: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A refused single sign-on shows the server's words, and the app's own line
// only when there are none (owner 2026-12-06, Question 90): the production
// browser return, authLogin and sign-up bodies over the sdk's rule
// (SignInRefusalText, BrowserSignInRefusalText). X's refusal of an account
// without a confirmed email showed "Error signing in with X", and a refusal by
// code showed the code.
func TestSignInRefusalShowsTheServersWords(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, nil)
	if output, err := exec.Command(program, "sign-in-refusal").CombinedOutput(); err != nil {
		t.Fatalf("a refused sign-in's words: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The negative controls: a refusal shown as the server sent it, a bare code
// included, and a refused browser return shown as the provider's line in place
// of the server's words, are both caught.
func TestSignInRefusalRejectsTheMessageAsSent(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"std::string words = urnet::signInRefusalText(message);",
		"std::string words = message;",
		"authLogin refused X's token with a code: X's own line")
}

func TestSignInRefusalRejectsTheProviderLineOverTheServersWords(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"refusal = urnet::browserSignInRefusalText(e.what());",
		"(void)refusal;",
		"X's return refused for no confirmed email: the server's words")
}

// A failed sign-in hands its screen and the auth state relay the sdk's words
// (SignInErrorText, owner 2026-12-08): the server's for a refusal, none for a
// refusal by code or a call that failed, through the production password,
// code, verify and recovery phrase bodies. They handed both the call's error
// as Go wrote it ("Post ...: dial tcp ...", "400 Bad Request:
// invalid_request") and a bare code as it came.
func TestSignInErrorWordsAreTheSdks(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, nil)
	if output, err := exec.Command(program, "sign-in-error-words").CombinedOutput(); err != nil {
		t.Fatalf("a failed sign-in's words: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The negative controls: the raw error relayed, and a refusal's words dropped,
// are both caught.
func TestSignInErrorWordsRejectTheRawErrorRelayed(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"return sessionlimit::SignInRefusalKey(r.error) ? r.error : r.refusalText;",
		"return r.error;",
		"a password sign-in offline shows the screen's own line: the relay's words")
}

func TestSignInErrorWordsRejectARefusalWithoutItsWords(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"r.refusalText = urnet::signInErrorText(std::string(), error);",
		"(void)error;",
		"a wrong password shows the server's words: the screen's words")
}

// The old catch logged the storage exception and continued with a successful
// sign-in. Removing only the error assignment must reproduce that failure.
func TestSignOutRegistrationRejectsFailedCredentialStorage(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, func(source string) string {
		old := `persistenceError = "could not store the device credentials";`
		if strings.Count(source, old) != 1 {
			t.Fatalf("SdkHost.cpp no longer has exactly one %q; update this control", old)
		}
		return strings.Replace(source, old, "(void)e;", 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "failed credential storage never publishes LoggedIn") {
		t.Fatalf("ignored credential write failure was not detected: %v\n%s", err, output)
	}
}

func requireSignOutRegistrationFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := signOutRegistrationProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("SdkHost.cpp no longer has exactly one %q; update this control", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control did not reach the expected runtime assertion %q: %v\n%s", want, err, output)
	}
}

func TestSignOutRegistrationRejectsAnAuthResponseThatBorrowsTheNextEpoch(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"const std::uint64_t signOutEpoch = authEpoch;",
		"(void)authEpoch; const std::uint64_t signOutEpoch = signOutRun_.Epoch();",
		"passes its original epoch through registration, even after its earlier check passed")
}

// A sign-in noted only once it went through left the asking network's new
// recovery phrase to the person whose own sign-in had just failed.
func TestSignOutRegistrationRejectsASignInThatIsNotNoted(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"if (signOutRun_.Epoch() == authEpoch) NoteSignIn(byJwt);",
		"",
		"nor on the sign-in page after that sign-in failed")
}

func TestSignOutRegistrationRejectsAnOutstandingCredentialDelete(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"if (localState_) localState_->logout();",
		"if (asyncLocalState_) asyncLocalState_->logout([](bool) {});",
		"draining the old account's writes cannot erase the released sign-in")
}

func TestSignOutRegistrationRejectsDeferredReleaseUnderANewerEpoch(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"RegisterNetworkClient(next->byJwt, std::move(next->done), next->epoch);",
		"RegisterNetworkClient(next->byJwt, std::move(next->done), signOutRun_.Epoch());",
		"a second logout invalidates an already released deferred registration")
}

func TestSignOutRegistrationRejectsAnAuthResponseWithoutItsOriginalGuard(t *testing.T) {
	t.Parallel()
	requireSignOutRegistrationFailure(t,
		"if (AuthEventIsCurrent(epoch)) return true;",
		"const bool current = AuthEventIsCurrent(epoch); (void)current; if (true) return true;",
		"answers the old caller exactly once as cancelled")
}

func TestSignOutRegistrationRejectsQueuedProgressFromAnOlderTail(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgramWithUi(t, nil, func(source string) string {
		old := "sdk_.SetSignOutProgressHandler([this](bool) {\n    OnUi([this] {"
		if strings.Count(source, old) != 1 {
			t.Fatal("AppController's sign-out progress handler changed; update this control")
		}
		start := strings.Index(source, old)
		end := strings.Index(source[start:], "\n  });")
		if end < 0 {
			t.Fatal("AppController's sign-out progress handler has no closing registration")
		}
		end += start + len("\n  });")
		handler := source[start:end]
		if strings.Count(handler, "self->SetSigningOut(sdk_.SigningOut());") != 1 {
			t.Fatal("AppController's sign-out progress render changed; update this control")
		}
		handler = strings.Replace(handler, old,
			"sdk_.SetSignOutProgressHandler([this](bool signingOut) {\n    OnUi([this, signingOut] {", 1)
		handler = strings.Replace(handler, "self->SetSigningOut(sdk_.SigningOut());", "self->SetSigningOut(signingOut);", 1)
		return source[:start] + handler + source[end:]
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), "an old false sign-out progress event cannot hide a second logout still running") {
		t.Fatalf("stale sign-out progress did not reach its runtime assertion: %v\n%s", err, output)
	}
}

// Both server cleanup dependencies execute their extracted production bodies.
// Immediate local callbacks expose call ordering without sleeping or networking.
func TestSignOutRegistrationKeepsServerCleanupBeforeCredentialDisposal(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, nil)
	if output, err := exec.Command(program, "server-cleanup").CombinedOutput(); err != nil {
		t.Fatalf("production server cleanup ordering: %v\n%s", err, output)
	} else if !strings.Contains(string(output), "server-cleanup dependency checks passed") {
		t.Fatalf("server cleanup control did not run: %s", output)
	}
}

func TestSignOutRegistrationRemovesTheAbandonedResultClient(t *testing.T) {
	t.Parallel()
	program := signOutRegistrationProgram(t, nil)
	if output, err := exec.Command(program, "abandoned-client").CombinedOutput(); err != nil {
		t.Fatalf("production abandoned-client cleanup: %v\n%s", err, output)
	} else if !strings.Contains(string(output), "abandoned-client dependency checks passed") {
		t.Fatalf("abandoned-client control did not run: %s", output)
	}
}

// The ui's reads of the stored sign-in answer from what a read published
// (stored_sign_in_reads_test.go), so a sign-in and a sign-out's tail each read
// it after their write and before their auth push. A registration or a tail
// that no longer reads it is caught at its runtime assertion.
func TestSignOutRegistrationReadsTheStoredSignInBeforeTheUiIsTold(t *testing.T) {
	t.Parallel()
	for _, control := range []struct {
		name, after, want string
	}{
		{"the registration", `persistenceError = "could not store the device credentials";\s*\}\s*`,
			"a sign-in reads the stored sign-in once its credentials are stored"},
		{"the sign-out tail", `if \(localState_\) localState_->logout\(\);\s*`,
			"a sign-out's tail reads the stored sign-in once its wipe is stored"},
	} {
		read := regexp.MustCompile("(" + control.after + `)ReadStoredSignIn\(\);`)
		program := signOutRegistrationProgram(t, func(source string) string {
			if count := len(read.FindAllStringIndex(source, -1)); count != 1 {
				t.Fatalf("SdkHost.cpp has %d reads of the stored sign-in after %s's write; update this control",
					count, control.name)
			}
			return read.ReplaceAllString(source, "$1")
		})
		output, err := exec.Command(program).CombinedOutput()
		if err == nil || !strings.Contains(string(output), control.want) {
			t.Errorf("%s without its read of the stored sign-in was not caught: %v\n%s", control.name, err, output)
		}
	}
}
