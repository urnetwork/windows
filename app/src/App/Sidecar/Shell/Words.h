// Words the sidecar's screens share: a sentence with what goes in it, a name from
// elsewhere, a size, a time. The names are the Linux app's (sidecar/Page.hpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Localization.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

// A key's sentence with `args` in it, which are wide strings or numbers.
template <class... Args>
kit::hstring Say(std::string_view key, const Args&... args) {
  return kit::hstring{Format(key, args...)};
}
// The same in the form `count` takes; the sentence's first argument is the first of
// `args`, so give the count there too where the sentence says it.
template <class... Args>
kit::hstring SayCount(std::string_view key, int64_t count, const Args&... args) {
  return kit::hstring{PluralFormat(key, count, args...)};
}

// A name another device, person or service gave, as text to show.
kit::hstring NameText(std::string_view name);
// The same inside a sentence, where it stays one thing in a right-to-left one.
std::wstring InSentence(std::string_view name);
std::wstring InSentence(const kit::hstring& words);

// "12.4 GB" (Core/StoredSize.h)
kit::hstring SizeText(int64_t byteCount);
std::wstring SizeInSentence(int64_t byteCount);

// "9m ago", and the date once that is long past. "" for 0.
kit::hstring AgoText(int64_t atMillis);
// The day a thing ends or began. "" for 0.
kit::hstring DayText(int64_t atMillis);

// How a model's answer was protected, from its attestation's label (Core/Evidence.h).
kit::hstring EvidenceWords(const std::string& label, bool alone = false);

// "Mail · 12.4 GB": those that say something. In a right-to-left language each keeps to
// itself, or a Latin name would take the time beside it apart.
kit::hstring FactsLine(const std::vector<kit::hstring>& facts);

}  // namespace urnw::sidecar
