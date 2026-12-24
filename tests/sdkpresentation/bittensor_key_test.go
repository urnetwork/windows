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

// The one-tap Bittensor key and its claims on Windows (apple/BTEASY.md, the
// approved mocks' flows 1 to 4): the C++ spec of how the screens word what the
// sdk decides, and of the store's bytes (App/BittensorKeyPresentation.h,
// App/BittensorKeyStoreFormat.h, tools/bittensor-key-tests.cpp), with a
// negative control for each decision it pins; the spec against the generated
// SDK header when one is at hand; and the WinRT and Win32 half read on its
// source, since it cannot be built off Windows: the store stays on this device
// and this user, the decisions stay in the sdk, the words reach nothing but the
// screen and an explicit Copy, the funds disclaimer is the sdk's on every
// screen, and Sign out and Delete account warn of a key that isn't backed up.

// Every id the header mirrors against the generated SDK header's own, and the
// card, the screen and the claim status the views read as the header's types.
// The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without the
// header skips this (strict mode fails it), and so does a copy from before the
// claim status's TAO figures.
func TestBittensorKeyAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "pays_key_on_this_device")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the one-tap key's flow and the claim relay (set URNETWORK_SDK_INCLUDE)")
	}
	header, err := os.ReadFile(filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	if err != nil {
		t.Fatal(err)
	}
	// the calls the app makes, as the header declares them
	for _, want := range []string{
		"uint64_t urnet_new_bittensor_local_key_flow(uint64_t api, const char* network_id, urnet_bittensor_local_key_store_add_key_cb store_add_key, urnet_bittensor_local_key_store_delete_key_cb store_delete_key, urnet_bittensor_local_key_store_key_address_cb store_key_address, urnet_bittensor_local_key_store_key_phrase_cb store_key_phrase, urnet_bittensor_local_key_store_read_note_cb store_read_note, urnet_bittensor_local_key_store_write_note_cb store_write_note, void* store_user_data);",
		"uint64_t urnet_bittensor_local_key_flow_add_bittensor_local_key_flow_listener(uint64_t self, urnet_bittensor_local_key_flow_cb listener_bittensor_local_key_flow_changed, void* listener_user_data);",
		"char* urnet_copy_string(const char* s);",
	} {
		if !strings.Contains(string(header), want) && !strings.Contains(sdkCHeader(t, sdkDir), want) {
			t.Errorf("urnetwork_sdk.h: missing %s", want)
		}
	}
	for _, want := range []string{
		"std::optional<BittensorLocalKeyCard> getCard() const;",
		"std::optional<BittensorLocalKeyScreen> getScreen() const;",
		"std::optional<BittensorLocalKeyWordCheck> checkWords(const std::string& first_word, const std::string& second_word) const;",
		"void submitWords(const std::string& first_word, const std::string& second_word, bool authenticated) const;",
		"void reveal(bool authenticated) const;",
		"std::optional<StringList> revealedWords() const;",
		"std::string phraseToCopy() const;",
		"std::string fundsDisclaimerAt(const std::string& place) const;",
		"std::optional<BittensorLocalKeyReminder> reminder(int64_t current_epoch, int64_t claim_open_millis, int64_t epoch_blocks, bool claimable) const;",
		"void snClaimStatus(SnClaimStatusCallback callback) const;",
		"void snClaimNow(const std::string& coldkey_ss58, SnClaimNowCallback callback) const;",
		// what the sdk decides for the page: the card pays a key here, the tile
		// shows, the claim is drawn as claimed with its transaction
		"bool pays_key_on_this_device{};",
		"bool shows_tile{};",
		"bool shows_claimed{};",
		"std::optional<std::string> claim_tx_url;",
		"std::optional<int64_t> claim_amount_rao;",
	} {
		if !strings.Contains(string(header), want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_BITTENSOR_KEY_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	program := tests.BuildBittensorKeyTests(t, "", nil, extra...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("bittensor key against the sdk header: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The C header beside the wrapper, or "".
func sdkCHeader(t *testing.T, dir string) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h"))
	if err != nil {
		return ""
	}
	return string(data)
}
