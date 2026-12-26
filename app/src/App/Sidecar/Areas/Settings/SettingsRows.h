// The rows the sidecar adds to Settings, in titled groups (DESIGN-UI.md UI-87). Which
// rows, in what order and under which group is the sdk's (the shell controller's
// settings_rows); here are their names, and which have a page in this app. They stand
// on today's page (SettingsPage::ShowSidecarRows).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <vector>

#include <winrt/base.h>

namespace urnet {
struct SidecarShellSnapshot;
}

namespace urnw::sidecar {

class Areas;

struct SettingsRow {
  winrt::hstring title;
  // the page's route, which is the row's id
  std::string screen;

  bool operator==(const SettingsRow&) const = default;
};
struct SettingsGroup {
  winrt::hstring title;
  std::vector<SettingsRow> rows;

  bool operator==(const SettingsGroup&) const = default;
};

// The groups of the snapshot's rows, with each row that opens a page of this app. A
// row of a group without a title stays where the app as it ships has it, and is not
// among these. `toConfirm`: settings wait for the person, whose page then comes first.
std::vector<SettingsGroup> SettingsGroupsOf(const urnet::SidecarShellSnapshot& shell, const Areas& areas,
                                            bool toConfirm);

}  // namespace urnw::sidecar
