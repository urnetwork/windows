// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"regexp"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The client limit hold, as the app shows it (App/ClientLimitNotice.h; owner,
// 2026-11-08). Before it, nothing in the app read the session device's
// ClientLimitStatus: a device the platform held off for its network's concurrent
// client limit sat connecting with no explanation until the service's failsafe
// stopped it, and a sign-in the limit refused showed the server's raw message, or
// with production's x402 on, "402 Payment Required" and the payment terms. The
// decisions (the prompt, the notice policy, the 402 reading) are the sdk's and are
// tested there; this pins what the app does with them: the spec of the header,
// and the wiring the spec cannot run, read with every comment blanked.

// The header spells the sdk's values itself so it needs no sdk header; they must
// be the sdk's (cgo urnetwork_sdk.hpp, which carries the prompt and the notice
// tracker from the client limit sdk on). Skipped with no such header around.
func TestClientLimitNoticeSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "ClientLimitNoticeTracker")
	notice := tests.ReadAppSource(t, "ClientLimitNotice.h")
	for _, pair := range [][2]string{
		{"ClientLimitStatusExceeded", "kStatusExceeded"},
		{"ClientLimitPromptUpgrade", "kPromptUpgrade"},
		{"ClientLimitPromptRemoveClient", "kPromptRemoveClient"},
		{"ClientLimitNoticePost", "kNoticePost"},
		{"ClientLimitNoticeUpdate", "kNoticeUpdate"},
		{"ClientLimitNoticeRemove", "kNoticeRemove"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ClientLimitNotice.h", notice, pair[1])
		if sdkValue != appValue {
			t.Errorf("ClientLimitNotice.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"std::string Prompt{};", "std::optional<std::string> client_limit_prompt;",
		"bool retryClientLimit() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}

// The value of `inline constexpr const char* name = "...";` in source.
func constantValue(t *testing.T, where, source, name string) string {
	t.Helper()
	match := regexp.MustCompile(`inline constexpr const char\* ` + regexp.QuoteMeta(name) +
		` = "([^"]*)";`).FindStringSubmatch(source)
	if match == nil {
		t.Fatalf("%s: no %s", where, name)
	}
	return match[1]
}
