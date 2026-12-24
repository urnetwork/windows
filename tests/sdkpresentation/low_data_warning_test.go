// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"
)

// The sdk call the app makes, as the sdk's generated header spells it. Skipped
// with no such header around (set URNETWORK_SDK_INCLUDE).
func TestLowDataWarningEndIsTheSdksCall(t *testing.T) {
	header := sdkHeaderWith(t, "lowDataWarningEndedForBalance")
	want := "inline bool lowDataWarningEndedForBalance(const LocalState& local_state, const std::optional<SubscriptionBalanceResult>& result) {"
	if !strings.Contains(header, want) {
		t.Errorf("urnetwork_sdk.hpp: missing %s", want)
	}
}
