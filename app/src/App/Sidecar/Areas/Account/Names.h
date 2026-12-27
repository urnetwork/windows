// The network's name (Account, Profile, Name): the claim with X, the answer to a claim on
// it, a case and "Report this name". All of it is on the Api, so its pages are there
// without a sidecar; the list of the logins that use an old address is the sidecar's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

inline constexpr const char* kName = "name";
// its argument is the case's id
inline constexpr const char* kNameCase = "name_case";
inline constexpr const char* kNameRights = "name_rights";
// its argument is what ReportOf gives
inline constexpr const char* kNameReport = "name_report";
// the logins that use an address; its argument is the address's host
inline constexpr const char* kNameAddresses = "name_addresses";

// "Report this name" of a network whose name stands in `place`, one of the sdk's
// SidecarNameReportPlace*. Without a name the page asks for it.
Route ReportOf(const std::string& networkName, const char* place);
kit::Action ReportNameAction(const ScreenContext& context, const std::string& networkName, const char* place);

// Somebody claims this network's name, over Account's rows, with the way to its page.
kit::Item NameClaimedItem(const urnet::SidecarNameNotice& notice, const ScreenContext& context);

// "This name changed hands on {date}.", "" where it didn't. `key`: a page's own sentence with
// the date.
kit::hstring ChangedHands(int64_t changedAtMillis, const char* key = "name_changed_hands");

// ---- what several of the pages have (NameParts.cpp) ----

kit::hstring NameErrorWords(const std::string& id, int64_t retryAtMillis = 0);
kit::hstring NameReasonWords(const std::string& id, int64_t atMillis);

// Who reads what is sent, and the box that has to be ticked before it is. Its words unfold
// under it: a sheet has room for no second one.
struct NameBox {
  bool accepted = false;
  bool open = false;
};
void AddNameBox(std::vector<kit::Item>& items, NameBox& box, bool enabled, std::function<void()> changed,
                std::function<void()> redraw);
// The field for public links, one a line.
kit::Item NameLinksField(const std::string& text, int64_t fill, bool enabled, const std::string& errorId,
                         std::function<void(std::string)> edited, std::function<void()> left = {});
// Rows that open in the browser.
void AddNameLinks(std::vector<kit::Item>& items, const std::string& key,
                  const std::optional<urnet::StringList>& links);

void AddName(Areas& areas);
void AddNameAddresses(Areas& areas);
void AddNameCase(Areas& areas);
void AddNameForms(Areas& areas);

}  // namespace urnw::sidecar::account
