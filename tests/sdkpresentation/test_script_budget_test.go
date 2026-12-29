// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"testing"

	"github.com/urnetwork/windows/tests"
)

// Each test this package's binary lists runs in one part of
// ./tests/sdkpresentation, and so does a name that no test has yet: the last
// part takes what the first leaves.
func TestWindowsHostPartsRunEachSdkTestOnce(t *testing.T) {
	target := "./tests/sdkpresentation"
	tests.RequireHostPartsRunEachTestOnce(t, target, tests.HostPartSkips(t, target, 2),
		"Test", "TestO", "TestP", "Test9", "Test_name", "TestÄ", "Example", "FuzzName")
}
