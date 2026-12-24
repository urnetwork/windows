// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The pill stack's values against the sdk's own header; the spec, the keys and
// the wiring are ../connect_pill_stack_test.go.

// The header spells the sdk's values itself so it needs no sdk header; they must
// be the sdk's (cgo urnetwork_sdk.hpp from the pill stack sdk on), as the page's
// static_asserts hold them where the sdk's header is. Skipped with no such
// header around.
func TestConnectPillStackSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "connectPillStackFor")
	presentation := tests.ReadAppSource(t, "ConnectPillStackPresentation.h")
	page := tests.StripComments(tests.ReadAppSource(t, "ConnectPage.cpp"))
	for _, pair := range [][2]string{
		{"ConnectPillKindMode", "kKindMode"},
		{"ConnectPillKindSystemStop", "kKindSystemStop"},
		{"ConnectPillKindKillSwitch", "kKindKillSwitch"},
		{"ConnectPillKindPostQuantum", "kKindPostQuantum"},
		{"ConnectPillIconNone", "kIconNone"},
		{"ConnectPillIconQuality", "kIconQuality"},
		{"ConnectPillIconSpeed", "kIconSpeed"},
		{"ConnectPillIconSwap", "kIconSwap"},
		{"ConnectPillIconPostQuantum", "kIconPostQuantum"},
		{"ConnectPillToneControl", "kToneControl"},
		{"ConnectPillToneStatus", "kToneStatus"},
		{"ConnectPillToneNotice", "kToneNotice"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ConnectPillStackPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ConnectPillStackPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
		if !strings.Contains(page, "static_assert(std::string_view(urnet::"+pair[0]+") == pillstack::"+pair[1]+");") {
			t.Errorf("ConnectPage.cpp does not hold pillstack::%s to urnet::%s", pair[1], pair[0])
		}
	}
	for _, want := range []string{
		"inline constexpr int64_t ConnectPillToastMillis = 3000;",
		"inline std::optional<ConnectPillList> connectPillStackFor(const std::optional<ConnectPillStackState>& state) {",
		"inline std::string connectPillNextWindowType(const std::string& window_type) {",
		"inline std::string connectPillToastKeyFor(const std::string& window_type) {",
		`inline constexpr const char* SplitPlatformWindows = "windows";`,
	} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}
