// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Earnings provider status (App/ProviderStatusPresentation.h): the C++
// spec, alone and against the generated sdk header, the page's wiring read
// from the app sources, and negative controls on the readings.

// The same spec built against the generated SDK header, so the templates are
// instantiated with urnet::ProviderStatus, ProviderRankingNumber and
// ProviderStatusCountry, a status parsed through the header's json goes
// through the page model, and the sdk's reason and number constants match the
// presentation's. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without
// the header skips this (strict mode fails it), and so does a copy from
// before the provider status API, its SN25 data or its demand view.
func TestProviderStatusPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := providerStatusSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the provider status API (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_PROVIDER_STATUS_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunProviderStatusTests(t, tests.BuildProviderStatusTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp that has the provider status API with
// its SN25 data and its demand view, or "".
func providerStatusSdkHeaderDir(t *testing.T, root string) string {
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
		if !strings.Contains(string(header), "class ProviderStatusViewController final") ||
			!strings.Contains(string(header), "struct ProviderStatusProvided {") ||
			!strings.Contains(string(header), "struct ProviderDemandView {") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no provider status API with its SN25 data and demand view", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the provider status API, its SN25 data or its demand view", dir)
			continue
		}
		return dir
	}
	return ""
}
