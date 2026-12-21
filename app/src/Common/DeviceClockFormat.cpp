// SPDX-License-Identifier: MPL-2.0
#include "DeviceClockFormat.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <initializer_list>
#include <iterator>
#include <vector>

#include "DeviceClock.h"
#include "Strings.h"

#pragma comment(lib, "shlwapi.lib")

namespace urnw::device_clock {

namespace {

// ICU's C API as Windows' icu.dll exports it: unversioned names (Windows
// builds ICU with U_DISABLE_RENAMING), UChar a UTF-16 unit, which is wchar_t
// here, and UErrorCode an int that is a failure above zero.
using UErrorCode = int;
constexpr UErrorCode kZeroError = 0;
constexpr UErrorCode kBufferOverflowError = 15;
constexpr bool Failed(UErrorCode status) { return kZeroError < status; }
// UListFormatterType ULISTFMT_TYPE_UNITS, UListFormatterWidth ULISTFMT_WIDTH_WIDE
constexpr int kListTypeUnits = 2;
constexpr int kListWidthWide = 0;

struct Icu {
  // unumf_openForSkeletonAndLocale (ICU 64), unumf_openResult, unumf_formatInt,
  // unumf_resultToString, unumf_close, unumf_closeResult
  void*(__cdecl* openNumber)(const wchar_t*, int32_t, const char*, UErrorCode*) = nullptr;
  void*(__cdecl* openResult)(UErrorCode*) = nullptr;
  void(__cdecl* formatInt)(const void*, int64_t, void*, UErrorCode*) = nullptr;
  int32_t(__cdecl* resultToString)(const void*, wchar_t*, int32_t, UErrorCode*) = nullptr;
  void(__cdecl* closeNumber)(void*) = nullptr;
  void(__cdecl* closeResult)(void*) = nullptr;
  // ulistfmt_openForType (ICU 67, the list of units), else ulistfmt_open
  // (ICU 55, the plain "and" list); ulistfmt_format, ulistfmt_close
  void*(__cdecl* openListForType)(const char*, int, int, UErrorCode*) = nullptr;
  void*(__cdecl* openList)(const char*, UErrorCode*) = nullptr;
  int32_t(__cdecl* formatList)(const void*, const wchar_t* const*, const int32_t*, int32_t,
                               wchar_t*, int32_t, UErrorCode*) = nullptr;
  void(__cdecl* closeList)(void*) = nullptr;

  bool Numbers() const {
    return openNumber && openResult && formatInt && resultToString && closeNumber && closeResult;
  }
  bool Lists() const { return (openListForType || openList) && formatList && closeList; }
};

// Loaded once, from System32 only, and never unloaded.
const Icu& LoadIcu() {
  static const Icu icu = [] {
    Icu loaded;
    const HMODULE module = ::LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return loaded;
    const auto find = [module]<typename Function>(Function& slot, const char* name) {
      slot = reinterpret_cast<Function>(::GetProcAddress(module, name));
    };
    find(loaded.openNumber, "unumf_openForSkeletonAndLocale");
    find(loaded.openResult, "unumf_openResult");
    find(loaded.formatInt, "unumf_formatInt");
    find(loaded.resultToString, "unumf_resultToString");
    find(loaded.closeNumber, "unumf_close");
    find(loaded.closeResult, "unumf_closeResult");
    find(loaded.openListForType, "ulistfmt_openForType");
    find(loaded.openList, "ulistfmt_open");
    find(loaded.formatList, "ulistfmt_format");
    find(loaded.closeList, "ulistfmt_close");
    return loaded;
  }();
  return icu;
}

// An ICU string out: `write(buffer, capacity, &status)` answers the length,
// asked again with room for it when the first buffer was short. Empty on a
// failure.
template <typename Write>
std::wstring IcuString(Write write) {
  std::wstring out(64, L'\0');
  UErrorCode status = kZeroError;
  int32_t length = write(out.data(), static_cast<int32_t>(out.size()), &status);
  if (status == kBufferOverflowError || static_cast<int32_t>(out.size()) < length) {
    if (length <= 0) return {};
    out.assign(static_cast<size_t>(length) + 1, L'\0');
    status = kZeroError;
    length = write(out.data(), static_cast<int32_t>(out.size()), &status);
  }
  if (Failed(status) || length < 0 || static_cast<int32_t>(out.size()) < length) return {};
  out.resize(static_cast<size_t>(length));
  return out;
}

// One measure in full words: "8 hours".
std::wstring IcuMeasure(const Icu& icu, const char* locale, const wchar_t* skeleton,
                        int64_t value) {
  UErrorCode status = kZeroError;
  void* const formatter = icu.openNumber(skeleton, -1, locale, &status);
  if (!formatter) return {};
  std::wstring out;
  if (!Failed(status)) {
    void* const result = icu.openResult(&status);
    if (result) {
      if (!Failed(status)) {
        icu.formatInt(formatter, value, result, &status);
        if (!Failed(status)) {
          out = IcuString([&](wchar_t* buffer, int32_t capacity, UErrorCode* written) {
            return icu.resultToString(result, buffer, capacity, written);
          });
        }
      }
      icu.closeResult(result);
    }
  }
  icu.closeNumber(formatter);
  return out;
}

// The measures as the language lists units: "1 hour, 12 minutes".
std::wstring IcuList(const Icu& icu, const char* locale, const std::vector<std::wstring>& items) {
  if (items.size() == 1) return items.front();
  void* list = nullptr;
  UErrorCode status = kZeroError;
  if (icu.openListForType) {
    list = icu.openListForType(locale, kListTypeUnits, kListWidthWide, &status);
    if (Failed(status) && list) {
      icu.closeList(list);
      list = nullptr;
    }
  }
  if (!list && icu.openList) {
    status = kZeroError;
    list = icu.openList(locale, &status);
    if (Failed(status) && list) {
      icu.closeList(list);
      list = nullptr;
    }
  }
  if (!list) return {};
  std::vector<const wchar_t*> strings;
  std::vector<int32_t> lengths;
  for (const std::wstring& item : items) {
    strings.push_back(item.c_str());
    lengths.push_back(static_cast<int32_t>(item.size()));
  }
  std::wstring out = IcuString([&](wchar_t* buffer, int32_t capacity, UErrorCode* written) {
    return icu.formatList(list, strings.data(), lengths.data(), static_cast<int32_t>(items.size()),
                          buffer, capacity, written);
  });
  icu.closeList(list);
  return out;
}

// A unit's measure in full words, as ICU's number skeleton names it.
const wchar_t* Skeleton(Unit unit) {
  switch (unit) {
    case Unit::Year: return L"measure-unit/duration-year unit-width-full-name";
    case Unit::Month: return L"measure-unit/duration-month unit-width-full-name";
    case Unit::Day: return L"measure-unit/duration-day unit-width-full-name";
    case Unit::Hour: return L"measure-unit/duration-hour unit-width-full-name";
    case Unit::Minute: break;
  }
  return L"measure-unit/duration-minute unit-width-full-name";
}

std::wstring FormatIcu(int64_t skewMillis, std::string_view language, int64_t nowMillis) {
  const Icu& icu = LoadIcu();
  if (!icu.Numbers()) return {};
  // ICU's locale id: "pt_BR" for MRT's "pt-BR"; empty is the user's locale
  std::string locale{language};
  std::replace(locale.begin(), locale.end(), '-', '_');
  // at most the two largest units that are not zero (owner 2026-12-19, "Two
  // largest units"), "0 minutes" for none
  const Measures measures = LargestTwo(PartsOf(skewMillis, nowMillis));
  std::vector<std::wstring> items;
  for (size_t index = 0; index < measures.count; ++index) {
    const Measure& measure = measures.items[index];
    std::wstring item = IcuMeasure(icu, locale.c_str(), Skeleton(measure.unit), measure.value);
    if (item.empty()) return {};
    items.push_back(std::move(item));
  }
  if (1 < items.size() && !icu.Lists()) return {};
  return IcuList(icu, locale.c_str(), items);
}

uint64_t TotalMinutes(int64_t skewMillis) { return RoundedMinutes(skewMillis); }

// this device's clock, which the years and months are counted from
int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::wstring Trimmed(std::wstring text) {
  const auto blank = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\0'; };
  while (!text.empty() && blank(text.back())) text.pop_back();
  size_t first = 0;
  while (first < text.size() && blank(text[first])) ++first;
  return text.substr(first);
}

std::wstring FormatShellInterval(int64_t skewMillis) {
  const uint64_t minutes = TotalMinutes(skewMillis);
  const uint64_t millis = minutes * 60'000;
  if (0xFFFF'FFFFull < millis) return {};
  // significant digits: every digit of the hours and both of the minutes, so
  // nothing to the minute is rounded away
  const uint64_t hours = minutes / 60;
  int digits = 0;
  for (uint64_t rest = hours; 0 < rest; rest /= 10) ++digits;
  digits = 0 < hours ? digits + 2 : (minutes < 10 ? 1 : 2);
  wchar_t buffer[64] = {};
  const int written = ::StrFromTimeIntervalW(buffer, static_cast<UINT>(std::size(buffer)),
                                             static_cast<DWORD>(millis), digits);
  if (written <= 0) return {};
  return Trimmed(std::wstring(buffer, static_cast<size_t>(std::min<int>(written, 63))));
}

std::wstring FormatLocaleDuration(int64_t skewMillis, std::string_view language) {
  // the duration in 100 ns units
  const ULONGLONG duration = static_cast<ULONGLONG>(TotalMinutes(skewMillis)) * 60 * 10'000'000;
  const std::wstring locale = Widen(language);
  wchar_t buffer[128] = {};
  int written = ::GetDurationFormatEx(locale.empty() ? LOCALE_NAME_USER_DEFAULT : locale.c_str(), 0,
                                      nullptr, duration, nullptr, buffer,
                                      static_cast<int>(std::size(buffer)));
  if (written <= 0 && !locale.empty()) {
    written = ::GetDurationFormatEx(LOCALE_NAME_USER_DEFAULT, 0, nullptr, duration, nullptr, buffer,
                                    static_cast<int>(std::size(buffer)));
  }
  if (written <= 0) return {};
  return Trimmed(std::wstring(buffer, static_cast<size_t>(std::min<int>(written, 127))));
}

}  // namespace

std::wstring FormatSkewWith(Formatter formatter, int64_t skewMillis, std::string_view language,
                            int64_t nowMillis) {
  switch (formatter) {
    case Formatter::Icu: return FormatIcu(skewMillis, language, nowMillis);
    case Formatter::ShellInterval: return FormatShellInterval(skewMillis);
    case Formatter::LocaleDuration: return FormatLocaleDuration(skewMillis, language);
  }
  return {};
}

std::wstring FormatSkewWith(Formatter formatter, int64_t skewMillis, std::string_view language) {
  return FormatSkewWith(formatter, skewMillis, language, NowMillis());
}

std::wstring FormatSkew(int64_t skewMillis, std::string_view language) {
  return FormatSkew(skewMillis, language, NowMillis());
}

std::wstring FormatSkew(int64_t skewMillis, std::string_view language, int64_t nowMillis) {
  for (const Formatter formatter :
       {Formatter::Icu, Formatter::ShellInterval, Formatter::LocaleDuration}) {
    std::wstring words = FormatSkewWith(formatter, skewMillis, language, nowMillis);
    if (!words.empty()) return words;
  }
  const uint64_t minutes = TotalMinutes(skewMillis);
  return std::format(L"{}:{:02}", minutes / 60, minutes % 60);
}

}  // namespace urnw::device_clock
