// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SubscriptionStateText.h"

#include <chrono>
#include <format>

#include <winrt/Windows.Globalization.DateTimeFormatting.h>
#include <winrt/Windows.Globalization.NumberFormatting.h>

#include "Localization.h"
#include "PricePresentation.h"  // FormatMoney, the price without a formatter
#include "Strings.h"

namespace urnw::substate {

std::wstring TrialEndDateText(int64_t endTimeMillis) {
  const std::chrono::sys_time<std::chrono::milliseconds> end{std::chrono::milliseconds{endTimeMillis}};
  try {
    // an instant, so the reader's time zone names its day
    winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(
        L"month.abbreviated day year");
    return std::wstring{formatter.Format(winrt::clock::from_sys(end))};
  } catch (...) {
    // no formatter for the reader's languages: the UTC day, as ISO 8601
    const std::chrono::year_month_day day{std::chrono::floor<std::chrono::days>(end)};
    return std::format(L"{:04}-{:02}-{:02}", static_cast<int>(day.year()),
                       static_cast<unsigned>(day.month()), static_cast<unsigned>(day.day()));
  }
}

std::wstring TrialPriceText(const TrialStatusView& trial) {
  if (!trial.hasPrice || trial.priceCurrency.empty()) return std::wstring();
  const double amount = static_cast<double>(trial.priceAmountMicros) / 1'000'000.0;
  try {
    // the currency's own fraction digits: "$39.99", "¥4,000"
    winrt::Windows::Globalization::NumberFormatting::CurrencyFormatter formatter(
        winrt::to_hstring(trial.priceCurrency));
    return std::wstring{formatter.FormatDouble(amount)};
  } catch (...) {
    // a currency code the reader's languages do not know
    return Widen(FormatMoney(amount, trial.priceCurrency));
  }
}

std::wstring TrialStatusText(const TrialStatusView& trial) {
  if (trial.messageKey.empty()) return std::wstring();
  try {
    // a key without {price} uses the date alone (an unused argument is no error)
    return Format(trial.messageKey, TrialEndDateText(trial.endTimeMillis), TrialPriceText(trial));
  } catch (...) {
    // a translation whose placeholders do not parse
    return Localized(trial.messageKey);
  }
}

std::wstring TrialReminderTitleText(const ReminderView& reminder) {
  try {
    return Format(reminder.titleKey, TrialEndDateText(reminder.trial.endTimeMillis));
  } catch (...) {
    return Localized(reminder.titleKey);
  }
}

std::wstring TrialReminderBodyText(const ReminderView& reminder) {
  try {
    // trial_reminder_body names no price, and reads as it is
    return Format(reminder.bodyKey, TrialPriceText(reminder.trial));
  } catch (...) {
    return Localized(reminder.bodyKey);
  }
}

}  // namespace urnw::substate
