// Executable spec for the light theme's data colors (App/DataColors.h; owner,
// 2026-12-07, the light theme review): a country's sdk color, darkened in HSL
// lightness 2% at a time until it is at least 3:1 on the page #DCDFE4 and the
// raised #E9EBEF; one that passes stays as it is; black, the last step, passes.
//
//   c++ -std=c++20 -I ../src/App data-colors-tests.cpp -o /tmp/data-colors-tests && /tmp/data-colors-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>

#include "DataColors.h"

using urnw::datacolor::Contrast;
using urnw::datacolor::DarkenedForLight;
using urnw::datacolor::FromHsl;
using urnw::datacolor::kLightSurfaces;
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

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
