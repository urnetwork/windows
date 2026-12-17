// The Appearance setting (owner, 2026-12-07): Dark, Light, or Auto, which
// follows Windows's app mode (Settings > Personalization > Colors, the
// AppsUseLightTheme value). Dark until the user chooses (owner, 2026-12-07:
// "The default app should be dark mode"), as the sdk's LocalState answers.
//
// The choice is stored under the words below; nothing stored, or a word this
// build does not know, reads as Dark, so a value from a later build never
// strands the app in a theme the user cannot see a way out of, and a fresh
// install never shows the light theme or follows Windows. Theme.h applies it.
//
// WinRT-free, so tools/appearance-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::appearance {

enum class Choice { Dark, Light, Auto };

// Dark, until the user chooses
inline constexpr Choice kDefault = Choice::Dark;

// The light theme shows for Light, and for Auto while Windows asks apps for
// light; Dark is always dark.
constexpr bool ShowsLight(Choice choice, bool systemLight) {
  return choice == Choice::Light || (choice == Choice::Auto && systemLight);
}

// The stored words: "dark", "light", "auto".
constexpr std::string_view NameOf(Choice choice) {
  switch (choice) {
    case Choice::Dark: return "dark";
    case Choice::Light: return "light";
    case Choice::Auto: return "auto";
  }
  return "dark";
}

constexpr Choice FromName(std::string_view name) {
  if (name == "dark") return Choice::Dark;
  if (name == "light") return Choice::Light;
  if (name == "auto") return Choice::Auto;
  return kDefault;
}

}  // namespace urnw::appearance
