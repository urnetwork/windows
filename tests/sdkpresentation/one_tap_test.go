// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The one-tap Top 200 claim and Convert to TAO against the generated SDK header:
// the ids and the snapshots' fields their presentation headers mirror, and the C
// calls App/BittensorKeyStore.cpp makes past the wrapper. A host without the
// header skips it (strict mode fails it), as TestBittensorKeyAgainstSdkHeader.
func TestOneTapAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "struct SnFleetClaimSnapshot")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the one-tap claim and convert (set URNETWORK_SDK_INCLUDE)")
	}
	calls := sdkCHeader(t, sdkDir)
	for _, want := range []string{
		"uint64_t urnet_new_sn_fleet_claim_view_controller_for_network_space(uint64_t network_space, urnet_sn_fleet_claim_store_load_sn_fleet_coldkey_phrase_cb store_load_sn_fleet_coldkey_phrase, urnet_sn_fleet_claim_store_load_sn_fleet_hotkey_seed_cb store_load_sn_fleet_hotkey_seed, urnet_sn_fleet_claim_store_save_sn_fleet_hotkey_seed_cb store_save_sn_fleet_hotkey_seed, void* store_user_data);",
		"urnet_sn_fleet_claim_view_controller_add_listener(uint64_t self, ",
		"urnet_new_bittensor_convert_view_controller_for_network_space(uint64_t network_space, urnet_bittensor_local_key_store_add_key_cb store_add_key, ",
		"urnet_bittensor_convert_view_controller_add_listener(uint64_t self, ",
	} {
		if !strings.Contains(calls, want) {
			t.Errorf("urnetwork_sdk.h: missing %s", want)
		}
	}
	header, err := os.ReadFile(filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{
		`inline constexpr const char* BittensorWalletPurposeFleet = "fleet";`,
		"void setFleetAuthorization(",
		"void setDevice(const Device& device) const;",
		"void clearDevice() const;",
		"bool offers_convert{};",
	} {
		if !strings.Contains(string(header), want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
	jsonDir := jsonIncludeDir(t, root)
	for _, spec := range []struct{ name, header, define string }{
		{"top200-claim-tests", "Top200ClaimPresentation.h", "URNW_TOP200_CLAIM_TESTS_SDK"},
		{"bittensor-convert-tests", "BittensorConvertPresentation.h", "URNW_BITTENSOR_CONVERT_TESTS_SDK"},
	} {
		t.Logf("%s against %s", spec.name, filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
		// System includes: the generated wrapper does not build with -Wextra -Werror.
		program := tests.BuildOneTapTests(t, spec.name, spec.header, nil, "-D"+spec.define, "-isystem", sdkDir, "-isystem", jsonDir)
		if output, err := exec.Command(program).CombinedOutput(); err != nil {
			t.Fatalf("%s against the sdk header: %v\n%s", spec.name, err, output)
		}
	}
}
