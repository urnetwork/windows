// What the ids of a network name's claims, addresses and cases are called, as keys of the
// words. Null for none and for an id that this app doesn't know, but for an error's: that
// one says that nothing changed.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// {0}: the day from which it works again, for "limit"
inline const char* NameErrorKey(std::string_view id) {
  if (id.empty()) return nullptr;
  if (id == "changed") return "name_error_changed";
  if (id == "claim_open") return "name_error_claim_open";
  if (id == "email") return "name_error_email";
  if (id == "expired") return "name_error_expired";
  if (id == "limit") return "name_error_limit";
  if (id == "link") return "name_error_link";
  if (id == "long") return "name_error_long";
  if (id == "missing") return "name_error_missing";
  if (id == "name_invalid") return "name_error_name_invalid";
  if (id == "name_same") return "name_error_name_same";
  if (id == "name_taken") return "name_error_name_taken";
  if (id == "no_case") return "name_error_no_case";
  if (id == "not_allowed") return "name_error_not_allowed";
  if (id == "not_started_here") return "name_error_not_started_here";
  if (id == "offline") return "name_error_offline";
  if (id == "settled") return "name_error_settled";
  if (id == "too_soon") return "name_error_too_soon";
  if (id == "unavailable") return "name_error_unavailable";
  if (id == "unknown") return "name_error_unknown";
  if (id == "x_cancelled") return "name_error_x_cancelled";
  if (id == "x_failed") return "name_error_x_failed";
  if (id == "x_off") return "name_error_x_off";
  return "name_error_failed";
}

// Why a claim stands or ended as it did. {0}: a day, for "limit" and "released"
inline const char* NameReasonKey(std::string_view id) {
  if (id == "brand") return "name_reason_brand";
  if (id == "claim_open") return "name_reason_claim_open";
  if (id == "decided") return "name_reason_decided";
  if (id == "handed_over") return "name_reason_handed_over";
  if (id == "limit") return "name_reason_limit";
  if (id == "objected") return "name_reason_objected";
  if (id == "open_case") return "name_reason_open_case";
  if (id == "other") return "name_reason_other";
  if (id == "other_claim") return "name_reason_other_claim";
  if (id == "other_x") return "name_reason_other_x";
  if (id == "paused") return "name_reason_paused";
  if (id == "refused") return "name_reason_refused";
  if (id == "released") return "name_reason_released";
  if (id == "reserved") return "name_reason_reserved";
  if (id == "same_x") return "name_reason_same_x";
  if (id == "shape") return "name_reason_shape";
  if (id == "short") return "name_reason_short";
  if (id == "standing") return "name_reason_standing";
  if (id == "time") return "name_reason_time";
  if (id == "x_gone") return "name_reason_x_gone";
  if (id == "x_new") return "name_reason_x_new";
  if (id == "x_parody") return "name_reason_x_parody";
  if (id == "x_renamed") return "name_reason_x_renamed";
  if (id == "x_unread") return "name_reason_x_unread";
  return nullptr;
}

// {0}: the name. {1}: the day it moves
inline const char* NameClaimKey(std::string_view state) {
  if (state == "cancelled") return "name_claim_cancelled";
  if (state == "lapsed") return "name_claim_lapsed";
  if (state == "moved") return "name_claim_moved";
  if (state == "person") return "name_claim_person";
  if (state == "refused") return "name_claim_refused";
  if (state == "waiting") return "name_claim_waiting";
  return nullptr;
}

// {0}: the name. {1}: the day it is theirs
inline const char* NameOfferKey(std::string_view outcome) {
  if (outcome == "free") return "name_offer_free";
  if (outcome == "held") return "name_offer_held";
  if (outcome == "mine") return "name_offer_mine";
  if (outcome == "no") return "name_offer_no";
  if (outcome == "person") return "name_offer_person";
  return nullptr;
}

// {0}: a day, for "retiring" and "waiting"
inline const char* NameAddressKey(std::string_view state) {
  if (state == "never") return "name_address_never";
  if (state == "off") return "name_address_off";
  if (state == "on") return "name_address_on";
  if (state == "opening") return "name_address_opening";
  if (state == "retiring") return "name_address_retiring";
  if (state == "waiting") return "name_address_waiting";
  return nullptr;
}

// ---- a case ----

inline const char* NameCaseKindKey(std::string_view kind) {
  if (kind == "report") return "name_case_kind_report";
  if (kind == "rights") return "name_case_kind_rights";
  if (kind == "x_claim") return "name_case_kind_x_claim";
  return nullptr;
}

// {0}: the day until which its side can write, or by which it is decided
inline const char* NameCaseStateKey(std::string_view state, std::string_view role) {
  if (state == "answering") return role == "holder" ? "name_case_state_answering_you" : "name_case_state_answering";
  if (state == "appealed") return "name_case_state_appealed";
  if (state == "checking") return "name_case_state_checking";
  if (state == "closed") return "name_case_state_closed";
  if (state == "decided") return "name_case_state_decided";
  if (state == "deciding") return "name_case_state_deciding";
  if (state == "incomplete") return "name_case_state_incomplete";
  return nullptr;
}

// {0}: the mark, {1}: its office, {2}: its number
inline const char* NameCaseGroundKey(std::string_view ground) {
  if (ground == "likeness") return "name_case_ground_likeness";
  if (ground == "registered") return "name_case_ground_registered";
  if (ground == "unregistered") return "name_case_ground_unregistered";
  return nullptr;
}

inline const char* NameCaseByKey(std::string_view by) {
  if (by == "you") return "name_case_by_you";
  if (by == "team") return "name_case_by_team";
  if (by == "other_side") return "name_case_by_other_side";
  return nullptr;
}

// Null for a message too: its text says it all.
inline const char* NameCaseEntryKey(std::string_view kind) {
  if (kind == "answer") return "name_case_entry_answer";
  if (kind == "ask") return "name_case_entry_ask";
  if (kind == "extended") return "name_case_entry_extended";
  if (kind == "frozen") return "name_case_entry_frozen";
  if (kind == "hidden") return "name_case_entry_hidden";
  if (kind == "moved") return "name_case_entry_moved";
  if (kind == "notice") return "name_case_entry_notice";
  if (kind == "objection") return "name_case_entry_objection";
  if (kind == "opened") return "name_case_entry_opened";
  if (kind == "shown") return "name_case_entry_shown";
  if (kind == "withdrawn") return "name_case_entry_withdrawn";
  return nullptr;
}

inline const char* NameCaseStageKey(std::string_view stage) {
  if (stage == "answer") return "name_case_stage_answer";
  if (stage == "appeal") return "name_case_stage_appeal";
  if (stage == "claim") return "name_case_stage_claim";
  if (stage == "decision") return "name_case_stage_decision";
  return nullptr;
}

inline const char* NameCaseOutcomeKey(std::string_view outcome) {
  if (outcome == "dismissed") return "name_case_decision_dismissed";
  if (outcome == "refused") return "name_case_decision_refused";
  if (outcome == "rename") return "name_case_decision_rename";
  if (outcome == "reversed") return "name_case_decision_reversed";
  if (outcome == "upheld") return "name_case_decision_upheld";
  return nullptr;
}

// ---- a claim by right, a report ----

inline const char* NameGroundKey(std::string_view ground) {
  if (ground == "likeness") return "name_rights_ground_likeness";
  if (ground == "registered") return "name_rights_ground_registered";
  if (ground == "unregistered") return "name_rights_ground_unregistered";
  return nullptr;
}
inline const char* NameGroundLineKey(std::string_view ground) {
  if (ground == "likeness") return "name_rights_likeness_line";
  if (ground == "registered") return "name_rights_registered_line";
  if (ground == "unregistered") return "name_rights_unregistered_line";
  return nullptr;
}

inline const char* NameReportKey(std::string_view category) {
  if (category == "hate") return "name_report_hate";
  if (category == "impersonation") return "name_report_impersonation";
  if (category == "other") return "name_report_other";
  if (category == "phishing") return "name_report_phishing";
  return nullptr;
}

}  // namespace urnw::sidecar
