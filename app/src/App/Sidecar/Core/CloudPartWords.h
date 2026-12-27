// The words for what a machine consists of in the person's own cloud, what its delete left
// there, and the refusals that come with both (sidecar_cloud_part_rules.go). Which parts
// there are, and how each stands, is the sdk's to say.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

struct CloudPartName {
  std::string_view kind;
  const char* word;
};
inline constexpr CloudPartName kCloudPartNames[] = {
    {"vm", "cloud_part_vm"},           {"disk", "cloud_part_disk"},       {"boot_disk", "cloud_part_boot_disk"},
    {"address", "cloud_part_address"}, {"network", "cloud_part_network"}, {"access", "cloud_part_access"},
    {"stack", "cloud_part_stack"},
};
// Null for a kind that this app doesn't know: the cloud's own name stands for it.
constexpr const char* CloudPartWord(std::string_view kind) {
  for (const CloudPartName& name : kCloudPartNames) {
    if (name.kind == kind) return name.word;
  }
  return nullptr;
}

// Whether the cloud bills for it now.
constexpr bool CloudPartBills(bool costs, std::string_view state) { return costs && state != "gone"; }

// What a delete left: one that may go on costing money says so, whether or not anybody can
// tell that it is there.
constexpr const char* CloudLeftWord(bool costs, std::string_view state) {
  if (costs) return "cloud_left_costs";
  return state == "maybe" ? "cloud_left_maybe" : "cloud_left_free";
}

// The refusals that are always in the app's own words, never in the cloud's.
struct CloudRefusal {
  std::string_view id;
  const char* word;
  bool namesCloud = false;
};
inline constexpr CloudRefusal kCloudRefusals[] = {
    {"CLOUD_LEFT", "cloud_error_left", true},
    {"not_confirmed", "cloud_error_not_confirmed"},
    {"CLOUD_NOT_RELEASED", "cloud_setup_test_version"},
    {"console_link", "cloud_error_console_link"},
};
constexpr const CloudRefusal* CloudRefusalOf(std::string_view errorId) {
  for (const CloudRefusal& refusal : kCloudRefusals) {
    if (refusal.id == errorId) return &refusal;
  }
  return nullptr;
}

}  // namespace urnw::sidecar
