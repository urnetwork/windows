// Whether the reader of a longer sheet is at the top of one of its sections:
// the DNS editor's recent lookups (StatsSheets.cpp, DnsEditorSheet), a live list
// that ends a sheet which scrolls as one. The reader is away from the top only
// while the section's title is scrolled out above the visible area. A title in
// view is at the top, and so is one below the visible area or not laid out yet:
// nobody has scrolled past a section they have not reached.
//
// Pure, no Windows dependencies; tools/section-at-top-tests.cpp is the spec.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

namespace urnw {

// `titleTop` is where the title starts in the scrolled content, `titleHeight`
// its height, and `offset` how far the content is scrolled: the content's
// place at the top edge of the visible area.
constexpr bool SectionAtTop(double titleTop, double titleHeight, double offset) {
  if (titleHeight <= 0) return true;  // not laid out yet
  return offset < titleTop + titleHeight;
}

}  // namespace urnw
