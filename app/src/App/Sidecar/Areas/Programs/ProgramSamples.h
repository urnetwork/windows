// Programs, a program and a plan as the previews show them, written here: no account and
// no daemon is behind them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

enum class SampleCount { Few, Some, Many };

urnet::SidecarProgramsSnapshot SamplePrograms(SampleCount count);
urnet::SidecarProgramsSnapshot SampleProgramsState(const char* state);

// One that works, with four agents and runs before this one.
urnet::SidecarProgramSnapshot SampleProgram();
// One that waits for its next time, made from a template, with nothing left out.
urnet::SidecarProgramSnapshot SampleIdleProgram();
urnet::SidecarProgramSnapshot SampleRunForm();
// the form, with an enclave picked that can't be reached
urnet::SidecarProgramSnapshot SampleRunInEnclave();
urnet::SidecarProgramSnapshot SampleRunNeedsTiers();
// one that was installed from a skill's repository
urnet::SidecarProgramSnapshot SampleImportedProgram();
urnet::SidecarProgramSnapshot SampleTrust();
urnet::SidecarProgramSnapshot SampleRefine();
urnet::SidecarProgramSnapshot SampleProgramState(const char* state);

urnet::SidecarPlanSnapshot SamplePlan();
urnet::SidecarPlanSnapshot SampleLongPlan();
urnet::SidecarPlanSnapshot SamplePlanItems();
urnet::SidecarPlanSnapshot SampleItemsElsewhere();
urnet::SidecarPlanSnapshot SamplePlanWithoutGoal();
urnet::SidecarPlanSnapshot SamplePlanState(const char* state);

}  // namespace urnw::sidecar::bot
