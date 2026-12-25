// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamRuleEditor.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamRuleParts.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/TimeItem.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;
using Editor = urnet::SidecarTeamRuleEditor;
using Part = urnet::SidecarTeamRulePart;
using Parts = std::optional<urnet::SidecarTeamRulePartList>;

namespace {

constexpr int kNoteLineCount = 4;

constexpr int64_t kHourMillis = 3'600'000;
constexpr int64_t kDayMillis = 24 * kHourMillis;
// The times that a request rule offers. Another one that the policy has is shown with
// them.
constexpr int64_t kAtMost[] = {kHourMillis,    8 * kHourMillis, kDayMillis,
                               7 * kDayMillis, 30 * kDayMillis, urnet::SidecarTeamRuleNoEnd};

bool IsRequest(const Editor& editor) { return editor.kind_id == urnet::SidecarTeamAccessRuleRequest; }

const Parts& PartsOf(const Editor& editor, const std::string& field) {
  if (field == urnet::SidecarTeamRuleFieldFrom) return editor.from;
  if (field == urnet::SidecarTeamRuleFieldTo) return editor.to;
  if (field == urnet::SidecarTeamRuleFieldPorts) return editor.ports;
  if (field == urnet::SidecarTeamRuleFieldVia) return editor.via;
  return editor.approvers;
}

hstring FieldName(const std::string& field) {
  if (field == urnet::SidecarTeamRuleFieldFrom) return Loc("approval_field_from");
  if (field == urnet::SidecarTeamRuleFieldTo) return Loc("approval_field_reaches");
  if (field == urnet::SidecarTeamRuleFieldAllow) return Loc("approval_field_allows");
  if (field == urnet::SidecarTeamRuleFieldPorts) return Loc("approval_field_ports");
  if (field == urnet::SidecarTeamRuleFieldVia) return Loc("team_rules_via");
  if (field == urnet::SidecarTeamRuleFieldApprovers) return Loc("team_rules_approvers");
  if (field == urnet::SidecarTeamRuleFieldExpires) return Loc("expires");
  return Loc("team_rules_at_most");
}

hstring AtMostWords(int64_t millis) {
  return urnet::SidecarTeamRuleNoEnd <= millis ? Loc("approval_word_no_end") : bot::DurationText(millis / 1000);
}

kit::Row PartRow(const std::string& key, const Part& part, kit::Action act) {
  return {.key = key + "-" + part.text,
          .title = PartName(part),
          .whole = true,
          .supporting = PartFacts(part),
          .end = kit::End::Act(std::move(act))};
}

}  // namespace

bool TeamRuleEditor::LosesWork(const Editor& editor) {
  if (!editor.row_key.empty()) return editor.changed;
  // a new rule counts as changed from the start
  const auto& ways = ValuesOf(editor.ways);
  return !editor.name.empty() || !editor.note.empty() || !ValuesOf(editor.from).empty() ||
         !ValuesOf(editor.to).empty() || !ValuesOf(editor.ports).empty() || !ValuesOf(editor.via).empty() ||
         std::any_of(ways.begin(), ways.end(), [](const auto& way) { return way.on; });
}

std::vector<kit::Action> TeamRuleEditor::Show(const kit::FrameworkElement& over, const ScreenContext& context,
                                              const Editor& editor) {
  if (editor.id != editor_.id) {
    CloseSheet();
    ++fill_;
  }
  editor_ = editor;
  over_ = over;
  context_ = &context;
  std::vector<kit::Item> items;
  if (editor.changed_meanwhile) items.push_back(MessageItem("meanwhile", Loc("team_rule_meanwhile")));
  if (IsRequest(editor)) items.push_back(NoteItem("request", Loc("team_role_rule_request")));
  AddFields(items, editor);
  AddTimes(items, editor);
  AddTexts(items, editor);
  column_.Show(std::move(items));
  // what is wrong in the open sheet is said there
  const bool here = editor.problem && (open_.empty() || editor.problem->field_id != open_);
  column_.SetWords(here ? ProblemWords(*editor.problem) : hstring{}, kit::Tone::Danger);
  DrawSheet();
  return {{.label = editor.row_key.empty() ? Loc("add") : Loc("done"),
           .run = [act = act_] { act([](const Controller& c) { c.keepRule(); }); },
           .enabled = editor.can_keep}};
}

void TeamRuleEditor::Close() {
  editor_ = {};
  CloseSheet();
}

void TeamRuleEditor::AddFields(std::vector<kit::Item>& items, const Editor& editor) {
  kit::Group group;
  const auto add = [&](const char* field, const hstring& value, const hstring& none) {
    group.rows.push_back({.key = field,
                          .title = FieldName(field),
                          .supporting = value,
                          .end = kit::End::Go(value.empty() ? none : hstring{}),
                          .press = [this, field] { Open(field); }});
  };
  const hstring choose = Loc("cloud_choose");
  add(urnet::SidecarTeamRuleFieldFrom, PartNames(editor.from), choose);
  add(urnet::SidecarTeamRuleFieldTo, PartNames(editor.to), choose);
  add(urnet::SidecarTeamRuleFieldAllow, WayNames(editor.ways), choose);
  add(urnet::SidecarTeamRuleFieldPorts, PartNames(editor.ports), Loc("team_rule_every_port"));
  if (IsRequest(editor)) {
    add(urnet::SidecarTeamRuleFieldApprovers, PartNames(editor.approvers), choose);
  } else {
    add(urnet::SidecarTeamRuleFieldVia, PartNames(editor.via), {});
  }
  items.push_back({.key = "fields", .part = std::move(group)});
}

void TeamRuleEditor::AddTimes(std::vector<kit::Item>& items, const Editor& editor) {
  kit::Group group;
  if (IsRequest(editor)) {
    items.push_back({.key = "needed-title", .part = kit::SectionTitle{Loc("team_rules_approvals_needed")}});
    items.push_back({.key = "needed",
                     .part = kit::Choice{.name = Loc("team_rules_approvals_needed"),
                                         .options = std::vector<kit::Option>{{.key = "1", .label = CountText(1)},
                                                                             {.key = "2", .label = CountText(2)}},
                                         .chosenKey = std::to_string(editor.approver_count),
                                         .chosen = [act = act_](const std::string& key) {
                                           act([count = key == "2" ? 2 : 1](const Controller& c) {
                                             c.setRuleApproverCount(count);
                                           });
                                         }}});
    group.rows.push_back({.key = urnet::SidecarTeamRuleFieldMaxDuration,
                          .title = FieldName(urnet::SidecarTeamRuleFieldMaxDuration),
                          .end = kit::End::Go(AtMostWords(editor.max_duration_millis)),
                          .press = [this] { Open(urnet::SidecarTeamRuleFieldMaxDuration); }});
  }
  group.rows.push_back(
      {.key = urnet::SidecarTeamRuleFieldExpires,
       .title = FieldName(urnet::SidecarTeamRuleFieldExpires),
       .end = kit::End::Go(editor.expires_millis == 0 ? Loc("never") : DateTimeText(editor.expires_millis)),
       .press = [this] { Open(urnet::SidecarTeamRuleFieldExpires); }});
  items.push_back({.key = "times", .part = std::move(group)});
}

void TeamRuleEditor::AddTexts(std::vector<kit::Item>& items, const Editor& editor) {
  // what stands in the two is the person's while the rule is open
  items.push_back({.key = "name",
                   .part = kit::Field{.label = Loc("approval_field_record_name"),
                                      .text = winrt::to_hstring(editor.name),
                                      .fill = fill_,
                                      .edited = [act = act_](std::string text) {
                                        act([text = std::move(text)](const Controller& c) { c.setRuleName(text); });
                                      }}});
  items.push_back({.key = "note",
                   .part = kit::Field{.label = Loc("team_rule_note"),
                                      .text = winrt::to_hstring(editor.note),
                                      .fill = fill_,
                                      .lines = kNoteLineCount,
                                      .edited = [act = act_](std::string text) {
                                        act([text = std::move(text)](const Controller& c) { c.setRuleNote(text); });
                                      }}});
  if (!editor.comment.empty()) {
    items.push_back({.key = "comment-title", .part = kit::SectionTitle{Loc("team_rule_comment")}});
    items.push_back({.key = "comment", .part = kit::Words{PolicyText(editor.comment), kit::WordsUse::Code}});
  }
  if (const hstring kept = Selectors(editor.kept_keys); !kept.empty()) {
    items.push_back(NoteItem("kept", Say("team_rule_kept", std::wstring(kept))));
  }
}

// ---- one field ----

void TeamRuleEditor::Open(const std::string& field) {
  open_ = field;
  // all that there is, before anything is searched for
  act_([field](const Controller& c) { c.setRuleChoices(field, {}); });
  DrawSheet();
}

void TeamRuleEditor::CloseSheet() {
  open_.clear();
  sheet_.Close();
}

void TeamRuleEditor::DrawSheet() {
  if (open_.empty() || !context_) {
    sheet_.Close();
    return;
  }
  SheetParts parts{.title = FieldName(open_)};
  if (open_ == urnet::SidecarTeamRuleFieldAllow) {
    AddWays(parts.items);
  } else if (open_ == urnet::SidecarTeamRuleFieldExpires) {
    AddExpires(parts.items);
  } else if (open_ == urnet::SidecarTeamRuleFieldMaxDuration) {
    AddAtMost(parts.items);
  } else {
    AddParts(parts.items);
  }
  if (editor_.problem && editor_.problem->field_id == open_) {
    AddSaid(parts.foot, "problem", ProblemWords(*editor_.problem), kit::Tone::Danger);
  }
  // each change is in the rule at once
  parts.leave = Loc("done");
  sheet_.Show(over_, *context_, std::move(parts), [this] { open_.clear(); });
}

void TeamRuleEditor::AddWays(std::vector<kit::Item>& items) const {
  kit::Group group;
  for (const auto& way : ValuesOf(editor_.ways)) {
    const hstring name = WayName(way.way_id);
    const hstring written = PolicyText(way.way_id);
    group.rows.push_back({.key = "way-" + way.way_id,
                          .title = name,
                          .whole = true,
                          // the policy's own word, where the title is another
                          .supporting = name == written ? hstring{} : written,
                          .end = kit::End::Switch(way.on, [act = act_, id = way.way_id](bool on) {
                            act([id, on](const Controller& c) { c.setRuleWay(id, on); });
                          })});
  }
  items.push_back({.key = "ways", .part = std::move(group)});
}

void TeamRuleEditor::AddParts(std::vector<kit::Item>& items) const {
  const bool ports = open_ == urnet::SidecarTeamRuleFieldPorts;
  kit::Group held;
  for (const Part& part : ValuesOf(PartsOf(editor_, open_))) {
    held.rows.push_back(
        PartRow("held", part, {.label = Loc("remove"), .run = [act = act_, field = open_, text = part.text] {
                                 act([field, text](const Controller& c) { c.removeRulePart(field, text); });
                               }}));
  }
  if (!held.rows.empty()) {
    items.push_back({.key = "held", .part = std::move(held)});
  } else if (ports) {
    items.push_back(NoteItem("every-port", Loc("team_rule_every_port")));
  }
  // the choices of a field that was open before are not this one's
  const bool here = editor_.choice_field_id == open_;
  const std::string query = here ? editor_.choice_query : std::string();
  items.push_back({.key = "search",
                   .part = kit::Search{.name = ports ? Loc("team_rule_port_label") : Loc("team_rule_search"),
                                       .query = winrt::to_hstring(query),
                                       .changed = [act = act_, field = open_](std::string words) {
                                         act([field, words = std::move(words)](const Controller& c) {
                                           c.setRuleChoices(field, words);
                                         });
                                       }}});
  if (!here) return;
  kit::Group choices;
  for (const Part& part : ValuesOf(editor_.choices)) {
    choices.rows.push_back(
        PartRow("choice", part, {.label = Loc("add"), .run = [act = act_, field = open_, text = part.text] {
                                   act([field, text](const Controller& c) { c.addRulePart(field, text); });
                                 }}));
  }
  if (!choices.rows.empty()) {
    items.push_back({.key = "choices", .part = std::move(choices)});
  } else if (!query.empty()) {
    items.push_back(NoteItem("no-match", Loc("bot_agents_no_match")));
  }
  if (editor_.more_choices) items.push_back(NoteItem("more", Loc("team_rules_more")));
}

void TeamRuleEditor::AddExpires(std::vector<kit::Item>& items) {
  const auto set = [act = act_](int64_t atMillis) {
    act([atMillis](const Controller& c) { c.setRuleExpires(atMillis); });
  };
  items.push_back({.key = "never-card",
                   .part = kit::Group{std::vector<kit::Row>{{.key = "never",
                                                             .title = Loc("never"),
                                                             .end = kit::End::Choice(editor_.expires_millis == 0),
                                                             .press = [this, set] {
                                                               set(0);
                                                               CloseSheet();
                                                             }}}}});
  items.push_back(TimeItem("date", Loc("team_rule_date"), editor_.expires_millis, TimeRange::Future, set));
}

void TeamRuleEditor::AddAtMost(std::vector<kit::Item>& items) {
  std::vector<int64_t> times(std::begin(kAtMost), std::end(kAtMost));
  if (0 < editor_.max_duration_millis) times.push_back(editor_.max_duration_millis);
  std::sort(times.begin(), times.end());
  times.erase(std::unique(times.begin(), times.end()), times.end());
  kit::Group group;
  for (const int64_t millis : times) {
    group.rows.push_back({.key = "at-most-" + std::to_string(millis),
                          .title = AtMostWords(millis),
                          .end = kit::End::Choice(millis == editor_.max_duration_millis),
                          .press = [this, millis] {
                            act_([millis](const Controller& c) { c.setRuleMaxDuration(millis); });
                            CloseSheet();
                          }});
  }
  items.push_back({.key = "at-most", .part = std::move(group)});
}

}  // namespace urnw::sidecar::account
