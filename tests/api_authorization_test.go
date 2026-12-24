// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path/filepath"
	"testing"
)

// The api keeps its credential when a session is torn down and the person stays
// signed in: without it the next balance read is refused, and the app shows no
// balance. The program reads App/SdkHost.cpp.
func TestApiAuthorizationAfterATeardown(t *testing.T) {
	t.Parallel()
	runAppToolTests(t, "api-authorization-tests", filepath.Join(RepositoryRoot(t), "app"))
}
