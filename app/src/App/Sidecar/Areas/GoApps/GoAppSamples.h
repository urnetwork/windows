// A person's Go apps as the previews show them, written here: no account and no daemon is
// behind them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Areas/Programs/ProgramSamples.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

urnet::SidecarGoAppsSnapshot SampleGoApps(SampleCount count);
urnet::SidecarGoAppsSnapshot SampleGoAppsState(const char* state);

// One that runs on this device, with an address and a limit for the day.
urnet::SidecarGoAppSnapshot SampleGoApp();
// Made just now: nothing of it was built.
urnet::SidecarGoAppSnapshot SampleNewGoApp();
// The build tools are still to be downloaded.
urnet::SidecarGoAppSnapshot SampleFirstGoApp();
// The same where the app came without the compiler.
urnet::SidecarGoAppSnapshot SampleGoAppNoCompiler();
// The same while the app's compiler gets ready, before anybody asked for a build.
urnet::SidecarGoAppSnapshot SampleGoAppPreparing();
// It waits for two answers: a folder, and who may open its address.
inline constexpr char kSamplePublishKey[] = "q2";
urnet::SidecarGoAppSnapshot SampleGoAppAsks();
// It goes on on another device, asks whether it is still needed there, and has a known hole.
urnet::SidecarGoAppSnapshot SampleGoAppElsewhere();
// What it may do, before the file that an agent built again runs.
urnet::SidecarGoAppSnapshot SampleGoAppReview();
urnet::SidecarGoAppSnapshot SampleGoAppPlaces();
urnet::SidecarGoAppSnapshot SampleGoAppState(const char* state);

urnet::SidecarGoAppSnapshot SampleGoAppBuilding();
// Three errors, or a hundred and forty in three files.
urnet::SidecarGoAppSnapshot SampleGoAppErrors(SampleCount count);
// Two of its modules could not be fetched.
urnet::SidecarGoAppSnapshot SampleGoAppNoModules();

urnet::SidecarGoAppLogSnapshot SampleGoAppLog(int lines);
urnet::SidecarGoAppLogSnapshot SampleGoAppLogState(const char* state);

}  // namespace urnw::sidecar::bot
