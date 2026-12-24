// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamParts.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Compute/PayCode.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

void FootedColumn::SetWords(const hstring& words, kit::Tone tone) {
  std::vector<kit::Item> items;
  AddSaid(items, "words", words, tone);
  words_->Show(std::move(items));
  body_.SetFoot(words.empty() ? kit::FrameworkElement(nullptr) : words_->root(), true);
}

bool FootedColumn::FocusRow(const Route& closed) {
  return (!closed.argument.empty() && column_->Focus(closed.argument)) || column_->Focus(closed.screen);
}

SheetParts ActParts(const hstring& title, kit::Action act) {
  SheetParts parts{.title = title};
  if (act.label.empty()) parts.leave = Loc("done");
  parts.canLeave = !act.busy;
  parts.action = std::move(act);
  return parts;
}

kit::Item NoteItem(std::string key, const hstring& text) { return {.key = std::move(key), .part = kit::Note{text}}; }

kit::Item WordsItem(std::string key, const hstring& text) { return {.key = std::move(key), .part = kit::Words{text}}; }

kit::Row CopyRow(std::string key, const hstring& title, const hstring& shown, std::function<void()> copy) {
  return {.key = std::move(key),
          .title = title,
          .whole = true,
          .supporting = shown,
          .end = kit::End::Act({.label = Loc("copy"), .run = std::move(copy)})};
}

kit::Item CodeItem(std::string key, const std::string& text) {
  return {.key = std::move(key),
          .part = kit::Custom{.make = [] { return compute::MakePayCode(); },
                              .update = [text](const kit::FrameworkElement& code) { compute::DrawPayCode(code, text); }}};
}

hstring NumberLines(const std::optional<urnet::StringList>& number) {
  constexpr size_t kPerLine = 4;
  if (!number) return {};
  std::string lines;
  for (size_t i = 0; i < number->size(); ++i) {
    if (i) lines += i % kPerLine ? " " : "\n";
    lines += (*number)[i];
  }
  return winrt::to_hstring(lines);
}

int64_t WholeNumber(const std::string& text) {
  constexpr int kMostDigits = 7;
  const hstring typed = winrt::to_hstring(text);
  if (typed.empty()) return 0;
  // every language's digits as 0 to 9; each stays one place
  std::wstring folded(typed.size(), L'\0');
  const int length = static_cast<int>(typed.size());
  if (::FoldStringW(MAP_FOLDDIGITS, typed.c_str(), length, folded.data(), length) != length) return 0;
  int64_t number = 0;
  int digits = 0;
  for (const wchar_t c : folded) {
    if (c == L' ' && digits == 0) continue;
    if (c < L'0' || L'9' < c || kMostDigits < ++digits) return 0;
    number = number * 10 + (c - L'0');
  }
  return number;
}

}  // namespace urnw::sidecar::account
