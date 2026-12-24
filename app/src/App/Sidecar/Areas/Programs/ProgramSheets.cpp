// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramSheets.h"

#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/TimeItem.h"

namespace urnw::sidecar::bot {

namespace {

// a long answer's field, which grows with what is typed
constexpr int kTextLines = 3;

hstring UnfitWords(const urnet::SidecarProgramInput& input) {
  if (input.value.empty() || input.fits) return {};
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

}  // namespace

SheetParts RunFormSheet(const urnet::SidecarProgramRunForm& form, bool picksDue, bool starts, bool failed,
                        const RunFormActs& acts) {
  SheetParts sheet{.title = Loc("programs_run")};
  // instructions nobody read yet: said where the run is started
  if (form.untrusted) sheet.items.push_back({.key = "untrusted", .part = kit::Words{Loc("programs_run_untrusted")}});
  for (const auto& input : ValuesOf(form.inputs)) {
    sheet.items.push_back(
        {.key = "input-" + input.name,
         .part = kit::Field{.label = NameText(input.prompt.empty() ? input.name : input.prompt),
                            .text = winrt::to_hstring(input.value),
                            .lines = input.kind == urnet::SidecarProgramInputText ? kTextLines : 1,
                            .enabled = !starts,
                            .line = UnfitWords(input),
                            .tone = kit::Tone::Danger,
                            .edited = [set = acts.input, name = input.name](std::string text) { set(name, text); }}});
  }
  AddDue(sheet.items, form, picksDue, starts, acts);
  AddSaid(sheet.items, "failed", failed ? Loc("connected_apps_unconfirmed") : hstring{}, kit::Tone::Danger);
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
