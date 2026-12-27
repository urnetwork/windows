// What Bridge says of the machines a person runs: what is on a device, the enclave it is,
// its harnesses, and New enclave, which one tap makes where all that it spends stands
// beside the button (DESIGN-UI.md BR1, BR2).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// ---- a device's row ------------------------------------------------------------

// "Codex, api.example.net, 2 more": what is on it, the most used first. "" for nothing.
kit::hstring HoldsWords(const urnet::SidecarBridgeDeviceRow& device);
// The Go apps that run on it, "" for none.
kit::hstring GoAppsWords(const urnet::SidecarBridgeDeviceRow& device);
// How an enclave of the person's stands, in the place of the row's own end. None for a
// device that isn't one.
std::optional<kit::End> EnclaveEnd(const std::string& stateId);

// ---- a device's page -----------------------------------------------------------

// Its state with Stop, what it is, how it reaches the internet, whether its agents may use
// the person's provider keys (`keys` hears the switch), and Delete by itself under
// that. The person approves a
// deletion in a request of its own, which nothing here opens. One that a hold on the
// network's compute stopped says so with the way to `support`: nobody here knows why.
void AddEnclaveFacts(std::vector<kit::Item>& items, const urnet::SidecarBridgeEnclave& enclave,
                     std::function<void()> stop, std::function<void()> deletes, std::function<void()> support,
                     std::function<void()> internet, std::function<void(bool on)> keys);
// The ways that it can reach the internet, the chosen one marked, with what holds for each.
// `choose` hears the key of the one that was pressed.
std::vector<kit::Item> InternetWayItems(const urnet::SidecarBridgeInternet& internet,
                                        const std::function<void(const std::string& key)>& choose);
// The way that was asked for, and what follows from it.
std::vector<kit::Item> InternetQuestionItems(const urnet::SidecarBridgeInternet& internet);
// What its agents can do with the keys once the switch is on.
std::vector<kit::Item> KeysQuestionItems(const urnet::SidecarBridgeProviderKeys& keys);
// What is lost with it, asked before it is deleted.
kit::hstring EnclaveDeletionText(const urnet::SidecarBridgeEnclave& enclave);
void AddHarnesses(std::vector<kit::Item>& items, const std::vector<urnet::SidecarBridgeHarness>& harnesses,
                  std::function<void(const urnet::SidecarBridgeHarness&)> open);
// The sessions of a connected harness that has more than one, each told by what it is about.
std::vector<kit::Item> HarnessSessionItems(const urnet::SidecarBridgeHarness& harness,
                                           const std::function<void(const urnet::SidecarBridgeHarness&)>& open);
// Goes to what a harness's row opens, in Bot. `device` is the one whose page it is on.
void OpenHarness(const ScreenContext& context, const std::shared_ptr<const OpenAgent>& openAgent,
                 const urnet::SidecarBridgeHarness& harness, const urnet::SidecarBridgeDeviceRow* device);

// ---- a new one -----------------------------------------------------------------

struct NewEnclaveActs {
  // the version of what stands beside the button
  std::function<void(int64_t version)> make;
  std::function<void()> cancel;
};
// What stands under the list, and stays in view.
std::vector<kit::Item> NewEnclaveItems(const urnet::SidecarBridgeNewEnclave& made, const NewEnclaveActs& acts);

// ---- samples -------------------------------------------------------------------

// Puts an enclave, harnesses and running Go apps on a sample's devices, and New enclave
// under them.
void SampleEnclaves(urnet::SidecarBridgeSnapshot& snapshot);

}  // namespace urnw::sidecar::account
