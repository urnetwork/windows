// The words of the tuning's pages, for the ids of the sdk's two controllers
// (sidecar_tuning_*.go, sidecar_model_tuning_*.go). A state, a reason or a setting that this
// build has no words for shows what the core says of it, so a new one is never hidden.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// The name over the models that stand together. A plan's is its own.
kit::hstring TuningGroupWords(const urnet::SidecarTuningGroup& group);
// Why a tuning stands still, and when it goes on where that is known. `device` is the other
// computer that the page shows, "" for this one, here and below.
kit::hstring TuningPauseWords(const std::string& pauseId, int64_t untilMillis, const std::string& device);
// Why a model can't be tuned.
kit::hstring TuningWhyNotWords(const std::string& whyNotId, const std::string& whyNot, const std::string& pays);
// Why the person's settings don't count now.
kit::hstring TuningStaleWords(const std::string& staleId, const std::string& name);
// What pays for a tuning, "" where nobody said.
kit::hstring TuningPaysWords(const std::string& pays, const std::string& planName, const std::string& device);
// Why the other computer's tunings can't be read, "" where nothing says so.
kit::hstring TuningUnreachableWords(const std::string& errorId, const std::string& device);
// What a setting does, or its id.
kit::hstring TuningSettingWords(const std::string& name);
// "Runs: 84 of about 300"
kit::hstring TuningRunsWords(int64_t runs, int64_t likelyAll);
// "Runs: 84 of about 300 · Used $4.10 of $25 · 90 min left"
kit::hstring TuningProgressWords(const urnet::SidecarTuningProgress& progress, bool running);
// "About $3.30, at most $9"
kit::hstring TuningCostWords(int64_t likelyNanoUsd, int64_t mostNanoUsd);
// Why the last act wasn't done.
kit::hstring TuningFailedWords(const urnet::SidecarModelTuningSnapshot& now);
// What a limit has to be: an amount is written with a point in every language, as the sdk
// reads it.
kit::hstring TuningLimitWords(bool charged);
// A day that comes as 2026-12-24, as the person's Windows writes it.
kit::hstring TuningDay(const std::string& day);
// "−25%", "+13%"
kit::hstring TuningChange(int64_t percent);

}  // namespace urnw::sidecar::bot
