// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Account > Sessions page (server session/REVOKE-UI-FINAL.md): the C++
// spec of its presentation (App/SessionsPresentation.h) and of the relative
// time it shares (App/RelativeTimeSpan.h), alone and through the generated sdk
// header's own classes; negative controls on both; and, for what needs
// Windows to build, the wiring read from the sources: the page's controller
// lifecycle, the client info and the app's version, and the Account rows'
// leading marks.

// The same spec with the snapshot read through the generated header's
// urnet::ClientSessionSnapshot family, over a fake of the C ABI functions
// those classes call: every field arrives, the trusted session-revoked cause
// and the groups among them, nil handles read as nothing, and every handle the
// reader takes is released once. The logout listeners' reads of the cause
// (AuthLogoutCause.h) run over the same fake: each listener reads its own
// object's cause by its handle and frees the sdk's string, and the header's
// constant is the cause the notice is for; the account sign-in listener reads
// its own report's cause, never the logout cause; the group kinds and the
// session cap's code are the header's, and the cap's refusal reads as its
// token through the header's result structs. The header is git-ignored
// (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a header from before the session controller, the logout
// cause, the session groups or the account sign-in cause.
func TestSessionsPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sessionsSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the session view controller, its groups, the logout cause and the account sign-in cause (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_SESSIONS_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunSessionsTests(t, tests.BuildSessionsTests(t, extra...))

	// a listener that reads another object's cause, or keeps the sdk's string
	tests.RequireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "urnet_api_get_auth_logout_cause(api)", "urnet_device_get_auth_logout_cause(api)", 1)
	}, "the Api's listener reads the Api's cause")
	tests.RequireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "  urnet_free_string(cause);\n", "", 1)
	}, "and frees every one of them")
	// the account sign-in listener that reads the logout cause in place of its own report's
	tests.RequireSessionsFailureWith(t, extra, "AuthLogoutCause.h", func(source string) string {
		return strings.Replace(source, "urnet_api_get_account_sign_in_required_cause(api)", "urnet_api_get_auth_logout_cause(api)", 1)
	}, "the account sign-in listener reads its own report's cause")
}

// The directory of a urnetwork_sdk.hpp that has the session view controller,
// the logout cause, the session groups and the account sign-in cause, or "".
func sessionsSdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		if !strings.Contains(string(header), "class ClientSessionViewController final") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no session view controller", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the session view controller", dir)
			continue
		}
		if !strings.Contains(string(header), "AuthLogoutCauseSessionRevoked") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no logout cause", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the logout cause", dir)
			continue
		}
		if !strings.Contains(string(header), "class ClientSessionGroup final") ||
			!strings.Contains(string(header), "SessionErrorCodeLimitReached") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no session groups or session cap code", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the session groups", dir)
			continue
		}
		if !strings.Contains(string(header), "getAccountSignInRequiredCause") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no account sign-in cause", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the account sign-in cause", dir)
			continue
		}
		return dir
	}
	return ""
}

// The session cap's code and the group kinds the app spells itself are the
// sdk's (cgo urnetwork_sdk.hpp). Skipped with no header that has them.
func TestSessionsSpellTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "SessionErrorCodeLimitReached")
	limit := tests.ReadAppSource(t, "SessionLimitNotice.h")
	if sdkValue, appValue := constantValue(t, "urnetwork_sdk.hpp", header, "SessionErrorCodeLimitReached"),
		constantValue(t, "SessionLimitNotice.h", limit, "kErrorCodeLimitReached"); sdkValue != appValue {
		t.Errorf("SessionLimitNotice.h: kErrorCodeLimitReached is %q, the sdk's SessionErrorCodeLimitReached is %q", appValue, sdkValue)
	}
	presentation := tests.ReadAppSource(t, "SessionsPresentation.h")
	for _, pair := range [][2]string{
		{"ClientSessionGroupSignIns", "kGroupSignIns"},
		{"ClientSessionGroupHostedProxies", "kGroupHostedProxies"},
		{"ClientSessionGroupApiClients", "kGroupApiClients"},
		{"ClientSessionGroupPairedDevices", "kGroupPairedDevices"},
		{"ClientSessionGroupOtherClients", "kGroupOtherClients"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "SessionsPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("SessionsPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"void setGroupExpanded(const std::string& kind, bool expanded) const;",
		"void showMoreSessions(const std::string& kind) const;", "ClientSessionGroupList getGroups() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}
