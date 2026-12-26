// Words the sidecar's screens share: a sentence with what goes in it, a name from
// elsewhere, a size, a time. The names are the Linux app's (sidecar/Page.hpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "Localization.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

using kit::CountText;

// What goes into a sentence: a whole number as a count, words as they are.
template <class Arg>
decltype(auto) Written(const Arg& arg) {
  if constexpr (std::is_integral_v<Arg>) {
    return std::wstring{CountText(static_cast<int64_t>(arg))};
  } else {
    return (arg);
  }
}

// A key's sentence with `args` in it, which are wide strings or whole numbers. It reads
// in the app's direction whatever it begins with, so one that may begin with a name in
// other letters comes from here too, not from Loc: "AWS ..." in Persian.
template <class... Args>
kit::hstring Say(std::string_view key, const Args&... args) {
  return kit::hstring{kit::Directed(Format(key, Written(args)...), kit::ReadsFromRight())};
}
// The same in the form `count` takes; the sentence's first argument is the first of
// `args`, so give the count there too where the sentence says it.
template <class... Args>
kit::hstring SayCount(std::string_view key, int64_t count, const Args&... args) {
  return kit::hstring{kit::Directed(PluralFormat(key, count, Written(args)...), kit::ReadsFromRight())};
}

// A name another device, person or service gave, as text to show.
kit::hstring NameText(std::string_view name);
// The same inside a sentence, where it stays one thing in a right-to-left one.
std::wstring InSentence(std::string_view name);
std::wstring InSentence(const kit::hstring& words);

// The start of somebody's words on one line, for a row that says more after them.
kit::hstring StartOf(std::string_view text);

// Why the person's storage can't be used now, for a read's error and a review's problem
// (Core/StateWords.h). "" for any other id. `deviceName` is the device that a move of it
// waits for.
kit::hstring StorageWords(const std::string& id, const std::string& deviceName = {});

// "12.4 GB" (Core/StoredSize.h)
kit::hstring SizeText(int64_t byteCount);
std::wstring SizeInSentence(int64_t byteCount);

// "9m ago", and the date once that is long past. "" for 0.
kit::hstring AgoText(int64_t atMillis);
// The day a thing ends or began. "" for 0.
kit::hstring DayText(int64_t atMillis);
// That day and its time, for what has to be exact. "" for 0.
kit::hstring DateTimeText(int64_t atMillis);

// How a model's answer was protected, from its attestation's label (Core/Evidence.h).
kit::hstring EvidenceWords(const std::string& label, bool alone = false);

// "Mail · 12.4 GB": those that say something, with what the language's digits allow
// between them (KitRules.h FactsDivider). Each keeps to itself, or a name in other
// letters would take the time beside it apart.
kit::hstring FactsLine(const std::vector<kit::hstring>& facts);

}  // namespace urnw::sidecar
