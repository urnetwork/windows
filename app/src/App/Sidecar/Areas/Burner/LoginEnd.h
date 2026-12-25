// "Done with this login": the site's lists are left, the address is burned and the login
// moves to Trash, in one act and after one look at what it does. And the logins that went
// there, for as long as they can be put back (DESIGN-UI.md B6).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

struct LoginEndActs {
  // what it would do, read again
  std::function<void()> review;
  // the version of the review the person saw
  std::function<void(int64_t version)> end;
  std::function<void()> close;
  std::function<void(const std::string& url)> openSite;
};
// The sheet of the whole act: a line for each thing it will do, which then says how far
// that is. `asksHere`: the device's confirmation is asked of the app, which has none.
SheetParts LoginEndSheet(const urnet::SidecarMailLoginEnd& end, bool asksHere, const LoginEndActs& acts);

struct TrashActs {
  std::function<void()> toggle;
  std::function<void(const std::string& entryId)> putBack;
};
// The logins in Trash under one line that unfolds them. Nothing where there are none.
void AddTrash(std::vector<kit::Item>& items, const std::vector<urnet::SidecarMailTrashedLogin>& logins, bool open,
              bool working, const TrashActs& acts);

}  // namespace urnw::sidecar::burner
