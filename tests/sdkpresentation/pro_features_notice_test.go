// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The network's Pro features in use, as the app shows them
// (App/ProFeaturesNotice.h; owner, 2026-11-11): SOCKS and WireGuard hosted
// proxies are part of Pro (pro.yml), and a network without Pro whose proxies
// hold them is told so above the device list and in a notice on the main
// window, before the server's enforce_features switch turns on and after it.
// The decisions (the prompt, when the main window's notice shows, the
// dismissal) are the sdk's ProFeaturesViewController's and are tested there;
// this pins what the app does with them: the spec of the header, and the wiring
// the spec cannot run, read with every comment blanked.

// The header spells the sdk's prompts itself so it needs no sdk header; they
// must be the sdk's (cgo urnetwork_sdk.hpp, which carries the controller from
// the Pro features sdk on), and the wrapper must have the calls the app makes.
// Skipped with no such header around.
func TestProFeaturesNoticeSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "ProFeaturesViewController")
	notice := tests.ReadAppSource(t, "ProFeaturesNotice.h")
	for _, pair := range [][2]string{
		{"ProFeaturesPromptNone", "kPromptNone"},
		{"ProFeaturesPromptUpgrade", "kPromptUpgrade"},
		{"ProFeaturesPromptStopped", "kPromptStopped"},
		{"ProFeaturesPromptStoppedGrace", "kPromptStoppedGrace"},
		{"ProFeaturesPromptHostedProxiesGrace", "kPromptHostedGrace"},
		{"ProFeaturesPromptHostedProxiesProRequired", "kPromptHostedProRequired"},
		{"HostedProxiesEntryUnchanged", "kEntryUnchanged"},
		{"HostedProxiesEntrySite", "kEntrySite"},
		{"HostedProxiesEntryUpgrade", "kEntryUpgrade"},
		{"HostedProxiesEmbedAddress", "kEmbedAddress"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ProFeaturesNotice.h", notice, pair[1])
		if sdkValue != appValue {
			t.Errorf("ProFeaturesNotice.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{
		"ProFeaturesViewController openProFeaturesViewController() const;",
		"Sub addProFeaturesListener(ProFeaturesListener listener) const;",
		"void dismissMainNotice() const;",
		"using ProFeaturesListener = std::function<void(std::optional<ProFeaturesSnapshot> snapshot)>;",
		"std::string MainPrompt{};",
		"std::optional<ProFeaturesStatus> ProFeatures;",
		"std::optional<HostedProxiesStatus> HostedProxies;",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}
