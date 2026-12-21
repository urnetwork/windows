// What one host split rule does, as the split-rules sheet and the connect
// page's rule rows label it. Before, both labelled every rule by its route
// alone: the sheet drew a fixed "Local" chip on each, the inspector's Block,
// Allow and Use-the-tunnel rules included, and the connect page called every
// rule that was not Local "remote"; the per-app rules, which carry no host,
// were listed there too as empty rows. Each rule now shows what it does: its
// block override (Blocked, or Allowed for a rule that lifts a block) and its
// route (Local, else Always tunnel, Local winning as connect resolves it). A
// pin keeps its host inside the tunnel, so it reads Always tunnel too: Windows
// has no pin rule of its own yet, and the sdk's rules view controller brings
// the pin's own label when the shared rule screens land. The per-app rules
// have their own sheet and are not host rules.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>
#include <vector>

namespace urnw {

// The colour a badge carries: amber around the tunnel, green through it, red
// blocked, as the connections table colours the same decisions.
enum class SplitRuleTone { Bypass, Tunnel, Block };

struct SplitRuleBadge {
  std::string_view key;  // a localized string's key
  SplitRuleTone tone;
  bool operator==(const SplitRuleBadge&) const = default;
};

// A rule's overrides, as the sdk's BlockActionOverride holds them.
struct SplitRuleFacts {
  bool hasBlock = false;
  bool block = false;
  bool hasRoute = false;
  bool routeLocal = false;
  bool pin = false;
  bool operator==(const SplitRuleFacts&) const = default;
};

// The badges of one rule, the block first. Empty for a rule with neither.
inline std::vector<SplitRuleBadge> SplitRuleBadges(const SplitRuleFacts& f) {
  std::vector<SplitRuleBadge> out;
  if (f.hasBlock) {
    out.push_back(f.block ? SplitRuleBadge{"blocked", SplitRuleTone::Block}
                          : SplitRuleBadge{"allowed", SplitRuleTone::Tunnel});
  }
  if (f.hasRoute) {
    out.push_back(f.routeLocal ? SplitRuleBadge{"local", SplitRuleTone::Bypass}
                               : SplitRuleBadge{"adv_always_tunnel", SplitRuleTone::Tunnel});
  }
  return out;
}

}  // namespace urnw
