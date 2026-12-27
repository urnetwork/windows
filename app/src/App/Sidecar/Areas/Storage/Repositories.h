// The git repositories on Storage (DESIGN-UI.md ST3, D-UI-145; owner decision 1176): their
// rows, and what came of making one. A repository is made by the person's own press on the
// page (StorageScreen.cpp), and by nothing else.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::storage {

struct RepositoryActs {
  // the address itself, which git takes, never the text on the screen
  std::function<void(const std::string& address)> copy;
  // the same name goes on where making it was cut short; none where this device can't
  std::function<void(const std::string& name)> finish;
  // the page of one that is finished, by its key
  std::function<void(const std::string& key)> open;
  // whether what is opened from it stays on this device, by its key
  std::function<void(const std::string& key, bool keep)> keepOffline;
  // one is being made
  bool making = false;
  // that is being changed for one
  bool offlineWaits = false;
};

kit::hstring RepositoryName(const urnet::SidecarStorageRepository& repository);
// Its name with what this device may do there, then what git clones.
void AddRepository(kit::Group& group, const urnet::SidecarStorageRepository& repository, const RepositoryActs& acts);

// The same on its own page, whose title is the name.
void AddRepositoryAbout(std::vector<kit::Item>& items, const urnet::SidecarStorageRepository& repository,
                        const RepositoryActs& acts);

// How making one went.
kit::hstring RepositoryAnswerWords(const urnet::SidecarStorageRepositoryAnswer& answer);

urnet::SidecarStorageRepositories SampleRepositories();

}  // namespace urnw::sidecar::storage
