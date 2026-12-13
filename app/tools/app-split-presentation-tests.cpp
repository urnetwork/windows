// Executable spec for the App split rules sheet and its Settings row as per-app
// split tunneling's availability draws them (App/AppSplitPresentation.h) - run
// against the SAME header the app compiles, on any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App -I ../src/Common app-split-presentation-tests.cpp -o /tmp/app-split-presentation-tests && /tmp/app-split-presentation-tests
//
// The root cause it pins (windows#28): the sheet offered and drew per-app
// rules on a PC where the driver that applies them does not load. While per-app
// split tunneling is unavailable no rule can be added, a rule already set is
// kept and can only be cleared, nothing is drawn as applied, and the summary
// says why.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "AppSplitPresentation.h"

using namespace urnw::appsplit;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

std::string Str(const char* text) { return text ? std::string(text) : std::string("(none)"); }

std::string RuleName(std::optional<bool> rule) {
  if (!rule.has_value()) return "no rule";
  return *rule ? "an include rule" : "a bypass rule";
}

const State kNotInstalled = StateBeforeLoad(false);
const State kNotSigned = StateAfterLoad({LoadStep::StartService, kErrorInvalidImageHash});
const State kBlocked = StateAfterLoad({LoadStep::StartService, kErrorDriverBlocked});
const State kLoadFailed = StateAfterLoad({LoadStep::CreateService, 5});
const std::vector<State> kUnavailable{kNotInstalled, kNotSigned, kBlocked, kLoadFailed};
const std::vector<std::optional<bool>> kRules{std::nullopt, true, false};

void NoRuleCanBeAdded() {
  for (const State& state : kUnavailable) {
    const std::string where = std::string("unavailable (") + ToString(state.reason) + ")";
    Check(!CanAddRule(state.availability), where + ": a new rule can be made");
    // an app without a rule offers no choice at all
    const RowControls none = RowControlsFor(state.availability, std::nullopt);
    Check(!none.enabled, where + ": an app with no rule can choose one");
    Check(!none.includeEnabled && !none.bypassEnabled,
          where + ": an app with no rule is offered Include or Bypass");
    // and nothing that reaches its combo anyway is written
    Check(!AllowsChoice(state.availability, std::nullopt, 1), where + ": Include is written for an app with no rule");
    Check(!AllowsChoice(state.availability, std::nullopt, 2), where + ": Bypass is written for an app with no rule");
  }
}

void ARuleSetIsKeptAndCanBeCleared() {
  for (const State& state : kUnavailable) {
    const std::string where = std::string("unavailable (") + ToString(state.reason) + ")";
    for (bool included : {true, false}) {
      const RowControls ruled = RowControlsFor(state.availability, included);
      const std::string rule = RuleName(included);
      // the row stays usable, to clear it (Default is never disabled)
      Check(ruled.enabled, where + ": " + rule + " cannot be cleared");
      Check(AllowsChoice(state.availability, included, 0), where + ": clearing " + rule + " is refused");
      // its own choice stays offered (it is what the row shows), the other is not
      Check(ruled.includeEnabled == included, where + ": " + rule + " offers Include " +
                                                  (ruled.includeEnabled ? "on" : "off"));
      Check(ruled.bypassEnabled == !included, where + ": " + rule + " offers Bypass " +
                                                  (ruled.bypassEnabled ? "on" : "off"));
      // switching to the other kind would add a rule nothing applies
      Check(!AllowsChoice(state.availability, included, included ? 2 : 1),
            where + ": " + rule + " can be switched to the other kind");
      // and the stored rule is what the combo goes back to
      Check(ChoiceFor(included) == (included ? 1 : 2), where + ": " + rule + " shows another item");
    }
  }
}

void NothingIsDrawnAsApplied() {
  for (const State& state : kUnavailable) {
    for (bool included : {true, false}) {
      for (bool includeMode : {true, false}) {
        Check(!ChipActive(state.availability, included, includeMode),
              std::string("unavailable (") + ToString(state.reason) + "): " +
                  RuleName(included) + "'s chip is drawn active");
      }
    }
  }
}

void TheSummarySaysWhy() {
  // not installed (a release install today) and refused for its signature say
  // it is coming once the driver is signed
  for (const State& state : {kNotInstalled, kNotSigned}) {
    const Notice notice = NoticeFor(state);
    Check(notice.shown, std::string(ToString(state.reason)) + ": no notice");
    Check(Str(notice.titleKey) == "app_split_unavailable",
          std::string(ToString(state.reason)) + ": title " + Str(notice.titleKey));
    Check(Str(notice.noteKey) == "app_split_unavailable_unsigned_note",
          std::string(ToString(state.reason)) + ": note " + Str(notice.noteKey));
  }
  // a policy or any other failure says Windows did not load it
  for (const State& state : {kBlocked, kLoadFailed}) {
    const Notice notice = NoticeFor(state);
    Check(notice.shown, std::string(ToString(state.reason)) + ": no notice");
    Check(Str(notice.titleKey) == "app_split_unavailable",
          std::string(ToString(state.reason)) + ": title " + Str(notice.titleKey));
    Check(Str(notice.noteKey) == "app_split_unavailable_blocked_note",
          std::string(ToString(state.reason)) + ": note " + Str(notice.noteKey));
  }
}

// Available, and unknown (no load tried yet, or a service too old to say),
// draw the sheet exactly as before: every choice offered, every chip by the
// include-precedence rule alone, no notice.
void AvailableAndUnknownAreAsBefore() {
  for (const State& state : {StateAfterLoad({}), State{}}) {
    const std::string where = ToString(state.availability);
    Check(CanAddRule(state.availability), where + ": a rule cannot be added");
    Check(!NoticeFor(state).shown, where + ": a notice shows");
    for (const std::optional<bool>& rule : kRules) {
      const RowControls controls = RowControlsFor(state.availability, rule);
      Check(controls.enabled && controls.includeEnabled && controls.bypassEnabled,
            where + ": " + RuleName(rule) + " is not offered every choice");
      for (int choice : {0, 1, 2}) {
        Check(AllowsChoice(state.availability, rule, choice),
              where + ": " + RuleName(rule) + " refuses choice " + std::to_string(choice));
      }
    }
    Check(ChipActive(state.availability, true, true), where + ": an include chip is inactive");
    Check(ChipActive(state.availability, false, false), where + ": a bypass chip is inactive");
    Check(!ChipActive(state.availability, false, true),
          where + ": a bypass chip is active while an app is included");
  }
}

void ChoiceForEveryRule() {
  Check(ChoiceFor(std::nullopt) == 0, "no rule shows Default");
  Check(ChoiceFor(true) == 1, "an include rule shows Include in VPN");
  Check(ChoiceFor(false) == 2, "a bypass rule shows Bypass VPN");
}

}  // namespace

int main() {
  NoRuleCanBeAdded();
  ARuleSetIsKeptAndCanBeCleared();
  NothingIsDrawnAsApplied();
  TheSummarySaysWhy();
  AvailableAndUnknownAreAsBefore();
  ChoiceForEveryRule();
  std::cout << (gFailures == 0 ? "PASS" : "FAIL") << " app-split-presentation-tests: " << gCases
            << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
