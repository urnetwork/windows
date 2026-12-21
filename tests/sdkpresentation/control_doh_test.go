// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The bootstrap DNS-over-HTTPS servers: the extender UI spec that covers their
// box, the settings block's wiring read from the app sources, and the
// mirrored error ids against the generated sdk header.

// The mirrored error ids are the SDK's own, and the generated header carries
// everything SdkHost calls and the server lists a space's values keep. The
// header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory), so a host without one skips this, and so does a stale copy from
// before the bootstrap DoH servers.
func TestControlDohMatchesTheSdkHeader(t *testing.T) {
	root := tests.RepositoryRoot(t)
	dir := sdkHeaderDirWith(t, root, "setControlDohUrls(")
	if dir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the bootstrap DoH servers (set URNETWORK_SDK_INCLUDE)")
	}
	data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
	if err != nil {
		t.Fatal(err)
	}
	header := string(data)
	presentation := tests.ReadAppSource(t, "ExtenderPresentation.h")
	for name, id := range map[string]string{
		"ControlDohErrorUrlInvalid":    "control_doh_error_url_invalid",
		"ControlDohErrorHttpsRequired": "control_doh_error_https_required",
		"ControlDohErrorIpRequired":    "control_doh_error_ip_required",
		"ControlDohErrorTooMany":       "control_doh_error_too_many",
	} {
		if !strings.Contains(header, `inline constexpr const char* `+name+` = "`+id+`";`) {
			t.Errorf("urnetwork_sdk.hpp: urnet::%s is not %q", name, id)
		}
		if !strings.Contains(presentation, `inline constexpr const char* k`+name+` = "`+id+`";`) {
			t.Errorf("ExtenderPresentation.h: k%s does not mirror the sdk's %q", name, id)
		}
	}
	for _, want := range []string{
		"std::optional<StringList> getControlDohUrls() const;",
		"std::string setControlDohUrls(const std::optional<StringList>& doh_urls) const;",
		"inline std::optional<StringList> regionalControlDohUrls(const std::string& country_code)",
		"std::optional<std::vector<std::string>> control_doh_urls_ipv4;",
		"std::optional<std::vector<std::string>> control_doh_urls_ipv6;",
		"std::optional<StringList> ControlDohUrls;",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
	t.Logf("against %s", filepath.Join(dir, "urnetwork_sdk.hpp"))
}
