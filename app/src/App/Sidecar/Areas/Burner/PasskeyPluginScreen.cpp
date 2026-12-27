// Passkeys in Windows' page, from Burner settings: whether Windows asks Burner for a passkey, and
// the way to the page of Windows' settings that decides it (PasskeyPlugin.h).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/PasskeyPlugin.h"

namespace urnw::sidecar::burner {

using pages::Loc;
using passkeys::Standing;

namespace {

class PasskeyPluginScreen final : public Screen {
 public:
  explicit PasskeyPluginScreen(const ScreenContext& context) : Screen(context, Loc("passkey_system_title")) {
    if (auto* plugin = PasskeyPlugin::Current()) {
      plugin->SetOnChanged(this, [this] { Draw(); });
      plugin->Look();
    }
    Draw();
  }
  ~PasskeyPluginScreen() override {
    if (auto* plugin = PasskeyPlugin::Current()) plugin->SetOnChanged(this, {});
  }

 private:
  static void TurnOn() {
    if (auto* now = PasskeyPlugin::Current()) now->TurnOn();
  }

  void Draw() {
    PasskeyPlugin* plugin = PasskeyPlugin::Current();
    const Standing standing = plugin ? plugin->standing() : Standing::Old;
    std::vector<kit::Item> items{{.key = "line", .part = kit::Words{Loc("passkey_system_line")}}};
    if (standing == Standing::Old) {
      items.push_back(MessageItem("old", Loc("passkey_system_old")));
    } else if (standing == Standing::On) {
      // switched off where it was switched on
      std::vector<kit::Row> rows{{.key = "on",
                                  .title = Loc("passkey_system_title"),
                                  .end = kit::End::Go(kit::Dot::Good, Loc("on")),
                                  .press = [] { TurnOn(); }}};
      items.push_back({.key = "standing", .part = kit::Group{std::move(rows)}});
    } else if (standing != Standing::Unknown) {
      items.push_back({.key = "turn-on",
                       .part = kit::Actions{.actions = {{.label = Loc("passkey_system_turn_on"), .run = [] { TurnOn(); }}},
                                            .primary = true}});
      if (standing == Standing::Refused) AddSaid(items, "refused", Loc("passkey_system_failed"), kit::Tone::Caution);
    }
    Show(std::move(items));
  }
};

}  // namespace

ScreenPtr MakePasskeysInWindows(const ScreenContext& context) { return std::make_shared<PasskeyPluginScreen>(context); }

}  // namespace urnw::sidecar::burner
