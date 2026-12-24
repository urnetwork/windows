// What one host split rule does, as the split-rules sheet and the connect
// page's rule rows label it, from the mode the sdk reads it in
// (SplitRulesViewController's rows; sdk SplitMode*). Before, both labelled
// every rule by its route alone: the sheet drew a fixed "Local" chip on each,
// the inspector's Block, Allow and Use-the-tunnel rules included, and the
// connect page called every rule that was not Local "remote". A pin keeps its
// hosts inside the tunnel, so it reads Always tunnel until the pin's own
// label is tagged for Windows in the localizations store.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string_view>

namespace urnw {

// The colour a badge carries: amber around the tunnel, green through it, red
// blocked, as the connections table colours the same decisions.
enum class SplitRuleTone { Bypass, Tunnel, Block };

struct SplitRuleBadge {
  std::string_view key;  // a localized string's key
  SplitRuleTone tone;
  bool operator==(const SplitRuleBadge&) const = default;
};

// The badge of a rule in `mode`; none for a mode this build does not know.
inline std::optional<SplitRuleBadge> SplitRuleBadgeFor(std::string_view mode) {
  if (mode == "bypass") return SplitRuleBadge{"local", SplitRuleTone::Bypass};
  if (mode == "tunnel" || mode == "pin") return SplitRuleBadge{"adv_always_tunnel", SplitRuleTone::Tunnel};
  if (mode == "block") return SplitRuleBadge{"blocked", SplitRuleTone::Block};
  if (mode == "allow") return SplitRuleBadge{"allowed", SplitRuleTone::Tunnel};
  return std::nullopt;
}

}  // namespace urnw
