// The network's storage in an enclave of the person's own that is locked, or has to be left
// by a day: one line with one button on the Bot's first page, on Storage, and on the page of
// a move that waits for it. It can't be put away, and it draws nothing where there is nothing
// to say.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::storage {

using EnclaveController = urnet::SidecarStorageEnclaveViewController;
using EnclaveSnapshot = urnet::SidecarStorageEnclaveSnapshot;
using EnclaveHolder = ControllerHolder<EnclaveController, EnclaveSnapshot>;

struct EnclaveActs {
  // Empty where the page has a button of its own for it.
  std::function<void()> unlock;
  std::function<void()> signIn;
  std::function<void()> cancelSignIn;
  // the move to another of the person's devices
  std::function<void()> move;
  // the computer's own page
  std::function<void(const std::string& key)> machine;
};

EnclaveController OpenEnclave(const urnet::Sidecar& sidecar, const urnet::Api& api);
// What a press does to the holder's controller. The sdk asks for this computer's lock or the
// passkey itself. `holder` outlives what the acts are drawn in; null in a preview.
EnclaveActs EnclaveActsOf(EnclaveHolder* holder, std::function<void()> move,
                          std::function<void(const std::string& key)> machine);

void AddEnclave(std::vector<kit::Item>& items, const EnclaveSnapshot* now, const EnclaveActs& acts);

// For the previews.
EnclaveSnapshot SampleEnclave(const char* stateId);

}  // namespace urnw::sidecar::storage
