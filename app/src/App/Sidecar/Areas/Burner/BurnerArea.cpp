// Burner's screens: B1 to B26, mail and logins (DESIGN-UI.md Burner).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/BurnerRules.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/MailFileSheet.h"
#include "Sidecar/Areas/Burner/OutgoingRules.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar {

namespace burner {

void OpenPairing(const ScreenContext& context) { context.follow(Section::Account, {{"ST3"}, {"ST18"}}); }

void OpenStoreIndexer(const ScreenContext& context) { context.open({place::kIndexer}); }

void OpenTeam(const ScreenContext& context) { context.follow(Section::Account, {{"TM1"}}); }

}  // namespace burner

void AddBurner(Areas& areas) {
  namespace place = burner::place;
  const auto shared = std::make_shared<burner::Shared>();
  burner::ClearMailFiles();
  areas.AddScreen("B1", burner::MakeHome);
  // a list, and a message from it, which knows the ones beside it
  for (const char* list : {place::kAllInboxes, place::kInbox, place::kCategoryInbox}) {
    areas.AddScreen(list, [shared](const ScreenContext& context) { return burner::MakeMailList(context, shared); });
  }
  areas.AddScreen(place::kMessage,
                  [shared](const ScreenContext& context) { return burner::MakeMessage(context, shared); });
  for (const char* compose : {place::kCompose, place::kReply, place::kForward, place::kFromLink, place::kKept}) {
    areas.AddScreen(compose, burner::MakeCompose);
  }
  areas.AddScreen(place::kOutbox, burner::MakeOutbox);
  areas.AddScreen(place::kCategory, burner::MakeCategory);
  areas.AddScreen(place::kNewCategory, burner::MakeNewCategory);
  areas.AddScreen(place::kGroup, burner::MakeGroup);
  areas.AddScreen(place::kNewGroup, burner::MakeNewGroup);
  areas.AddScreen(place::kSearch, burner::MakeSearchScreen);
  areas.AddScreen(place::kMailTools, burner::MakeMailTools);
  areas.AddScreen(place::kForwarding, burner::MakeForwarding);
  areas.AddScreen(place::kQuickLogin, burner::MakeQuickLogin);
  areas.AddScreen(place::kPasskeysInWindows, burner::MakePasskeysInWindows);
  areas.AddScreen(place::kIndexer, burner::MakeIndexer);
  areas.AddScreen(place::kRecords, burner::MakeRecords);
  for (const char* cleanup : {place::kCleanup, place::kBlockSender, place::kChangeSender}) {
    areas.AddScreen(cleanup, burner::MakeCleanup);
  }
  areas.AddScreen(place::kBlocked, burner::MakeBlocked);
  areas.AddScreen(place::kRules, burner::MakeRules);
  areas.AddScreen(place::kSpam, burner::MakeSpam);
  areas.AddScreen(place::kBrowsers, burner::MakeBrowsers);
  areas.AddScreen(place::kPasskeyUse, burner::MakePasskeyUse);
  burner::AddPreviews(areas);
}

}  // namespace urnw::sidecar
