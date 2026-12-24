// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The same spec built against the generated SDK header, so the mapping and the
// stored-values reading are instantiated with urnet::VlessSettings,
// urnet::NetworkSpaceKey and urnet::NetworkSpaceValues, and a space export's
// stored values are read through the header's json conversions. The header is
// git-ignored (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a stale copy from before the VLESS API.
func TestVlessPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := vlessSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the VLESS API (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_VLESS_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunVlessPresentationTests(t, tests.BuildVlessPresentationTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp that has the VLESS API, or "".
func vlessSdkHeaderDir(t *testing.T, root string) string {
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
		if !strings.Contains(string(header), "struct VlessSettings {") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no VLESS API", explicit)
			}
			t.Logf("%s: urnetwork_sdk.hpp predates the VLESS API", dir)
			continue
		}
		return dir
	}
	return ""
}

// The directory to add for nlohmann/json.hpp: the committed copy under
// app/third_party/vendor-include, json.hpp 3.12.0, the bytes the app builds
// with (app/third_party/README.md). It is part of the checkout, so a missing
// one is a failure, never a skip.
func jsonIncludeDir(t *testing.T, root string) string {
	t.Helper()
	dir := filepath.Join(root, "app", "third_party", "vendor-include")
	if _, err := os.Stat(filepath.Join(dir, "nlohmann", "json.hpp")); err != nil {
		t.Fatalf("the committed nlohmann/json.hpp is missing: %v", err)
	}
	return dir
}
