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

// The device that holds the network's storage, in a sentence.
std::wstring HolderIn(const std::string& holder);

// Where bringing this device's own storage in stands: the page's first line, and the row's
// that leads there. "" for a state without one.
struct JoinStands {
  std::string state;
  std::string holderKind;
  // the device that holds the network's storage, "" where its name isn't known
  std::string holder;
};
kit::hstring JoinLine(const JoinStands& now);

// It came to its end, with everything or without what stayed on this device.
bool JoinEnded(const std::string& state);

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
  // "Bring it too", none where it can't come
  std::optional<kit::Action> bring = {};
};
// Under their title; nothing for none.
void AddStayed(std::vector<kit::Item>& items, const std::vector<Stayed>& stayed);

}  // namespace urnw::sidecar::storage
