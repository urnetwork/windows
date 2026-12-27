// urnetwork:// links on a command line and in the log: where a command line
// holds one, and what the log gets instead of one.
//
// A browser round trip comes back to the app as a urnetwork:// link on the
// command line of the process the browser starts: the Google, Apple, Microsoft
// and X returns carry an identity token, the wallet bridges a key, a nonce and a
// signature, and the campaign emails' links a token. Anything on the machine can
// fire a link of this scheme at the app, and every value in one is a secret until
// the flow it answers has checked it, so a link never reaches the log as it is.
// AWS's console comes back with a link of the ur: scheme (ur://cloud/aws...), which holds
// a secret of a few minutes.
//   * LinkInCommandLine cuts the link out of a command line for the router
//     (AppController::HandleDeepLink), whatever the case of its scheme.
//   * IsCloudLink says whether it is the console's.
//   * RedactUrl, RedactCommandLine and RedactLogText are what the log gets
//     instead of a link: the scheme, the host and a length.
// Nothing here reads a value out of a link, and nothing here logs.
//
// Pure, header-only and free of Windows, WinRT and SDK headers (and of
// <format>): tools/auth-link-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace urnw::authlink {

namespace detail {

constexpr char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

constexpr wchar_t Lower(wchar_t c) {
  return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

// Equal but for the case of ASCII letters; `lower` is already lowercase.
template <class Char>
constexpr bool EqualsLower(std::basic_string_view<Char> text, std::basic_string_view<Char> lower) {
  if (text.size() != lower.size()) return false;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (Lower(text[i]) != lower[i]) return false;
  }
  return true;
}

// A scheme or host the log may echo: short, and nothing but letters, digits and
// . _ + - (so it holds no delimiter, no line break and no secret-shaped text).
constexpr bool IsPlainToken(std::string_view token, std::size_t maxBytes) {
  if (token.size() > maxBytes) return false;
  for (const char c : token) {
    const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                       c == '.' || c == '_' || c == '+' || c == '-';
    if (!plain) return false;
  }
  return true;
}

// The first place at or after `from` where `line` has `lowerScheme` (lowercase,
// ASCII), whatever the case of the scheme in the line.
template <class Char>
std::size_t FindSchemeIgnoringCase(std::basic_string_view<Char> line, std::basic_string_view<Char> lowerScheme,
                                   std::size_t from) {
  for (std::size_t i = from; i + lowerScheme.size() <= line.size(); ++i) {
    if (EqualsLower(line.substr(i, lowerScheme.size()), lowerScheme)) return i;
  }
  return std::basic_string_view<Char>::npos;
}

// Where a link that starts at `begin` ends: at the first of `enders`, or the end
// of the line. The shell quotes the argument it hands over, and a browser
// percent-encodes a space and a quote in a link, so a real one has none.
template <class Char>
std::size_t LinkEnd(std::basic_string_view<Char> line, std::size_t begin, std::basic_string_view<Char> enders) {
  const std::size_t end = line.find_first_of(enders, begin);
  return end == std::basic_string_view<Char>::npos ? line.size() : end;
}

// `text` with every link that starts with `lowerScheme` reduced by RedactUrl, and
// the rest kept. A link ends at the first of `enders`.
template <class Char>
std::basic_string<Char> RedactLinks(std::basic_string_view<Char> text, std::basic_string_view<Char> lowerScheme,
                                    std::basic_string_view<Char> enders);

// Whether `text` begins with ur://cloud and nothing makes another host of it.
template <class Char>
bool BeginsCloudLink(std::basic_string_view<Char> text) {
  constexpr std::string_view kStart = "ur://cloud";
  if (text.size() < kStart.size()) return false;
  for (std::size_t i = 0; i < kStart.size(); ++i) {
    if (Lower(text[i]) != static_cast<Char>(kStart[i])) return false;
  }
  if (text.size() == kStart.size()) return true;
  const Char next = text[kStart.size()];
  return next == '/' || next == '?' || next == '#' || next == ' ' || next == '\t' || next == '"';
}

// The first console link that is an argument of its own: the line may hold the letters
// inside another, such as a web address that names one.
inline std::size_t FindCloudLink(std::wstring_view line) {
  for (std::size_t i = 0; i < line.size(); ++i) {
    const bool begins = i == 0 || line[i - 1] == L' ' || line[i - 1] == L'\t' || line[i - 1] == L'"';
    if (begins && BeginsCloudLink<wchar_t>(line.substr(i))) return i;
  }
  return std::wstring_view::npos;
}

}  // namespace detail

// ---- finding and redacting a link in a command line, and in a log ------------

// The urnetwork:// or ur://cloud link in a command line (the shell appends it as an
// argument, possibly quoted), the first where there are more, from the scheme to the first
// space, tab or quote, or empty when there is none. The scheme is matched without regard to
// case. What this returns can carry a credential, so it never reaches a log or the UI.
inline std::wstring_view LinkInCommandLine(std::wstring_view line) {
  const std::size_t begin = detail::FindSchemeIgnoringCase<wchar_t>(line, L"urnetwork://", 0);
  const std::size_t cloud = detail::FindCloudLink(line);
  // none is the largest number there is
  if (cloud < begin) return line.substr(cloud, detail::LinkEnd<wchar_t>(line, cloud, L" \t\"") - cloud);
  if (begin == std::wstring_view::npos) return {};
  return line.substr(begin, detail::LinkEnd<wchar_t>(line, begin, L" \t\"") - begin);
}

// Whether a link is the one that AWS's console comes back with. Which sign-in it is of, and
// whether one waits for it, is the sdk's to say.
inline bool IsCloudLink(std::string_view url) { return detail::BeginsCloudLink<char>(url); }

// "urnetwork://oauth/google?state=..." -> "urnetwork://oauth [redacted 412 chars]":
// the scheme, the host and a length, nothing else (the path and the query carry
// id tokens, wallet signatures and campaign tokens). The host is echoed
// only when it is a short plain token that nothing follows but a '/', '?', '#' or
// the end; "user:secret@host" and a host with a line break in it print "*" for
// it, because a link's own text must not reach the log, not even as its host.
inline std::string RedactUrl(std::string_view url) {
  std::string out;
  const std::size_t schemeEnd = url.find("://");
  if (schemeEnd != std::string_view::npos && schemeEnd > 0 && detail::IsPlainToken(url.substr(0, schemeEnd), 16)) {
    out.append(url.substr(0, schemeEnd));
    out.append("://");
    const std::size_t hostStart = schemeEnd + 3;
    const std::size_t stop = url.find_first_of("/?#:@", hostStart);
    const std::size_t hostEnd = stop == std::string_view::npos ? url.size() : stop;
    const bool plainStop = stop == std::string_view::npos || url[stop] == '/' || url[stop] == '?' || url[stop] == '#';
    const std::string_view host = url.substr(hostStart, hostEnd - hostStart);
    if (plainStop && detail::IsPlainToken(host, 32)) {
      out.append(host);
    } else {
      out.push_back('*');
    }
    out.push_back(' ');
  }
  out.append("[redacted ");
  out.append(std::to_string(url.size()));
  out.append(" chars]");
  return out;
}

namespace detail {

// `text` as ASCII, every unit above 0x7F as '~'.
template <class Char>
std::string AsciiOnly(std::basic_string_view<Char> text) {
  std::string narrow;
  narrow.reserve(text.size());
  for (const Char unit : text) {
    // a byte of a signed char above 0x7F converts to a huge unsigned value: not ASCII
    const auto code = static_cast<unsigned long>(unit);
    narrow.push_back(code < 0x80 ? static_cast<char>(code) : '~');
  }
  return narrow;
}

// What RedactUrl wrote for a link is "scheme://host [redacted N chars]", and its first half looks like
// a link to the scanner: reduced again, the line would carry a second, false length in front of the
// real one. `link` is that first half and `after` what follows it. Only the exact text RedactUrl makes
// is taken for its own; a link that merely has words of that kind after it is still reduced.
inline bool IsRedactedAlready(std::string_view link, std::string_view after) {
  const std::size_t schemeEnd = link.find("://");
  if (schemeEnd == std::string_view::npos || schemeEnd == 0 || !IsPlainToken(link.substr(0, schemeEnd), 16)) return false;
  const std::string_view host = link.substr(schemeEnd + 3);
  if (host != "*" && !IsPlainToken(host, 32)) return false;
  constexpr std::string_view kBefore = " [redacted ";
  constexpr std::string_view kAfter = " chars]";
  if (after.substr(0, kBefore.size()) != kBefore) return false;
  std::size_t at = kBefore.size();
  const std::size_t digits = at;
  while (at < after.size() && after[at] >= '0' && after[at] <= '9') ++at;
  return at > digits && after.substr(at, kAfter.size()) == kAfter;
}

template <class Char>
std::basic_string<Char> RedactLinks(std::basic_string_view<Char> text, std::basic_string_view<Char> lowerScheme,
                                    std::basic_string_view<Char> enders) {
  std::basic_string<Char> out;
  std::size_t at = 0;
  while (at < text.size()) {
    const std::size_t found = FindSchemeIgnoringCase<Char>(text, lowerScheme, at);
    if (found == std::basic_string_view<Char>::npos) {
      out.append(text.substr(at));
      break;
    }
    out.append(text.substr(at, found - at));
    const std::size_t end = LinkEnd<Char>(text, found, enders);
    const std::string narrow = AsciiOnly<Char>(text.substr(found, end - found));
    if (IsRedactedAlready(narrow, AsciiOnly<Char>(text.substr(end, 40)))) {
      out.append(text.substr(found, end - found));
    } else {
      const std::string redacted = RedactUrl(narrow);
      out.append(redacted.begin(), redacted.end());
    }
    at = end;
  }
  return out;
}

}  // namespace detail

// A whole command line with every link of ours reduced by RedactUrl. The urnetwork:
// scheme token is matched without regard to case and WITHOUT its slashes, so
// urnetwork:oauth?... and urnetwork:/oauth?... are redacted as well as the
// urnetwork://oauth?... the shell passes: the app acts on only the last, but a
// line that is logged must not carry the others. A link ends where
// LinkInCommandLine ends it (at a space, a tab or a quote), so what the app acts
// on is never in the log; the rest of the line is kept. Every ur:// link goes the same way,
// with its slashes: "ur:" alone ends many a word of a log.
inline std::wstring RedactCommandLine(std::wstring_view line) {
  const std::wstring others = detail::RedactLinks<wchar_t>(line, L"ur://", L" \t\"");
  line = others;
  return detail::RedactLinks<wchar_t>(line, L"urnetwork:", L" \t\"");
}

// The same for text that has been logged (UTF-8, a line or many): an earlier build
// wrote the whole command line of a protocol launch to the log, and the log is copied
// out as it is when a person exports it. A link ends at a space, a tab, a quote or the
// end of its line, so the line break after it is kept.
inline std::string RedactLogText(std::string_view text) {
  const std::string others = detail::RedactLinks<char>(text, "ur://", " \t\"\r\n");
  text = others;
  return detail::RedactLinks<char>(text, "urnetwork:", " \t\"\r\n");
}

}  // namespace urnw::authlink
