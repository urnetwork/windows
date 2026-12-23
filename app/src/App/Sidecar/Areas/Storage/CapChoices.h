// The sizes a storage cap can have (ST4): whole ones up to the disk's, the one it has
// now, and none. The sdk's rule (SidecarStoragePart's cap_choices), here only until
// the base's sdk has that field.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <set>
#include <vector>

namespace urnw::sidecar::storage {

// `cap` 0 is no cap, `disk` 0 is unknown. The first choice is no cap.
inline std::vector<int64_t> CapChoices(int64_t cap, int64_t disk) {
  constexpr int64_t kGigabyte = 1'000'000'000;
  std::set<int64_t> sizes;
  for (const int64_t size : {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000}) {
    if (disk <= 0 || size * kGigabyte <= disk) sizes.insert(size * kGigabyte);
  }
  if (0 < cap) sizes.insert(cap);
  std::vector<int64_t> choices{0};
  choices.insert(choices.end(), sizes.begin(), sizes.end());
  return choices;
}

}  // namespace urnw::sidecar::storage
