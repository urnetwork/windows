// When an event of a calendar is, for the calendars' page and the events an agent proposed.
// Whole days are days and no moments: they are the same everywhere.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::settings {

// Noon of a day like "2026-12-26" on this computer's clock, 0 for no day.
int64_t NoonOf(const std::string& day);

// The time alone where it is of that day.
std::wstring TimeOn(int64_t atMillis, int64_t dayMillis);

kit::hstring Between(const std::wstring& start, const std::wstring& end);

// With its days, for an event that stands under no day.
kit::hstring EventWhen(bool allDay, const std::string& day, const std::string& lastDay, int64_t startMillis,
                       int64_t endMillis);

}  // namespace urnw::sidecar::settings
