// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"path/filepath"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// Settings > Hotspot proxy (App/HotspotProxyPresentation.h, HotspotProxySheet;
// sdk hotspot_proxy.go, PROXY-DEVICES.md): the C++ spec, alone and against the
// generated sdk header, and the wiring of the service, SdkHost and its
// ProxyViewController, the page, the sheet with its devices and their pages,
// the join notification and the installer, read from the sources with comments
// stripped.

// The same spec on the generated header's urnet:: structs, parsed through their
// json, with the mirrored ids held to the header's, and the calls SdkHost.cpp
// makes on the sheet's ProxyViewController and the session's device compiled
// against the header (SdkHostCalls; SdkHost cannot be built off Windows). The
// header is git-ignored (URNETWORK_SDK_INCLUDE names a directory) and builds
// with the committed nlohmann/json, so a host without the header skips this
// (strict mode fails it), and so does a copy from before the proxy's devices.
func TestHotspotProxyPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "class ProxyViewController final")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the hotspot proxy's devices (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_HOTSPOT_PROXY_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunHotspotProxyTests(t, tests.BuildHotspotProxyTests(t, extra...))
}
