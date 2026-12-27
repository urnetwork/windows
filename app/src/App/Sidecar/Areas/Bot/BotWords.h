// The words of the Bot's run screens: for the ids the sdk gives (sidecar_bot_run*.go,
// sidecar_session_thread_rows.go, sidecar_run_*.go), and for a price, a length of time
// and a moment. An id this build has no words for says nothing, or what the sdk gave
// beside it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

using pages::Loc;
using winrt::hstring;

// "119,000"
std::wstring CountIn(int64_t count);
// How many sessions a harness with this status has: "3 sessions". That it has none is only
// known of one that answers; "" of any other.
hstring SessionsText(const std::string& status, int64_t count);
// What reads from left to right in every language, as a number to compare does: "+1 -1".
hstring LeftToRight(const std::wstring& text);
// A path or an address as others wrote it: its parts keep their order also where the
// first one is an Arabic word.
hstring PathText(const std::string& path);
// The number in `written` with a sign before it, which stays at its left: "+15 min".
hstring Signed(wchar_t sign, const hstring& written);
// "91%", "91 %"
hstring ShareText(int64_t percent);
// "$0.0042"
hstring PriceText(int64_t nanoUsd);
std::wstring PriceIn(int64_t nanoUsd);
// "20 sec", "4 min", "2 hr": the largest unit it is a whole number of.
hstring DurationText(int64_t seconds);
// The same of a wait, in seconds under a minute and else in whole minutes.
hstring WaitText(int64_t millis);
hstring MinutesText(int64_t minutes);
// "Waited 4 min for an approval", by the id of what is waited for.
hstring WaitedWords(const std::string& cause, int64_t millis);
// The same of a wait that goes on. "" for 0.
hstring WaitedSinceWords(const std::string& cause, int64_t startedAtMillis);
// "3:40 PM". "" for 0.
hstring HourText(int64_t atMillis);
// The same, with its day where that is not today.
hstring ClockText(int64_t atMillis);
// When the day began that was `daysAgo` before today, by the person's clock.
int64_t DayStartMillis(int daysAgo);
// "4.2 sec"
hstring TookText(int64_t millis);
// Each that says something, with an empty line between.
hstring Paragraphs(const std::vector<hstring>& parts);
// Each that says something, on a line of its own: a row's facts.
hstring RowLines(const std::vector<hstring>& parts);

// ---- the session ----

// Its name, or "Run 6c5d2f43".
hstring SessionName(const std::string& label, const std::string& key);
hstring DeviceName(const std::string& name);
// Why nothing of another device can be opened from here: a setting of the network, or what
// this computer can't do. "" for none, and for an id without words.
hstring DeniedWords(const std::string& deniedBy);
// A model as every screen names it, else its id.
hstring ModelName(const std::string& name, const std::string& model);
// Why a session can't go on or be shown; `other` for an id without words.
hstring SessionErrorWords(const std::string& errorId, const hstring& other);
// Who sees what is sent to a model. "" for not known.
hstring ModelSeenWords(const std::string& seen);
// Why the Bot didn't take a message, a model or a compacting, by the id of the cause. ""
// for one without words.
hstring NotTakenCause(const std::string& failedId);
// What failed, and on a line of its own why, where that is known.
hstring WithCause(const hstring& failed, const std::string& failedId);
hstring NoticeWords(const urnet::SidecarBotRunNotice& notice);
bool IsFailedNotice(const std::string& id);
// Why the chosen model can't be sent to. "" where it can.
hstring HoldWords(const std::string& reason);
hstring CommandWords(const std::string& command);

// ---- the thread ----

hstring GoneWords(const std::string& gone);
// "" for a line this build has no words for: a newer core's, whose meaning isn't known.
hstring LineWords(const urnet::SidecarThreadLineView& line);
kit::Tone LineTone(const std::string& what);
// What came of an approval that no longer waits, and of a call that waited for one.
hstring ApprovalOutcomeWords(const urnet::SidecarThreadApprovalView& approval);
// Where the person can answer, by the names of their other devices; none of them is said
// to be on, which nobody knows.
hstring AnswerOnWords(const std::optional<urnet::StringList>& devices, bool more);
// Why a run or its compacting failed, by the id of the cause. "" for one without words:
// the core's own text is for a log.
hstring RunFailedWords(const std::string& failedId);
// What a call waits for, or was refused for want of. "" for none. `device`: the name of
// the one that runs it, "" for this one.
hstring NeedsWords(const urnet::SidecarThreadToolView& tool, const std::string& device);
hstring ParkedOutcomeWords(const std::string& outcome);
hstring StepWords(const std::string& state);
hstring SeverityWords(const std::string& severity);
hstring CheckWords(const std::string& check);

// ---- the deadline ----

hstring DeadlineTitle(const urnet::SidecarRunCard& card);
// When the run is due and who said so.
hstring DueWords(const urnet::SidecarRunCard& card);
hstring ResultWords(const std::string& kind);
// Why an answer or a change was not taken.
hstring NotTakenWords(const std::string& reason);

// ---- what is left open ----

// Why nothing was done, by its SidecarLeftOpenOutcome* id.
hstring NothingDoneWords(const std::string& outcomeId);

}  // namespace urnw::sidecar::bot
