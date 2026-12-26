// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Words.h"

#include <algorithm>
#include <chrono>

#include <winrt/Windows.Globalization.NumberFormatting.h>

#include "Localization.h"
#include "Sidecar/Core/Evidence.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Core/StoredSize.h"
#include "StatsFormat.h"
#include "UrComponents.h"

namespace urnw::sidecar {

kit::hstring NameText(std::string_view name) {
  return winrt::to_hstring(urnw::kit::SanitizeExternalDisplayText(name));
}

std::wstring InSentence(std::string_view name) { return InSentence(NameText(name)); }
std::wstring InSentence(const kit::hstring& words) { return OwnDirectionText(words, kit::ReadsFromRight()); }

kit::hstring StartOf(std::string_view text) {
  constexpr size_t kLetters = 60;
  std::wstring start{NameText(text)};
  std::replace(start.begin(), start.end(), L'\n', L' ');
  if (start.size() <= kLetters) return kit::hstring{start};
  size_t end = kLetters;
  // not through a letter of two parts
  if (0xDC00 <= start[end] && start[end] <= 0xDFFF) --end;
  return kit::hstring{start.substr(0, end) + L"\x2026"};
}

kit::hstring StorageWords(const std::string& id, const std::string& deviceName) {
  const std::string_view key = StorageWordsKey(id, !deviceName.empty());
  return key.empty() ? kit::hstring{} : Say(key, InSentence(deviceName));
}

kit::hstring SizeText(int64_t byteCount) {
  const StoredSize size = StoredSizeOf(byteCount);
  winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter;
  formatter.FractionDigits(size.fractionDigits);
  return kit::hstring{std::wstring(formatter.FormatDouble(size.value)) + L"\x00A0" + size.unit};
}

std::wstring SizeInSentence(int64_t byteCount) { return InSentence(SizeText(byteCount)); }

kit::hstring AgoText(int64_t atMillis) {
  if (atMillis <= 0) return {};
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  return kit::OwnDigits(RelativeTime(std::min(atMillis, now), now));
}

kit::hstring DayText(int64_t atMillis) {
  return atMillis <= 0 ? kit::hstring{} : kit::OwnDigits(FormatLocalDate(atMillis));
}

kit::hstring DateTimeText(int64_t atMillis) {
  return atMillis <= 0 ? kit::hstring{} : kit::OwnDigits(FormatLocalDateTime(atMillis));
}

kit::hstring EvidenceWords(const std::string& label, bool alone) {
  const std::string_view key = EvidenceKey(label, alone);
  return key.empty() ? NameText(label) : kit::hstring{Localized(key)};
}

kit::hstring FactsLine(const std::vector<kit::hstring>& facts) {
  std::vector<std::string> narrow;
  narrow.reserve(facts.size());
  for (const kit::hstring& fact : facts) narrow.push_back(winrt::to_string(InSentence(fact)));
  const kit::hstring line = winrt::to_hstring(kit::JoinFacts(narrow, kit::LanguageZero()));
  return kit::hstring{kit::Directed(std::wstring{line}, kit::ReadsFromRight())};
}

}  // namespace urnw::sidecar
