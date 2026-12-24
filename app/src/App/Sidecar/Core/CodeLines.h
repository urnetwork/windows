// Where the exact text a person decides on, copies or types goes on in a next line: a
// command, a path, a key, what an agent wants to send. It wraps between words, and
// inside a word only where the word is longer than a line. No line ends after a slash
// that begins a path: "rm -rf /a /" over "srv/web" would read as another command.
// Every app wraps the same way (Android's KitCodeText.kt has the rule; plan
// PORTING-BOT.md, point 8).
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sidecar {

inline bool IsCodeSpace(char32_t c) {
  return (0x09 <= c && c <= 0x0D) || (0x1C <= c && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
         (0x2000 <= c && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

// A line of the text, without the line end that stands behind it in the text.
struct CodeLine {
  size_t from = 0;
  size_t to = 0;
  // goes on in the next line
  bool goesOn = false;
  // begins inside a word
  bool inWord = false;
  friend bool operator==(const CodeLine&, const CodeLine&) = default;
};

namespace code {

template <class Char>
bool In(Char c, std::string_view of) {
  for (const char one : of) {
    if (c == static_cast<Char>(one)) return true;
  }
  return false;
}

// A line that ends before `at` would end with "/", "~/", "./" or "../", and its path
// would stand on the next line.
template <class Char>
bool EndsAtFirstSlash(std::basic_string_view<Char> text, size_t start, size_t at) {
  if (text[at - 1] != Char('/') || at == text.size() || IsCodeSpace(text[at])) return false;
  size_t i = at - 1;
  while (start < i && In(text[i], "/.~")) --i;
  return In(text[i], "/.~") || IsCodeSpace(text[i]) || In(text[i], "\"'`=:,;(){}[]<>|&");
}

}  // namespace code

// A tab goes on to the next stop of this many columns, counted from its line's start in
// the text, with the "+" or "-" of a diff.
inline constexpr int kTabColumns = 4;

// Gives each tab of `text` its width; `column` is one character's.
template <class Char>
void SetTabWidths(std::basic_string_view<Char> text, double column, std::vector<double>& widths) {
  if (column <= 0) return;
  const double stop = column * kTabColumns;
  double at = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == Char('\n')) {
      at = 0;
      continue;
    }
    // what stands on a stop but for the rounding of its widths stands on it
    if (text[i] == Char('\t')) widths[i] = (std::floor(at / stop + 0.05) + 1) * stop - at;
    at += widths[i];
  }
}

// The same by characters, for a text that is only looked at: nobody copies these spaces.
template <class Char>
std::basic_string<Char> TabsAsSpaces(std::basic_string_view<Char> text) {
  std::basic_string<Char> drawn;
  size_t column = 0;
  for (const Char c : text) {
    const size_t wide = c == Char('\t') ? kTabColumns - column % kTabColumns : 1;
    drawn.append(wide, c == Char('\t') ? Char(' ') : c);
    column = c == Char('\n') ? 0 : column + wide;
  }
  return drawn;
}

// `widths` has one width for each unit of `text`, 0 for one that belongs to the one
// before it, and `room` is a line's. `between(at)` says where a script that writes no
// spaces may wrap.
template <class Char, class Between>
std::vector<CodeLine> CodeLinesOf(std::basic_string_view<Char> text, const std::vector<double>& widths, double room,
                                  const Between& between) {
  std::vector<CodeLine> lines;
  size_t start = 0;
  while (true) {
    const size_t found = text.find(Char('\n'), start);
    const size_t end = found == text.npos ? text.size() : found;
    size_t from = start;
    bool inWord = false;
    while (true) {
      size_t at = from;
      double width = 0;
      size_t word = from;
      size_t part = from;
      size_t letter = from;
      bool begun = false;
      while (at < end && (IsCodeSpace(text[at]) || width + widths[at] <= room)) {
        width += widths[at];
        if (!IsCodeSpace(text[at])) begun = true;
        ++at;
        // a line of nothing but its indent says nothing
        if (at == end || !begun || widths[at] == 0 || IsCodeSpace(text[at]) ||
            code::EndsAtFirstSlash(text, start, at)) {
          continue;
        }
        letter = at;
        if (IsCodeSpace(text[at - 1]) || between(at)) {
          word = at;
        } else if (text[at - 1] == Char('/')) {
          part = at;
        }
      }
      // spaces at the end of a line need no room of their own
      size_t next = end;
      if (at < end) {
        next = from < word ? word : from < part ? part : letter;
        // where not even one character fits, one stands there all the same
        if (next == from) {
          next = at + 1;
          while (next < end && (widths[next] == 0 || code::EndsAtFirstSlash(text, start, next))) ++next;
        }
      }
      lines.push_back({.from = from, .to = next, .goesOn = next < end, .inWord = inWord});
      if (next == end) break;
      inWord = next != word;
      from = next;
    }
    if (end == text.size()) return lines;
    start = end + 1;
  }
}

// Chinese and Japanese write no spaces, and a line may end between any two of their
// characters, but not before what closes and not after what opens.
inline bool WrapsBetween(char32_t before, char32_t after) {
  const auto wide = [](char32_t c) {
    return (0x2E80 <= c && c <= 0x30FF) || (0x31F0 <= c && c <= 0x9FFF) || (0xF900 <= c && c <= 0xFAFF) ||
           (0xFF00 <= c && c <= 0xFFEF) || (0x20000 <= c && c <= 0x3FFFF);
  };
  const auto in = [](char32_t c, std::u32string_view of) { return of.find(c) != of.npos; };
  return wide(before) && wide(after) &&
         !in(after, U"\u3001\u3002\uFF0C\uFF0E\uFF01\uFF1F\uFF1A\uFF1B\uFF09\uFF3D\uFF5D\u300D\u300F\u3011\u3009\u300B"
                    U"\u3015\u30FC\u3005\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087\u308E\u30A1\u30A3\u30A5"
                    U"\u30A7\u30A9\u30C3\u30E3\u30E5\u30E7\u30EE\u30F5\u30F6") &&
         !in(before, U"\uFF08\uFF3B\uFF5B\u300C\u300E\u3010\u3008\u300A\u3014");
}

}  // namespace urnw::sidecar
