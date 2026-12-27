// What the ids of a teammate's session say (PORTING-AGENT-ASK.md), as keys of the words. A
// person always reads "session": the code's "agent" is one of these, whole, with its helpers.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

#include "Sidecar/Core/RepositoryWords.h"

namespace urnw::sidecar {

// What a person may do with one, or asks for (SidecarAgentLevel*). Null for nothing, and for
// one that isn't known here: nobody is told that they have less or more than they have.
inline const char* SessionLevelKey(std::string_view level) {
  if (level == "look") return "agent_access_look";
  if (level == "prompt") return "agent_access_prompt";
  return nullptr;
}

// What it does now (SidecarAgentWork*), beside its name in a list.
inline const char* SessionWorkKey(std::string_view work) {
  if (work == "works") return "agent_access_works";
  if (work == "waits") return "agent_access_waits";
  if (work == "away") return "agent_access_away";
  return nullptr;
}

// The same on its open page (SidecarAgentUse*). Null while it is read.
inline const char* SessionUseKey(std::string_view state) {
  if (state == "works") return "agent_access_works";
  if (state == "waits") return "agent_access_waits";
  if (state == "away") return "agent_access_away_line";
  if (state == "ended") return "agent_access_ended_line";
  return nullptr;
}

// Why it did no more for the person (SidecarAgentHeld*): always said, also for a reason that
// isn't known here. Null for nothing.
inline const char* SessionHeldKey(std::string_view held) {
  if (held.empty()) return nullptr;
  if (held == "limit") return "agent_access_held_limit";
  if (held == "ended") return "agent_access_held_ended";
  if (held == "model") return "agent_access_held_model";
  if (held == "tool") return "agent_access_held_tool";
  return "agent_access_held";
}

// What came of the newest task, where there is no answer to read (SidecarAgentAnswer*). The
// first two take the teammate's name. Null for one that works or was sent.
inline const char* SessionAnswerKey(std::string_view answer) {
  if (answer == "waiting") return "agent_access_answer_waiting";
  if (answer == "not_sent") return "agent_access_answer_not_sent";
  if (answer == "none") return "agent_access_answer_none";
  return nullptr;
}

// Why an answer can't be sent (SidecarAgentBlocked*). Null for one that can.
inline const char* SessionAnswerBlockedKey(std::string_view blocked) {
  if (blocked == "long") return "agent_access_answer_long";
  if (blocked == "ended") return "agent_access_answer_ended";
  return nullptr;
}

// Why something wasn't done: as with a teammate's repository, and three more.
inline const char* SharedSessionErrorKey(std::string_view error, bool named) {
  if (error == "rules") return "agent_access_rules_closed";
  if (error == "busy") return "agent_access_error_busy";
  if (error == "level") return "agent_access_error_level";
  return TeamRepositoryErrorKey(error, named);
}

// What was done (SidecarTeamAgentAct*). "end" and "answer_send" take the person's name.
// Null for a task and a stop, which the page shows.
inline const char* SharedSessionDoneKey(std::string_view act) {
  if (act == "ask") return "repo_access_asked";
  if (act == "take_back") return "repo_access_taken_back";
  if (act == "show") return "agent_access_shown";
  if (act == "hide") return "agent_access_hidden";
  if (act == "end") return "agent_access_end_done";
  if (act == "give_up") return "agent_access_given_up";
  if (act == "answer_send") return "agent_access_answer_sent_done";
  if (act == "answer_keep") return "agent_access_answer_kept";
  return nullptr;
}

}  // namespace urnw::sidecar
