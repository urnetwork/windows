// The Appearance setting (owner, 2026-12-07): Dark, Light, or Auto, which
// follows Windows's app mode (Settings > Personalization > Colors, the
// AppsUseLightTheme value). Auto until the user chooses.
//
// The choice is stored under the words below; a word this build does not know
// reads as Auto, so a value from a later build never strands the app in a
// theme the user cannot see a way out of. Theme.h applies it.
//
// WinRT-free, so tools/appearance-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::appearance {

enum class Choice { Dark, Light, Auto };

// Auto, until the user chooses
inline constexpr Choice kDefault = Choice::Auto;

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
  return "auto";
}

constexpr Choice FromName(std::string_view name) {
  if (name == "dark") return Choice::Dark;
  if (name == "light") return Choice::Light;
  return kDefault;
}

}  // namespace urnw::appearance
