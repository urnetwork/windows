// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Post-quantum identities are the sdk PostQuantumIdentityViewController's rows
// (owner, 2026-12-08: "Fix now, through the SDK"), read with comments
// stripped:
//   - Settings > Post-quantum identity read the device's getters, grouped each
//     provider's raw public key (GroupHash over identity.PublicKey) where every
//     other app and this app's own drawer show the canonical hash, so the
//     identities it listed could not be compared across devices, and it was
//     not live. It now reads the controller's rows off the UI thread, shows
//     this device's GroupedHash and each provider's DisplayHash, copies the
//     canonical hash, and reads again on each change the controller tells.
//   - SdkHost's identity feed (the provider-locations badge) reads the same
//     controller instead of the device and its own hash call
//     (urnet::publicIdentityKeyHash), so no app copy of the hash or its
//     grouping is left.

func TestPostQuantumIdentitySheetDrawsTheSdkRows(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	load := definitionBody(t, "SettingsSheets.cpp", sheets, "winrt::fire_and_forget PostQuantumIdentitySheet::Load() {")
	provideRequireOrder(t, "PostQuantumIdentitySheet::Load", load,
		"const auto controller = sdk_.PostQuantumIdentityController();", "co_await winrt::resume_background();")
	provideRequireOrder(t, "PostQuantumIdentitySheet::Load", load, "co_await winrt::resume_background();",
		"controller->getOwnIdentity()")
	provideRequireOrder(t, "PostQuantumIdentitySheet::Load", load, "co_await winrt::resume_background();",
		"controller->getProviderIdentityRows()")
	// live: the controller's listener reads the sheet again, on the UI thread
	provideRequire(t, "PostQuantumIdentitySheet::Load", load,
		"identitySub_.emplace(controller->addPostQuantumIdentityListener(", "self->Load();")
	requireNone(t, "PostQuantumIdentitySheet::Load", load, "sdk_.device()", "getPublicIdentityKey",
		"getProviderIdentities(")

	apply := definitionBody(t, "SettingsSheets.cpp", sheets, "void PostQuantumIdentitySheet::ApplyIdentity(")
	provideRequire(t, "PostQuantumIdentitySheet::ApplyIdentity", apply,
		"hash_ = own ? own->hash : std::string();", "H(own->groupedHash)", "H(identity.displayHash)")
	requireNone(t, "PostQuantumIdentitySheet::ApplyIdentity", apply, "PublicKey", "GroupHash")

	header := stripComments(readAppSource(t, "SettingsSheets.h"))
	provideRequire(t, "SettingsSheets.h", header, "std::optional<urnet::Sub> identitySub_;")
}

func TestPostQuantumIdentityFeedReadsTheSdkController(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	subscribe := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	provideRequireOrder(t, "SdkHost::SubscribeDrawer", subscribe,
		"device_->openPostQuantumIdentityViewController()",
		"pqiVc_->addPostQuantumIdentityListener([this] { PublishProviderIdentities(); })")
	provideRequireOrder(t, "SdkHost::SubscribeDrawer", subscribe,
		"pqiVc_->addPostQuantumIdentityListener(", "pqiVc_->start();")
	requireNone(t, "SdkHost::SubscribeDrawer", subscribe, "addProviderIdentityChangeListener(")
	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishProviderIdentities() {")
	provideRequire(t, "SdkHost::PublishProviderIdentities", publish,
		"const auto controller = PostQuantumIdentityController();",
		"ReadProviderIdentityRows(controller->getProviderIdentityRows())")
	requireNone(t, "SdkHost::PublishProviderIdentities", publish, "device_->getProviderIdentities(")
	closing := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClosePresentationLocked(bool sessionEnding) {")
	provideRequire(t, "SdkHost::ClosePresentationLocked", closing,
		"if (pqiVc_) device_->closePostQuantumIdentityViewController(*pqiVc_);", "pqiVc_.reset();")

	identity := stripComments(readAppSource(t, "PostQuantumIdentity.cpp"))
	row := definitionBody(t, "PostQuantumIdentity.cpp", identity,
		"std::optional<ProviderIdentityRow> IdentityRowOf(const urnet::PostQuantumIdentityRow& row) {")
	provideRequire(t, "IdentityRowOf", row, "plain.hash = row.PublicKeyHash;",
		"plain.displayHash = row.DisplayHash;", "plain.groupedHash = row.GroupedHash;")
}

func TestNoAppCopyOfTheIdentityHashRules(t *testing.T) {
	for name, source := range appSourceFiles(t, ".h", ".cpp") {
		code := stripComments(source)
		for _, copy := range []string{"GroupHash(", "publicIdentityKeyHash("} {
			if strings.Contains(code, copy) {
				t.Errorf("%s keeps the app's own copy of the identity hash or its grouping (%s)", name, copy)
			}
		}
	}
}
