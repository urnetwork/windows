// SPDX-License-Identifier: MPL-2.0
// How well a model kept what was sent to it, from its attestation's label. A person
// decides by it, so each level has words of its own and none passes for another.
#pragma once

#include <string_view>

namespace urnw::sidecar {

// The key of a level's words, "" for one that this build doesn't know: its code is shown
// then, so that it isn't missed. `alone`: no page behind the words says more, so they say
// too that the machine's holder is known.
inline std::string_view EvidenceKey(std::string_view label, bool alone) {
  if (label == "A2" && alone) return "bot_run_badge_tee_holder";
  if (label == "A2" || label == "A1") return "bot_run_badge_tee";
  // the provider's word for it, never a TEE's
  if (label == "AP") return "bot_run_badge_provider";
  if (label == "none") return "bot_run_badge_none";
  if (label == "local") return "bot_run_badge_local";
  return "";
}

}  // namespace urnw::sidecar
