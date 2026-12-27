// What the ids of Settings > Agents > Assistants are called, as keys of the words (owner
// decision 1593): how this computer stands, why it can't serve, and what came of an act. Null
// for an id that this app doesn't know.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why this device, or a cloud computer, can't let assistants in. One of a later sdk still says
// that it can't.
inline const char* AssistantsRefusedKey(std::string_view refusal) {
  if (refusal == "phone") return "assistants_refused_phone";
  if (refusal == "page") return "assistants_refused_page";
  if (refusal == "enclave") return "assistants_refused_enclave";
  if (refusal == "network") return "assistants_refused_network";
  if (refusal == "app") return "assistants_refused_app";
  if (refusal == "no_internet") return "assistants_refused_no_internet";
  if (refusal == "unreachable") return "assistants_refused_unreachable";
  return "assistants_refused_device";
}

// How this computer stands. The words of "taking" take the time until which it does.
inline const char* AssistantsStateKey(std::string_view state, std::string_view refusal) {
  if (state == "cant_serve") return AssistantsRefusedKey(refusal);
  if (state == "off") return "assistants_off";
  if (state == "connecting") return "assistants_connecting";
  if (state == "on") return "assistants_on";
  if (state == "taking") return "assistants_taking";
  // a cloud computer's alone: the person's yes under Approvals is still to come
  if (state == "asked") return "assistants_cloud_asked";
  if (state == "unread") return "assistants_unread";
  return nullptr;
}

// How the last act went. That of a removal has the words of Lasting approvals.
inline const char* AssistantsNoticeKey(std::string_view notice) {
  if (notice == "turned_off") return "assistants_turned_off";
  if (notice == "not_kept") return "assistants_not_kept";
  if (notice == "refused") return "assistants_refused";
  if (notice == "unanswered") return "assistants_unanswered";
  if (notice == "asked") return "assistants_cloud_asked";
  return nullptr;
}

}  // namespace urnw::sidecar
