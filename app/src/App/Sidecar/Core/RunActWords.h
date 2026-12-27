// What the ids of an act inside a run that goes on say (T25): stopping one job of it, and
// taking back a message that the agent hasn't been given. As keys of the words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// When the agent is given a message that waits (SidecarQueuedMessage.how).
inline const char* QueuedHowKey(std::string_view how) {
  return how == "steer" ? "run_act_queued_steer" : "run_act_queued_follow_up";
}

// Why the act `failed` (SidecarRunActs.failed) did nothing, by its failed_id. Null for none
// that failed. A reason that isn't known here is still said to have failed.
inline const char* RunActFailedKey(std::string_view failed, std::string_view reason) {
  if (failed.empty()) return nullptr;
  if (reason == "taken") return "run_act_failed_taken";
  if (reason == "older") return "run_act_failed_older";
  if (reason == "not_sent") return "run_act_failed_not_sent";
  if (reason == "unsure") return "run_act_failed_unsure";
  if (reason == "refused" && failed == "stop_job") return "run_act_failed_refused_job";
  if (reason == "refused" && failed == "take_back") return "run_act_failed_refused_message";
  return "something_went_wrong";
}

// Whether a call of the run is one that a person can stop by itself (SidecarThreadToolView).
inline bool IsJobToStop(std::string_view jobId, std::string_view state) {
  return !jobId.empty() && (state == "queued" || state == "background");
}

}  // namespace urnw::sidecar
