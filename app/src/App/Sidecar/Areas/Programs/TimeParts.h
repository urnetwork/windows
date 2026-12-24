// When a program runs, as its schedule's form and a template's have it: how often, the
// days, the day, the hours, and the time in the person's own way of writing it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// "9:30 AM"
hstring TimeOfDayWords(int64_t hour, int64_t minute);
// A day as the sdk writes it, YYYY-MM-DD, in the person's own way; another text as it is.
hstring DateWords(const std::string& date);
// "Weekly on Mon, Wed at 11:55 PM", with when it is due.
hstring WhenWords(const urnet::SidecarProgramScheduleForm& when);
// "Every 4 hours"
hstring HoursWords(int64_t hours);
// "6 hr", and that it is off for none.
hstring LengthWords(int64_t minutes);

// What a form still needs (a SidecarSchedule* problem), by the name its own row has. "" for
// one that its field says.
hstring NeedWords(const std::string& problem);

struct WhenActs {
  std::function<void(const std::string& every)> every;
  std::function<void(int64_t hour, int64_t minute)> time;
  std::function<void(const std::string& day, bool on)> day;
  // the hours between two runs are picked in a sheet
  std::function<void()> pickHours;
  // of one run, YYYY-MM-DD
  std::function<void(const std::string& date)> date;
};
// How often, and then the day and the time that go with it. `open` off: it can't change
// now.
void AddWhen(std::vector<kit::Item>& items, const urnet::SidecarProgramScheduleForm& when, bool open,
             const WhenActs& acts);

// A time of day on a card, with the system's own picker.
kit::Item TimeOfDayItem(std::string key, const hstring& label, int64_t hour, int64_t minute, bool open,
                        std::function<void(int64_t hour, int64_t minute)> changed);

// One of a few values, on a card of rows.
kit::Item PickItem(std::string key, const std::vector<int64_t>& choices, int64_t chosen,
                   const std::function<hstring(int64_t)>& words, std::function<void(int64_t)> picked);

}  // namespace urnw::sidecar::bot
