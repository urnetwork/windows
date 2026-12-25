// What the Team's pages are made of beside the kit: a column with words over its
// buttons, the sheet of an act that is asked for, sent and told of, a row that copies,
// a code for another device's camera, and a number somebody typed.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

// A page's column that scrolls over words which stay in view above its buttons: why one
// is off, what came of a press.
class FootedColumn {
 public:
  kit::FrameworkElement root() const { return body_.root(); }
  void Show(std::vector<kit::Item> items) { column_->Show(std::move(items)); }
  // "" for none
  void SetWords(const kit::hstring& words, kit::Tone tone = kit::Tone::Neutral);
  // Screen's FocusRow and Mark, for one whose body this is.
  bool FocusRow(const Route& closed);
  void Mark(const std::string& rowKey) { column_->Mark(rowKey); }

 private:
  const std::shared_ptr<kit::Column> column_ = kit::Column::Make();
  const std::shared_ptr<kit::Column> words_ = kit::Column::MakeHead();
  FootedBody body_{column_->root()};
};

// The sheet of an act a controller holds open. While it is asked and sent it has the act
// beside Cancel; once it is told what came of it, an action without a label, there is
// Done alone. It can't be left while the act is on its way.
SheetParts ActParts(const kit::hstring& title, kit::Action act);

// Quiet words, or the page's own words, under `key`.
kit::Item NoteItem(std::string key, const kit::hstring& text);
kit::Item WordsItem(std::string key, const kit::hstring& text);

// A row that copies something, with what of it is shown under its name: nothing of a
// secret.
kit::Row CopyRow(std::string key, const kit::hstring& title, const kit::hstring& shown, std::function<void()> copy);

// `text` as a code, dark on light in either look. It says nothing to a screen reader: the
// row beside it copies the same.
kit::Item CodeItem(std::string key, const std::string& text);

// A device's safety number in three lines of four groups, read left to right in every
// language and never in other digits: two people compare it. "" for none.
kit::hstring NumberLines(const std::optional<urnet::StringList>& number);

// The whole number in `text`, in any language's digits, 0 where it is none or too long.
int64_t WholeNumber(const std::string& text);

}  // namespace urnw::sidecar::account
