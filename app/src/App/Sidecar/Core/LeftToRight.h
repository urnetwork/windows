// What reads from left to right in every language: a count of changes, a number with its
// sign, a path. In a line that reads from the right a sign has no side of its own, so
// "+1 -1" would stand there as "1- 1+".
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace urnw::sidecar {

// `text` between the marks U+2066 and U+2069.
inline std::wstring LeftToRightText(std::wstring_view text) {
  return text.empty() ? std::wstring{} : L'\x2066' + std::wstring(text) + L'\x2069';
}

// Whether something in `text` gives it a direction. Digits, spaces and signs don't: a code
// in groups, a phone number, a day with its time. Windows gives those the page's, which
// from the right would show the code "418 302" as "302 418". Arabic digits have their own.
inline bool HasLetter(std::wstring_view text) {
  return std::any_of(text.begin(), text.end(), [](wchar_t c) {
    const auto at = static_cast<char32_t>(c);
    if (at < 0x80) return (U'a' <= at && at <= U'z') || (U'A' <= at && at <= U'Z');
    const bool sign = at <= 0xBF || (0x2000 <= at && at <= 0x20CF) || (0x2190 <= at && at <= 0x22FF);
    return !sign;
  });
}

// `text` in its own direction, between U+2068 and U+2069; from the left without a letter.
inline std::wstring OwnDirectionText(std::wstring_view text) {
  if (!HasLetter(text)) return LeftToRightText(text);
  return L'\x2068' + std::wstring(text) + L'\x2069';
}

// The first number in `written` with `sign` at its left, whichever side the words around
// it stand on: "+15 min". `zero` is the language's own nought.
inline std::wstring SignedText(wchar_t sign, std::wstring_view written, char32_t zero) {
  const auto isDigit = [zero](wchar_t c) {
    const auto at = static_cast<char32_t>(c);
    return (U'0' <= at && at <= U'9') || (zero <= at && at <= zero + 9);
  };
  size_t from = 0;
  while (from < written.size() && !isDigit(written[from])) ++from;
  size_t to = from;
  while (to < written.size() && isDigit(written[to])) ++to;
  return std::wstring(written.substr(0, from)) +
         LeftToRightText(sign + std::wstring(written.substr(from, to - from))) + std::wstring(written.substr(to));
}

}  // namespace urnw::sidecar
