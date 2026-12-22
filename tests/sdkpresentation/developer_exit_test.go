// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The developer page's exit policy part (App/DeveloperExitPresentation.h): the
// built-in security rules generation of each exit's provider, in the exit's
// State cell. The C++ spec runs alone and against the generated sdk header,
// and the page's wiring is read from the app sources, which cannot be built
// off Windows.

// The same spec built against the generated sdk header, so the template is
// instantiated with urnet::Exit and an exit parsed through the header's json
// carries the generation under the name the sdk writes. The header is
// git-ignored (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a copy from before the sdk carried the generation.
func TestDeveloperExitPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := developerExitSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp whose Exit carries ProviderSecurityPolicyGeneration (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_DEVELOPER_EXIT_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunDeveloperExitTests(t, tests.BuildDeveloperExitTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp whose Exit carries the provider's
// security policy generation, or "".
func developerExitSdkHeaderDir(t *testing.T, root string) string {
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
		if !strings.Contains(string(header), "int64_t ProviderSecurityPolicyGeneration{};") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp's Exit has no ProviderSecurityPolicyGeneration", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the exit's policy generation", dir)
			continue
		}
		return dir
	}
	return ""
}
