// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamReview.h"

#include <algorithm>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamGroupWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRuleParts.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;
using Change = urnet::SidecarTeamRulesChange;
using ChangeItem = urnet::SidecarTeamRulesChangeItem;

namespace {

// The three that the person made on the pages; the other two are a switch's.
bool IsOwnEdit(const std::string& id) {
  return id == urnet::SidecarTeamRulesEdits || id == urnet::SidecarTeamRulesPeople;
}

hstring TitleOf(const Change& change) {
  if (IsOwnEdit(change.change_id)) return Loc("team_rules_review");
  if (change.change_id == urnet::SidecarTeamRulesStart) return Loc("team_rules_start");
  return Loc("team_rules_change");
}

// What it does in one sentence, "" for the person's own edits, which are listed, and for a
// change that this app has no words for.
hstring EffectOf(const std::string& id) {
  if (id == urnet::SidecarTeamRulesOwnSessionsOn) return Loc("team_rules_own_sessions");
  if (id == urnet::SidecarTeamRulesOwnSessionsOff) return Loc("team_rules_own_sessions_off");
  if (id == urnet::SidecarTeamRulesUnlockOn) return Loc("team_rules_unlock_ask_on");
  if (id == urnet::SidecarTeamRulesUnlockOff) return Loc("team_rules_unlock_ask_off");
  if (id == urnet::SidecarTeamRulesStart) return Loc("team_rules_start_about");
  return {};
}

// What the button does: the switch for a computer's unlock says so in its own words.
hstring ActOf(const std::string& id) {
  if (id == urnet::SidecarTeamRulesUnlockOn) return Loc("turn_on");
  if (id == urnet::SidecarTeamRulesUnlockOff) return Loc("turn_off");
  return Loc("save");
}

// Why nothing was saved, or that nobody knows.
hstring RefusalOf(const std::string& id) {
  if (id == urnet::SidecarTeamRulesErrorDevice) return Loc("team_rules_not_here");
  if (id == urnet::SidecarTeamErrorRole) return Loc("team_reason_role");
  // no answer came: it may be saved
  if (id == urnet::SidecarTeamErrorUnknown) return Loc("product_updates_email_outcome_unknown");
  if (id == urnet::SidecarTeamOwnSessionsEnclavesOff) return Loc("team_rules_enclaves_off");
  if (id == urnet::SidecarTeamRulesNoPolicy) return Loc("team_rules_no_policy");
  if (id == urnet::SidecarTeamRulesErrorTests) return Loc("team_rules_tests_fail");
  if (id == urnet::SidecarViewNotBuilt) return Loc("coming_soon");
  if (id == urnet::SidecarViewUpdateRequired) return Loc("ur_older_than_app");
  return Loc("storage_act_refused");
}

// What a record of the Team's settings is.
hstring RecordName(const std::string& id) {
  if (id == urnet::SidecarTeamRecordServices) return Loc("team_rules_left_services");
  if (id == urnet::SidecarTeamRecordVersions) return Loc("team_rules_left_versions");
  if (id == urnet::SidecarTeamRecordPolicy) return Loc("team_scope_policy");
  if (id == urnet::SidecarTeamRecordBridge) return Loc("team_rules_left_bridge");
  return Loc("team_rules_left_other");
}

// A card under words of its own, or nothing.
void AddCard(std::vector<kit::Item>& items, const std::string& key, const hstring& title, kit::Group group) {
  if (group.rows.empty()) return;
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = key, .part = std::move(group)});
}

// Rules as the policy writes them, each whole.
void AddTexts(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
              const std::optional<urnet::StringList>& texts) {
  kit::Group group;
  for (const std::string& text : ValuesOf(texts)) {
    group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                          .title = PolicyText(text),
                          .code = true,
                          .whole = true});
  }
  AddCard(items, key, title, std::move(group));
}

// Settings of somebody else that the save says something about, with who signed them.
void AddRecords(std::vector<kit::Item>& items, const std::string& key, const hstring& title, const hstring& why,
                const std::optional<urnet::SidecarTeamLeftOutList>& records) {
  kit::Facts facts;
  for (const auto& record : ValuesOf(records)) {
    facts.facts.push_back({RecordName(record.record_id), record.signer ? SubjectName(*record.signer) : hstring{}});
  }
  if (facts.facts.empty()) return;
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = key, .part = std::move(facts)});
  items.push_back(NoteItem(key + "-why", why));
}

// ---- what keeps it from being saved ----

void AddBlocked(std::vector<kit::Item>& items, const Change& change, const ReviewActs& acts) {
  kit::Group problems;
  for (const auto& problem : ValuesOf(change.problems)) {
    problems.rows.push_back(
        {.key = "problem-" + std::to_string(problems.rows.size()), .title = ProblemWords(problem), .whole = true});
  }
  if (!problems.rows.empty()) items.push_back({.key = "problems", .part = std::move(problems)});

  kit::Group failed;
  for (const auto& check : ValuesOf(change.failed)) {
    const std::wstring asks{PolicyText(check.check)};
    const std::wstring who{check.asker ? PartName(*check.asker) : hstring{}};
    failed.rows.push_back(
        {.key = "test-" + check.key,
         .title = check.unknown         ? Say("team_rules_test_unknown", asks)
                  : check.wants_allowed ? Say("team_rules_test_allow", who, asks)
                                        : Say("team_rules_test_refuse", who, asks),
         .whole = true,
         .end = kit::End::Act({.label = Loc("team_rules_test_remove"),
                               .run = [remove = acts.removeCheck, id = change.id, key = check.key] {
                                 remove(id, key);
                               }})});
  }
  if (!failed.rows.empty()) items.push_back({.key = "tests", .part = std::move(failed)});

  kit::Group departed;
  for (const std::string& email : ValuesOf(change.departed)) {
    departed.rows.push_back({.key = "departed-" + email, .title = PersonName(email), .whole = true});
  }
  if (departed.rows.empty()) return;
  AddCard(items, "departed", Loc("team_rules_departed"), std::move(departed));
  items.push_back(
      {.key = "departed-drop",
       .part = kit::Actions{.actions = std::vector<kit::Action>{
                                {.label = Loc("team_rules_departed_drop"),
                                 .run = [drop = acts.dropDeparted, id = change.id] { drop(id); }}}}});
}

// ---- what it does ----

// Whether this app can say all that the person agrees to.
bool SaysAll(const Change& change) {
  if (!SaysAddresses(change.addresses)) return false;
  if (!IsOwnEdit(change.change_id) && EffectOf(change.change_id).empty()) return false;
  const auto& gains = ValuesOf(change.gains);
  const auto& loses = ValuesOf(change.loses);
  return SaysWarnings(change.warnings) && std::all_of(gains.begin(), gains.end(), SaysEffect) && std::all_of(loses.begin(), loses.end(), SaysEffect);
}

void AddEffects(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                const std::optional<urnet::SidecarTeamRulesEffectList>& effects) {
  kit::Group group;
  for (const auto& effect : ValuesOf(effects)) {
    group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                          .title = SubjectNames(effect.who, effect.who_count),
                          .whole = true,
                          .supporting = EffectWords(effect)});
  }
  AddCard(items, key, title, std::move(group));
}

hstring MoveWords(const urnet::SidecarTeamAddressMove& move) {
  const std::wstring from = InSentence(move.address);
  const std::wstring range = InSentence(move.range);
  if (move.waits) return Say("team_address_waits", from, range);
  if (move.role_id.empty() && move.role.empty()) return Say("team_address_moves_out", from, range);
  return Say("team_address_moves_to", from,
             move.role_id.empty() ? InSentence(move.role) : InSentence(TeamRole(move.role_id)), range);
}

void AddPeople(std::vector<kit::Item>& items, const Change& change) {
  kit::Group group;
  for (const auto& person : ValuesOf(change.people)) {
    group.rows.push_back(
        {.key = "person-" + std::to_string(group.rows.size()),
         .title = PersonName(person.email),
         .whole = true,
         .supporting = FactsLine({TeamRole(person.role_id), PersonId(person.email, person.member_id),
                                  SayCount("team_roles_devices", person.device_count, person.device_count)})});
  }
  AddCard(items, "people", Loc("team_rules_people"), std::move(group));
}

// The repositories whose readers the save moves: how many devices may read each from then on, and
// how many no longer.
void AddRepos(std::vector<kit::Item>& items, const Change& change) {
  if (0 < change.repo_count) items.push_back(NoteItem("repos", Say("team_rules_repos", change.repo_count)));
  const auto count = [](const char* key, int64_t of) { return of == 0 ? hstring{} : Say(key, of); };
  kit::Group moved;
  for (const auto& repo : ValuesOf(change.repos)) {
    moved.rows.push_back({.key = "repo-" + repo.repo_id,
                          .title = NameText(repo.repo_id),
                          .whole = true,
                          .supporting = bot::RowLines({count("team_rules_repo_gains", repo.added_count),
                                                       count("team_rules_repo_loses", repo.removed_count)})});
  }
  AddCard(items, "repos-moved", Loc("team_rules_repos_moved"), std::move(moved));
}

// The cloud computers that an SSH rule of the save lets nobody into.
void AddClosedEnclaves(std::vector<kit::Item>& items, const Change& change) {
  kit::Group closed;
  for (const auto& enclave : ValuesOf(change.closed_enclaves)) {
    closed.rows.push_back({.key = "closed-" + std::to_string(closed.rows.size()),
                           .title = PartName(enclave),
                           .whole = true,
                           .supporting = PartFacts(enclave)});
  }
  if (closed.rows.empty()) return;
  AddCard(items, "closed-enclaves", Loc("team_rules_closed_enclaves"), std::move(closed));
  items.push_back(NoteItem("closed-enclaves-why", Loc("team_rules_closed_enclaves_why")));
}

// The rules and the people themselves: a rule as the policy has it before and after.
void AddItems(std::vector<kit::Item>& items, const Change& change) {
  int number = 0;
  kit::Group people;
  std::vector<kit::Item> rules;
  for (const ChangeItem& item : ValuesOf(change.items)) {
    const std::string key = "item-" + std::to_string(++number);
    const hstring mark = MarkWords(item.mark_id);
    if (!item.email.empty()) {
      people.rows.push_back({.key = key,
                             .title = PersonName(item.email),
                             .whole = true,
                             .supporting = FactsLine({mark, PolicyText(item.group)})});
      continue;
    }
    const bool both = !item.before.empty() && !item.after.empty();
    kit::Group rule;
    const auto add = [&](const char* of, const std::string& text, const hstring& when) {
      if (text.empty()) return;
      rule.rows.push_back({.key = key + of,
                           .title = PolicyText(text),
                           .code = true,
                           .whole = true,
                           .supporting = both ? FactsLine({mark, when}) : mark});
    };
    add("-before", item.before, Loc("team_rules_before"));
    // a rule that only moved says the same after it
    if (item.before != item.after) add("-after", item.after, Loc("team_rules_after"));
    if (!rule.rows.empty()) rules.push_back({.key = key, .part = std::move(rule)});
    // a role that goes follows nothing from then on
    if (item.mark_id != urnet::SidecarTeamRulesMarkRemoved) {
      std::vector<kit::Item> follows;
      AddFollowsGroup(follows, NameText(item.group), item.follows_group);
      for (kit::Item& line : follows) {
        line.key = key + "-" + line.key;
        rules.push_back(std::move(line));
      }
    }
  }
  AddCard(items, "group-people", Loc("team_role_group_people"), std::move(people));
  if (rules.empty()) return;
  items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("team_rules_rules")}});
  for (kit::Item& rule : rules) items.push_back(std::move(rule));
}

void AddAsked(std::vector<kit::Item>& items, const Change& change, const ReviewActs& acts, bool saving) {
  const hstring effect = EffectOf(change.change_id);
  if (!effect.empty()) items.push_back(WordsItem("effect", effect));
  if (!SaysAll(change)) items.push_back(WordsItem("not-shown", Loc("team_change_not_shown")));
  AddWarnings(items, change.warnings, {.needed = change.needs_understood,
                                       .is = change.understood,
                                       .enabled = !saving,
                                       .set = [understood = acts.understood, id = change.id](bool on) {
                                         understood(id, on);
                                       }});
  AddEffects(items, "gains", Loc("team_rules_gains"), change.gains);
  AddEffects(items, "loses", Loc("team_rules_loses"), change.loses);
  if (0 < change.more_effect_count) {
    items.push_back(NoteItem("more", Say("team_rules_effects_more", change.more_effect_count)));
  }
  AddAddresses(items, change.addresses);
  AddPeople(items, change);
  AddRepos(items, change);
  AddClosedEnclaves(items, change);
  AddItems(items, change);
  AddTexts(items, "added", Loc("team_rules_added"), change.added);
  AddTexts(items, "removed", Loc("team_rules_removed"), change.removed);
  AddRecords(items, "pending", Loc("team_rules_pending_title"), Loc("team_rules_pending"), change.pending);
  AddRecords(items, "left", Loc("approval_field_left_out"), Loc("team_rules_left_out"), change.left_out);
}

// What came of it.
hstring OutcomeOf(const Change& change) {
  if (change.state_id == urnet::SidecarTeamRulesStepDone) return Loc("team_rules_saved");
  if (change.state_id == urnet::SidecarTeamRulesStepSame) return Loc("team_rules_same");
  if (change.state_id == urnet::SidecarTeamRulesStepChanged) {
    return IsOwnEdit(change.change_id) ? Loc("team_rules_changed_draft") : Loc("team_rules_changed");
  }
  if (change.error_id == "presence") return SigningRefusal(change.error_id, change.presence_id);
  return RefusalOf(change.error_id);
}

}  // namespace

bool SaysAddresses(const std::optional<urnet::SidecarTeamAddressMoves>& addresses) {
  if (!addresses) return true;
  const std::string& state = addresses->state_id;
  return state == urnet::SidecarTeamAddressesStay || state == urnet::SidecarTeamAddressesTurnOn ||
         state == urnet::SidecarTeamAddressesMove;
}

void AddAddresses(std::vector<kit::Item>& items, const std::optional<urnet::SidecarTeamAddressMoves>& moved) {
  if (!moved || !SaysAddresses(moved)) return;
  const urnet::SidecarTeamAddressMoves& addresses = *moved;
  items.push_back({.key = "addresses-title", .part = kit::SectionTitle{Loc("team_addresses_title")}});
  if (addresses.state_id == urnet::SidecarTeamAddressesStay) {
    items.push_back(WordsItem("addresses-update", Loc("team_role_moves_update")));
    kit::Group updates;
    for (const auto& device : ValuesOf(addresses.updates)) {
      updates.rows.push_back(
          {.key = "update-" + std::to_string(updates.rows.size()), .title = SubjectName(device), .whole = true});
    }
    if (!updates.rows.empty()) items.push_back({.key = "addresses-updates", .part = std::move(updates)});
    if (addresses.more_updates) items.push_back(NoteItem("addresses-more", Loc("team_role_moves_more")));
    return;
  }
  // from this save on, for good
  if (addresses.state_id == urnet::SidecarTeamAddressesTurnOn) {
    AddSaid(items, "addresses-save", Loc("team_role_moves_save"), kit::Tone::Caution);
  }
  kit::Group moves;
  bool connectsAgain = false;
  for (const auto& move : ValuesOf(addresses.moves)) {
    moves.rows.push_back({.key = "move-" + std::to_string(moves.rows.size()),
                          .title = move.device ? SubjectName(*move.device) : hstring{},
                          .whole = true,
                          .supporting = MoveWords(move)});
    connectsAgain = connectsAgain || !move.waits;
  }
  const int64_t more = addresses.move_count - static_cast<int64_t>(moves.rows.size());
  if (!moves.rows.empty()) items.push_back({.key = "addresses-moves", .part = std::move(moves)});
  if (0 < more) items.push_back(NoteItem("addresses-more", Say("team_rules_effects_more", more)));
  if (connectsAgain) items.push_back(NoteItem("addresses-again", Loc("team_addresses_reconnect")));
}

hstring PolicyEditReason(const std::string& id) {
  if (id.empty() || id == urnet::SidecarTeamRulesNoPolicy || id == urnet::SidecarViewNotBuilt) return {};
  if (id == urnet::SidecarTeamRuleProblemDirectory) return Loc("team_role_directory");
  return TeamReason(id);
}

std::vector<kit::Action> DraftBody::Show(const std::optional<urnet::SidecarTeamRulesDraftState>& draft,
                                         const DraftActs& acts) {
  if (!draft || draft->edit_count == 0) {
    body_.SetFoot(nullptr, true);
    return {};
  }
  std::vector<kit::Item> items;
  AddSaid(items, "unsaved", Say("team_rules_unsaved", draft->edit_count), kit::Tone::Neutral);
  if (0 < draft->conflict_count) {
    AddSaid(items, "conflicts", Say("team_rules_conflicts", draft->conflict_count), kit::Tone::Caution);
  }
  // a conflict is said by its own line, and why else it can't be reviewed by this one
  if (draft->review_reason_id != urnet::SidecarTeamRulesMarkConflict) {
    // of a role among the changes, whose page says what is wrong with its name
    const hstring why = draft->review_reason_id == "role_name" ? Loc("team_own_role_name_first")
                                                               : PolicyEditReason(draft->review_reason_id);
    AddSaid(items, "why", why, kit::Tone::Neutral);
  }
  words_->Show(std::move(items));
  body_.SetFoot(words_->root(), true);
  return {{.label = Loc("other_device_review"), .run = acts.review, .enabled = draft->review_reason_id.empty()},
          {.label = Loc("programs_discard"), .run = acts.discard, .plain = true}};
}

kit::Question DiscardQuestion(std::function<void()> discard) {
  return {.title = Loc("team_rules_discard_title"),
          .text = Loc("team_rules_discard_body"),
          .action = {.label = Loc("programs_discard"), .run = std::move(discard), .danger = true}};
}

bool SaysWarnings(const Warnings& warnings) {
  const auto& all = ValuesOf(warnings);
  return std::all_of(all.begin(), all.end(), [](const auto& warning) { return !WarningWords(warning).empty(); });
}

void AddWarnings(std::vector<kit::Item>& items, const Warnings& warnings, Understood understood) {
  int number = 0;
  for (const auto& warning : ValuesOf(warnings)) {
    // one that this app has no words for is said to be there, and nobody agrees to it
    // (SaysWarnings)
    const hstring words = WarningWords(warning);
    AddSaid(items, "warning-" + std::to_string(++number), words.empty() ? Loc("team_change_not_shown") : words,
            warning.hard ? kit::Tone::Danger : kit::Tone::Caution);
  }
  if (!understood.needed) return;
  items.push_back({.key = "understood-card",
                   .part = kit::Group{std::vector<kit::Row>{
                       {.key = "understood",
                        .title = Loc("bot_run_understand"),
                        .whole = true,
                        .end = kit::End::Switch(understood.is, std::move(understood.set)),
                        .enabled = understood.enabled}}}});
}

SheetParts ReviewSheet(const Change& change, const ReviewActs& acts) {
  const std::string& step = change.state_id;
  const bool saving = step == urnet::SidecarTeamRulesStepSaving;
  const bool asked = saving || step == urnet::SidecarTeamRulesStepConfirm;
  const bool reading = step == urnet::SidecarTeamRulesStepReading;
  if (step == urnet::SidecarTeamRulesStepBlocked) {
    SheetParts parts{.title = Loc("team_rules_blocked")};
    AddBlocked(parts.items, change, acts);
    return parts;
  }
  kit::Action save;
  if (asked || reading) {
    save = {.label = ActOf(change.change_id),
            .run = [confirm = acts.confirm, id = change.id] { confirm(id); },
            // nobody agrees to what this app can't say
            .enabled = change.can_confirm && SaysAll(change),
            .busy = saving,
            .agrees = true};
  }
  SheetParts parts = ActParts(TitleOf(change), std::move(save));
  if (reading) {
    parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 3}});
  } else if (asked) {
    AddAsked(parts.items, change, acts, saving);
    parts.asked = AskedBy(change, {"state_id", "error_id", "presence_id", "understood", "can_confirm"});
  } else {
    const bool failed = step == urnet::SidecarTeamRulesStepFailed;
    const bool unsure = change.error_id == urnet::SidecarTeamErrorUnknown;
    AddSaid(parts.items, "told", OutcomeOf(change),
            !failed  ? kit::Tone::Neutral
            : unsure ? kit::Tone::Caution
                     : kit::Tone::Danger);
  }
  return parts;
}

}  // namespace urnw::sidecar::account
