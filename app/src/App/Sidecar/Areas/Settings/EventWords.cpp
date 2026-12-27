// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/EventWords.h"

#include <cstdlib>
#include <ctime>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;
using pages::Loc;

namespace {

// The day here that a time is of, as "20261226".
int64_t DayNumberOf(int64_t atMillis) {
  const std::time_t at = static_cast<std::time_t>(atMillis / 1000);
  std::tm here{};
  if (::localtime_s(&here, &at) != 0) return 0;
  return (here.tm_year + 1900) * 10000 + (here.tm_mon + 1) * 100 + here.tm_mday;
}

}  // namespace

int64_t NoonOf(const std::string& day) {
  if (day.size() != 10) return 0;
  std::tm at{};
  at.tm_year = std::atoi(day.substr(0, 4).c_str()) - 1900;
  at.tm_mon = std::atoi(day.substr(5, 2).c_str()) - 1;
  at.tm_mday = std::atoi(day.substr(8, 2).c_str());
  at.tm_hour = 12;
  at.tm_isdst = -1;
  const std::time_t noon = std::mktime(&at);
  return noon < 0 ? 0 : static_cast<int64_t>(noon) * 1000;
}

std::wstring TimeOn(int64_t atMillis, int64_t dayMillis) {
  if (DayNumberOf(atMillis) == DayNumberOf(dayMillis)) return InSentence(bot::ClockText(atMillis));
  return InSentence(DateTimeText(atMillis));
}

hstring Between(const std::wstring& start, const std::wstring& end) {
  return hstring{end.empty() || start == end ? start : start + L" \u2013 " + end};
}

hstring EventWhen(bool allDay, const std::string& day, const std::string& lastDay, int64_t startMillis,
                  int64_t endMillis) {
  if (allDay) {
    return FactsLine({Between(InSentence(DayText(NoonOf(day))), InSentence(DayText(NoonOf(lastDay.empty() ? day : lastDay)))),
                      Loc("settings_calendar_all_day")});
  }
  return Between(InSentence(DateTimeText(startMillis)),
                 endMillis <= startMillis ? std::wstring{} : TimeOn(endMillis, startMillis));
}

}  // namespace urnw::sidecar::settings
