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

// `text` between the marks U+2066 and U+2069, and inside them between two of U+200E.
// Windows passes over the first two: a line without a letter still took the page's
// direction. U+200E is a letter to it that nobody sees. A text that has them already
// stays as it is.
inline std::wstring LeftToRightText(std::wstring_view text) {
  if (text.empty() || (text.front() == L'\x2066' && text.find(L'\x2069') == text.size() - 1)) return std::wstring(text);
  return L"\x2066\x200E" + std::wstring(text) + L"\x200E\x2069";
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

// A Hebrew or an Arabic letter.
inline bool IsFromRight(wchar_t c) {
  const auto at = static_cast<char32_t>(c);
  return (0x0590 <= at && at <= 0x08FF) || (0xFB1D <= at && at <= 0xFDFF) || (0xFE70 <= at && at <= 0xFEFC);
}

// Whether the first letter of `text` is one of those, by which Windows gives a whole text
// its direction.
inline bool BeginsFromRight(std::wstring_view text) {
  for (const wchar_t c : text) {
    if (IsFromRight(c)) return true;
    if (HasLetter({&c, 1})) return false;
  }
  return false;
}

// `text` as one thing in a line that reads from the right or from the left: a name, a fact,
// a size. Inside it reads in its own direction, from the left without a letter, and what
// stands beside it keeps to the line's. That is what U+2068 and U+2069 are for, but Windows
// passes over them: in an Arabic line "coder · Qwen" stood in the order of an English one,
// and a sentence's full stop at its wrong end. So the text is embedded, from U+202A or
// U+202B to U+202C, between two of the line's own marks. In a line from the left a text
// with nothing from the right in it stands well as it is.
inline std::wstring OwnDirectionText(std::wstring_view text, bool lineFromRight) {
  if (text.empty() || (!lineFromRight && std::none_of(text.begin(), text.end(), IsFromRight))) return std::wstring(text);
  const wchar_t side = lineFromRight ? L'\x200F' : L'\x200E';
  std::wstring own{side, BeginsFromRight(text) ? L'\x202B' : L'\x202A'};
  own += HasLetter(text) ? std::wstring(text) : LeftToRightText(text);
  own += {L'\x202C', side};
  return own;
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
