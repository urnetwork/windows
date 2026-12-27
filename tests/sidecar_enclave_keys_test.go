// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// An enclave's agents get the person's provider keys only by the button of the question, with the warning that stood there.
func TestSidecarEnclaveKeysAreAskedFirst(t *testing.T) {
	name := "BridgeScreen.cpp"
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeScreen.cpp"))
	if sends := strings.Count(screen, ".confirmEnclaveProviderKeys("); sends != 1 {
		t.Errorf("the keys are given from %d places, want 1", sends)
	}
	asks := DefinitionBody(t, name, screen, "void ShowKeys(const urnet::SidecarBridgeEnclave* enclave) {")
	ProvideRequireOrder(t, name, asks, "step_id != urnet::SidecarBridgeStepConfirm", "keys_.Close();", "return;",
		"KeysQuestionItems(*keys)", "if (EnclaveKeysWarningOf(keys->warning_id).canAgree) {", "c.confirmEnclaveProviderKeys(id);",
		".agrees = true};", "parts.asked =")
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/BridgeEnclave.cpp"))
	question := DefinitionBody(t, "BridgeEnclave.cpp", parts,
		"std::vector<kit::Item> KeysQuestionItems(const urnet::SidecarBridgeProviderKeys& keys) {")
	ProvideRequireOrder(t, "BridgeEnclave.cpp", question, `Loc("bridge_enclave_keys_body")`, "EnclaveKeysWarningOf(keys.warning_id)",
		"Loc(warning)")
}
