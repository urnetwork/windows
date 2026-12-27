// A program's schedule, and a program that leaves or arrives, as the previews show them.
// Written here: no account, no daemon and no file is behind them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// A review the person can act on, with nothing to accept.
urnet::SidecarReview SampleReview();
// One text to accept, whole.
urnet::SidecarReviewAsk SampleAsk(const char* kind, const char* agent, bool accepted);
urnet::SidecarProgramReviewAgent SampleReviewAgent(const char* name, const char* reviewer);

urnet::SidecarProgramScheduleSnapshot SampleSchedule();
// With nothing entered.
urnet::SidecarProgramScheduleSnapshot SampleNewSchedule();
urnet::SidecarProgramScheduleSnapshot SampleScheduleReview();
urnet::SidecarProgramScheduleSnapshot SampleSchedulePending();

urnet::SidecarProgramArchiveSnapshot SampleExport();
urnet::SidecarProgramArchiveSnapshot SampleGoal();
urnet::SidecarProgramArchiveSnapshot SampleEditor();
urnet::SidecarProgramArchiveSnapshot SampleProposal();
urnet::SidecarProgramArchiveSnapshot SampleShare(const char* audience);
// Of an import, whose link says what the sharer writes: here more than fits.
urnet::SidecarProgramArchiveSnapshot SampleDescribedShare();
// a smaller one, at the step before its link is made
urnet::SidecarProgramArchiveSnapshot SampleSmallerShare();
urnet::SidecarProgramArchiveSnapshot SampleSentShare(const char* stage);

urnet::SidecarProgramImportSnapshot SampleImport();
urnet::SidecarProgramImportSnapshot SampleUnreadImport();

}  // namespace urnw::sidecar::bot
