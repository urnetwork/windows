// Find a login's page, from Burner settings: opens its window (QuickLogin.h), and chooses the
// shortcut that opens it over any program, or none.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/QuickLogin.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

class QuickLoginScreen final : public Screen {
 public:
  explicit QuickLoginScreen(const ScreenContext& context) : Screen(context, Loc("quick_login_title")) { Draw(); }

  void OnShell() override { Draw(); }

 private:
  void Draw() {
    QuickLogin* quick = QuickLogin::Current();
    std::vector<kit::Item> items{{.key = "line", .part = kit::Words{Loc("quick_login_line")}}};
    if (!quick) {
      items.push_back(MessageItem("unavailable", Loc("sidecar_state_unavailable")));
      Show(std::move(items));
      return;
    }
    items.push_back({.key = "open",
                     .part = kit::Actions{.actions = {{.label = Loc("quick_login_title"),
                                                       .run =
                                                           [] {
                                                             if (auto* now = QuickLogin::Current()) now->Open();
                                                           },
                                                       .enabled = quick->isOn()}},
                                          .primary = true}});
    const quick::Shortcut* now = quick->shortcut();
    items.push_back({.key = "shortcut-title", .part = kit::SectionTitle{.text = Loc("quick_login_shortcut")}});
    kit::Choice choice{.name = Loc("quick_login_shortcut"),
                       .chosenKey = now ? std::string(now->id) : std::string(quick::kNoShortcut),
                       .chosen = [this](const std::string& id) {
                         if (auto* own = QuickLogin::Current()) own->SetShortcut(id);
                         Draw();
                       }};
    for (const quick::Shortcut* shortcut : quick->shortcuts()) {
      choice.options.push_back({.key = shortcut->id, .label = kit::hstring{shortcut->words}});
    }
    choice.options.push_back({.key = std::string(quick::kNoShortcut), .label = Loc("off")});
    items.push_back({.key = "shortcut", .part = std::move(choice)});
    if (now && quick->shortcutTaken()) {
      AddSaid(items, "taken", Say("quick_login_shortcut_taken", std::wstring(now->words)), kit::Tone::Caution);
    }
    Show(std::move(items));
  }
};

}  // namespace

ScreenPtr MakeQuickLogin(const ScreenContext& context) { return std::make_shared<QuickLoginScreen>(context); }

}  // namespace urnw::sidecar::burner
