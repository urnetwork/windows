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

// How the app reads a failed api call (App/ApiErrorKind.h): only by the sdk's
// kind, which a callback reads from its own err as it runs (ApiErrorKindSdk.h,
// apierror::FailureOf), never by the call's text (owner 2026-12-14). The spec
// runs here with a negative control; the kinds have one copy in the app; and
// every keyed call site listed below classifies its failure and puts no call
// text on screen.

// Compile `spec` (app/tools) with the App headers, a copy of `header`
// rewritten by `mutate` searched first when mutate is set.
func apiSpecProgram(t *testing.T, spec, header string, mutate func(string) string, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the api error outcome specs require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror"}
	if mutate != nil {
		source := readAppSource(t, header)
		content := mutate(source)
		if content == source {
			t.Fatalf("negative control did not change the production %s", header)
		}
		if err := os.WriteFile(filepath.Join(includeDir, header), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
		// An app header that includes the mutated one looks in its own
		// directory first: a copy of it beside the mutated header includes
		// that, rather than the production one a second time.
		appDir := filepath.Join(root, "app", "src", "App")
		entries, err := os.ReadDir(appDir)
		if err != nil {
			t.Fatal(err)
		}
		for _, entry := range entries {
			if filepath.Ext(entry.Name()) != ".h" || entry.Name() == header {
				continue
			}
			including, err := os.ReadFile(filepath.Join(appDir, entry.Name()))
			if err != nil {
				t.Fatal(err)
			}
			if strings.Contains(string(including), `#include "`+header+`"`) {
				if err := os.WriteFile(filepath.Join(includeDir, entry.Name()), including, 0600); err != nil {
					t.Fatal(err)
				}
			}
		}
		// -iquote: the spec's quoted include finds the mutated header ahead of the app's -I
		args = append(args, "-iquote", includeDir)
	}
	program := filepath.Join(includeDir, strings.TrimSuffix(spec, ".cpp"))
	args = append(args, extra...)
	args = append(args, "-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", spec), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", spec, err, output)
	}
	return program
}

// Run a spec and require that it passes.
func requireApiSpecPasses(t *testing.T, spec string) {
	t.Helper()
	program := apiSpecProgram(t, spec, "", nil)
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("%s: %v\n%s", spec, err, output)
	}
	t.Logf("%s", output)
}

// Run a spec against a rewritten copy of `header` and require that it fails,
// naming each of wants.
func requireApiSpecFailure(t *testing.T, spec, header string, mutate func(string) string, wants ...string) {
	t.Helper()
	program := apiSpecProgram(t, spec, header, mutate)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil {
		t.Fatalf("negative control was not detected:\n%s", output)
	}
	for _, want := range wants {
		if !strings.Contains(string(output), want) {
			t.Errorf("negative control did not fail %q:\n%s", want, output)
		}
	}
}

// `source` with its one `old` replaced; the control fails when `header` no
// longer has exactly one.
func replaceApiOnce(t *testing.T, header, source, old, replacement string) string {
	t.Helper()
	if strings.Count(source, old) != 1 {
		t.Fatalf("%s no longer has exactly one %q; update this control", header, old)
	}
	return strings.Replace(source, old, replacement, 1)
}

func TestApiErrorKindReactionsAndGate(t *testing.T) {
	requireApiSpecPasses(t, "api-error-kind-tests.cpp")
}

// The negative control: a header that treats in_progress as a plain failure,
// which would invite a new attempt while the first copy still runs, is caught.
func TestApiErrorKindCatchesInProgressAsAFailure(t *testing.T) {
	requireApiSpecFailure(t, "api-error-kind-tests.cpp", "ApiErrorKind.h", func(source string) string {
		return replaceApiOnce(t, "ApiErrorKind.h", source,
			"if (kind == kInProgress) return Reaction::WaitThenRecheck;",
			"if (kind == kInProgress) return Reaction::Failed;")
	}, "FAIL in_progress: wait, then re-check")
}

// A gate that forgets the server's Retry-After is caught.
func TestApiErrorKindCatchesAGateThatIgnoresRetryAfter(t *testing.T) {
	requireApiSpecFailure(t, "api-error-kind-tests.cpp", "ApiErrorKind.h", func(source string) string {
		return replaceApiOnce(t, "ApiErrorKind.h", source,
			"      waitMillis = settings_.retryShortlyFloorMillis;\n      if (failure.retryAfterMillis > waitMillis) waitMillis = failure.retryAfterMillis;",
			"      waitMillis = settings_.retryShortlyFloorMillis;")
	}, "FAIL retry_shortly with 1500 ms: closed at +1499 ms")
}

// The kinds' literals, which a mirror of the sdk's could let drift apart
// unseen: ApiErrorKind.h's definitions are the app's one copy. "failed" is an
// ordinary word in other codes, so it is held by ApiErrorKindSdk.h's
// static_assert alone.
var apiErrorKindDefinition = regexp.MustCompile(
	`inline constexpr const char\* (kOutcomeUnknown|kInProgress|kNotSent|kRetryShortly) = ("[^"]*");`)

// Another code of the sdk's that is spelled like a kind, by the file that names it,
// each with how often and what it is.
var apiErrorKindNamesakes = map[string]struct {
	literal string
	count   int
}{
	// a message's state in the Outbox (urnet::SidecarMailOutboxNotSent)
	filepath.Join("app", "src", "App", "Sidecar", "Areas", "Burner", "BurnerRules.h"): {`"not_sent"`, 1},
}

func TestApiErrorKindsHaveOneCopy(t *testing.T) {
	root := repositoryRoot(t)
	definitions := apiErrorKindDefinition.FindAllStringSubmatch(
		stripComments(readAppSource(t, "ApiErrorKind.h")), -1)
	if len(definitions) != 4 {
		t.Fatalf("App/ApiErrorKind.h defines %d of the four kinds; update this contract", len(definitions))
	}
	home := filepath.Join("app", "src", "App", "ApiErrorKind.h")
	for _, dir := range append([]string{
		filepath.Join("app", "src", "App"),
		filepath.Join("app", "src", "Common"),
		filepath.Join("app", "src", "Service"),
		filepath.Join("app", "tools"),
	}, sidecarSourceDirs(t)...) {
		entries, err := os.ReadDir(filepath.Join(root, dir))
		if err != nil {
			t.Fatal(err)
		}
		for _, entry := range entries {
			switch filepath.Ext(entry.Name()) {
			case ".cpp", ".h", ".hpp", ".idl":
			default:
				continue
			}
			name := filepath.Join(dir, entry.Name())
			source, err := os.ReadFile(filepath.Join(root, name))
			if err != nil {
				t.Fatal(err)
			}
			code := stripComments(string(source))
			for _, definition := range definitions {
				count := strings.Count(code, definition[2])
				if name == home {
					count--
				}
				if namesake := apiErrorKindNamesakes[name]; namesake.literal == definition[2] {
					count -= namesake.count
					if count < 0 {
						t.Errorf("%s no longer spells %s: drop it from apiErrorKindNamesakes", name, definition[2])
					}
				}
				if count > 0 {
					t.Errorf("%s spells the sdk's kind %s %d time(s); name apierror::%s (ApiErrorKind.h)",
						name, definition[2], count, definition[1])
				}
			}
		}
	}
}

// The values are held equal to the sdk's where the wrapper is included, and
// the kind is read from the callback's own err.
func TestApiErrorKindSdkHoldsTheKindsToTheSdks(t *testing.T) {
	sdkSide := stripComments(readAppSource(t, "ApiErrorKindSdk.h"))
	for _, want := range []string{
		"#include <urnetwork_sdk.hpp>",
		`#include "ApiErrorKind.h"`,
		"static_assert(std::string_view(urnet::ApiErrorKindOutcomeUnknown) ==",
		"static_assert(std::string_view(urnet::ApiErrorKindInProgress) == urnw::apierror::kInProgress);",
		"static_assert(std::string_view(urnet::ApiErrorKindNotSent) == urnw::apierror::kNotSent);",
		"static_assert(std::string_view(urnet::ApiErrorKindRetryShortly) ==",
		"static_assert(std::string_view(urnet::ApiErrorKindFailed) == urnw::apierror::kFailed);",
		"static_assert(std::string_view(urnet::RecheckOutcomeDone) == urnw::apierror::kRecheckDone);",
		"static_assert(std::string_view(urnet::RecheckOutcomeNotDone) == urnw::apierror::kRecheckNotDone);",
		"static_assert(std::string_view(urnet::RecheckOutcomeUnknown) == urnw::apierror::kRecheckUnknown);",
		".kind = urnet::apiErrorKindFor(err),",
		".retryAfterMillis = urnet::apiErrorRetryAfterMillisFor(err)}",
	} {
		if !strings.Contains(sdkSide, want) {
			t.Errorf("ApiErrorKindSdk.h: missing %s", want)
		}
	}
	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClInclude Include="ApiErrorKind.h" />`, `<ClInclude Include="ApiErrorKindSdk.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj: missing %s", item)
		}
	}
}

// When an sdk header is at hand (URNETWORK_SDK_INCLUDE, or the vendored one),
// it declares the classifier the app calls: a header from before the sdk's
// feat/api-error-kinds-1214 cannot build the app.
func TestApiErrorKindSdkHeaderDeclaresTheClassifier(t *testing.T) {
	root := repositoryRoot(t)
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	checked := 0
	for _, dir := range candidates {
		cHeader, cErr := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h"))
		hpp, hppErr := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if cErr != nil || hppErr != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v %v", explicit, cErr, hppErr)
			}
			continue
		}
		checked++
		for _, want := range []string{"urnet_api_error_kind_for", "urnet_api_error_retry_after_millis_for"} {
			if !strings.Contains(string(cHeader), want) {
				t.Errorf("%s/urnetwork_sdk.h does not declare %s", dir, want)
			}
		}
		for _, want := range []string{"apiErrorKindFor(", "apiErrorRetryAfterMillisFor(", "ApiErrorKindOutcomeUnknown",
			"RecheckOutcomeDone"} {
			if !strings.Contains(string(hpp), want) {
				t.Errorf("%s/urnetwork_sdk.hpp does not declare %s", dir, want)
			}
		}
	}
	if checked == 0 {
		t.Skip("no sdk header at hand (set URNETWORK_SDK_INCLUDE)")
	}
}

// No app source spells connect's or the server's words for these outcomes:
// a screen that matched them would be reading the call's text.
func TestNoSourceReadsTheOutcomesText(t *testing.T) {
	root := repositoryRoot(t)
	for _, dir := range append([]string{filepath.Join("app", "src", "App"), filepath.Join("app", "src", "Common")},
		sidecarSourceDirs(t)...) {
		entries, err := os.ReadDir(filepath.Join(root, dir))
		if err != nil {
			t.Fatal(err)
		}
		for _, entry := range entries {
			switch filepath.Ext(entry.Name()) {
			case ".cpp", ".h":
			default:
				continue
			}
			source, err := os.ReadFile(filepath.Join(root, dir, entry.Name()))
			if err != nil {
				t.Fatal(err)
			}
			requireNone(t, filepath.Join(dir, entry.Name()), stripComments(string(source)),
				"may or may not have taken effect", "idempotency_", "Retry shortly with the same")
		}
	}
}

// The keyed call sites of the windows audit (section 2), and the raw-text
// sites beside them: each reads its call's failure by the sdk's kind in its
// callback (apierror::FailureOf, a re-check helper, or SignInCallFailed,
// which reads it), and none puts the call's own text on screen (owner
// decisions 1 and 5).
var apiErrorKindCallSites = []struct{ file, signature, want string }{
	{"SdkHost.cpp", "AuthResult SignInCallFailed(", "r.failure = apierror::FailureOf(err);"},
	{"SdkHost.cpp", "void SdkHost::SendNetworkCreate(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::CreateInstantAccount(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::RegisterNetworkClient(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::VerifyCode(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::LoginWithPassword(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::LoginWithCode(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::LoginWithSeedphrase(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::AuthLoginWithSso(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::AuthLoginWithWallet(", `SignInCallFailed(err, "no result")`},
	{"SdkHost.cpp", "void SdkHost::ResendVerifyCode(", "apierror::FailureOf(err)"},
	{"SdkHost.cpp", "void SdkHost::SendPasswordResetLink(", "apierror::FailureOf(err)"},
	{"SdkHost.cpp", "void SdkHost::RequestWalletChallenge(", "apierror::FailureOf(err)"},
	{"SettingsSheets.cpp", "class SdkEmailChangeSession", "authEmailChangeAndRecheck("},
	{"SettingsSheets.cpp", "class SdkEmailChangeSession", "authEmailChangeConfirmAndRecheck("},
	{"SettingsSheets.cpp", "class SdkWalletDisconnectSession", "snWalletDisconnectAndRecheck("},
	{"SettingsSheets.cpp", "class SdkWalletDisconnectSession", "apierror::FailureOf(err)"},
	{"SettingsSheets.cpp", "void AuthCodeSheet::Create()", "apierror::FailureOf(err)"},
	{"SettingsSheets.cpp", "std::string CallFailureMessage(", "apierror::FailureOf(err)"},
	{"SettingsSheets.cpp", "class SdkAddSignInSession", "apierror::FailureOf(err)"},
	{"SettingsPage.cpp", "void SettingsPage::RemoveAuth(", "apierror::FailureOf(err)"},
	{"SettingsPage.cpp", "winrt::fire_and_forget SettingsPage::OpenCustomerPortal()", "apierror::FailureOf(err)"},
	{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Submit()", "apierror::FailureOf(err)"},
	{"AccountPage.cpp", "void AccountPage::OnSaveNetworkName(", "apierror::FailureOf(err)"},
	{"BalanceSheets.cpp", "void UpgradeSheet::RequestSession(", "apierror::FailureOf(err)"},
	{"SettingsPage.cpp", "void SettingsPage::OnProductUpdatesToggled()", "apierror::FailureOf(err)"},
	{"SettingsPage.cpp", "void SettingsPage::SendProductUpdatesEmail(", "apierror::FailureOf(err)"},
	{"SettingsPage.cpp", "void SettingsPage::OnSendFeedback(", "apierror::FailureOf(err)"},
	{"WalletPage.cpp", "winrt::fire_and_forget WalletPage::OpenClaimRelaySheet()", "apierror::FailureOf(err)"},
}

func TestKeyedCallSitesClassifyTheirFailure(t *testing.T) {
	sources := map[string]string{}
	for _, site := range apiErrorKindCallSites {
		if _, ok := sources[site.file]; !ok {
			sources[site.file] = stripComments(readAppSource(t, site.file))
		}
		body := functionBody(sources[site.file], site.signature)
		if body == "" {
			t.Errorf("%s no longer defines %s; update this list", site.file, site.signature)
			continue
		}
		if !strings.Contains(body, site.want) {
			t.Errorf("%s %s: does not read its failure by the sdk's kind (%s)", site.file, site.signature, site.want)
		}
		for _, raw := range []string{"H(*err)", "Widen(*err)", "H(err.value_or(", "H(transportError)", "H(error->message)"} {
			if strings.Contains(body, raw) {
				t.Errorf("%s %s: puts the call's text on screen (%s)", site.file, site.signature, raw)
			}
		}
	}
}
