// Executable spec for a section's top in a longer scrolling sheet
// (App/SectionAtTop.h): the DNS editor's recent lookups are away from their top
// only while their title is scrolled out above the visible area. Run on any
// host with a C++20 compiler:
//
//   c++ -std=c++20 -I ../src/App section-at-top-tests.cpp -o /tmp/st && /tmp/st
//
// The editor's wiring is pinned by tests/dns_lookups_test.go.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "SectionAtTop.h"

using urnw::SectionAtTop;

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

// the sheet: a title 1200 down in the content and 16 high, and a visible area
// of 520, so the title comes into view from below at an offset of 680
constexpr double kTitleTop = 1200;
constexpr double kTitleHeight = 16;

bool AtTop(double offset) { return SectionAtTop(kTitleTop, kTitleHeight, offset); }

}  // namespace

int main() {
  // not reached yet
  Check(AtTop(0), "the sheet just opened, the section below the visible area: at the top");
  Check(AtTop(400), "scrolled, the section still below the visible area: at the top");
  Check(AtTop(690), "the title comes into view from below: at the top");
  // reached
  Check(AtTop(1000), "the title in the middle of the visible area: at the top");
  Check(AtTop(1200),
        "the title at the top of the visible area, where the chip's tap scrolls: at the top");
  Check(AtTop(1208), "half of the title in view: at the top");
  Check(AtTop(1215.5), "the last of the title in view: at the top");
  // passed
  Check(!AtTop(1216), "the title just out above the visible area: away");
  Check(!AtTop(1217), "the title out above the visible area: away");
  Check(!AtTop(4000), "far down the section's rows: away");
  // back
  Check(AtTop(1199), "scrolled back up until the title is in view: at the top");

  // the content above the section changes size under a still reader
  Check(!SectionAtTop(1200, kTitleHeight, 1300) && SectionAtTop(1400, kTitleHeight, 1300),
        "what is above grows and brings the title into view: at the top");
  Check(SectionAtTop(1300, kTitleHeight, 1300) && !SectionAtTop(1200, kTitleHeight, 1300),
        "what is above shrinks and takes the title out above: away");

  // not laid out: no height, and a place that says nothing
  Check(SectionAtTop(0, 0, 0), "a title not laid out, nothing scrolled: at the top");
  Check(SectionAtTop(0, 0, 900), "a title not laid out, never away: at the top");

  std::cout << (gCases - gFailures) << "/" << gCases << " section at top checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
