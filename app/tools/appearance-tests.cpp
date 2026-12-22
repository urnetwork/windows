// Executable spec for the Appearance setting's rule (App/Appearance.h; owner,
// 2026-12-07): Dark by default ("The default app should be dark mode"), the
// light theme for Light and for Auto while Windows asks for light, the dark
// one otherwise, and the stored words, where nothing stored and a word this
// build does not know read as Dark.
//
//   c++ -std=c++20 -I ../src/App appearance-tests.cpp -o /tmp/appearance-tests && /tmp/appearance-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

#include "Appearance.h"

using urnw::appearance::Choice;
using urnw::appearance::FromName;
using urnw::appearance::kDefault;
using urnw::appearance::NameOf;
using urnw::appearance::ShowsLight;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

// the rule is a constant expression, so the app can never disagree with it
static_assert(ShowsLight(Choice::Light, false));
static_assert(!ShowsLight(Choice::Dark, true));
static_assert(FromName(NameOf(Choice::Auto)) == Choice::Auto);

}  // namespace

int main() {
  Check(kDefault == Choice::Dark, "the default is Dark");
  Check(!ShowsLight(kDefault, true), "a fresh install is dark under a light Windows too");

  // every choice, under each of Windows's modes
  Check(!ShowsLight(Choice::Dark, false), "Dark under a dark Windows is dark");
  Check(!ShowsLight(Choice::Dark, true), "Dark under a light Windows is dark");
  Check(ShowsLight(Choice::Light, false), "Light under a dark Windows is light");
  Check(ShowsLight(Choice::Light, true), "Light under a light Windows is light");
  Check(!ShowsLight(Choice::Auto, false), "Auto under a dark Windows is dark");
  Check(ShowsLight(Choice::Auto, true), "Auto under a light Windows is light");

  // the stored words are the sdk's (LocalState.GetAppearance)
  Check(NameOf(Choice::Dark) == "dark", "Dark is stored as dark");
  Check(NameOf(Choice::Light) == "light", "Light is stored as light");
  Check(NameOf(Choice::Auto) == "auto", "Auto is stored as auto");
  for (const Choice choice : {Choice::Dark, Choice::Light, Choice::Auto}) {
    Check(FromName(NameOf(choice)) == choice, std::string("the word for ") + std::string(NameOf(choice)) + " reads back");
  }

  // nothing stored, or a word this build does not know, reads as Dark, never
  // as a theme the user cannot see the way out of, and never as Windows's mode
  for (const std::string_view unknown : {"", "Dark", "LIGHT", "Auto", "sepia", "high_contrast", " dark"}) {
    Check(FromName(unknown) == Choice::Dark, "'" + std::string(unknown) + "' reads as Dark");
  }

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
