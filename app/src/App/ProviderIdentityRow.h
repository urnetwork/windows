// One provider's post-quantum identity as the app's surfaces hold it, and whether
// two reads of them are the same identities. The identities are a set: the
// device collects them from a map, so a read of the same ones comes in another
// order, and an order is never a change (owner, 2026-12-18: the comparison is
// independent of order). Free of WinRT and the SDK, so
// tools/provider-identity-tests.cpp runs it on any host with a C++20 compiler;
// PostQuantumIdentity.h reads the rows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace urnw {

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

// The same identities in any order (skips a rebuild when nothing changed).
inline bool SameProviderIdentityRows(const std::vector<ProviderIdentityRow>& a,
                                     const std::vector<ProviderIdentityRow>& b) {
  return a.size() == b.size() && std::is_permutation(a.begin(), a.end(), b.begin());
}

}  // namespace urnw
