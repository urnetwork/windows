// When Burner's and Bot's icons take which drawing, and how large they are
// (sidecar/DESIGN-ICON.md). Kit/SectionIcon.h draws them.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cmath>

namespace urnw::sidecar {

// The drawings' box. A turning Bot and the wheel's top reach up to 4 past it.
inline constexpr double kSectionDrawingBox = 32;

// Under this many real pixels the faces of the small drawing run together.
inline constexpr double kTinyUnderPixels = 30;

// `size` in device independent pixels, `scale` the screen's.
inline bool DrawsTiny(double size, double scale) { return size * scale < kTinyUnderPixels; }

// The size of a drawing beside words, for text at `textScale`: as Windows grows a letter
// of that size, less the larger it is.
inline double SizeBesideText(double size, double textScale) {
  if (textScale <= 1) return size;
  return size + std::max(0.0, 18.64 - 5.3 * std::log(size)) * (textScale - 1);
}

}  // namespace urnw::sidecar
