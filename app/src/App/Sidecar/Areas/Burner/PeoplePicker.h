// The people of a group (B15 to B17): how each is called, and choosing among the
// Team's, or why there is nobody but the person.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

// What a person is called: by the Team, else by their address, else by their role.
hstring PersonName(const urnet::SidecarMailPerson& person);
hstring PersonLine(const urnet::SidecarMailPerson& person);

class PeoplePicker {
 public:
  struct Acts {
    std::function<void(const std::string& memberId, bool chosen)> choose;
    std::function<void(std::string query)> search;
    std::function<void()> more;
    std::function<void()> refresh;
    // the network's people (TM1)
    std::function<void()> team;
  };
  explicit PeoplePicker(Acts acts) : acts_(std::move(acts)) {}

  // Every snapshot, whether or not the picker shows: its list is what changed.
  void Take(const std::optional<urnet::SidecarListWindow>& list,
            const std::optional<urnet::SidecarMailPersonList>& rows) {
    held_.Take(list, rows);
  }
  void Add(std::vector<kit::Item>& items, const urnet::SidecarMailPeople& people);

 private:
  const Acts acts_;
  HeldList<urnet::SidecarMailPerson> held_;
};

}  // namespace urnw::sidecar::burner
