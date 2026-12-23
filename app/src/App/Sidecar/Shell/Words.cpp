// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Words.h"

#include <algorithm>
#include <chrono>

#include <winrt/Windows.Globalization.NumberFormatting.h>

#include "Localization.h"
#include "Sidecar/Core/Evidence.h"
#include "Sidecar/Core/StoredSize.h"
#include "StatsFormat.h"
#include "UrComponents.h"

namespace urnw::sidecar {

namespace {

// U+2068 and U+2069: what is between reads in its own direction
std::wstring Isolated(std::wstring_view words) {
  return words.empty() ? std::wstring() : L"\x2068" + std::wstring(words) + L"\x2069";
}

// Whether the app's language is written from right to left.
bool ReadsFromRight() {
  static const bool fromRight = [] {
    DWORD layout = 0;
    const std::wstring language{winrt::to_hstring(PrimaryLanguage())};
    ::GetLocaleInfoEx(language.c_str(), LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER,
                      reinterpret_cast<wchar_t*>(&layout), sizeof(layout) / sizeof(wchar_t));
    return layout == 1;
  }();
  return fromRight;
}

}  // namespace

kit::hstring NameText(std::string_view name) {
  return winrt::to_hstring(urnw::kit::SanitizeExternalDisplayText(name));
}

std::wstring InSentence(std::string_view name) { return Isolated(NameText(name)); }
std::wstring InSentence(const kit::hstring& words) { return Isolated(words); }

kit::hstring SizeText(int64_t byteCount) {
  const StoredSize size = StoredSizeOf(byteCount);
  winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter;
  formatter.FractionDigits(size.fractionDigits);
  return kit::hstring{std::wstring(formatter.FormatDouble(size.value)) + L"\x00A0" + size.unit};
}

std::wstring SizeInSentence(int64_t byteCount) { return Isolated(SizeText(byteCount)); }

kit::hstring AgoText(int64_t atMillis) {
  if (atMillis <= 0) return {};
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  return winrt::to_hstring(RelativeTime(std::min(atMillis, now), now));
}

kit::hstring DayText(int64_t atMillis) {
  return atMillis <= 0 ? kit::hstring{} : winrt::to_hstring(FormatLocalDate(atMillis));
}

kit::hstring EvidenceWords(const std::string& label, bool alone) {
  const std::string_view key = EvidenceKey(label, alone);
  return key.empty() ? NameText(label) : kit::hstring{Localized(key)};
}

kit::hstring FactsLine(const std::vector<kit::hstring>& facts) {
  std::vector<std::string> narrow;
  narrow.reserve(facts.size());
  if (!ReadsFromRight()) {
    for (const kit::hstring& fact : facts) narrow.push_back(winrt::to_string(fact));
    return winrt::to_hstring(kit::JoinFacts(narrow));
  }
  for (const kit::hstring& fact : facts) narrow.push_back(winrt::to_string(Isolated(fact)));
  const std::string line = kit::JoinFacts(narrow);
  // U+200F: what is isolated doesn't say which way the line itself reads
  return line.empty() ? kit::hstring{} : kit::hstring{L"\x200F" + std::wstring(winrt::to_hstring(line))};
}

}  // namespace urnw::sidecar
