// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"path/filepath"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The SN payout line and settlement v2 (App/SnPayoutPresentation.h): the C++
// spec, the page's wiring and the strings.

// The v2 boundary templates against the generated SDK header: WalletPage
// instantiates snpayout::LedgerAccountFrom with urnet::SnLedgerAccount,
// snpayout::UnavailablePoolsFrom with its unavailable pools,
// snpayout::LedgerClaimCallbackFor with urnet::SnLedgerClaimCallback,
// snpayout::CtfWinsReadFrom with urnet::SnCtfClientResult (its unclaimed wins)
// and snpayout::RelayAccountsFrom with urnet::SnClaimStatusResult, and the
// claim sheet snpayout::RelayAccountsFrom too, so the spec builds each with the
// header's own types and reads the json the device answers with. The header is
// git-ignored (fetch-deps unpacks it into app/third_party/urnetwork-sdk/<arch>;
// URNETWORK_SDK_INCLUDE names another directory) and builds with the committed
// nlohmann/json, so a host without the header skips this (strict mode fails
// it), and so does a copy from before the sdk's unclaimed wins (sdk-ctf-v2).
func TestSnPayoutAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "unclaimed_wins")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with capture the flag's unclaimed wins (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_SN_PAYOUT_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunSnPayoutTests(t, tests.BuildSnPayoutTests(t, extra...))
}
