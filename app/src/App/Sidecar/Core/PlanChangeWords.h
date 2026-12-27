// The words of a change of the monthly plan (DESIGN-UI.md T7, owner decision C44), as keys
// of the texts, for the ids of the sdk (sidecar_compute_change.go), which chooses the
// sentence.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// A question's or an answer's one line, with what its text takes, in this order. A line
// that this app doesn't know has no key, and is never agreed to.
struct PlanChangeLine {
  const char* key = nullptr;
  enum class Takes { Nothing, PlanDateNextPrice, PlanDateNextPriceOther, PlanPriceDateOther, PlanDatePrice, NextDate, PlanDate };
  Takes takes = Takes::Nothing;
};

inline PlanChangeLine PlanChangeLineOf(std::string_view line) {
  using Takes = PlanChangeLine::Takes;
  if (line == "change") return {"compute_change_line_change", Takes::PlanDateNextPrice};
  if (line == "change_instead") return {"compute_change_line_change_instead", Takes::PlanDateNextPriceOther};
  if (line == "keep") return {"compute_change_line_keep", Takes::PlanPriceDateOther};
  if (line == "renew") return {"compute_change_line_renew", Takes::PlanDatePrice};
  if (line == "changed") return {"compute_change_line_changed", Takes::NextDate};
  if (line == "changed_later") return {"compute_change_line_changed_later", Takes::NextDate};
  if (line == "kept") return {"compute_change_line_kept", Takes::PlanDate};
  if (line == "kept_later") return {"compute_change_line_kept_later", Takes::PlanDate};
  if (line == "store_has_it") return {"compute_change_line_store_has_it"};
  if (line == "store_asks_others") return {"compute_change_line_store_asks_others"};
  return {};
}

// What a button does at the renewal, "" and what this app doesn't know: no button.
inline const char* PlanAtRenewalKey(std::string_view act) {
  if (act == "change") return "compute_change_at_renewal";
  if (act == "keep") return "compute_change_keep_plan";
  if (act == "renew") return "compute_change_renew_plan";
  return nullptr;
}

// Where the plan is changed, null for here.
inline const char* PlanChangeWhereKey(std::string_view where) {
  if (where == "app_store") return "compute_change_in_app_store";
  if (where == "google_play") return "compute_change_in_google_play";
  if (where == "google_play_page") return "compute_change_in_google_play_page";
  if (where == "elsewhere") return "compute_plan_change_there";
  return nullptr;
}

}  // namespace urnw::sidecar
