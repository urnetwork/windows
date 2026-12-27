// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramSheets.h"

#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/TimeItem.h"

namespace urnw::sidecar::bot {

namespace {

// a long answer's field, which grows with what is typed
constexpr int kTextLines = 3;

// `refused`: the run was asked for and this is why it didn't start, so an empty one is
// marked too.
hstring UnfitWords(const urnet::SidecarProgramInput& input, bool refused) {
  if (input.fits || (input.value.empty() && !refused)) return {};
  return input.kind == urnet::SidecarProgramInputDate ? Loc("programs_input_date") : Loc("programs_input_unfit");
}

// When it must end: the program's own deadline until a day and a time are picked here.
void AddDue(std::vector<kit::Item>& items, const urnet::SidecarProgramRunForm& form, bool picksDue, bool starts,
            const RunFormActs& acts) {
  const bool own = form.due_at_millis == 0;
  kit::Row row{.key = "due",
               .title = Loc("programs_deadline"),
               .supporting = form.due_fits ? hstring{} : Loc("programs_due_passed"),
               .end = kit::End::Value(own ? Loc("programs_due_own") : ClockText(form.due_at_millis))};
  if (own && !picksDue) {
    row.end = kit::End::Go(Loc("programs_due_own"));
    row.enabled = !starts;
    row.press = [pick = acts.pickDue] { pick(true); };
  }
  items.push_back({.key = "due-row", .part = kit::Group{{std::move(row)}}});
  if (own && !picksDue) return;
  items.push_back(TimeItem("due-time", Loc("programs_deadline"), form.due_at_millis, TimeRange::Future, acts.due));
  items.push_back({.key = "due-own",
                   .part = kit::Actions{{{.label = Loc("programs_due_own"),
                                          .run = [pick = acts.pickDue] { pick(false); },
                                          .enabled = !starts,
                                          .plain = true}}}});
}

// Where it runs: this device or one of the person's enclaves.
void AddPlaces(std::vector<kit::Item>& items, const urnet::SidecarProgramRunForm& form, bool starts,
               const RunFormActs& acts) {
  const auto& places = ValuesOf(form.places);
  if (places.empty()) return;
  items.push_back({.key = "where-title", .part = kit::SectionTitle{Loc("programs_run_where")}});
  kit::Group group;
  for (const auto& place : places) {
    group.rows.push_back({.key = "place:" + place.key,
                          .title = place.this_ ? Loc("programs_place_this_device") : NameText(place.name),
                          .whole = true,
                          .end = kit::End::Choice(place.key == form.place_key),
                          .enabled = !starts,
                          .press = [pick = acts.place, key = place.key] { pick(key); }});
  }
  items.push_back({.key = "where", .part = std::move(group)});
}

hstring RefusedWords(const urnet::SidecarProgramRunRefusal& refusal) {
  using Names = RunRefusedLine::Names;
  const RunRefusedLine line = RunRefusedLineOf(refusal.reason_id);
  switch (line.names) {
    case Names::Agent:
      return Say(line.key, InSentence(refusal.agent));
    case Names::AgentModel:
      return Say(line.key, InSentence(refusal.agent), InSentence(refusal.model));
    case Names::Input:
      return Say(line.key, InSentence(refusal.input));
    case Names::Place:
      return Say(line.key, InSentence(refusal.place));
    case Names::None:
      break;
  }
  return Loc(line.key);
}

// Why it didn't start, and the way out. Both stay in view over the form's button.
void AddRefusal(SheetParts& sheet, const urnet::SidecarProgramRunRefusal& refusal, bool starts, const RunFormActs& acts) {
  AddSaid(sheet.foot, "refused", RefusedWords(refusal), kit::Tone::Danger);
  if (const char* way = RunWayKey(refusal.way_id)) {
    sheet.foot.push_back(
        {.key = "refused-way",
         .part = kit::Actions{{{.label = Loc(way), .run = acts.way, .enabled = !starts, .plain = true}}}});
  }
}

}  // namespace

SheetParts RunFormSheet(const urnet::SidecarProgramSnapshot& now, bool picksDue, const RunFormActs& acts) {
  const urnet::SidecarProgramRunForm form = now.form.value_or(urnet::SidecarProgramRunForm{});
  const bool starts = now.making == urnet::SidecarProgramActRun;
  const bool failed = now.failed == urnet::SidecarProgramActRun;
  const std::string unfit = now.refusal ? now.refusal->input : std::string();
  SheetParts sheet{.title = Loc("programs_run")};
  // instructions nobody read yet: said where the run is started
  if (form.untrusted) sheet.items.push_back({.key = "untrusted", .part = kit::Words{Loc("programs_run_untrusted")}});
  for (const auto& input : ValuesOf(form.inputs)) {
    const hstring wrong = UnfitWords(input, !unfit.empty() && input.name == unfit);
    sheet.items.push_back(
        {.key = "input-" + input.name,
         .part = kit::Field{.label = NameText(input.prompt.empty() ? input.name : input.prompt),
                            .text = winrt::to_hstring(input.value),
                            .lines = input.kind == urnet::SidecarProgramInputText ? kTextLines : 1,
                            .enabled = !starts,
                            .line = wrong,
                            .tone = kit::Tone::Danger,
                            .edited = [set = acts.input, name = input.name](std::string text) { set(name, text); }}});
  }
  AddPlaces(sheet.items, form, starts, acts);
  // a run in an enclave has the program's own deadline
  if (form.can_run_by) AddDue(sheet.items, form, picksDue, starts, acts);
  if (now.refusal) {
    AddRefusal(sheet, *now.refusal, starts, acts);
  } else {
    AddSaid(sheet.foot, "failed", failed ? Loc("connected_apps_unconfirmed") : hstring{}, kit::Tone::Danger);
  }
  sheet.action = {.label = Loc("programs_run"), .run = acts.start, .enabled = form.can_start || starts, .busy = starts};
  return sheet;
}

SheetParts TrustSheet(const urnet::SidecarProgramSnapshot& now, const ReviewActs& acts) {
  SheetParts sheet{.title = Loc("programs_trust")};
  sheet.items.push_back({.key = "warning", .part = kit::Words{Loc("programs_trust_warning")}});
  if (!now.trust && IsReviewing(now.review)) sheet.items.push_back(ReviewOutline());
  int number = 0;
  for (const auto& agent : ValuesOf(now.trust)) {
    const std::string at = "agent-" + std::to_string(++number);
    sheet.asked += agent.name + "\n" + agent.role + "\n" + agent.model + "\n" + agent.instructions + "\n";
    sheet.items.push_back({.key = at,
                           .part = kit::Group{{{.key = at,
                                                .title = NameText(agent.name),
                                                .whole = true,
                                                .supporting = FactsLine(
                                                    {NameText(agent.role), NameText(agent.model),
                                                     CountOf("programs_hidden_characters", agent.hidden_count)})}}}});
    // another's words, whole: they are what the model will be told
    if (!agent.instructions.empty()) {
      sheet.items.push_back(
          {.key = at + "-text", .part = kit::Words{NameText(agent.instructions), kit::WordsUse::Code}});
    }
  }
  AddReviewState(sheet.items, now.review);
  sheet.action = ReviewButton(now.review, Loc("programs_trust"), acts);
  sheet.action.agrees = IsReviewed(now.review);
  return sheet;
}

SheetParts RefineSheet(const urnet::SidecarProgramSnapshot& now, bool on, const ReviewActs& acts) {
  SheetParts sheet{.title = on ? Loc("programs_refine_runs") : Loc("programs_refine_off")};
  if (!now.refine) {
    if (IsReviewing(now.review)) sheet.items.push_back(ReviewOutline());
  } else if (!now.refine->on) {
    sheet.items.push_back({.key = "plain", .part = kit::Words{Loc("programs_refine_plain")}});
  } else {
    const urnet::SidecarProgramRefine& terms = *now.refine;
    sheet.items.push_back({.key = "model",
                           .part = kit::Group{{{.key = "model",
                                                .title = NameText(terms.model),
                                                .whole = true,
                                                .supporting = NameText(terms.label)}}}});
    // the core's own words, unless they are ones the app has in the person's language
    const bool known = terms.terms == urnet::SidecarRefineTermsEstimate;
    const auto add = [&sheet](const char* at, const hstring& text) {
      if (!text.empty()) sheet.items.push_back({.key = at, .part = kit::Words{text}});
    };
    add("cost", known ? Loc("programs_refine_estimate") : NameText(terms.cost));
    add("copies", Loc("programs_refine_copies"));
    add("approval", known ? Loc("programs_refine_approval") : NameText(terms.approval));
    add("scheduled", Loc("programs_refine_scheduled"));
    add("disclosure", NameText(terms.disclosure));
    sheet.asked = terms.model + "\n" + terms.label + "\n" + terms.cost + "\n" + terms.approval + "\n" + terms.disclosure;
  }
  AddReviewState(sheet.items, now.review);
  sheet.action = ReviewButton(now.review, on ? Loc("compute_auto_renew_turn_on") : Loc("turn_off"), acts);
  sheet.action.agrees = on && IsReviewed(now.review);
  return sheet;
}

}  // namespace urnw::sidecar::bot
