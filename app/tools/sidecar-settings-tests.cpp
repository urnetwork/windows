// Executable spec for what the sidecar's pages of Settings work out for themselves: when
// the dialog for a private input is up and when what was typed in it is thrown away
// (App/Sidecar/Areas/Settings/PrivateInputRules.h), and what the ids of the calendars' page
// are called (App/Sidecar/Core/CalendarWords.h), why the person can't leave their Team
// (App/Sidecar/Areas/Account/TeamLeaveWords.h), and the words of a file's link and of a share
// with another network (App/Sidecar/Core/FileLinkWords.h, NetworkShareWords.h), and of the
// git repositories on Storage (App/Sidecar/Core/RepositoryWords.h), and what a machine in the
// person's own cloud offers after a refusal (App/Sidecar/Core/CloudRules.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-settings-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Account/TeamLeaveWords.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"
#include "Sidecar/Areas/Settings/PrivateInputRules.h"
#include "Sidecar/Core/CalendarWords.h"
#include "Sidecar/Core/CloudPartWords.h"
#include "Sidecar/Core/CloudRules.h"
#include "Sidecar/Core/EnclaveInternetWords.h"
#include "Sidecar/Core/FileLinkWords.h"
#include "Sidecar/Core/AutoApprovalWords.h"
#include "Sidecar/Core/InvitationWords.h"
#include "Sidecar/Core/HarnessFilesWords.h"
#include "Sidecar/Core/RemovalWords.h"
#include "Sidecar/Core/NameWords.h"
#include "Sidecar/Core/NetworkShareWords.h"
#include "Sidecar/Core/OldVersionsWords.h"
#include "Sidecar/Core/PublicNameWords.h"
#include "Sidecar/Core/RepositoryWords.h"
#include "Sidecar/Core/SharedSessionWords.h"
#include "Sidecar/Core/SettingToConfirmWords.h"
#include "Sidecar/Core/TeamChangeKeys.h"

namespace {

using namespace urnw::sidecar::settings;
using Shows = PrivateInputRules::Shows;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

PrivateInputRules::Now Asks(const char* id) { return {.requestId = id, .hasEnded = false}; }
PrivateInputRules::Now Ended() { return {.requestId = "", .hasEnded = true}; }

void TestOneRequest() {
  PrivateInputRules rules;
  CHECK(rules.shows() == Shows::Nothing && rules.dialog().empty());
  CHECK(rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Request);
  const std::string dialog = rules.dialog();
  // another one came to wait behind it: what is typed stays
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.dialog() == dialog);
  // Submit empties the fields at the press, and the dialog doesn't wait for the snapshot
  CHECK(rules.OnAnswered());
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(rules.OnSnapshot({}));
  CHECK(rules.shows() == Shows::Nothing);
}

void TestTheNextRequest() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string first = rules.dialog();
  // the first was taken back while it was read: its fields and its dialog go with it
  CHECK(rules.OnSnapshot(Asks("b")));
  CHECK(rules.shows() == Shows::Request && rules.dialog() != first);
  // one that is answered leaves the next one alone
  rules.OnAnswered();
  CHECK(rules.OnSnapshot(Asks("c")));
  CHECK(rules.shows() == Shows::Request);
}

void TestAnAnswerNotTaken() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.OnAnswered());
  rules.OnNotTaken("a");
  CHECK(rules.shows() == Shows::Request);
  // a late word about another request brings nothing back
  rules.OnSnapshot(Asks("b"));
  rules.OnAnswered();
  rules.OnNotTaken("a");
  CHECK(rules.shows() == Shows::Nothing);
}

void TestEnded() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string dialog = rules.dialog();
  // it ran out: its own dialog closes, and another says so
  CHECK(rules.OnSnapshot(Ended()));
  CHECK(rules.shows() == Shows::Ended && !rules.dialog().empty() && rules.dialog() != dialog);
  CHECK(!rules.OnSnapshot({}));
  CHECK(rules.shows() == Shows::Nothing);
  // what ended before says nothing over a request
  CHECK(rules.OnSnapshot({.requestId = "b", .hasEnded = true}));
  CHECK(rules.shows() == Shows::Request);
}

void TestLocked() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  const std::string dialog = rules.dialog();
  CHECK(rules.SetLocked(true));
  CHECK(rules.shows() == Shows::Nothing && rules.dialog().empty());
  // nothing comes up behind the lock
  CHECK(!rules.OnSnapshot(Asks("a")));
  CHECK(rules.OnSnapshot(Asks("b")));
  CHECK(rules.shows() == Shows::Nothing);
  CHECK(!rules.SetLocked(false));
  CHECK(rules.shows() == Shows::Request && rules.dialog() != dialog);
  // an ending waits for the person too
  rules.SetLocked(true);
  rules.OnSnapshot(Ended());
  CHECK(rules.shows() == Shows::Nothing);
  rules.SetLocked(false);
  CHECK(rules.shows() == Shows::Ended);
}

void TestHost() {
  PrivateInputRules rules;
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.OnHost());
  CHECK(rules.shows() == Shows::Nothing);
  // the same request from the new sidecar starts with empty fields
  CHECK(rules.OnSnapshot(Asks("a")));
  CHECK(rules.shows() == Shows::Request);
  // a sign-out while the session is locked shows nothing at unlock
  rules.SetLocked(true);
  CHECK(rules.OnHost());
  rules.SetLocked(false);
  CHECK(rules.shows() == Shows::Nothing);
  // what was answered on the old sidecar may be asked again on the new one
  rules.OnSnapshot(Asks("a"));
  rules.OnAnswered();
  rules.OnHost();
  rules.OnSnapshot(Asks("a"));
  CHECK(rules.shows() == Shows::Request);
}

bool Is(const char* key, const char* expected) { return key && std::string(key) == expected; }

void TestCalendarWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(Is(CalendarFormKey("caldav"), "calendar_add_form_caldav"));
  CHECK(Is(CalendarFormKey("ics"), "calendar_add_form_ics"));
  CHECK(Is(CalendarFormKey("google"), "calendar_add_form_google"));
  CHECK(Is(CalendarFormKey("microsoft"), "calendar_add_form_microsoft"));
  // it has no page here, so it isn't offered
  CHECK(!CalendarFormKey(kNew) && !CalendarFormKey(""));
  CHECK(!CalendarStateKey(""));
  CHECK(Is(CalendarStateKey("rejected"), "calendar_row_rejected"));
  CHECK(Is(CalendarStateKey("needs_connection"), "calendar_row_connection"));
  CHECK(Is(CalendarStateKey("not_reached"), "calendar_row_unreached"));
  CHECK(Is(CalendarStateKey(kNew), "calendar_row_unreached"));
  CHECK(!CalendarErrorKey("", false));
  CHECK(Is(CalendarErrorKey("rejected", false), "calendar_add_error_rejected"));
  // that one has no username to be wrong
  CHECK(Is(CalendarErrorKey("rejected", true), "calendar_add_error_rejected_address"));
  CHECK(Is(CalendarErrorKey("max_count", false), "calendar_add_full"));
  for (const char* id : {"address", "unanswered", "too_large", "not_allowed", "connection", "gone", "failed"}) {
    CHECK(Is(CalendarErrorKey(id, false), (std::string("calendar_add_error_") + id).c_str()));
  }
  CHECK(Is(CalendarErrorKey(kNew, false), "calendar_add_error_failed"));
  CHECK(!CalendarLabelErrorKey(""));
  CHECK(Is(CalendarLabelErrorKey("taken"), "calendar_add_name_taken"));
  CHECK(Is(CalendarLabelErrorKey("invalid"), "calendar_add_name_invalid"));
  CHECK(!CalendarReachKey(""));
  for (const char* id : {"icloud", "fastmail", "nextcloud", "other"}) {
    CHECK(Is(CalendarReachKey(id), (std::string("calendar_add_reach_") + id).c_str()));
  }
  CHECK(Is(CalendarReachKey(kNew), "calendar_add_reach_other"));
}

void TestLeaveWords() {
  using urnw::sidecar::account::LeaveErrorKey;
  CHECK(!LeaveErrorKey(""));
  for (const char* id : {"last_owner", "admins_unsigned", "too_few_admins", "changed", "offline", "unknown", "failed"}) {
    CHECK(Is(LeaveErrorKey(id), (std::string("team_leave_error_") + id).c_str()));
  }
  // where the answer was lost nobody says that they are still in the Team
  CHECK(Is(LeaveErrorKey("ambiguous"), "team_leave_error_unknown"));
  CHECK(Is(LeaveErrorKey("sign_in_again"), "api_error_sign_in_again"));
  CHECK(Is(LeaveErrorKey("a_newer_one"), "team_leave_error_failed"));
}

void TestFileLinkWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(!FileLinkErrorKey(""));
  for (const char* id : {"offline", "file_changed", "no_file", "no_space", "no_link", "other_network", "not_allowed",
                         "not_served", "ended", "spent", "changed", "cut_off", "exists", "failed"}) {
    CHECK(Is(FileLinkErrorKey(id), (std::string("filelink_error_") + id).c_str()));
  }
  CHECK(Is(FileLinkErrorKey(kNew), "filelink_error_failed"));
  for (const char* id : {"offline", "cut_off", "not_served", "file_changed", "failed", kNew}) CHECK(FileLinkMayTryAgain(id));
  // the same link would only be refused again, and another place or file is asked for
  for (const char* id : {"", "spent", "ended", "changed", "exists", "no_space", "no_file", "other_network"}) {
    CHECK(!FileLinkMayTryAgain(id));
  }
  // where the app serves it, nobody is told that the computer is enough
  CHECK(Is(FileLinkWhileKey("computer_on", false), "filelink_while_computer"));
  CHECK(Is(FileLinkWhileKey("computer_on", true), "filelink_while_app_runs"));
  CHECK(Is(FileLinkWhileKey(kNew, false), "filelink_while_app_runs"));
  CHECK(Is(FileLinkUsesKey(0), "filelink_uses_any"));
  CHECK(Is(FileLinkUsesKey(1), "filelink_uses_once"));
  CHECK(Is(FileLinkUsesKey(10), "filelink_uses_ten"));
  CHECK(!FileLinkUsesKey(3));
}

// A change without words of its own is told from the others, so that nobody signs it.
void TestTeamChangeKeys() {
  using namespace urnw::sidecar;
  for (const char* id : {"roles", "member_admit", "device_admit", "enclave_admit", "device_revoke", "suspend",
                         "unsuspend", "role_rights", "role_follow", "recovery_code"}) {
    CHECK(Is(TeamChangeTitleKey(id), (std::string("team_change_") + id).c_str()));
  }
  CHECK(Is(TeamChangeTitleKey("member_remove"), "team_remove"));
  for (const char* id : {"", "other", "a_newer_one"}) CHECK(!TeamChangeTitleKey(id));
}

void TestOldVersionsWords() {
  using namespace urnw::sidecar;
  for (const char* id : {"changed", "gone", "holder_offline", "limit", "locked", "not_allowed", "nothing", "storage_full",
                         "too_large", "too_late", "typed", "unavailable", "unfollowed", "unlock", "unsure", "failed"}) {
    CHECK(Is(OldVersionsErrorKey(id), (std::string("old_versions_error_") + id).c_str()));
  }
  CHECK(!OldVersionsErrorKey(""));
  CHECK(Is(OldVersionsErrorKey("a_newer_one"), "old_versions_error_failed"));
  CHECK(Is(OldVersionsErrorKey("update_required"), "ur_older_than_app"));
  for (const char* id : {"small_files", "full_copies", "may_full_copies", "offline_devices", "undo_copies"}) {
    CHECK(Is(OldVersionsStaysKey(id), (std::string("old_versions_stays_") + id).c_str()));
  }
  // what stays and has no words here keeps the button off, so it is told from the others
  CHECK(!OldVersionsStaysKey("a_newer_one") && !OldVersionsStaysKey(""));
  for (const char* id : {"pending", "running", "done", "stopped", "refused", "unsure"}) {
    CHECK(Is(OldVersionsStateKey(id), (std::string("old_versions_state_") + id).c_str()));
  }
  CHECK(!OldVersionsStateKey("a_newer_one"));
}

// Each setting has the name of its own page, and each reason a sentence. A newer one shows by
// its own name, and a reason that this app doesn't know says nothing.
void TestSettingToConfirmWords() {
  using namespace urnw::sidecar;
  const std::pair<const char*, const char*> kNames[] = {
      {"approvals", "settings_auto_approval_title"},
      {"models.allow", "models_allow"},
      {"models.tiers", "model_tiers_title"},
      {"models.tee_only", "models_tee_only"},
      {"models.residency", "models_residency"},
      {"models.egress", "settings_confirm_name_egress"},
      {"models.any_seller", "models_any_seller"},
      {"models.mcp_mail", "settings_confirm_name_mcp_mail"},
      {"models.sign_in_mail", "settings_confirm_name_sign_in_mail"},
      {"models.search_engine", "models_search_engine"},
      {"harness.cache_longer", "models_cache_longer"},
      {"deadline_defaults", "settings_confirm_name_deadlines"},
      {"compute.disclosures", "settings_confirm_name_disclosures"},
      {"compute.indexer_grant", "settings_confirm_name_indexer"},
      {"programs", "settings_confirm_name_programs"},
      {"instructions", "agent_prefs_instructions"},
  };
  for (const auto& [setting, key] : kNames) CHECK(Is(SettingNameKey(setting), key));
  CHECK(!SettingNameKey("models.newer") && !SettingNameKey(""));
  for (const char* id : {"written", "reset", "unread", "unclear", "other"}) {
    CHECK(Is(SettingReasonKey(id), (std::string("settings_confirm_reason_") + id).c_str()));
  }
  CHECK(!SettingReasonKey("a_newer_one") && !SettingReasonKey(""));
}

// What the check of automatic approvals decided, and why it isn't here (DESIGN-COMPUTE 27).
void TestAutoApprovalWords() {
  using namespace urnw::sidecar;
  for (const char* id : {"memory", "device", "no_approvals", "off", "offline", "space", "changed", "absent", "engine"}) {
    CHECK(Is(SafetyCheckReasonKey(id), (std::string("auto_approvals_check_reason_") + id).c_str()));
  }
  // a browser's own page says that one
  CHECK(!SafetyCheckReasonKey("browser"));
  CHECK(!SafetyCheckReasonKey("") && !SafetyCheckReasonKey("a_newer_one"));
  for (const char* kind : {"address", "enclave", "calendar", "service"}) {
    const DecidedKey did = AutoApprovalKey("approved", kind, true);
    const DecidedKey asked = AutoApprovalKey("asked", kind, true);
    CHECK(did.takesPlace && asked.takesPlace);
    CHECK(Is(did.key, (std::string("auto_approvals_did_") + kind).c_str()));
    CHECK(Is(asked.key, (std::string("auto_approvals_asked_") + kind).c_str()));
    // a sentence with a place in it is never said without one
    CHECK(Is(AutoApprovalKey("approved", kind, false).key, "auto_approvals_did_other"));
    CHECK(!AutoApprovalKey("asked", kind, false).takesPlace);
  }
  CHECK(Is(AutoApprovalKey("approved", "support", false).key, "auto_approvals_did_support"));
  CHECK(!AutoApprovalKey("asked", "support", true).takesPlace);
  CHECK(Is(AutoApprovalKey("asked", "", false).key, "auto_approvals_asked_other"));
  CHECK(Is(AutoApprovalKey("asked", "a_newer_one", true).key, "auto_approvals_asked_other"));
}

void TestNameWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  // an error that this app doesn't know still says that nothing changed
  CHECK(!NameErrorKey(""));
  CHECK(Is(NameErrorKey(kNew), "name_error_failed"));
  for (const char* id : {"changed", "claim_open", "expired", "limit", "name_taken", "not_started_here", "offline", "x_cancelled"}) {
    CHECK(Is(NameErrorKey(id), (std::string("name_error_") + id).c_str()));
  }
  // anything else without words says nothing
  for (const auto key : {NameReasonKey, NameClaimKey, NameOfferKey, NameAddressKey, NameCaseKindKey, NameCaseGroundKey,
                         NameCaseByKey, NameCaseEntryKey, NameCaseStageKey, NameCaseOutcomeKey, NameGroundKey,
                         NameGroundLineKey, NameReportKey}) {
    CHECK(!key("") && !key(kNew));
  }
  for (const char* id : {"cancelled", "lapsed", "moved", "person", "refused", "waiting"}) {
    CHECK(Is(NameClaimKey(id), (std::string("name_claim_") + id).c_str()));
  }
  // the side that has to answer is told so
  CHECK(Is(NameCaseStateKey("answering", "holder"), "name_case_state_answering_you"));
  CHECK(Is(NameCaseStateKey("answering", "claimant"), "name_case_state_answering"));
  CHECK(!NameCaseStateKey(kNew, "holder"));
  // a message's text says it all
  CHECK(!NameCaseEntryKey("message"));
}

void TestNetworkShareWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  for (const char* id : {"not_admin", "device", "plan"}) {
    CHECK(Is(NetworkShareBlockedKey(id), (std::string("netshare_blocked_") + id).c_str()));
  }
  CHECK(!NetworkShareBlockedKey("") && !NetworkShareBlockedKey(kNew));
  for (const char* id : {"own_plan", "own_standing", "other_network", "renewal", "time", "ended_there", "ended_here",
                         "maker_left", "addresses_changed", "targets_gone", "no_room", "too_large"}) {
    CHECK(Is(NetworkShareReasonKey(id, "ended", "given"), (std::string("netshare_reason_") + id).c_str()));
  }
  CHECK(!NetworkShareReasonKey(kNew, "ended", "given") && !NetworkShareReasonKey(kNew, "paused", "taken"));
  // paused for its maker's sake it goes on by itself: it doesn't say that they left
  CHECK(Is(NetworkShareReasonKey("maker_left", "paused", "given"), "netshare_reason_maker_no_admin"));
  CHECK(Is(NetworkShareReasonKey("maker_left", "paused", "taken"), "netshare_reason_accepter_no_admin"));
  CHECK(Is(NetworkShareReasonKey("time", "paused", "given"), "netshare_reason_time"));
  // while it is read, and once it is good, nothing is wrong
  CHECK(!NetworkShareLookErrorKey("") && !NetworkShareLookErrorKey("reading") && !NetworkShareLookErrorKey("ready"));
  CHECK(Is(NetworkShareLookErrorKey("own"), "netshare_look_own"));
  CHECK(Is(NetworkShareLookErrorKey("offline"), "netshare_offline"));
  CHECK(Is(NetworkShareLookErrorKey(kNew), "netshare_no_code"));
  // what takes access away is red; an act that this app can't explain isn't offered
  CHECK(NetworkShareActOf("end").danger && NetworkShareActOf("withdraw").danger);
  CHECK(!NetworkShareActOf("turn_on").danger && !NetworkShareActOf("use").danger && !NetworkShareActOf("remove").danger);
  CHECK(!NetworkShareActOf(kNew).label);
  CHECK(!NetworkShareLifetimeKey(kNew));
  CHECK(!NetworkShareNoticeKey(""));
  CHECK(Is(NetworkShareNoticeKey("on"), "netshare_notice_on"));
  CHECK(Is(NetworkShareNoticeKey("storage_offline"), "unsent_error_holder_offline"));
  CHECK(Is(NetworkShareServersLearnKey("turn_on"), "netshare_servers_turn_on"));
  CHECK(Is(NetworkShareServersLearnKey("use"), "netshare_servers_use"));
  CHECK(!NetworkShareServersLearnKey("") && !NetworkShareServersLearnKey(kNew));
  // one that isn't known never reads as done
  CHECK(Is(NetworkShareNoticeKey(kNew), "netshare_notice_unsure"));
}

// A removal that waits, and an account whose deletion a Team still needs the person for
// (owner decision 1446).
void TestTeamStillNeedsWords() {
  using namespace urnw::sidecar::account;
  CHECK(Is(RemovalWaitsKey("admins_unsigned"), "team_remove_waits_unsigned"));
  CHECK(Is(RemovalWaitsKey("too_few_admins"), "team_remove_waits_too_few"));
  CHECK(Is(RemovalWaitsKey("log_unread"), "team_remove_waits_log"));
  // any other failure has the server's own words
  CHECK(!RemovalWaitsKey(""));
  CHECK(!RemovalWaitsKey("error"));
  CHECK(Is(DeletionTeamKey("admins_unsigned"), "delete_account_team_unsigned"));
  CHECK(Is(DeletionTeamKey("too_few_admins"), "delete_account_team_too_few"));
  CHECK(Is(DeletionTeamKey("log_unread"), "delete_account_team_unread"));
  // never that nothing is needed
  CHECK(Is(DeletionTeamKey("a_newer_one"), "delete_account_team_unread"));
}

void TestPublicNameWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(!PublicNamesUnavailableKey(""));
  CHECK(Is(PublicNamesUnavailableKey("old_device"), "publish_name_old_device"));
  CHECK(Is(PublicNamesUnavailableKey("enclave"), "publish_name_enclave_stopped"));
  CHECK(Is(PublicNamesUnavailableKey("none"), "publish_name_none"));
  for (const char* id : {"restarted", "time", "stopped", "refused", "unanswered", "changed", "port_closed", "rules",
                         "taken", "certificate", "failed"}) {
    CHECK(Is(PublicNameEndedKey(id), (std::string("publish_name_ended_") + id).c_str()));
  }
  CHECK(Is(PublicNameEndedKey(kNew), "publish_name_ended_failed"));
  for (const char* id : {"network", "port_closed", "changed", "plan", "rules", "taken", "failed"}) {
    CHECK(Is(PublicNameWaitingKey(id), (std::string("publish_name_waiting_") + id).c_str()));
  }
  CHECK(Is(PublicNameWaitingKey(kNew), "publish_name_waiting_failed"));
  CHECK(!PublicNameErrorKey(""));
  for (const char* id : {"invalid", "port_closed", "port_own", "taken", "rules", "limit", "not_reached", "failed",
                         "own_taken", "own_none", "role", "sign_in", "entries", "first_days", "restricted", "mapped",
                         "address_refused"}) {
    CHECK(Is(PublicNameErrorKey(id), (std::string("publish_name_error_") + id).c_str()));
  }
  CHECK(Is(PublicNameErrorKey(kNew), "publish_name_error_failed"));
  CHECK(!PublicNamePortErrorKey(""));
  CHECK(Is(PublicNamePortErrorKey("invalid"), "publish_name_error_port_number"));
  CHECK(Is(PublicNamePortErrorKey("port_own"), "publish_name_error_port_own"));
}

// A name on a domain of the network's own.
void TestPublicNameOwnWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  for (const bool caaFirst : {true, false}) {
    for (const char* id : {"unallowed", "checking", "refused"}) {
      CHECK(Is(PublicNameOwnStateKey(id, caaFirst), (std::string("publish_name_own_") + id).c_str()));
    }
    // and a name of ours, whose id is ""
    for (const char* id : {"certificate", "", kNew}) CHECK(Is(PublicNameOwnStateKey(id, caaFirst), "publish_name_opening"));
  }
  CHECK(Is(PublicNameOwnStateKey("records", true), "publish_name_own_records_first"));
  CHECK(Is(PublicNameOwnStateKey("records", false), "publish_name_own_records"));
  for (const char* id : {"terms", "account", "admin", "caa"}) {
    CHECK(Is(PublicNameOwnProblemKey(id), (std::string("publish_name_own_problem_") + id).c_str()));
  }
  CHECK(!PublicNameOwnProblemKey(""));
  CHECK(!PublicNameOwnProblemKey(kNew));
  for (const char* id : {"address", "alias"}) {
    CHECK(Is(PublicNameWayKey(id), (std::string("publish_name_way_") + id).c_str()));
    CHECK(Is(PublicNameWayNoteKey(id), (std::string("publish_name_way_") + id + "_note").c_str()));
  }
  // one that this app can't explain isn't offered
  CHECK(!PublicNameWayKey(kNew));
  CHECK(!PublicNameWayNoteKey(kNew));
  CHECK(Is(PublicNameRecordKey("caa"), "publish_name_own_record_caa"));
  CHECK(Is(PublicNameRecordKey("caa_domain"), "publish_name_own_record_caa_domain"));
  CHECK(!PublicNameRecordKey("address"));

  for (const char* id : {"records", "checking", "refused"}) {
    CHECK(PublicNameRecordsAt(false, id, "") == PublicNameRecords::Shown);
  }
  for (const char* id : {"unallowed", "certificate", ""}) {
    CHECK(PublicNameRecordsAt(false, id, "") == PublicNameRecords::None);
    CHECK(PublicNameRecordsAt(false, id, "terms") == PublicNameRecords::None);
    // whose words name "the record below"
    CHECK(PublicNameRecordsAt(false, id, "caa") == PublicNameRecords::Shown);
  }
  CHECK(PublicNameRecordsAt(true, "open", "") == PublicNameRecords::Folded);
  CHECK(PublicNameRecordsAt(true, "open", "caa") == PublicNameRecords::Shown);

  CHECK(PageHostOf("https://ca.example.com/documents/terms.pdf") == "ca.example.com");
  CHECK(PageHostOf("https://ca.example.com") == "ca.example.com");
  CHECK(PageHostOf("https://ca.example.com?x=/y") == "ca.example.com");
  for (const char* other : {"", "http://ca.example.com/terms", "https://", "https://someone@example.com/", "file:///terms"}) {
    CHECK(PageHostOf(other).empty());
  }
}

void TestRepositoryWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(!RepositoryAccessKey("write"));
  CHECK(Is(RepositoryAccessKey("read"), "storage_repository_reads"));
  CHECK(Is(RepositoryAccessKey("none"), "storage_repository_closed"));
  // one that isn't known is never said to be open
  CHECK(Is(RepositoryAccessKey(kNew), "storage_repository_closed"));
  CHECK(!RepositoryRefusalKey(""));
  for (const char* id : {"taken", "elsewhere", "unfinished", "name", "no_team", "directory", "full", "holder_offline",
                         "unreachable", "max_count", "device", "cant_read", "not_enrolled", "unavailable", "failed"}) {
    CHECK(Is(RepositoryRefusalKey(id), (std::string("storage_repository_error_") + id).c_str()));
  }
  CHECK(Is(RepositoryRefusalKey(kNew), "storage_repository_error_failed"));
  CHECK(RepositoryNameOf("  my notes ") == "my notes");
  CHECK(RepositoryNameOf("notes") == "notes");
  CHECK(RepositoryNameOf("  ").empty());
}

void TestCloudSignIn() {
  using namespace urnw::sidecar;
  CHECK(CloudCardSaysSignIn("CLOUD_SIGN_IN") && CloudCardSaysSignIn("CLOUD_ACCESS_REMOVED"));
  // these say that nothing was lost, or that it was another account, and the rest what failed
  CHECK(!CloudCardSaysSignIn("CLOUD_SIGN_IN_ENDED") && !CloudCardSaysSignIn("CLOUD_OTHER_ACCOUNT"));
  CHECK(!CloudCardSaysSignIn("") && !CloudCardSaysSignIn("CLOUD_DENIED") && !CloudCardSaysSignIn("CLOUD_SIGN"));

  const auto foot = [](bool signingIn, bool failed, bool again, bool first) {
    const CloudMakingFoot made = CloudMakingFootOf(signingIn, failed, again, first);
    return std::string(made.cancels ? "cancel " : "") + (made.again ? made.again : "") + (made.deletes ? " delete" : "");
  };
  CHECK(foot(false, true, true, true) == "cloud_step_account delete");
  CHECK(foot(false, true, true, false) == "try_again delete");
  // one that was denied can only go, whether or not that signs in first
  CHECK(foot(false, true, false, true) == " delete" && foot(false, true, false, false) == " delete");
  // the cloud's page is open: only the way out of it
  CHECK(foot(true, true, true, true) == "cancel " && foot(true, true, false, false) == "cancel ");
  CHECK(foot(false, false, true, true).empty());
}

// What a machine has in the person's cloud, what its delete left there, and why one was
// refused. A part that may go on costing money always says so.
void TestCloudParts() {
  using namespace urnw::sidecar;
  CHECK(Is(CloudPartWord("vm"), "cloud_part_vm") && Is(CloudPartWord("disk"), "cloud_part_disk"));
  CHECK(Is(CloudPartWord("boot_disk"), "cloud_part_boot_disk") && Is(CloudPartWord("address"), "cloud_part_address"));
  CHECK(Is(CloudPartWord("network"), "cloud_part_network") && Is(CloudPartWord("access"), "cloud_part_access"));
  CHECK(Is(CloudPartWord("stack"), "cloud_part_stack"));
  CHECK(!CloudPartWord("") && !CloudPartWord("bucket"));

  CHECK(CloudPartBills(true, "there") && CloudPartBills(true, "maybe") && CloudPartBills(true, "new"));
  CHECK(!CloudPartBills(true, "gone") && !CloudPartBills(false, "there"));

  CHECK(Is(CloudLeftWord(true, "there"), "cloud_left_costs") && Is(CloudLeftWord(true, "maybe"), "cloud_left_costs"));
  CHECK(Is(CloudLeftWord(false, "maybe"), "cloud_left_maybe"));
  CHECK(Is(CloudLeftWord(false, "there"), "cloud_left_free"));

  const auto refused = [](const char* id) {
    const CloudRefusal* const refusal = CloudRefusalOf(id);
    return refusal ? std::string(refusal->word) + (refusal->namesCloud ? " cloud" : "") : std::string();
  };
  CHECK(refused("CLOUD_LEFT") == "cloud_error_left cloud");
  CHECK(refused("not_confirmed") == "cloud_error_not_confirmed");
  CHECK(refused("CLOUD_NOT_RELEASED") == "cloud_setup_test_version");
  CHECK(refused("console_link") == "cloud_error_console_link");
  CHECK(refused("").empty() && refused("CLOUD_DENIED").empty());
}

void TestTeamRepositoryWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(Is(SharedAccessKey("reader"), "team_rule_way_read"));
  CHECK(Is(SharedAccessKey("writer"), "team_rule_way_write"));
  CHECK(Is(SharedAccessKey("deposit"), "repo_access_add_only"));
  // one that isn't known is said to be nothing, not less or more
  CHECK(!SharedAccessKey("") && !SharedAccessKey(kNew));

  CHECK(Is(AccessHoursKey(1), "filelink_hour") && Is(AccessHoursKey(24), "filelink_day"));
  CHECK(Is(AccessHoursKey(168), "filelink_week") && Is(AccessHoursKey(720), "filelink_month"));
  CHECK(!AccessHoursKey(0) && !AccessHoursKey(48));

  CHECK(Is(TeamRepositoryStateKey("none", true), "repo_access_closed") && !TeamRepositoryStateKey("none", false));
  for (const char* id : {"approved", "denied", "expired", "ended"}) {
    CHECK(Is(TeamRepositoryStateKey(id, false), (std::string("repo_access_") + id).c_str()));
  }
  CHECK(Is(TeamRepositoryStateKey("own", false), "bot_file_yours"));
  // these take a date or an access
  CHECK(!TeamRepositoryStateKey("waiting", false) && !TeamRepositoryStateKey("allowed", false));
  CHECK(!TeamRepositoryStateKey(kNew, false));

  CHECK(!TeamRepositoryErrorKey("", true));
  for (const char* id : {"limit", "closed", "gone", "elsewhere", "off", "unsure", "not_confirmed"}) {
    CHECK(Is(TeamRepositoryErrorKey(id, true), (std::string("repo_access_error_") + id).c_str()));
  }
  CHECK(Is(TeamRepositoryErrorKey("elsewhere", false), "repo_access_error_gone"));
  CHECK(Is(TeamRepositoryErrorKey("offline", true), "bot_thr_offline"));
  CHECK(Is(TeamRepositoryErrorKey(kNew, true), "filelink_error_failed"));
  CHECK(Is(TeamRepositoryErrorKey("update_required", true), "ur_older_than_app"));

  CHECK(Is(TeamRepositoryDoneKey("ask"), "repo_access_asked") && Is(TeamRepositoryDoneKey("take_back"), "repo_access_taken_back"));
  CHECK(Is(TeamRepositoryDoneKey("show"), "storage_repository_shown") && Is(TeamRepositoryDoneKey("hide"), "repo_access_hidden"));
  CHECK(Is(TeamRepositoryDoneKey("end"), "repo_access_end_done") && !TeamRepositoryDoneKey(kNew));
}

void TestSharedSessionWords() {
  using namespace urnw::sidecar;
  const char* const kNew = "a_newer_one";
  CHECK(Is(SessionLevelKey("look"), "agent_access_look") && Is(SessionLevelKey("prompt"), "agent_access_prompt"));
  // one that isn't known is said to be nothing, not less or more
  CHECK(!SessionLevelKey("") && !SessionLevelKey(kNew));

  for (const char* id : {"works", "waits", "away"}) {
    CHECK(Is(SessionWorkKey(id), (std::string("agent_access_") + id).c_str()));
  }
  CHECK(!SessionWorkKey("") && !SessionWorkKey(kNew));
  CHECK(Is(SessionUseKey("works"), "agent_access_works") && Is(SessionUseKey("waits"), "agent_access_waits"));
  CHECK(Is(SessionUseKey("away"), "agent_access_away_line") && Is(SessionUseKey("ended"), "agent_access_ended_line"));
  CHECK(!SessionUseKey("loading") && !SessionUseKey(kNew));

  // that it stopped is always said
  CHECK(!SessionHeldKey(""));
  for (const char* id : {"limit", "ended", "model", "tool"}) {
    CHECK(Is(SessionHeldKey(id), (std::string("agent_access_held_") + id).c_str()));
  }
  CHECK(Is(SessionHeldKey(kNew), "agent_access_held"));

  for (const char* id : {"waiting", "not_sent", "none"}) {
    CHECK(Is(SessionAnswerKey(id), (std::string("agent_access_answer_") + id).c_str()));
  }
  // the page shows that it works, and the answer itself
  CHECK(!SessionAnswerKey("") && !SessionAnswerKey("working") && !SessionAnswerKey("sent") && !SessionAnswerKey(kNew));
  CHECK(Is(SessionAnswerBlockedKey("long"), "agent_access_answer_long"));
  CHECK(Is(SessionAnswerBlockedKey("ended"), "agent_access_answer_ended") && !SessionAnswerBlockedKey(""));

  CHECK(Is(SharedSessionErrorKey("rules", false), "agent_access_rules_closed"));
  CHECK(Is(SharedSessionErrorKey("busy", false), "agent_access_error_busy"));
  CHECK(Is(SharedSessionErrorKey("level", false), "agent_access_error_level"));
  // the rest as with a teammate's repository
  CHECK(Is(SharedSessionErrorKey("unsure", false), "repo_access_error_unsure"));
  CHECK(Is(SharedSessionErrorKey("elsewhere", true), "repo_access_error_elsewhere"));
  CHECK(!SharedSessionErrorKey("", true));

  CHECK(Is(SharedSessionDoneKey("end"), "agent_access_end_done"));
  CHECK(Is(SharedSessionDoneKey("give_up"), "agent_access_given_up"));
  CHECK(Is(SharedSessionDoneKey("show"), "agent_access_shown") && Is(SharedSessionDoneKey("hide"), "agent_access_hidden"));
  CHECK(Is(SharedSessionDoneKey("answer_send"), "agent_access_answer_sent_done"));
  CHECK(Is(SharedSessionDoneKey("answer_keep"), "agent_access_answer_kept"));
  CHECK(!SharedSessionDoneKey("task") && !SharedSessionDoneKey("stop") && !SharedSessionDoneKey(kNew));
}

// A rented computer's internet access (1577): every id has its words, one of a later core
// doesn't pass for a way that can be chosen, and no sentence has a hole.
void TestEnclaveInternetWords() {
  using namespace urnw::sidecar;
  CHECK(Is(InternetWayKey("auto"), "approval_word_internet_exits"));
  CHECK(Is(InternetWayKey("exit"), "models_exits_exit"));
  CHECK(Is(InternetWayKey("none"), "approval_word_internet_none"));
  CHECK(Is(InternetWayKey("direct"), "approval_word_internet_straight"));
  CHECK(!InternetWayKey("") && !InternetWayKey("of_a_later_core"));
  CHECK(!InternetNoteKey("reading", "", "") && !InternetNoteKey("ready", "", "auto"));
  CHECK(Is(InternetNoteKey("ready", "changing", "direct"), "bridge_internet_changing"));
  CHECK(Is(InternetNoteKey("ready", "unread", ""), "bridge_internet_unread"));
  CHECK(Is(InternetNoteKey("ready", "not_applied", "exit"), "bridge_internet_not_applied"));
  CHECK(Is(InternetNoteKey("unasked", "", "none"), "bridge_internet_unasked"));
  CHECK(Is(InternetNoteKey("unavailable", "", "auto"), "sidecar_state_unavailable"));
  CHECK(Is(InternetNoteKey("unasked", "", ""), "sidecar_state_unavailable"));
  CHECK(!InternetNoteKey("ready", "changing", ""));
  CHECK(Is(InternetStepKey("working"), "bridge_internet_waits"));
  CHECK(Is(InternetStepKey("failed"), "compute_launch_failed"));
  CHECK(!InternetStepKey("") && !InternetStepKey("checking") && !InternetStepKey("confirm"));
  CHECK(!InternetWhyNotKey(true, ""));
  CHECK(Is(InternetWhyNotKey(false, "policy"), "models_exits_refused_policy"));
  CHECK(Is(InternetWhyNotKey(false, "after_input"), "bridge_internet_after_input"));
  CHECK(Is(InternetWhyNotKey(false, "unasked"), "bridge_internet_ask_later"));
  CHECK(Is(InternetWhyNotKey(false, ""), "sidecar_state_unavailable"));
  CHECK(Is(InternetWhyNotKey(false, "of_a_later_core"), "sidecar_state_unavailable"));
  CHECK(Is(InternetWarningKey("took_input"), "approval_note_does_internet_after"));
  CHECK(Is(InternetWarningKey("provider_sees"), "approval_note_does_straight"));
  CHECK(!InternetWarningKey(""));
  // the provider keys go on only with the warning that stood there
  CHECK(!EnclaveKeysWarningOf("").key && EnclaveKeysWarningOf("").canAgree);
  CHECK(Is(EnclaveKeysWarningOf("cathedral").key, "bridge_enclave_keys_cathedral") && EnclaveKeysWarningOf("cathedral").canAgree);
  CHECK(!EnclaveKeysWarningOf("of_a_later_core").canAgree);
}

}  // namespace

// What letting a browser in also signs out, and the ids that a later core added: each has its
// words, and one of a later core still has none.
void TestApprovalKeys() {
  using namespace urnw::sidecar::settings;
  for (const std::string_view id : {"signs_out_browser", "signs_out_their_browser"}) {
    CHECK(SignsOutFormOf(id).known && !SignsOutFormOf(id).several);
    CHECK(!ApprovalKey("approval_note_", id).empty());
  }
  for (const std::string_view id : {"signs_out_browsers", "signs_out_their_browsers"}) {
    CHECK(SignsOutFormOf(id).known && SignsOutFormOf(id).several);
    CHECK(!ApprovalKey("approval_note_", id).empty());
  }
  CHECK(!SignsOutFormOf("").known && !SignsOutFormOf("does_admit_browser").known);
  CHECK(!SignsOutFormOf("signs_out_of_a_later_core").known);
  CHECK(ApprovalKey("approval_field_", "signs_out") == "approval_field_signs_out");
  for (const std::string_view id : {"check_marked", "does_start_device", "does_start_enclave",
                                    "does_given_folder_replace", "does_given_folder_delete"}) {
    CHECK(!ApprovalKey("approval_note_", id).empty());
  }
  CHECK(ApprovalKey("approval_word_", "from_assistant") == "approval_word_from_assistant");
  CHECK(ApprovalKey("approval_word_", "once") == "approval_word_once");
  CHECK(ApprovalKey("approval_note_", "of_a_later_core").empty());
}

void TestInvitationWords() {
  using namespace urnw::sidecar;
  CHECK(Is(InvitationErrorKey("invite_invalid"), "team_invitation_invalid"));
  CHECK(Is(InvitationErrorKey("invite_expired"), "team_invitation_expired"));
  CHECK(Is(InvitationErrorKey("invite_other_email"), "team_invitation_other_email"));
  CHECK(Is(InvitationErrorKey("invite_inviter_sign_in"), "team_invitation_inviter_sign_in"));
  CHECK(Is(InvitationErrorKey("invite_already_member"), "team_invitation_already_member"));
  CHECK(Is(InvitationErrorKey("invite_keys_used"), "team_invitation_keys_used"));
  CHECK(Is(InvitationErrorKey("invite_here"), "team_join_here"));
  CHECK(!InvitationErrorKey("") && !InvitationErrorKey("rate_limited") && !InvitationErrorKey("of_a_later_core"));
  CHECK(Is(InvitationUnreadKey("rate_limited"), "team_invitation_limited"));
  CHECK(Is(InvitationUnreadKey("offline"), "team_invitation_failed"));
}

// What a removal may take along for good. Of a later core's id this device can't tell more
// than that, and it promises no sign-out.
void TestRemovalWords() {
  using namespace urnw::sidecar;
  CHECK(Is(InboxKeysNameKey("record"), "inbox_keys_record"));
  CHECK(Is(InboxKeysNameKey("of_a_later_core"), "inbox_keys_group"));
  CHECK(Is(InboxKeysTextKey("group", "nobody"), "inbox_keys_nobody"));
  CHECK(Is(InboxKeysTextKey("admin", "unhanded"), "inbox_keys_unhanded"));
  CHECK(Is(InboxKeysTextKey("group", "unread"), "inbox_keys_others"));
  CHECK(Is(InboxKeysTextKey("moved", "nobody"), "inbox_keys_moved_nobody"));
  CHECK(Is(InboxKeysTextKey("moved", "unread"), "inbox_keys_moved_unread"));
  CHECK(Is(InboxKeysTextKey("moved", "of_a_later_core"), "inbox_keys_moved_others"));
  CHECK(Is(SignOutHintKey("ends"), "other_device_signs_out"));
  CHECK(Is(SignOutHintKey("unless"), "other_device_signs_out_unless"));
  CHECK(!SignOutHintKey("") && !SignOutHintKey("of_a_later_core"));
}

// The files that harnesses keep themselves. Of a later core's status the file is still said to
// hold the value, and a note without words is left out.
void TestHarnessFilesWords() {
  using namespace urnw::sidecar;
  for (const char* kind :
       {"transcript", "subagent", "spill", "snapshot", "paste", "history", "debug", "shell_snapshot", "database"}) {
    CHECK(Is(HarnessFileKey(kind), (std::string("private_file_") + kind).c_str()));
  }
  CHECK(Is(HarnessFileKey("of_a_later_core"), "private_file_other"));
  for (const char* status : {"found", "redacted", "next", "in_use", "gone", "ask_again", "version", "format", "linked",
                             "size", "permission", "kept"}) {
    CHECK(Is(HarnessFileStatusKey(status), (std::string("private_file_") + status).c_str()));
  }
  // the kind's own name is another word
  CHECK(Is(HarnessFileStatusKey("database"), "private_file_in_database"));
  CHECK(Is(HarnessFileStatusKey("of_a_later_core"), "private_file_kept"));
  CHECK(HarnessFileCounts("found") && HarnessFileCounts("redacted") && !HarnessFileCounts("in_use"));
  for (const char* note : {"left", "sealed", "snapshot"}) {
    CHECK(Is(HarnessFileNoteKey(note, false), (std::string("private_file_note_") + note).c_str()));
    CHECK(Is(HarnessFileNoteKey(note, true), (std::string("private_files_note_") + note).c_str()));
  }
  CHECK(!HarnessFileNoteKey("of_a_later_core", false));
  CHECK(Is(HarnessFilesNoteKey("more"), "private_files_more"));
  CHECK(Is(HarnessFilesNoteKey("unread"), "private_files_unread"));
  CHECK(Is(HarnessFilesNoteKey("not_found"), "private_files_not_found"));
  CHECK(!HarnessFilesNoteKey(""));
  CHECK(Is(HarnessFilesSearchKey("go_on"), "private_files_go_on"));
  CHECK(Is(HarnessFilesSearchKey("again"), "waiting_look_again"));
  CHECK(!HarnessFilesSearchKey(""));
}

// The ways on where the computer couldn't ask for its unlock; one of a later core draws
// nothing.
void TestUnlockWays() {
  using urnw::sidecar::settings::UnlockWayKey;
  CHECK(Is(UnlockWayKey("device"), "unlock_way_device"));
  CHECK(Is(UnlockWayKey("package"), "unlock_way_package"));
  CHECK(Is(UnlockWayKey("password"), "unlock_way_password"));
  CHECK(Is(UnlockWayKey("terminal"), "unlock_way_terminal"));
  CHECK(Is(UnlockWayKey("here"), "unlock_way_here"));
  CHECK(Is(UnlockWayKey("key"), "unlock_way_key"));
  CHECK(Is(UnlockWayKey("browser"), "unlock_way_browser"));
  CHECK(!UnlockWayKey("") && !UnlockWayKey("of_a_later_core"));
}

int main() {
  TestInvitationWords();
  TestRemovalWords();
  TestHarnessFilesWords();
  TestUnlockWays();
  TestApprovalKeys();
  TestTeamStillNeedsWords();
  TestPublicNameWords();
  TestPublicNameOwnWords();
  TestRepositoryWords();
  TestTeamRepositoryWords();
  TestSharedSessionWords();
  TestCloudSignIn();
  TestCloudParts();
  TestFileLinkWords();
  TestAutoApprovalWords();
  TestNameWords();
  TestNetworkShareWords();
  TestEnclaveInternetWords();
  TestSettingToConfirmWords();
  TestOldVersionsWords();
  TestTeamChangeKeys();
  TestLeaveWords();
  TestCalendarWords();
  TestOneRequest();
  TestTheNextRequest();
  TestAnAnswerNotTaken();
  TestEnded();
  TestLocked();
  TestHost();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
