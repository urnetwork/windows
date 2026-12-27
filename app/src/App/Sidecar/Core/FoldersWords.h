// What the ids of a repository's "Rules for folders" (owner decisions 1593, 1595) are called,
// as keys of the words, and the two steps between folders. Null for an id that this app
// doesn't know, unless there is something true to say of it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

namespace urnw::sidecar {

// What a rule does and doesn't do.
inline const char* FoldersNoteKey(std::string_view note) {
  if (note == "reads_all") return "repo_folders_note_reads_all";
  if (note == "agents") return "repo_folders_note_agents";
  if (note == "servers") return "repo_folders_note_servers";
  if (note == "role_follows") return "repo_folders_note_role_follows";
  if (note == "changes_rules") return "repo_folders_note_changes_rules";
  if (note == "others_all") return "repo_folders_note_others_all";
  if (note == "others_none") return "repo_folders_note_others_none";
  return nullptr;
}

// Why the rules can't be shown here; the other states have no words of their own.
inline const char* FoldersStateKey(std::string_view state) {
  if (state == "waiting") return "repo_folders_waiting";
  if (state == "update") return "repo_folders_update";
  return nullptr;
}

// What the person may change themselves. A rule isn't to blame where they only read.
inline const char* FoldersOwnKey(std::string_view writes, std::string_view why) {
  if (writes == "all") return "repo_folders_own_all";
  if (writes == "some") return "repo_folders_own_some";
  if (writes == "none") return why == "reads" ? "repo_folders_own_reads" : "repo_folders_own_none";
  return nullptr;
}

// Whether the rules have the people that a role has now.
inline const char* FoldersRolesKey(std::string_view change) {
  if (change == "ask") return "repo_folders_roles_ask";
  if (change == "soon") return "repo_folders_roles_soon";
  if (change == "elsewhere") return "repo_folders_roles_elsewhere";
  return nullptr;
}

// Whom a rule is about where that has no name of its own.
inline const char* FoldersWhoKey(std::string_view kind) {
  if (kind == "everyone") return "repo_folders_who_everyone";
  if (kind == "people") return "repo_folders_who_people";
  if (kind == "servers") return "repo_folders_who_servers";
  if (kind == "temporary") return "repo_folders_who_temporary";
  return nullptr;
}

inline const char* FoldersWhyKey(std::string_view why) {
  if (why == "rule") return "repo_folders_why_rule";
  if (why == "role") return "repo_folders_why_role";
  if (why == "others") return "repo_folders_why_others";
  if (why == "reads") return "repo_folders_why_reads";
  return nullptr;
}

// How a branch stands. A stopped one names who pushed, and where it is known what.
inline const char* FoldersBranchKey(std::string_view state, bool hasPath) {
  if (state == "held") return "repo_folders_branch_held";
  if (state == "next") return "repo_folders_branch_next";
  if (state == "stopped") return hasPath ? "repo_folders_branch_stopped" : "repo_folders_branch_stopped_no_path";
  return nullptr;
}

// A change against the rules. One of a later sdk's kind changed the file somehow.
inline const char* FoldersBreachKey(std::string_view kind) {
  if (kind == "added") return "repo_folders_breach_added";
  if (kind == "removed") return "repo_folders_breach_removed";
  return "repo_folders_breach_changed";
}

// Why a folder wasn't added, null where nothing is wrong.
inline const char* FoldersPathKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "deep") return "repo_folders_path_deep";
  if (error == "twice") return "repo_folders_path_twice";
  return "repo_folders_path_name";
}

// Why an act did nothing, null for none. One this app doesn't know failed.
inline const char* FoldersErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "elsewhere") return "repo_folders_error_elsewhere";
  if (error == "full") return "repo_folders_error_full";
  if (error == "gone") return "repo_folders_error_gone";
  if (error == "moved") return "repo_folders_error_moved";
  if (error == "not_allowed") return "repo_folders_error_not_allowed";
  if (error == "not_confirmed") return "repo_folders_error_not_confirmed";
  if (error == "off") return "repo_folders_error_off";
  if (error == "offline") return "repo_folders_error_offline";
  if (error == "too_many") return "repo_folders_error_too_many";
  if (error == "unsure") return "repo_folders_error_unsure";
  if (error == "update") return "repo_folders_error_update";
  if (error == "waiting") return "repo_folders_error_waiting";
  if (error == "update_required") return "ur_older_than_app";
  return "repo_folders_error_failed";
}

// What an act did. Those of "save" and "remove" take the name of whom, that of "put_back" the
// count of files, which is `some` where there were any.
inline const char* FoldersDoneKey(std::string_view act, bool some) {
  if (act == "save") return "repo_folders_done_save";
  if (act == "remove") return "repo_folders_done_remove";
  if (act == "lift") return "repo_folders_done_lift";
  if (act == "others_on") return "repo_folders_done_others_on";
  if (act == "others_off") return "repo_folders_done_others_off";
  if (act == "reset") return "repo_folders_done_reset";
  if (act == "roles") return "repo_folders_done_roles";
  if (act == "put_back") return some ? "repo_folders_done_put_back" : "repo_folders_done_put_back_none";
  return nullptr;
}

// What is asked before an act. An act without words here can't be said yes to.
struct FoldersAskKeys {
  const char* title = nullptr;
  const char* text = nullptr;
  const char* yes = nullptr;
  // it takes something away
  bool danger = false;
};
inline FoldersAskKeys FoldersAskOf(std::string_view act, bool othersWrite) {
  if (act == "remove") {
    return {"repo_folders_ask_remove",
            othersWrite ? "repo_folders_ask_remove_others_on" : "repo_folders_ask_remove_others_off",
            "repo_folders_take_away", true};
  }
  if (act == "lift") return {"repo_folders_ask_lift", "repo_folders_ask_lift_text", "repo_folders_lift", true};
  if (act == "others_on") {
    return {"repo_folders_ask_others_on", "repo_folders_ask_others_on_text", "repo_folders_others_on", false};
  }
  if (act == "others_off") {
    return {"repo_folders_ask_others_off", "repo_folders_ask_others_off_text", "repo_folders_others_off", true};
  }
  if (act == "reset") return {"repo_folders_ask_reset", "repo_folders_ask_reset_text", "repo_folders_reset", true};
  return {};
}

// The folder that the one at `path` is in, "" for the whole repository.
inline std::string FolderOver(const std::string& path) {
  const size_t end = path.rfind('/');
  return end == std::string::npos ? std::string() : path.substr(0, end);
}
// The folder of that name in the one at `path`.
inline std::string FolderIn(const std::string& path, const std::string& name) {
  return path.empty() ? name : path + "/" + name;
}

}  // namespace urnw::sidecar
