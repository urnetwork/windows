// Words and parts that the screens of the Bot's programs share: where a program came
// from and runs, when its schedule runs it next, and what the person is asked before it
// is stopped.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Merges Programs.xaml into the app's resources, once.
void LoadProgramsLook();

// ---- words ----

// Each on its own: "This device, nas".
hstring ListedText(const std::vector<hstring>& names);
hstring PlaceText(const urnet::SidecarProgramPlace& place);
// "From a prompt", or its kind and the source's own words. "" for a kind this build
// doesn't know and no source.
hstring FromWords(const std::string& kind, const std::string& source);
// "2 of 3 agents running · This device, nas"
hstring AgentsWords(const urnet::SidecarProgramRow& program);
// When its schedule runs it next, or that a run of the schedule waits for the person. ""
// for none.
hstring NextRunWords(bool paused, int64_t nextRunAtMillis);
// Why its schedule is paused and what helps, or else what became of the last time it was
// due: it failed, the app closed under it, or it was left out. "" where it ran, and for a
// reason this build doesn't know.
hstring ScheduleOutcomeWords(const urnet::SidecarProgramTimes& times);
// An amount as it stands in a sentence: "$1.20" of "$1.20 today".
std::wstring SpentIn(int64_t nanoUsd);

// A group of the list: a section of a short one, what its programs do in a longer one.
hstring ProgramGroupTitle(const std::string& groupId);

// The state of a step of a plan, or of one of its items.
hstring PlanStateWords(const std::string& state);
kit::End PlanStateEnd(const std::string& state);

// What a reviewer is: off, automatic with its model, or the model.
hstring ReviewerWords(const urnet::SidecarProgramReviewAgent& terms);
// What two checks of a delivery reserve, and that the reviewer is of the worker's family.
hstring ReviewerPriceWords(const urnet::SidecarProgramReviewAgent& terms);

// A template's check in a word. "" for a state this build doesn't know.
hstring TemplateCheckWord(const std::string& state);
// What the repository's own checks say of a pull request.
hstring PullWords(const std::string& ci);

// ---- questions ----

kit::Question StopQuestion(const std::string& name, std::function<void()> stop);

}  // namespace urnw::sidecar::bot
