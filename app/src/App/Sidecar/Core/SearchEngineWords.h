// Who a web search went to, and why another company answered it (decision 1498), as keys of
// the words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why a choice can't be made. One that is off for a reason this app doesn't know can't be
// made either. Null where it can.
inline const char* SearchEngineOffKey(std::string_view state) {
  if (state.empty()) return nullptr;
  if (state == "team_off") return "models_search_engine_team_off";
  // the person's own switch, or their Team's: the sentence has the tier's name, not the company's
  if (state == "tier_off") return "models_search_engine_tier_off";
  return "models_search_engine_not_offered";
}

// That a company was asked first and another answered. Whatever the reason, the first may
// have read the search, so there is always a sentence.
inline const char* SearchPassedKey(std::string_view reason) {
  if (reason == "refused") return "thread_search_passed_refused";
  if (reason == "rate_limited") return "thread_search_passed_busy";
  if (reason == "price" || reason == "payee") return "thread_search_passed_payment";
  if (reason == "closed") return "thread_search_passed_closed";
  return "thread_search_passed_unavailable";
}

}  // namespace urnw::sidecar
