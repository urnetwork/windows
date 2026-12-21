// The Windows split tunnel adapter's pure half (sdk SplitTunnelAdapter,
// SPLIT-TUNNEL.md): the plan the sdk derives from the rules and this PC's
// capabilities, as the service enforces it (proto::SetSplitTunnel). The sdk
// decides every set; this only names them in the service's terms:
//   * the driver's {paths, allowlist}: the bypass apps in denylist mode, the
//     tunnel apps (included and pinned) in allowlist mode, none otherwise;
//   * the pinned apps, which the service's flow-owner lookup answers for;
//   * the bypass host rules' hosts, whose addresses the firewall lets out in
//     every state, the kill switch's included.
// The plan arrives from the session's enforcement (DeviceRemote
// OpenSplitTunnelEnforcement), or, with no session, from the stored rules
// (NewSplitTunnelPlan over the LocalState), so the kill switch's floor follows
// the rules while disconnected too. Spec: app/tools/split-tunnel-adapter-tests.cpp.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::splitadapter {

// The plan's app modes (sdk SplitAppMode*).
inline constexpr std::string_view kAppModeDenylist = "denylist";
inline constexpr std::string_view kAppModeAllowlist = "allowlist";
// The host mode whose hosts go outside the tunnel (sdk SplitModeBypass).
inline constexpr std::string_view kModeBypass = "bypass";

// What the service enforces (proto::SetSplitTunnel's fields).
struct ServiceRules {
  std::vector<std::string> paths;
  bool allowlist = false;
  std::vector<std::string> pinned;
  std::vector<std::string> bypassRoutes;
  bool operator==(const ServiceRules&) const = default;
};

namespace detail {
template <class List>
std::vector<std::string> Values(const std::optional<List>& list) {
  if (!list) return {};
  return std::vector<std::string>(list->begin(), list->end());
}
}  // namespace detail

// The service's rules for `plan` (urnet::SplitTunnelPlan, or a spec's stand-in
// with the same fields) and the hosts the bypass rules name.
template <class Plan>
ServiceRules RulesOf(const Plan& plan, std::vector<std::string> bypassRoutes) {
  ServiceRules rules;
  if (plan.AppMode == kAppModeAllowlist) {
    rules.paths = detail::Values(plan.TunnelAppIds);
    rules.allowlist = !rules.paths.empty();
  } else if (plan.AppMode == kAppModeDenylist) {
    rules.paths = detail::Values(plan.BypassAppIds);
  }
  rules.pinned = detail::Values(plan.PinnedAppIds);
  rules.bypassRoutes = std::move(bypassRoutes);
  return rules;
}

// The hosts of the rules in bypass mode, in rule order: `modeOf` is the sdk's
// SplitRuleModeOf, so a legacy plain Local rule counts as the sdk reads it.
template <class OverrideList, class ModeOf>
std::vector<std::string> BypassRoutesOf(const OverrideList& overrides, ModeOf&& modeOf) {
  std::vector<std::string> routes;
  for (const auto& over : overrides) {
    if (!over.Hosts || modeOf(over) != kModeBypass) continue;
    for (const auto& host : *over.Hosts) routes.push_back(host);
  }
  return routes;
}

}  // namespace urnw::splitadapter
