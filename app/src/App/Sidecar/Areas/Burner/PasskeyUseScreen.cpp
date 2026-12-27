// "Sign in with this passkey": which site and account a saved passkey is for, and the way to
// the site, where the browser asks Burner for it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Passkey = urnet::SidecarPasskeyUseViewController;
using PasskeySnapshot = std::decay_t<decltype(*std::declval<Passkey>().getSnapshot())>;

class PasskeyUseScreen final : public ControllerScreen<Passkey, PasskeySnapshot> {
 public:
  explicit PasskeyUseScreen(const ScreenContext& context) : ControllerScreen(context, Loc("passkey_use_title")) {}

  void Connect() {
    Open([entry = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openPasskeyUseViewController(api, entry);
    });
  }

  void Draw(const PasskeySnapshot* snapshot) override {
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("burner_category_login_unavailable")),
                                        .failed = std::wstring(Loc("load_failed"))}));
    if (snapshot && HasContent(*snapshot)) {
      const std::wstring site = InSentence(snapshot->site);
      items.push_back({.key = "passkey",
                       .part = kit::Group{{{.key = "passkey",
                                            .title = NameText(snapshot->site),
                                            .whole = true,
                                            .supporting = NameText(snapshot->username)}}}});
      items.push_back({.key = "body", .part = kit::Words{Say("passkey_use_body", site)}});
      if (!snapshot->url.empty()) {
        items.push_back({.key = "open",
                         .part = kit::Actions{.actions = {{.label = Say("passkey_use_open", site),
                                                           .run = [url = snapshot->url] { OpenLink(url); }}},
                                              .primary = true}});
      }
      if (!snapshot->ready && snapshot->can_connect) {
        items.push_back(MessageItem("connect", Loc("passkey_use_connect"),
                                    kit::Action{.label = Loc("browsers_title"),
                                                .run = [open = context().open] { open({place::kBrowsers}); }}));
      }
    }
    Show(std::move(items));
  }
};

}  // namespace

ScreenPtr MakePasskeyUse(const ScreenContext& context) {
  auto screen = std::make_shared<PasskeyUseScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewPasskeyUse(const ScreenContext& context, const std::string& passkey) {
  auto screen = std::make_shared<PasskeyUseScreen>(context);
  screen->ShowSample(SnapshotOf<PasskeySnapshot>(passkey).value_or(PasskeySnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
