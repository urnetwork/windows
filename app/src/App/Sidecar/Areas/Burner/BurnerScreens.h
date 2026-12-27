// Burner's screens, as its area adds them (BurnerArea.cpp) and its previews draw them
// (BurnerPreviews.cpp). A screen's constructor makes what never changes, Connect opens
// its controllers, and Draw shows a snapshot: a preview calls Draw alone, with one it
// wrote.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::burner {

using ScreenPtr = std::shared_ptr<Screen>;

// What Burner's screens share while the shell is open: the list of mail a message was
// opened from, which knows the messages beside it.
struct Shared {
  // Asks for the key of the message beside `key`, "" for none, and answers on the UI
  // thread. Empty while no list is open.
  std::function<void(const std::string& key, bool older, std::function<void(std::string)> answer)> neighbor;
  // which list set `neighbor`, so that no other clears it
  const void* list = nullptr;
  // the list is another one, or its messages changed; by the message that asks
  std::map<const void*, std::function<void()>> listed;
};
using SharedPtr = std::shared_ptr<Shared>;

// Pairs this device with the one that has the mail (ST18), in Storage's own screens.
void OpenPairing(const ScreenContext& context);
// A device that keeps the mail and files (B10).
void OpenStoreIndexer(const ScreenContext& context);
// The network's people (TM1), where a group's are asked in.
void OpenTeam(const ScreenContext& context);

ScreenPtr MakeHome(const ScreenContext& context);
ScreenPtr MakeMailList(const ScreenContext& context, const SharedPtr& shared);
ScreenPtr MakeMessage(const ScreenContext& context, const SharedPtr& shared);
// A new message, an answer, one sent on, or one the Outbox holds, by the route.
ScreenPtr MakeCompose(const ScreenContext& context);
ScreenPtr MakeOutbox(const ScreenContext& context);
ScreenPtr MakeCategory(const ScreenContext& context);
ScreenPtr MakeNewCategory(const ScreenContext& context);
ScreenPtr MakeGroup(const ScreenContext& context);
ScreenPtr MakeNewGroup(const ScreenContext& context);
ScreenPtr MakeSearchScreen(const ScreenContext& context);
// The inboxes, or one's tools.
ScreenPtr MakeMailTools(const ScreenContext& context);
// The one address outside the network that copies of new mail go to.
ScreenPtr MakeForwarding(const ScreenContext& context);
// Find a login: its window and its shortcut.
ScreenPtr MakeQuickLogin(const ScreenContext& context);
// Whether Windows asks Burner for passkeys.
ScreenPtr MakePasskeysInWindows(const ScreenContext& context);
ScreenPtr MakeIndexer(const ScreenContext& context);
// Burner settings, or one domain's records.
ScreenPtr MakeRecords(const ScreenContext& context);
// The wizard, a message's sender, or one decision to change, by the route.
ScreenPtr MakeCleanup(const ScreenContext& context);
ScreenPtr MakeBlocked(const ScreenContext& context);
ScreenPtr MakeRules(const ScreenContext& context);
ScreenPtr MakeSpam(const ScreenContext& context);
// The web browsers that fill in logins, and how to use one saved passkey.
ScreenPtr MakeBrowsers(const ScreenContext& context);
ScreenPtr MakePasskeyUse(const ScreenContext& context);

void AddPreviews(Areas& areas);
// Each draws a snapshot a preview wrote, as JSON, without a controller.
ScreenPtr PreviewHome(const ScreenContext& context, const std::string& home, const std::string& outbox,
                      const std::string& records);
ScreenPtr PreviewMailList(const ScreenContext& context, const std::string& mail, const std::string& edit = {});
ScreenPtr PreviewMessage(const ScreenContext& context, const std::string& message);
// Its file's sheet, and what came of reading it, "" for not yet.
ScreenPtr PreviewMessageFile(const ScreenContext& context, const std::string& message, const std::string& file,
                             const std::string& copy);
// What a link of it asks.
ScreenPtr PreviewMessageLink(const ScreenContext& context, const std::string& message, const std::string& link);
ScreenPtr PreviewCompose(const ScreenContext& context, const std::string& compose);
// A sent message with what this device allows (AllowedDomains.h), and the question for
// `domain` over it unless that is empty.
ScreenPtr PreviewAllowing(const ScreenContext& context, const std::string& compose, const std::string& allowed,
                          const std::string& domain);
ScreenPtr PreviewOutbox(const ScreenContext& context, const std::string& outbox);
// `secret` is the text of the one that shows, which no snapshot has.
ScreenPtr PreviewCategory(const ScreenContext& context, const std::string& category, const std::string& secret);
ScreenPtr PreviewNewCategory(const ScreenContext& context, const std::string& category);
ScreenPtr PreviewGroup(const ScreenContext& context, const std::string& group);
ScreenPtr PreviewNewGroup(const ScreenContext& context, const std::string& group);
ScreenPtr PreviewSearch(const ScreenContext& context, const std::string& search);
ScreenPtr PreviewMailTools(const ScreenContext& context, const std::string& tools);
// `spam`: the page Spam's snapshot, which its row shows.
ScreenPtr PreviewMailToolsWithSpam(const ScreenContext& context, const std::string& tools, const std::string& spam);
ScreenPtr PreviewForwarding(const ScreenContext& context, const std::string& forwarding);
ScreenPtr PreviewIndexer(const ScreenContext& context, const std::string& indexer);
ScreenPtr PreviewRecords(const ScreenContext& context, const std::string& records);
ScreenPtr PreviewAllowedDomains(const ScreenContext& context, const std::string& records, const std::string& allowed);
ScreenPtr PreviewCleanup(const ScreenContext& context, const std::string& cleanup);
ScreenPtr PreviewBlocked(const ScreenContext& context, const std::string& blocked);
ScreenPtr PreviewRules(const ScreenContext& context, const std::string& rules);
// `asks`: the id of the choice whose question stands over it, "" for none.
ScreenPtr PreviewSpam(const ScreenContext& context, const std::string& spam, const std::string& asks = {});
ScreenPtr PreviewBrowsers(const ScreenContext& context, const std::string& browsers);
ScreenPtr PreviewPasskeyUse(const ScreenContext& context, const std::string& passkey);

}  // namespace urnw::sidecar::burner
