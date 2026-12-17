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

#include "Sdk.h"

namespace urnw {

// the provider-locations trailing badge size (android BADGE_IDENTICON_SIZE);
// rasters render at 2x this, like every other identicon size
constexpr int kBadgeIdenticonSize = 16;

// One identity row (urnet::PostQuantumIdentityRow in plain values): a provider
// with an established, identity-verified e2e session, or this device's own.
// The egress client id (the join key against the provider-locations rows), the
// canonical key hash with the forms the screens show, all the sdk's
// (PostQuantumIdentityViewController), and the raw public identity key the
// identicon renders from.
struct ProviderIdentityRow {
  std::string clientId;
  // the canonical hash; a copy takes this, never a grouped form
  std::string hash;
  // 4-character groups, the first 4, an ellipsis, the last 2
  std::string displayHash;
  // every 4-character group
  std::string groupedHash;
  std::vector<uint8_t> key;
  // the controller's identicon png of the key at 2x kBadgeIdenticonSize
  // (getIdenticonPng), read off the UI thread with the row
  // (SdkHost::PublishProviderIdentities); empty until the controller has
  // rendered it, which it tells its listener
  std::vector<uint8_t> badgeIdenticonPng;
};

// value equality on (client id, hash, whether the badge raster is here) -- the
// identicon derives from the key, which the hash captures (apple
// ProviderIdentityRow ==), and a raster that lands after the row was first
// shown is a change
inline bool operator==(const ProviderIdentityRow& a, const ProviderIdentityRow& b) {
  return a.clientId == b.clientId && a.hash == b.hash &&
         a.badgeIdenticonPng.empty() == b.badgeIdenticonPng.empty();
}
inline bool operator!=(const ProviderIdentityRow& a, const ProviderIdentityRow& b) {
  return !(a == b);
}

// One sdk row in plain values, its key decoded from the base64 it crosses the
// c abi as; nullopt for a row with no key.
std::optional<ProviderIdentityRow> IdentityRowOf(const urnet::PostQuantumIdentityRow& row);

// The controller's provider rows (getProviderIdentityRows) in plain values,
// the hashes as the sdk formed them. Entries with no client id or key are
// skipped.
std::vector<ProviderIdentityRow> ReadProviderIdentityRows(
    const std::optional<urnet::PostQuantumIdentityRowList>& list);

// value equality across the row set (skips a rebuild when nothing changed)
bool SameProviderIdentityRows(const std::vector<ProviderIdentityRow>& a,
                              const std::vector<ProviderIdentityRow>& b);

}  // namespace urnw
