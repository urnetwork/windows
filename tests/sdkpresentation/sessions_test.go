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
// reader takes is released once. The ended sign-in's ids, the group kinds and the
// session cap's code are the header's, and the cap's refusal reads as its
// token through the header's result structs. The header is git-ignored
// (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a header from before the session controller, the session
// groups or the desktop host.
func TestSessionsPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sessionsSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the session view controller, its groups and the desktop host (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_SESSIONS_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunSessionsTests(t, tests.BuildSessionsTests(t, extra...))

}

// The directory of a urnetwork_sdk.hpp that has the session view controller,
// the session groups and the desktop host, or "".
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
		if !strings.Contains(string(header), "class ClientSessionGroup final") ||
			!strings.Contains(string(header), "SessionErrorCodeLimitReached") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no session groups or session cap code", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the session groups", dir)
			continue
		}
		if !strings.Contains(string(header), "SidecarSignOutNoticeRemote") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no desktop host", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the desktop host", dir)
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
