// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"regexp"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The C ABI's internal error id (URNET_ERROR_ID_INTERNAL: what an sdk
// error-id function answers when the call could not run) has one copy in the
// app, App/SdkErrorId.h. It was mirrored twice, as vless::kErrorInternal and
// kSdkErrorIdInternal, and two mirrors of one sdk value can drift apart
// unseen: both map an unknown id to something_went_wrong anyway.

// The one copy is the C header's value. SdkHost.cpp includes that header for
// the calls that answer the id and holds the two equal at compile time, so
// every Windows build checks it; and the generated header on this host, when
// there is one (URNETWORK_SDK_INCLUDE, or the git-ignored copy fetch-deps
// unpacks), is read here too.
func TestSdkInternalErrorIdIsTheSdkHeaders(t *testing.T) {
	host := tests.SdkHostSource(t)
	tests.ProvideRequire(t, "SdkHost.cpp", host,
		"#include <urnetwork_sdk.h>",
		`#include "SdkErrorId.h"`,
		"static_assert(std::string_view{URNET_ERROR_ID_INTERNAL} == kSdkErrorIdInternal,")
	// a header from before the define still builds the app
	tests.ProvideRequireOrder(t, "SdkHost.cpp", host, "#if defined(URNET_ERROR_ID_INTERNAL)",
		"static_assert(std::string_view{URNET_ERROR_ID_INTERNAL} == kSdkErrorIdInternal,")

	root := tests.RepositoryRoot(t)
	dir := sdkHeaderDirWith(t, root, "ErrorIdInternal")
	if dir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the internal error id (set URNETWORK_SDK_INCLUDE)")
	}
	data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h"))
	if err != nil {
		t.Fatal(err)
	}
	define := regexp.MustCompile(`(?m)^#define URNET_ERROR_ID_INTERNAL ("[^"]*")`).FindStringSubmatch(string(data))
	if define == nil {
		t.Fatalf("%s: urnetwork_sdk.h does not define URNET_ERROR_ID_INTERNAL", dir)
	}
	definition := tests.SdkInternalErrorIdDefinition.FindStringSubmatch(
		tests.StripComments(tests.ReadAppSource(t, "SdkErrorId.h")))
	if definition == nil {
		t.Fatal("App/SdkErrorId.h no longer defines kSdkErrorIdInternal; update this contract")
	}
	if definition[1] != define[1] {
		t.Errorf("SdkErrorId.h's kSdkErrorIdInternal is %s, but the sdk's URNET_ERROR_ID_INTERNAL is %s",
			definition[1], define[1])
	}
	t.Logf("against %s", filepath.Join(dir, "urnetwork_sdk.h"))
}
