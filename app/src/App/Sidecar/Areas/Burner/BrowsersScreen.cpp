// Web browsers: those that fill in logins from Burner, and where the extension is.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Browsers = urnet::SidecarBrowsersViewController;
using BrowsersSnapshot = urnet::SidecarBrowsersSnapshot;
using Browser = urnet::SidecarBrowser;

class BrowsersScreen final : public ControllerScreen<Browsers, BrowsersSnapshot> {
 public:
  explicit BrowsersScreen(const ScreenContext& context) : ControllerScreen(context, Loc("browsers_title")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openBrowsersViewController(api); });
  }

  void Draw(const BrowsersSnapshot* snapshot) override {
    std::vector<kit::Item> items;
    items.push_back({.key = "explain", .part = kit::Words{Loc("browsers_explain")}});
    if (snapshot && snapshot->blocked == urnet::SidecarBrowsersBlockedSandbox) {
      items.push_back(MessageItem("sandbox", Loc("browsers_sandbox")));
      Show(std::move(items));
      return;
    }
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("browsers_none")),
                                        .failed = std::wstring(Loc("load_failed"))}));
    if (snapshot) {
      if (HasContent(*snapshot)) {
        for (const Browser& browser : ValuesOf(snapshot->browsers)) AddBrowser(items, browser);
      }
      kit::Group stores;
      for (const auto& store : ValuesOf(snapshot->stores)) {
        stores.rows.push_back({.key = "store-" + store.name,
                               .title = NameText(store.name),
                               .end = kit::End::Go(),
                               .press = [url = store.url] { OpenLink(url); }});
      }
      if (!stores.rows.empty()) {
        items.push_back({.key = "stores-title", .part = kit::SectionTitle{Loc("browsers_extension")}});
        items.push_back({.key = "stores", .part = std::move(stores)});
      }
    }
    Show(std::move(items));
  }

 private:
  void AddBrowser(std::vector<kit::Item>& items, const Browser& browser) {
    const std::string key = "browser-" + browser.id;
    const bool removing = IsRunning(browser.task);
    kit::Row row{.key = key,
                 .title = NameText(browser.name),
                 .supporting = FactsLine({Say("browsers_connected", InSentence(DayText(browser.paired_millis))),
                                          browser.used_millis == 0
                                              ? Loc("browsers_not_used")
                                              : Say("browsers_used", InSentence(DayText(browser.used_millis)))})};
    row.end = removing ? kit::End::Busy(Loc("disconnect"))
                       : kit::End::Act({.label = Loc("disconnect"),
                                        .run = [this, id = browser.id, name = browser.name] { AskToDisconnect(id, name); },
                                        .danger = true,
                                        .enabled = browser.can_act});
    items.push_back({.key = key, .part = kit::Group{{std::move(row)}}});
    if (browser.task) AddSaid(items, key + "-said", ChangeTaskText(browser.task), kit::Tone::Caution);
  }

  void AskToDisconnect(const std::string& id, const std::string& name) {
    Ask({.title = Say("browsers_disconnect_title", InSentence(name)),
         .text = Loc("browsers_disconnect_body"),
         .action = {.label = Loc("disconnect"),
                    .run = [this, id] { Act([id](const Browsers& browsers) { browsers.remove(id); }); },
                    .danger = true}});
  }
};

}  // namespace

ScreenPtr MakeBrowsers(const ScreenContext& context) {
  auto screen = std::make_shared<BrowsersScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewBrowsers(const ScreenContext& context, const std::string& browsers) {
  auto screen = std::make_shared<BrowsersScreen>(context);
  screen->ShowSample(SnapshotOf<BrowsersSnapshot>(browsers).value_or(BrowsersSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
