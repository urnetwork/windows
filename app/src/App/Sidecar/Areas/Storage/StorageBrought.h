// What the pages of files that come into the storage in use share (owner decision 1593):
// the bar while they come, and what stays where it is.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Storage/Storage.h"

namespace urnw::sidecar::storage {

// How far it is, or what it waits for: then it goes on by itself.
struct BringingNow {
  int64_t doneByteCount = 0;
  int64_t totalByteCount = 0;
  std::string waits;
  // the device that holds the storage, "" where its name isn't known
  std::string holder;
};
void AddBringing(std::vector<kit::Item>& items, const kit::hstring& activity, const BringingNow& now);

// A thing's name, or what it is where it has none.
kit::hstring BroughtName(const std::string& kind, const std::string& name);

struct Stayed {
  std::string kind;
  std::string name;
  std::string reason;
};
// Under their title; nothing for none.
void AddStayed(std::vector<kit::Item>& items, const std::vector<Stayed>& stayed);

}  // namespace urnw::sidecar::storage
