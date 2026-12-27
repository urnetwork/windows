// What the ids of a file that is more than plain text are called, as keys of the words
// (DESIGN-UI.md T43 to T46): what stays in it unseen, why an act did nothing, why it can
// only be read, what a row, a style, a tool and a colour is.
//
// Portable, and tested by tools/sidecar-file-tests.cpp.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>

namespace urnw::sidecar {

// What others tracked in a document: it is said at the top of its page, and everything else
// that is kept at its end.
inline constexpr std::string_view kFileKeptChanges = "changes";

// A name in a sentence that lists several.
inline const char* FileKeptKey(std::string_view id) {
  if (id == "charts") return "file_doc_kept_charts";
  if (id == "pivots") return "file_doc_kept_pivots";
  if (id == "macros") return "file_doc_kept_macros";
  if (id == "comments") return "file_doc_kept_comments";
  if (id == kFileKeptChanges) return "file_doc_kept_changes";
  if (id == "conditional") return "file_doc_kept_conditional";
  if (id == "validation") return "file_doc_kept_validation";
  if (id == "drawings") return "file_doc_kept_drawings";
  if (id == "headers") return "file_doc_kept_headers";
  if (id == "notes") return "file_doc_kept_notes";
  if (id == "fields") return "file_doc_kept_fields";
  if (id == "scripts") return "file_doc_kept_scripts";
  return "file_doc_kept_other";
}

// Null where the last act was done.
inline const char* FileRefusedKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "kept") return "file_doc_refused_kept";
  if (id == "shape") return "file_doc_refused_shape";
  if (id == "value") return "file_doc_refused_value";
  if (id == "too_large") return "file_doc_refused_too_large";
  if (id == "name") return "file_doc_refused_name";
  if (id == "letters") return "file_doc_refused_letters";
  return "file_doc_refused_gone";
}

// Null where nothing about the file itself keeps the person from changing it.
inline const char* FileReadOnlyKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "too_large") return "file_doc_read_only_too_large";
  if (id == "password") return "file_doc_read_only_password";
  if (id == "signed") return "file_doc_read_only_signed";
  if (id == "form") return "file_doc_read_only_form";
  if (id == "picture") return "file_doc_read_only_picture";
  return "file_doc_read_only_damaged";
}

// A heading's words take its level.
inline const char* FileRowKey(std::string_view kind) {
  if (kind == "heading") return "file_doc_row_heading";
  if (kind == "bullet") return "file_doc_row_bullet";
  if (kind == "number") return "file_doc_row_number";
  if (kind == "check") return "file_doc_row_check";
  if (kind == "code") return "file_doc_row_code";
  if (kind == "table") return "file_doc_row_table";
  if (kind == "line") return "file_doc_row_line";
  if (kind == "picture") return "file_doc_row_picture";
  return "file_doc_row_text";
}

inline const char* FileStyleKey(std::string_view style) {
  if (style == "italic") return "file_doc_style_italic";
  if (style == "strike") return "file_doc_style_strike";
  if (style == "underline") return "file_doc_style_underline";
  if (style == "code") return "file_doc_style_code";
  if (style == "link") return "file_doc_style_link";
  return "file_doc_style_bold";
}

inline const char* FilePictureToolKey(std::string_view kind) {
  if (kind == "highlight") return "file_doc_highlight";
  if (kind == "arrow") return "file_doc_arrow";
  if (kind == "box") return "file_doc_box";
  if (kind == "blur") return "file_doc_blur";
  return "file_doc_pen";
}

// The colours and widths that the sdk offers for a line, by their place among them. Null
// for one that has no name.
inline const char* FileColorKey(size_t at) {
  constexpr const char* kKeys[] = {"file_doc_color_red",  "file_doc_color_yellow", "file_doc_color_green",
                                   "file_doc_color_blue", "file_doc_color_black",  "file_doc_color_white"};
  return at < std::size(kKeys) ? kKeys[at] : nullptr;
}
inline const char* FileWidthKey(size_t at) {
  constexpr const char* kKeys[] = {"file_doc_width_thin", "file_doc_width_middle", "file_doc_width_wide"};
  return at < std::size(kKeys) ? kKeys[at] : nullptr;
}

struct FileColor {
  uint8_t red = 0;
  uint8_t green = 0;
  uint8_t blue = 0;

  bool operator==(const FileColor&) const = default;
};
// "#RRGGBB", or none for what is no colour.
inline std::optional<FileColor> FileColorOf(std::string_view written) {
  if (written.size() != 7 || written[0] != '#') return std::nullopt;
  uint32_t value = 0;
  for (const char c : written.substr(1)) {
    const int digit = '0' <= c && c <= '9'   ? c - '0'
                      : 'a' <= c && c <= 'f' ? c - 'a' + 10
                      : 'A' <= c && c <= 'F' ? c - 'A' + 10
                                             : -1;
    if (digit < 0) return std::nullopt;
    value = value * 16 + static_cast<uint32_t>(digit);
  }
  return FileColor{static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)};
}

}  // namespace urnw::sidecar
