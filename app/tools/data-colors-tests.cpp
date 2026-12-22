// Executable spec for the themes' data colors (App/DataColors.h). The light
// theme (owner, 2026-12-07, the light theme review): a country's sdk color,
// darkened in HSL lightness 2% at a time until it is at least 3:1 on the page
// #DCDFE4 and the raised #E9EBEF; black, the last step, passes. The dark theme
// (the dark theme review, 2026-12-08): lightened the same way until it is at
// least 3:1 on a card #1C1C1C and a card under the pointer #242424; white, the
// last step, passes. In both, a color that passes stays as it is.
//
//   c++ -std=c++20 -I ../src/App data-colors-tests.cpp -o /tmp/data-colors-tests && /tmp/data-colors-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <utility>

#include "DataColors.h"

using urnw::datacolor::Contrast;
using urnw::datacolor::DarkenedForLight;
using urnw::datacolor::FromHsl;
using urnw::datacolor::kDarkSurfaces;
using urnw::datacolor::kLightSurfaces;
using urnw::datacolor::LightenedForDark;
using urnw::datacolor::PassesOnDarkSurfaces;
using urnw::datacolor::PassesOnLightSurfaces;
using urnw::datacolor::Rgb;
using urnw::datacolor::ToHsl;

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

std::string Hex(Rgb c) {
  char buffer[8];
  std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", c.r, c.g, c.b);
  return buffer;
}

}  // namespace

int main() {
  // the review's example: the United States' #BAC5B3 is 1.34:1 on the page
  const Rgb unitedStates{0xBA, 0xC5, 0xB3};
  Check(!PassesOnLightSurfaces(unitedStates), "#BAC5B3 does not pass as the sdk gives it");
  const Rgb darkened = DarkenedForLight(unitedStates);
  Check(PassesOnLightSurfaces(darkened), "#BAC5B3 darkened to " + Hex(darkened) + " passes on both surfaces");
  for (Rgb surface : kLightSurfaces) {
    Check(3.0 <= Contrast(darkened, surface), Hex(darkened) + " is 3:1 or more on " + Hex(surface));
  }
  // only as dark as it has to be: one step lighter does not pass
  float hsl[3];
  ToHsl(darkened, hsl);
  float lighter[3] = {hsl[0], hsl[1], std::min(1.0f, hsl[2] + 0.02f)};
  Check(!PassesOnLightSurfaces(FromHsl(lighter)), Hex(darkened) + " is the first step that passes");

  // a color that passes stays as it is
  for (Rgb passing : {Rgb{0x2A, 0x60, 0xFF}, Rgb{0x10, 0x10, 0x10}, Rgb{0xA0, 0x22, 0x1A}}) {
    Check(DarkenedForLight(passing) == passing, Hex(passing) + " passes and stays");
  }

  // every color comes out passing, its hue kept
  int checked = 0;
  for (int r = 0; r < 256; r += 17) {
    for (int g = 0; g < 256; g += 17) {
      for (int b = 0; b < 256; b += 17) {
        const Rgb color{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)};
        const Rgb out = DarkenedForLight(color);
        ++checked;
        if (!PassesOnLightSurfaces(out)) {
          Check(false, Hex(color) + " -> " + Hex(out) + " does not pass");
          continue;
        }
        float in[3];
        float result[3];
        ToHsl(color, in);
        ToHsl(out, result);
        // lightness only goes down
        if (result[2] > in[2] + 0.01f) Check(false, Hex(color) + " -> " + Hex(out) + " got lighter");
        // a colored data color keeps its hue (greys and near-black have none)
        if (0.15f < in[1] && 0.08f < result[2] && 0.08f < in[2]) {
          float hueGap = std::fabs(in[0] - result[0]);
          hueGap = std::min(hueGap, 360.0f - hueGap);
          if (6.0f < hueGap) Check(false, Hex(color) + " -> " + Hex(out) + " changed hue");
        }
      }
    }
  }
  Check(4096 == checked, "the whole grid was checked");

  // the dark theme: the review's examples, each lightened to the first step
  // that is 3:1 on a card and on a card under the pointer
  for (auto const& [sdk, want] : {std::pair{Rgb{0x66, 0x3F, 0x46}, Rgb{0x98, 0x5E, 0x69}},   // Germany
                                  std::pair{Rgb{0xB4, 0x1F, 0x43}, Rgb{0xD7, 0x25, 0x50}},   // Spain
                                  std::pair{Rgb{0x3A, 0x17, 0x72}, Rgb{0x86, 0x50, 0xDC}},   // Malaysia
                                  std::pair{Rgb{0x64, 0x11, 0x3F}, Rgb{0xCD, 0x23, 0x81}}}) {  // Nigeria
    Check(!PassesOnDarkSurfaces(sdk), Hex(sdk) + " does not pass on the dark cards as the sdk gives it");
    const Rgb lightened = LightenedForDark(sdk);
    Check(lightened == want, Hex(sdk) + " lightens to " + Hex(lightened) + ", the review's " + Hex(want));
    for (Rgb surface : kDarkSurfaces) {
      Check(3.0 <= Contrast(lightened, surface), Hex(lightened) + " is 3:1 or more on " + Hex(surface));
    }
    float step[3];
    ToHsl(lightened, step);
    float darker[3] = {step[0], step[1], std::max(0.0f, step[2] - 0.02f)};
    Check(!PassesOnDarkSurfaces(FromHsl(darker)), Hex(lightened) + " is the first step that passes");
  }
  // a color that passes on the dark cards stays as it is
  for (Rgb passing : {Rgb{0x2A, 0x60, 0xFF}, Rgb{0xFF, 0xFF, 0xFF}, Rgb{0x00, 0x99, 0xFF}, Rgb{0x87, 0xFB, 0x67}}) {
    Check(LightenedForDark(passing) == passing, Hex(passing) + " passes on the dark cards and stays");
  }
  // every color comes out passing, only lighter, its hue kept
  int darkChecked = 0;
  for (int r = 0; r < 256; r += 17) {
    for (int g = 0; g < 256; g += 17) {
      for (int b = 0; b < 256; b += 17) {
        const Rgb color{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)};
        const Rgb out = LightenedForDark(color);
        ++darkChecked;
        if (!PassesOnDarkSurfaces(out)) {
          Check(false, Hex(color) + " -> " + Hex(out) + " does not pass on the dark cards");
          continue;
        }
        float in[3];
        float result[3];
        ToHsl(color, in);
        ToHsl(out, result);
        if (result[2] + 0.01f < in[2]) Check(false, Hex(color) + " -> " + Hex(out) + " got darker");
        if (0.15f < in[1] && result[2] < 0.92f && 0.08f < in[2]) {
          float hueGap = std::fabs(in[0] - result[0]);
          hueGap = std::min(hueGap, 360.0f - hueGap);
          if (6.0f < hueGap) Check(false, Hex(color) + " -> " + Hex(out) + " changed hue");
        }
      }
    }
  }
  Check(4096 == darkChecked, "the whole grid was checked on the dark cards");

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
