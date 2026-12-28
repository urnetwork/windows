// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/RelativeDay.h"

#include <algorithm>
#include <chrono>
#include <string>

#include "Localization.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

namespace {

// ICU's C API as Windows' icu.dll exports it: unversioned names, UChar a wchar_t, and an
// error code that is a failure above zero. These four are stable since ICU 57.
using UErrorCode = int;
constexpr int kLong = 0;             // UDAT_STYLE_LONG
constexpr int kMidSentence = 257;    // UDISPCTX_CAPITALIZATION_FOR_MIDDLE_OF_SENTENCE
constexpr int kDay = 4;              // UDAT_REL_UNIT_DAY

struct RelativeFormat {
  void*(__cdecl* open)(const char* locale, void* numbers, int style, int context, UErrorCode*) = nullptr;
  int32_t(__cdecl* format)(const void*, double offset, int unit, wchar_t* out, int32_t size, UErrorCode*) = nullptr;
  void(__cdecl* close)(void*) = nullptr;
};

// Loaded once, from System32 only, and never unloaded.
const RelativeFormat& Icu() {
  static const RelativeFormat icu = [] {
    RelativeFormat loaded;
    const HMODULE module = ::LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return loaded;
    const auto find = [module]<typename Function>(Function& slot, const char* name) {
      slot = reinterpret_cast<Function>(::GetProcAddress(module, name));
    };
    find(loaded.open, "ureldatefmt_open");
    find(loaded.format, "ureldatefmt_format");
    find(loaded.close, "ureldatefmt_close");
    return loaded;
  }();
  return icu;
}

std::wstring Written(int64_t days) {
  const RelativeFormat& icu = Icu();
  if (!icu.open || !icu.format || !icu.close) return {};
  // ICU's locale id: "pt_BR" for "pt-BR"
  std::string locale = PrimaryLanguage();
  std::replace(locale.begin(), locale.end(), '-', '_');
  UErrorCode status = 0;
  void* const format = icu.open(locale.c_str(), nullptr, kLong, kMidSentence, &status);
  if (!format) return {};
  wchar_t text[128] = {};
  int32_t length = 0;
  if (status <= 0) {
    length = icu.format(format, static_cast<double>(days), kDay, text, static_cast<int32_t>(std::size(text)), &status);
  }
  icu.close(format);
  if (0 < status || length <= 0 || static_cast<int32_t>(std::size(text)) <= length) return {};
  return std::wstring(text, static_cast<size_t>(length));
}

}  // namespace

kit::hstring RelativeDayText(int64_t days) {
  days = (std::max)(days, int64_t{0});
  if (const std::wstring text = Written(days); !text.empty()) return kit::hstring{text};
  const auto day = std::chrono::system_clock::now() + std::chrono::hours(24 * days);
  // every use is inside a sentence, where a date keeps its own order
  return kit::hstring{
      InSentence(DayText(std::chrono::duration_cast<std::chrono::milliseconds>(day.time_since_epoch()).count()))};
}

}  // namespace urnw::sidecar
