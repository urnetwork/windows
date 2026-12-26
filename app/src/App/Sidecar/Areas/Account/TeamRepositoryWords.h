// What the pages of a teammate's repository say by ids: the Team's Repositories, a
// repository's own page in Storage, and a request for access among the approvals. All that
// they know and do is the sdk's (sidecar_team_projects_view_controller.go).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// A SidecarAccess* value; "" for nothing and for one that isn't known here.
kit::hstring SharedAccessText(const std::string& accessId);
// "Until ...", or that it lasts until it is taken back, for 0.
kit::hstring AccessEndText(int64_t untilMillis);
kit::hstring AccessHoursText(int64_t hours);
// On which device the requests for a repository are answered; "" for one without a name.
kit::hstring AnsweredOnText(const std::string& deviceName);
// A teammate's device by its name, which it may not have, and that access is for it alone.
kit::hstring OneDeviceText(const std::string& deviceName);
// Why something wasn't done, "" for "".
kit::hstring TeamRepositoryError(const std::string& errorId, const std::string& answeredOnName);

// What came of the last act, once, with Dismiss; nothing for none.
void AddTeamRepositoryNotice(std::vector<kit::Item>& items,
                             const std::optional<urnet::SidecarTeamProjectNotice>& notice,
                             std::function<void()> dismiss);

}  // namespace urnw::sidecar::account
