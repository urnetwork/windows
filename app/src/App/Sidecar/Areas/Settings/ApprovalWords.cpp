// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalWords.h"

#include <charconv>

#include "PageContext.h"
#include "Sidecar/Areas/Settings/ApprovalKeyPart.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"

namespace urnw::sidecar::settings {

using kit::hstring;
using pages::Loc;

// by record.proto's names
hstring ApprovalActWords(std::string_view action) {
  if (action == "publish") return Loc("approval_act_publish");
  if (action == "listen") return Loc("approval_act_listen");
  if (action == "forward") return Loc("approval_act_forward");
  if (action == "expose") return Loc("approval_act_expose");
  if (action == "egress_change") return Loc("approval_act_egress_change");
  if (action == "invite") return Loc("approval_act_invite");
  if (action == "share") return Loc("approval_act_share");
  if (action == "alias_create") return Loc("approval_act_alias_create");
  if (action == "alias_delete") return Loc("approval_act_alias_delete");
  if (action == "agent_config_write") return Loc("approval_act_agent_config_write");
  if (action == "agent_config_delete") return Loc("approval_act_agent_config_delete");
  if (action == "dns_set") return Loc("approval_act_dns_set");
  if (action == "dns_delete") return Loc("approval_act_dns_delete");
  if (action == "mail_send") return Loc("approval_act_mail_send");
  if (action == "access_request") return Loc("approval_act_access_request");
  if (action == "agent_request") return Loc("approval_act_agent_request");
  if (action == "payment") return Loc("approval_act_payment");
  if (action == "restore") return Loc("approval_act_restore");
  if (action == "mail_tls_unauthenticated") return Loc("approval_act_mail_tls_unauthenticated");
  if (action == "enclave_create") return Loc("approval_act_enclave_create");
  if (action == "enclave_egress_direct") return Loc("approval_act_enclave_egress_direct");
  if (action == "compute_budget_raise") return Loc("approval_act_compute_budget_raise");
  if (action == "enclave_delete") return Loc("approval_act_enclave_delete");
  if (action == "fetch_unlisted_url") return Loc("approval_act_fetch_unlisted_url");
  if (action == "tainted_send") return Loc("approval_act_tainted_send");
  if (action == "calendar_write") return Loc("approval_act_calendar_write");
  if (action == "service_write") return Loc("approval_act_service_write");
  if (action == "support_send") return Loc("approval_act_support_send");
  if (action == "program_share") return Loc("approval_act_program_share");
  if (action == "program_schedule") return Loc("approval_act_program_schedule");
  if (action == "mail_unsubscribe") return Loc("approval_act_mail_unsubscribe");
  if (action == "delivery_review") return Loc("approval_act_delivery_review");
  if (action == "threads_finish") return Loc("approval_act_threads_finish");
  if (action == "git_push") return Loc("approval_act_git_push");
  if (action == "git_repository_use") return Loc("approval_act_git_repository_use");
  if (action == "assistant_use") return Loc("approval_act_assistant_use");
  if (action == "given_folder_change") return Loc("approval_act_given_folder_change");
  return {};
}

hstring ApprovalTitle(const std::string& kind, const std::string& action) {
  if (kind == "request") {
    const hstring words = ApprovalActWords(action);
    return words.empty() ? Loc("bot_run_approval_title") : words;
  }
  if (kind == "admission") return Loc("settings_approval_admission");
  if (kind == "admission_alarm") return Loc("approval_kind_admission_alarm");
  if (kind == "recovery_window") return Loc("approval_kind_recovery_window");
  if (kind == "recovery_rebind") return Loc("approval_kind_recovery_rebind");
  if (kind == "recovery_unseen") return Loc("approval_kind_recovery_unseen");
  if (kind == "access_request") return Loc("approval_act_access_request");
  if (kind == "agent_request") return Loc("approval_act_agent_request");
  if (kind == "revocation_proposal") return Loc("approval_kind_revocation_proposal");
  if (kind == "admissions_near_cap") return Loc("approval_kind_admissions_near_cap");
  return Loc("bot_run_approval_title");
}

hstring UnnamedApprovalAct(const std::string& kind, const std::string& action) {
  if (kind != "request" || !ApprovalActWords(action).empty()) return {};
  return NameText(action);
}

hstring SignsOutWords(const std::string& id, const SignedOut& out) {
  const SignsOutForm form = SignsOutFormOf(id);
  const std::string_view key = form.known ? ApprovalKey("approval_note_", id) : std::string_view{};
  if (key.empty()) return {};
  if (form.several) {
    return out.count <= 0 || out.days <= 0 ? hstring{} : SayCount(key, out.count, out.count, out.days);
  }
  return out.device.empty() || out.day.empty() ? hstring{} : Say(key, InSentence(out.device), InSentence(out.day));
}

namespace {

// "" for a line this build has no name for.
hstring KnownFieldLabel(const std::string& label) {
  if (label == "name") return Loc("name_label");
  if (label == "link") return Loc("settings_calendar_link");
  if (label == "host") return Loc("bot_agent_host");
  if (label == "account") return Loc("account");
  // a program, a page and a calendar's events
  if (label == "audience") return Loc("approval_field_audience");
  if (label == "event_id") return Loc("settings_calendar_event_id");
  if (label == "occurrence") return Loc("settings_calendar_occurrence");
  if (label == "revision") return Loc("settings_calendar_revision");
  if (label == "title") return Loc("settings_calendar_title");
  if (label == "start") return Loc("settings_calendar_start");
  if (label == "end") return Loc("settings_calendar_end");
  if (label == "zone") return Loc("settings_calendar_zone");
  if (label == "all_day") return Loc("settings_calendar_all_day");
  if (label == "recurrence") return Loc("settings_calendar_recurrence");
  if (label == "location") return Loc("settings_calendar_location");
  if (label == "reminders") return Loc("reengage_reminders_channel_name");
  if (label == "attendees") return Loc("settings_calendar_attendees");
  if (label == "description") return Loc("settings_calendar_description");
  if (label == "mails") return Loc("settings_calendar_mails");
  if (label == "source") return Loc("settings_calendar_claimed_source");
  if (label == "sender") return Loc("settings_calendar_sender");
  if (label == "subject") return Loc("burner_subject");
  if (label == "snippet") return Loc("settings_calendar_snippet");
  if (label == "target") return Loc("approval_field_target");
  if (label == "access") return Loc("approval_field_access");
  if (label == "ports") return Loc("approval_field_ports");
  if (label == "reason") return Loc("approval_field_reason");
  if (label == "for") return Loc("approval_field_for");
  if (label == "filed_by") return Loc("approval_field_filed_by");
  if (label == "until") return Loc("approval_field_until");
  if (label == "proposal") return Loc("settings_approval_proposal");
  if (label == "tainted") return Loc("approval_field_tainted");
  if (label == "address") return Loc("burner_address_label");
  const std::string_view key = ApprovalKey("approval_field_", label);
  return key.empty() ? hstring{} : Loc(key);
}

}  // namespace

bool HasApprovalFieldLabel(const std::string& label) { return !KnownFieldLabel(label).empty(); }

hstring ApprovalFieldLabel(const std::string& label) {
  const hstring words = KnownFieldLabel(label);
  return words.empty() ? winrt::to_hstring(label) : words;
}

hstring ApprovalFieldText(const std::string& label, const std::string& text) {
  if (label == "all_day" || label == "tainted") return text == "true" ? Loc("yes") : Loc("no");
  if (label == "until") {
    int64_t millis = 0;
    const char* end = text.data() + text.size();
    const auto read = std::from_chars(text.data(), end, millis);
    if (read.ec == std::errc{} && read.ptr == end) return DateTimeText(millis);
  }
  return text.empty() ? Loc("none") : NameText(text);
}

hstring ApprovalFieldValue(const std::string& label, const std::string& text, const std::string& before, bool changes) {
  std::wstring value = InSentence(ApprovalFieldText(label, text));
  if (changes) {
    value += L"\n" + std::wstring(Loc("settings_calendar_before")) + L": " + InSentence(ApprovalFieldText(label, before));
  }
  return hstring{value};
}

hstring ApprovalOperation(const std::string& operation) {
  if (operation == "add") return Loc("approval_event_add");
  if (operation == "change") return Loc("approval_event_change");
  if (operation == "remove") return Loc("approval_event_remove");
  return winrt::to_hstring(operation);
}

hstring ApprovalPromptWords(const urnet::SidecarApprovalDetail& detail) {
  if (!detail.asks_unlock || detail.unlock_code.empty()) return {};
  const hstring code = Say("approval_unlock_code", InSentence(winrt::to_hstring(detail.unlock_code)));
  // the key's own prompt can't show the code
  return detail.asks_key ? Loc("approval_unlock_then_key") + L"\n" + code : code;
}

// A reason of a later core is said as a prompt that failed.
hstring NotUnlocked(const std::string& unlock) {
  if (urnet::sidecarUnlockKindOf(unlock) == urnet::SidecarUnlockKindQuiet) return {};
  if (unlock == urnet::SidecarUnlockOtherAsked) return Loc("approval_unlock_other_asked");
  if (unlock == urnet::SidecarUnlockStillOpen) return Loc("unlock_still_open");
  if (unlock == urnet::SidecarUnlockTooMany) return Loc("unlock_too_many");
  if (unlock == urnet::SidecarUnlockKeysLost || unlock == urnet::SidecarUnlockKeysLostOther) {
    return Loc("approval_unlock_keys_lost");
  }
  if (unlock == urnet::SidecarUnlockNoDisplay) return Loc("unlock_no_display");
  if (unlock == urnet::SidecarUnlockNotSetUp) return Loc("unlock_not_set_up");
  if (unlock == urnet::SidecarUnlockNeverAsks) return Loc("approval_unlock_never_asks");
  // the unlock passed, and the approval key did not sign after it
  if (unlock == urnet::SidecarUnlockNoKey) return ApprovalKeyWords(urnet::SidecarPresenceKeyLost);
  if (unlock == urnet::SidecarUnlockKeyLocked) return ApprovalKeyWords(urnet::SidecarPresenceKeyLockedOut);
  if (urnet::sidecarUnlockKindOf(unlock) == urnet::SidecarUnlockKindCannotAsk) return Loc("approval_unlock_unsupported");
  return Loc("approval_unlock_failed");
}

hstring ApprovalOutcome(const std::string& outcome, const std::string& text, const std::string& unlock,
                        const std::string& closed) {
  if (outcome.empty()) return closed == "changed" ? Loc("settings_approvals_changed") : hstring{};
  if (outcome == "done") return Loc("settings_approvals_recorded");
  if (outcome == "cosign") return Loc("approval_outcome_cosign");
  if (outcome == "changed") return Loc("settings_approvals_changed");
  if (outcome == "presence") return Loc("settings_approvals_presence");
  if (outcome == urnet::SidecarApprovalsOutcomeUnlock) return NotUnlocked(unlock);
  if (outcome == "not_here") return Loc("approval_outcome_not_here");
  if (outcome == "unknown") return Loc("approval_outcome_unknown");
  if (outcome == urnet::SidecarApprovalsOutcomeEnded) return Loc("approval_outcome_ended");
  // it goes out by itself, once the network takes it
  if (outcome == urnet::SidecarApprovalsOutcomeUnsent) return Loc("bot_run_approval_unsent");
  if (outcome == urnet::SidecarApprovalsOutcomeFiles) return Loc("approval_files_first");
  return text.empty() ? Loc("approval_outcome_refused") : winrt::to_hstring(text);
}

}  // namespace urnw::sidecar::settings
