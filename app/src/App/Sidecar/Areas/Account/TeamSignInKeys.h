// The Team's own key for signing in at its provider (TM8, point C41): the address it is
// read at, the keys in use, next and past, and what makes and changes them. We keep the
// private half; only the public one is ever here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

struct SignInKeyActs {
  std::function<void()> make;
  std::function<void()> openNew;
  std::function<void(const std::string& id)> openUse;
  std::function<void(const std::string& text)> copy;
  std::function<void(int64_t id)> close;
};

// Where the keys stand on the page and in the sheet that connects a provider. `change`:
// what the page is doing, null for nothing.
void AddSignInKeys(std::vector<kit::Item>& items, const urnet::SidecarTeamSignInKeys& keys,
                   const urnet::SidecarTeamSignInChange* change, const SignInKeyActs& acts);

// It is asked in a sheet of its own: every act on a key but the first one's making.
bool AsksForKey(const urnet::SidecarTeamSignInChange& change);

}  // namespace urnw::sidecar::account
