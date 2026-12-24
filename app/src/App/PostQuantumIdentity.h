// Post Quantum Identity data shared by the SdkHost identity feed, the
// provider-locations badge and Settings > Post-quantum identity (port of the
// android PostQuantumIdentityViewModel row + apple ProviderIdentityRow / linux
// IdentityRow). The rows are the sdk PostQuantumIdentityViewController's, whose
// hash forms every app draws as they are. Kept WinRT-free, like
// ProviderLocations.h, so SdkHost.h can carry the row type and the pure logic
// stays unit-testable off a Windows host. The identicon rasterization (which
// needs WinUI image types) lives in IdenticonImage.h; the identicon pngs are
// the controller's (getIdenticonPng), rendered off the UI thread.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ProviderIdentityRow.h"
#include "Sdk.h"

namespace urnw {

// the provider-locations trailing badge size (android BADGE_IDENTICON_SIZE);
// rasters render at 2x this, like every other identicon size
constexpr int kBadgeIdenticonSize = 16;

// One sdk row in plain values, its key decoded from the base64 it crosses the
// c abi as; nullopt for a row with no key.
std::optional<ProviderIdentityRow> IdentityRowOf(const urnet::PostQuantumIdentityRow& row);

// The controller's provider rows (getProviderIdentityRows) in plain values,
// the hashes as the sdk formed them. Entries with no client id or key are
// skipped.
std::vector<ProviderIdentityRow> ReadProviderIdentityRows(
    const std::optional<urnet::PostQuantumIdentityRowList>& list);

}  // namespace urnw
