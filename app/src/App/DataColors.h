// A data color, a country's from the sdk (urnet::getColorHex), as each theme
// draws it as a mark on its page, sheets and cards. The light theme lowers its
// HSL lightness 2% at a time until it is at least 3:1 on both dim surfaces, the
// page #DCDFE4 and the raised #E9EBEF (owner, 2026-12-07, the light theme
// review: "darken the SDK's country colours", android's DataColors rule). The
// dark theme raises it the same way until it is at least 3:1 on a card #1C1C1C
// and a card under the pointer #242424 (the dark theme review, 2026-12-08:
// Germany's #663F46 was 1.92:1 on a card). A color that passes stays as it is.
// The HSL conversion is androidx ColorUtils', so the apps adjust a color to the
// same value.
//
// A color drawn on a surface of its own keeps the sdk's: the provider globe's
// marks, on its land.
//
// WinRT-free, so tools/data-colors-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace urnw::datacolor {

struct Rgb {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  constexpr bool operator==(Rgb const&) const = default;
};

// the light theme's surfaces a data color reads on: the page and the raised
// surface
inline constexpr Rgb kLightSurfaces[] = {{0xDC, 0xDF, 0xE4}, {0xE9, 0xEB, 0xEF}};
// the dark theme's surfaces a data color reads on: a card and a card under the
// pointer (the page and the sheet are darker, so a color that reads on these
// reads there too)
inline constexpr Rgb kDarkSurfaces[] = {{0x1C, 0x1C, 0x1C}, {0x24, 0x24, 0x24}};
// the least contrast a data color has on them: a mark's
inline constexpr double kMinimumContrast = 3.0;
// the HSL lightness each step takes
inline constexpr float kLightnessStep = 0.02f;

inline double Luminance(Rgb c) {
  auto channel = [](uint8_t v) {
    const double x = v / 255.0;
    return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}

inline double Contrast(Rgb a, Rgb b) {
  const double la = Luminance(a);
  const double lb = Luminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

inline bool PassesOnLightSurfaces(Rgb c) {
  for (Rgb surface : kLightSurfaces) {
    if (Contrast(c, surface) < kMinimumContrast) return false;
  }
  return true;
}

inline bool PassesOnDarkSurfaces(Rgb c) {
  for (Rgb surface : kDarkSurfaces) {
    if (Contrast(c, surface) < kMinimumContrast) return false;
  }
  return true;
}

// androidx.core.graphics.ColorUtils.colorToHSL
inline void ToHsl(Rgb c, float hsl[3]) {
  const float rf = c.r / 255.0f;
  const float gf = c.g / 255.0f;
  const float bf = c.b / 255.0f;
  const float max = std::max(rf, std::max(gf, bf));
  const float min = std::min(rf, std::min(gf, bf));
  const float deltaMaxMin = max - min;
  float h = 0.0f;
  float s = 0.0f;
  const float l = (max + min) / 2.0f;
  if (max != min) {
    if (max == rf) {
      h = std::fmod((gf - bf) / deltaMaxMin, 6.0f);
    } else if (max == gf) {
      h = ((bf - rf) / deltaMaxMin) + 2.0f;
    } else {
      h = ((rf - gf) / deltaMaxMin) + 4.0f;
    }
    s = deltaMaxMin / (1.0f - std::fabs(2.0f * l - 1.0f));
  }
  h = std::fmod(h * 60.0f, 360.0f);
  if (h < 0) h += 360.0f;
  hsl[0] = std::clamp(h, 0.0f, 360.0f);
  hsl[1] = std::clamp(s, 0.0f, 1.0f);
  hsl[2] = std::clamp(l, 0.0f, 1.0f);
}

// androidx.core.graphics.ColorUtils.HSLToColor
inline Rgb FromHsl(const float hsl[3]) {
  const float h = hsl[0];
  const float s = hsl[1];
  const float l = hsl[2];
  const float c = (1.0f - std::fabs(2 * l - 1.0f)) * s;
  const float m = l - 0.5f * c;
  const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  const int hueSegment = static_cast<int>(h) / 60;
  int r = 0;
  int g = 0;
  int b = 0;
  auto round255 = [](float v) { return static_cast<int>(std::lround(255.0f * v)); };
  switch (hueSegment) {
    case 0:
      r = round255(c + m);
      g = round255(x + m);
      b = round255(m);
      break;
    case 1:
      r = round255(x + m);
      g = round255(c + m);
      b = round255(m);
      break;
    case 2:
      r = round255(m);
      g = round255(c + m);
      b = round255(x + m);
      break;
    case 3:
      r = round255(m);
      g = round255(x + m);
      b = round255(c + m);
      break;
    case 4:
      r = round255(x + m);
      g = round255(m);
      b = round255(c + m);
      break;
    case 5:
    case 6:
      r = round255(c + m);
      g = round255(m);
      b = round255(x + m);
      break;
    default:
      break;
  }
  return Rgb{static_cast<uint8_t>(std::clamp(r, 0, 255)), static_cast<uint8_t>(std::clamp(g, 0, 255)),
             static_cast<uint8_t>(std::clamp(b, 0, 255))};
}

// `color` with its lightness lowered until it passes on the light theme's
// surfaces; black, the last step, passes on both. A color that passes as it
// is stays as it is.
inline Rgb DarkenedForLight(Rgb color) {
  if (PassesOnLightSurfaces(color)) return color;
  float hsl[3];
  ToHsl(color, hsl);
  Rgb candidate = color;
  while (!PassesOnLightSurfaces(candidate) && 0.0f < hsl[2]) {
    hsl[2] = std::max(0.0f, hsl[2] - kLightnessStep);
    candidate = FromHsl(hsl);
  }
  return candidate;
}

// `color` with its lightness raised until it passes on the dark theme's
// surfaces; white, the last step, passes on both. A color that passes as it is
// stays as it is.
inline Rgb LightenedForDark(Rgb color) {
  if (PassesOnDarkSurfaces(color)) return color;
  float hsl[3];
  ToHsl(color, hsl);
  Rgb candidate = color;
  while (!PassesOnDarkSurfaces(candidate) && hsl[2] < 1.0f) {
    hsl[2] = std::min(1.0f, hsl[2] + kLightnessStep);
    candidate = FromHsl(hsl);
  }
  return candidate;
}

}  // namespace urnw::datacolor
