// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PlanCards.h"

#include <algorithm>
#include <string>
#include <utility>

#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

namespace {

hstring SuggestionWords(const std::string& suggestion) {
  if (suggestion == urnet::SidecarComputeSuggestionBurner) return Loc("compute_tier_burner");
  if (suggestion == urnet::SidecarComputeSuggestionBot) return Loc("compute_tier_bot");
  if (suggestion == urnet::SidecarComputeSuggestionCompute) return Loc("compute_tier_suggest");
  return {};
}

}  // namespace

void AddFirstSuggestion(std::vector<kit::Item>& items, const ScreenContext& context, const char* own,
                        std::function<void()> start) {
  const Plans::Snapshot* now = context.plans->now();
  const std::string suggestion = now ? now->suggestion : std::string();
  const hstring words = SuggestionWords(suggestion);
  if (words.empty()) return;
  kit::Row row{.key = "suggestion", .title = words, .whole = true};
  row.end = kit::End::Act({.label = Loc("dismiss"), .run = [plans = context.plans, suggestion] {
                             plans->Act([suggestion](const Plans::Controller& c) {
                               c.advanceSuggestion(suggestion, false);
                             });
                           }});
  if (suggestion == own) {
    row.press = std::move(start);
  } else if (suggestion == urnet::SidecarComputeSuggestionCompute) {
    row.press = [plans = context.plans] { plans->Open(urnet::SidecarComputeSheetPlans, "enclave"); };
  } else {
    const bool isBurner = suggestion == urnet::SidecarComputeSuggestionBurner;
    row.press = [follow = context.follow, section = isBurner ? Section::Burner : Section::Bot] { follow(section, {}); };
  }
  items.push_back({.key = "suggestion", .part = kit::Group{{std::move(row)}}});
}

void UseFirstSuggestion(const ScreenContext& context, const char* own) {
  const Plans::Snapshot* now = context.plans->now();
  if (!now || now->suggestion != own) return;
  context.plans->Act([used = now->suggestion](const Plans::Controller& c) { c.advanceSuggestion(used, true); });
}

void AddPlanRequests(std::vector<kit::Item>& items, const ScreenContext& context) {
  const Plans::Snapshot* now = context.plans->now();
  if (!now || ValuesOf(now->requests).empty()) return;
  kit::Group group;
  for (const auto& request : *now->requests) {
    const auto& plans = ValuesOf(now->plans);
    const auto plan =
        std::find_if(plans.begin(), plans.end(), [&](const auto& row) { return row.plan == request.plan; });
    const std::wstring what = InSentence(plan == plans.end() ? Loc("compute_add_credit") : PlanName(*plan));
    kit::Row row{.key = "request-" + request.key, .whole = true, .supporting = ForWords(request.action)};
    row.title = request.member_name.empty()
                    ? Say("compute_request_from_member", what)
                    : Say("compute_request_from", InSentence(request.member_name), what);
    row.end = kit::End::Go();
    row.press = [plans = context.plans, key = request.key] { plans->OpenRequest(key); };
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "requests-title", .part = kit::SectionTitle{Loc("compute_plans_title")}});
  items.push_back({.key = "requests", .part = std::move(group)});
}

hstring IndexerOfferWords(const ScreenContext& context) {
  const Plans::Snapshot* now = context.plans->now();
  return now && now->current_plan == "mini" ? Loc("compute_tier_indexer") : hstring{};
}

}  // namespace urnw::sidecar::compute
