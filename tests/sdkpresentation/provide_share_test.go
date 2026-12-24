// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"path/filepath"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Connect page's sharing limits (App/ProvideSharePresentation.h; sdk
// provide_share.go, owner decision 2026-11-28, feature 10): the C++ spec,
// alone and against the generated sdk header, and the wiring of SdkHost, the
// page and the markup, read from the app sources with comments stripped.

// The same spec on the generated header's urnet::ProvideShareStatus, parsed
// through its json. The header is git-ignored (URNETWORK_SDK_INCLUDE names a
// directory) and builds with the committed nlohmann/json, so a host without
// the header skips this (strict mode fails it), and so does a copy from
// before the sharing limits.
func TestProvideSharePresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "struct ProvideShareStatus {")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the sharing limits (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_PROVIDE_SHARE_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunProvideShareTests(t, tests.BuildProvideShareTests(t, extra...))
}
