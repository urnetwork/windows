// The subscription notices' words (SubscriptionState.h): the sdk's store key,
// with {date} and {price} filled in the reader's locale. The sdk picks the key;
// this only fills it.
//
//   {date}   the trial's end, a day in the reader's locale and time zone, in
//            the app's medium style ("Dec 2, 2026": the abbreviated month,
//            DateTimeFormatter's nearest to a medium style)
//   {price}  PriceAmountMicros / 1,000,000 in PriceCurrency, in the reader's
//            locale (CurrencyFormatter: "$39.99")
//
// Windows' catalog lowers a key's one placeholder to "{}" and two to "{0}"
// and "{1}" in the store's order. The status line's keys take the date and
// then the price (a key without {price} reads the date alone), the reminder's
// title the date, and its body the price.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include "SubscriptionState.h"

namespace urnw::substate {

// {date}: the day `endTimeMillis` falls on in the reader's time zone.
std::wstring TrialEndDateText(int64_t endTimeMillis);
// {price}: the trial's price in its currency, "" when the store gave none.
std::wstring TrialPriceText(const TrialStatusView& trial);
// The status line: its key's words with the end date and the price.
std::wstring TrialStatusText(const TrialStatusView& trial);
// The reminder's title (its key's words with the end date) and body (with the
// price), to post as the tray's notification.
std::wstring TrialReminderTitleText(const ReminderView& reminder);
std::wstring TrialReminderBodyText(const ReminderView& reminder);

}  // namespace urnw::substate
