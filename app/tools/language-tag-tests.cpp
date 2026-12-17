// Executable spec for App/LanguageTag.h: the one language PrimaryLanguage reads
// out of MRT's Language qualifier, which is the user's languages separated by
// semicolons, not one tag. Runs on any host with a C++20 compiler:
//
//   c++ -std=c++20 -I ../src/App language-tag-tests.cpp -o /tmp/language-tag-tests && /tmp/language-tag-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

#include "LanguageTag.h"

namespace {

int gFailures = 0;
int gCases = 0;

void Expect(std::string_view languages, std::string_view want) {
  ++gCases;
  const std::string got = urnw::FirstLanguageTag(languages);
  if (got != want) {
    ++gFailures;
    std::cout << "  FAIL \"" << languages << "\": \"" << got << "\", want \"" << want << "\"\n";
  }
}

}  // namespace

int main() {
  // MRT's list: the first language is the one the strings resolved with
  Expect("en-US;zh-Hans-CN", "en-US");
  Expect("zh-Hans-CN;en-US;fa-IR", "zh-Hans-CN");
  Expect("fa-IR;en-US", "fa-IR");
  // one language is itself
  Expect("pt-BR", "pt-BR");
  Expect("sr-Latn-RS", "sr-Latn-RS");
  // spaces around an entry are not part of it
  Expect(" de-DE ; en-US", "de-DE");
  // a comma-separated list with weights reads the same way
  Expect("de-DE,de;q=0.9", "de-DE");
  // nothing first: the caller falls back to the user's locale
  Expect("", "");
  Expect(";en-US", "");
  Expect("  ", "");

  std::cout << gCases - gFailures << "/" << gCases << " language tag cases pass\n";
  return gFailures == 0 ? 0 : 1;
}
