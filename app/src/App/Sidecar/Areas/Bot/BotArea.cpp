// The Bot section's screens (DESIGN-UI.md T1 on), but for those Account opens.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>

#include "Sidecar/Areas/Bot/AgentScreen.h"
#include "Sidecar/Areas/Bot/AgentSettingsScreen.h"
#include "Sidecar/Areas/Bot/AttachedScreen.h"
#include "Sidecar/Areas/Bot/CalendarOffer.h"
#include "Sidecar/Areas/Bot/ExitsScreen.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/FileScreen.h"
#include "Sidecar/Areas/Bot/GitScreen.h"
#include "Sidecar/Areas/Bot/HarnessesScreen.h"
#include "Sidecar/Areas/Bot/InstructionsScreen.h"
#include "Sidecar/Areas/Bot/KeptScreen.h"
#include "Sidecar/Areas/Bot/LeftOpenScreen.h"
#include "Sidecar/Areas/Bot/MentorScreen.h"
#include "Sidecar/Areas/Bot/ModelSettingsScreen.h"
#include "Sidecar/Areas/Bot/PickerScreen.h"
#include "Sidecar/Areas/Bot/PlansScreen.h"
#include "Sidecar/Areas/Bot/ProvidersScreen.h"
#include "Sidecar/Areas/Bot/RemoteScreen.h"
#include "Sidecar/Areas/Bot/RunSamples.h"
#include "Sidecar/Areas/Bot/RunScreen.h"
#include "Sidecar/Areas/Bot/SessionsScreen.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Bot/TuningScreen.h"
#include "Sidecar/Areas/GoApps/GoAppBuildScreen.h"
#include "Sidecar/Areas/GoApps/GoAppLogScreen.h"
#include "Sidecar/Areas/GoApps/GoAppScreen.h"
#include "Sidecar/Areas/GoApps/GoAppsGroup.h"
#include "Sidecar/Areas/Programs/ProgramsArea.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar {

void AddBot(Areas& areas) {
  bot::ClearCalendarFiles();
  const auto link = std::make_shared<bot::RunLink>();
  const auto feed = std::make_shared<bot::FeedLink>();
  areas.AddScreen("T1", bot::MakesRun(link));
  *areas.openAgent() = [link](const ScreenContext& context, const std::string& agentId) {
    bot::GoToSession(context, *link, agentId);
  };
  areas.AddScreen("T9", bot::MakesSessions(link));
  bot::AddHarnesses(areas);
  bot::AddAgent(areas, link, feed);
  bot::AddFeed(areas, link, feed);
  bot::AddLeftOpen(areas, link);
  bot::AddKept(areas);
  bot::AddTuning(areas);
  bot::AddInstructions(areas);
  bot::AddAttachedRuns(areas);
  bot::AddRemoteSession(areas);
  bot::AddExits(areas);
  bot::AddPicker(areas, link);
  bot::AddMentor(areas, link);
  bot::AddModelSettings(areas, link);
  bot::AddTiers(areas);
  bot::AddProviders(areas);
  bot::AddPlans(areas);
  bot::AddAgentSettings(areas);
  bot::AddGit(areas);
  bot::AddFiles(areas);
  bot::AddPrograms(areas, link);
  bot::AddGoAppsPage(areas);
  bot::AddGoApp(areas);
  bot::AddGoAppBuild(areas);
  bot::AddGoAppLog(areas);
  bot::AddRunSamples(areas);
  bot::AddCalendarOfferPreviews(areas);
  bot::AddSessionSamples(areas);
}

}  // namespace urnw::sidecar
