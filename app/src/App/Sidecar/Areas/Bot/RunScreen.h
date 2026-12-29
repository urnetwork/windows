// The Bot's run (T1): its session with the pills of what it runs on, its thread, what
// waits on the person, and the composer.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>

#include "Sidecar/Areas/Bot/FileCards.h"
#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Areas/Settings/PrivacyReading.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// What each of the run's controllers said last: one of the run around its thread, and
// those that follow the session it shows. Null for one that has said nothing.
struct RunView {
  std::shared_ptr<const urnet::SidecarBotRunSnapshot> run;
  std::shared_ptr<const urnet::SidecarThreadSnapshot> thread;
  std::shared_ptr<const urnet::SidecarRunDeadlineSnapshot> deadline;
  std::shared_ptr<const urnet::SidecarRunQuestionsSnapshot> questions;
  std::shared_ptr<const urnet::SidecarRunRequestsSnapshot> requests;
  std::shared_ptr<const urnet::SidecarAgentApprovalsSnapshot> approvals;
  std::shared_ptr<const urnet::SidecarDeliveriesSnapshot> deliveries;
  std::shared_ptr<const urnet::SidecarPlanSnapshot> plan;
  std::shared_ptr<const urnet::SidecarLeftOpenSnapshot> leftOpen;
  std::shared_ptr<const settings::PrivacySnapshot> secrets;
  std::shared_ptr<const urnet::SidecarAttachedRunsSnapshot> attached;
  std::shared_ptr<const urnet::SidecarCloudUnfinishedSnapshot> unfinished;
  // the network's storage in the person's own cloud
  std::shared_ptr<const urnet::SidecarStorageEnclaveSnapshot> enclave;
  // the weekly digest, only where Windows shows no notification of it
  std::shared_ptr<const urnet::SidecarLeftOpenNoticeSnapshot> weekly;
};

// What a preview shows of it.
struct RunSample {
  RunView view;
  // words that go on being written into the thread's last row
  std::string writes;
  // what the answer that names the first of them names
  NamedFiles files;
  // "details", "disclosure", "secrets", "task" or "due": the sheet a press opens
  std::string sheet;
};

Areas::Factory MakesRun(std::shared_ptr<RunLink> link);
Areas::Factory MakesRunSample(RunSample sample);

}  // namespace urnw::sidecar::bot
