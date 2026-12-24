// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The same spec built against the generated SDK header: the value writers
// instantiated with urnet::NetworkSpaceValues, and a stored export carried
// through them by the header's own json conversions, every value a user saves
// in a space kept. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without the
// header skips this (strict mode fails it), and so does a copy from before the
// extender reset id the export carries.
func TestNetworkSpaceValuesAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "extender_reset_id")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the extender reset id (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_NETWORK_SPACE_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	program := tests.NetworkSpaceTestProgram(t, nil, extra...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("network space values against the sdk header: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The directory of a urnetwork_sdk.hpp that names `marker`, or "".
func sdkHeaderDirWith(t *testing.T, root string, marker string) string {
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
		if !strings.Contains(string(header), marker) {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no %s", explicit, marker)
			}
			t.Logf("%s: urnetwork_sdk.hpp has no %s", dir, marker)
			continue
		}
		return dir
	}
	return ""
}
