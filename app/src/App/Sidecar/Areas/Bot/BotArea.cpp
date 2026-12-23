// The Bot section's screens (DESIGN-UI.md T1 on), but for those Account opens.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>

#include "Sidecar/Areas/Bot/RunSamples.h"
#include "Sidecar/Areas/Bot/RunScreen.h"
#include "Sidecar/Areas/Bot/SessionsScreen.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar {

void AddBot(Areas& areas) {
  const auto link = std::make_shared<bot::RunLink>();
  areas.AddScreen("T1", bot::MakesRun(link));
  areas.AddScreen("T9", bot::MakesSessions(link));
  bot::AddRunSamples(areas);
  bot::AddSessionSamples(areas);
}

}  // namespace urnw::sidecar
