// The network's storage in an enclave in the person's own cloud (owner decision 1620), as one
// card with the button that helps: over the storage, on Bot's first page, and under what the
// page of a move says. Its words are in Core/StorageEnclaveWords.h.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <vector>

#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::storage {

using EnclaveController = urnet::SidecarStorageEnclaveViewController;
using EnclaveSnapshot = urnet::SidecarStorageEnclaveSnapshot;
using EnclaveHolder = ControllerHolder<EnclaveController, EnclaveSnapshot>;

// The controller for a page's Hold.
EnclaveController OpenEnclave(const urnet::Sidecar& sidecar, const urnet::Api& api);

// What the card can do. `act` runs on the page's own controller.
struct EnclaveActs {
  std::function<void(std::function<void(const EnclaveController&)>)> act;
  // the page of the storage's moves, none on that page itself
  std::function<void()> move;
  // false on a page that has the button already
  bool offersUnlock = true;
};
// The acts of `holder`, which outlives the page's items; null in a preview.
EnclaveActs ActsOf(EnclaveHolder* holder);

// Nothing where nothing is to be said, for a state that this version doesn't know, and where
// the sentence names a cloud that this computer doesn't.
void AddEnclave(std::vector<kit::Item>& items, const ScreenContext& context, const EnclaveSnapshot* now,
                EnclaveActs acts);

}  // namespace urnw::sidecar::storage
