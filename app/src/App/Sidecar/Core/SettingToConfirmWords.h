// What a setting that waits for the person since a device was removed is called, and why it
// waits (owner decision 1452), as keys of the words. Null for what this app doesn't know: a
// setting then shows by its own name, and a reason without a sentence.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// The name that the setting has on its own page.
inline const char* SettingNameKey(std::string_view setting) {
  if (setting == "approvals") return "settings_auto_approval_title";
  if (setting == "models.allow") return "models_allow";
  if (setting == "models.tiers") return "model_tiers_title";
  if (setting == "models.tee_only") return "models_tee_only";
  if (setting == "models.residency") return "models_residency";
  if (setting == "models.egress") return "settings_confirm_name_egress";
  if (setting == "models.any_seller") return "models_any_seller";
  if (setting == "models.mcp_mail") return "settings_confirm_name_mcp_mail";
  if (setting == "models.sign_in_mail") return "settings_confirm_name_sign_in_mail";
  if (setting == "models.search_engine") return "models_search_engine";
  if (setting == "harness.cache_longer") return "models_cache_longer";
  if (setting == "deadline_defaults") return "settings_confirm_name_deadlines";
  if (setting == "compute.disclosures") return "settings_confirm_name_disclosures";
  if (setting == "compute.indexer_grant") return "settings_confirm_name_indexer";
  if (setting == "programs") return "settings_confirm_name_programs";
  if (setting == "instructions") return "agent_prefs_instructions";
  return nullptr;
}

// A sentence with the removed device's name in it, but for "unread".
inline const char* SettingReasonKey(std::string_view reason) {
  if (reason == "written") return "settings_confirm_reason_written";
  if (reason == "reset") return "settings_confirm_reason_reset";
  if (reason == "unread") return "settings_confirm_reason_unread";
  if (reason == "unclear") return "settings_confirm_reason_unclear";
  if (reason == "other") return "settings_confirm_reason_other";
  return nullptr;
}

}  // namespace urnw::sidecar
