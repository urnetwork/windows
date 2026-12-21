// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The presentation spells the sdk's demand areas itself; they must be the
// sdk's. Skipped with no urnetwork_sdk.hpp that has the demand view around.
func TestProviderStatusSpellsTheSdksDemandAreas(t *testing.T) {
	header := sdkHeaderWith(t, "ProviderDemandAreaLoading")
	presentation := tests.ReadAppSource(t, "ProviderStatusPresentation.h")
	for _, pair := range [][2]string{
		{"ProviderDemandAreaLoading", "kAreaLoading"},
		{"ProviderDemandAreaUnavailable", "kAreaUnavailable"},
		{"ProviderDemandAreaEmpty", "kAreaEmpty"},
		{"ProviderDemandAreaBars", "kAreaBars"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ProviderStatusPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ProviderStatusPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
}
