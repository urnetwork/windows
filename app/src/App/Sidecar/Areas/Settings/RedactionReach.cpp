// See RedactionReach.h.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/RedactionReach.h"

#include <string>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {

using kit::hstring;

void AddCopies(std::vector<hstring>& lines, const std::vector<urnet::SidecarPrivacyCaveat>& copies) {
  for (const urnet::SidecarPrivacyCaveat& copy : copies) {
    const hstring place =
        FactsLine({NameText(copy.Provider), NameText(copy.Model), EvidenceWords(copy.Label), AgoText(copy.AtMs)});
    if (!place.empty()) lines.push_back(Say("private_already_sent", std::wstring{place}));
    if (copy.Rotate || copy.Possible) lines.push_back(Loc("private_sent"));
  }
}

std::vector<hstring> ReachLines(const urnet::SidecarPrivacySnapshot& now) {
  std::vector<hstring> lines;
  if (!now.Unreached.empty()) lines.push_back(Loc("private_unreached"));
  if (0 < now.ExportCount) {
    lines.push_back(SayCount("private_exports_hold", now.ExportCount, bot::CountIn(now.ExportCount)));
  }
  if (now.NeverLeft) lines.push_back(Loc("private_never_left"));
  AddCopies(lines, ValuesOf(now.Caveats));
  return lines;
}

}  // namespace urnw::sidecar::settings
