// The first language of a language list, as PrimaryLanguage (Localization.cpp)
// reads MRT's Language qualifier.
//
// MRT's ResourceContext gives the Language qualifier as the user's languages in
// preference order, separated by semicolons ("en-US;zh-Hans-CN"), not as one
// tag. Everything that reads the app's language wants the one tag the strings
// resolved with first:
// - the client events' locale: the server refuses an event whose locale is not
//   one token, and a refusal is final, so the list lost every event the app
//   sent (POST /client/events);
// - GetLocaleInfoEx's number formats, which find no locale named by a list;
// - the release notes' language and the CLDR plural rule.
//
// Pure and portable, no Windows header, so tools/language-tag-tests.cpp runs it
// on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

namespace urnw {

// The first entry of a semicolon- or comma-separated language list, without the
// spaces around it; "" when the list names none first (empty, or a leading
// separator), so the caller falls back.
inline std::string FirstLanguageTag(std::string_view languages) {
  std::string_view first = languages.substr(0, languages.find_first_of(";,"));
  const auto isSpace = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (!first.empty() && isSpace(first.front())) first.remove_prefix(1);
  while (!first.empty() && isSpace(first.back())) first.remove_suffix(1);
  return std::string{first};
}

}  // namespace urnw
