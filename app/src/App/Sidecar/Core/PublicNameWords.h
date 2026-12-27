// The words' keys for the public names of a computer (Areas/Account/PublicNamesScreen.cpp),
// by the ids that the sdk's SidecarPublishNameViewController gives.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

#include "Sidecar/Core/PageOpening.h"

namespace urnw::sidecar {

// Why a computer can have none, null where that isn't it. With one of them nothing else is
// drawn.
inline const char* PublicNamesUnavailableKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "old_device") return "publish_name_old_device";
  if (id == "enclave") return "publish_name_enclave_stopped";
  return "publish_name_none";
}

// Why a name is over. An id that this app doesn't know is `failed`.
inline const char* PublicNameEndedKey(std::string_view id) {
  if (id == "restarted") return "publish_name_ended_restarted";
  if (id == "time") return "publish_name_ended_time";
  if (id == "stopped") return "publish_name_ended_stopped";
  if (id == "refused") return "publish_name_ended_refused";
  if (id == "unanswered") return "publish_name_ended_unanswered";
  if (id == "changed") return "publish_name_ended_changed";
  if (id == "port_closed") return "publish_name_ended_port_closed";
  if (id == "rules") return "publish_name_ended_rules";
  if (id == "taken") return "publish_name_ended_taken";
  if (id == "certificate") return "publish_name_ended_certificate";
  if (id == "no_internet") return "publish_name_ended_no_internet";
  return "publish_name_ended_failed";
}

// What a name waits for that was open before ur or the app started again on the computer. It
// opens by itself, which may take days. An id that this app doesn't know is `failed`.
inline const char* PublicNameWaitingKey(std::string_view id) {
  if (id == "network") return "publish_name_waiting_network";
  if (id == "port_closed") return "publish_name_waiting_port_closed";
  if (id == "changed") return "publish_name_waiting_changed";
  if (id == "plan") return "publish_name_waiting_plan";
  if (id == "rules") return "publish_name_waiting_rules";
  if (id == "taken") return "publish_name_waiting_taken";
  return "publish_name_waiting_failed";
}

// What is wrong with a name or the request, null for nothing.
inline const char* PublicNameErrorKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "invalid") return "publish_name_error_invalid";
  if (id == "port_closed") return "publish_name_error_port_closed";
  if (id == "port_own") return "publish_name_error_port_own";
  if (id == "taken") return "publish_name_error_taken";
  if (id == "rules") return "publish_name_error_rules";
  if (id == "limit") return "publish_name_error_limit";
  if (id == "not_reached") return "publish_name_error_not_reached";
  // of an address on a domain of the network's own
  if (id == "own_taken") return "publish_name_error_own_taken";
  if (id == "own_none") return "publish_name_error_own_none";
  if (id == "role") return "publish_name_error_role";
  if (id == "sign_in") return "publish_name_error_sign_in";
  if (id == "entries") return "publish_name_error_entries";
  // the one with a time in it
  if (id == "first_days") return "publish_name_error_first_days";
  if (id == "restricted") return "publish_name_error_restricted";
  if (id == "mapped") return "publish_name_error_mapped";
  if (id == "address_refused") return "publish_name_error_address_refused";
  if (id == "no_internet") return "publish_name_error_no_internet";
  return "publish_name_error_failed";
}
// And with a port, whose `invalid` is about its number.
inline const char* PublicNamePortErrorKey(std::string_view id) {
  return id == "invalid" ? "publish_name_error_port_number" : PublicNameErrorKey(id);
}

// ---- an address on a domain of the network's own ----

// What it waits for while the name is opening. `caaFirst`: it can't be added to the network
// before its CAA record was seen.
inline const char* PublicNameOwnStateKey(std::string_view id, bool caaFirst) {
  if (id == "records") return caaFirst ? "publish_name_own_records_first" : "publish_name_own_records";
  if (id == "unallowed") return "publish_name_own_unallowed";
  if (id == "checking") return "publish_name_own_checking";
  if (id == "refused") return "publish_name_own_refused";
  return "publish_name_opening";
}

// Why it waits longer, null for nothing and for one that this app doesn't know.
inline const char* PublicNameOwnProblemKey(std::string_view id) {
  if (id == "terms") return "publish_name_own_problem_terms";
  if (id == "account") return "publish_name_own_problem_account";
  if (id == "admin") return "publish_name_own_problem_admin";
  if (id == "caa") return "publish_name_own_problem_caa";
  return nullptr;
}

// How its records lead to the page, and what follows from that for its certificates, null
// for a way that this app doesn't know.
inline const char* PublicNameWayKey(std::string_view id) {
  if (id == "address") return "publish_name_way_address";
  if (id == "alias") return "publish_name_way_alias";
  return nullptr;
}
inline const char* PublicNameWayNoteKey(std::string_view id) {
  if (id == "address") return "publish_name_way_address_note";
  if (id == "alias") return "publish_name_way_alias_note";
  return nullptr;
}

// What is said under a record, null for nothing.
inline const char* PublicNameRecordKey(std::string_view useId) {
  if (useId == "caa") return "publish_name_own_record_caa";
  if (useId == "caa_domain") return "publish_name_own_record_caa_domain";
  return nullptr;
}

// Whether the records to set stand there: while one is missing, or the others can be set
// meanwhile. An open name has them folded away.
enum class PublicNameRecords { None, Folded, Shown };
inline PublicNameRecords PublicNameRecordsAt(bool open, std::string_view ownStateId, std::string_view problemId) {
  // its words speak of "the record below"
  if (problemId == "caa") return PublicNameRecords::Shown;
  if (open) return PublicNameRecords::Folded;
  if (ownStateId == "records" || ownStateId == "checking" || ownStateId == "refused") return PublicNameRecords::Shown;
  return PublicNameRecords::None;
}

// The host of a page that the browser may open, "" for any other address.
inline std::string PageHostOf(std::string_view address) {
  if (!IsPageAddress(address)) return {};
  const std::string_view rest = address.substr(std::string_view("https://").size());
  return std::string(rest.substr(0, rest.find_first_of("/?#")));
}

}  // namespace urnw::sidecar
