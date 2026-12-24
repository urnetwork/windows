// Executable spec for what the Convert to TAO sheet decides
// (App/BittensorConvertPresentation.h): which value each of the sdk's texts
// takes, what the button does and what it confirms, when a figure is a
// placeholder, and whose the amount field's text is.
//
// The WinUI half (the sheet) cannot be built off Windows.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App bittensor-convert-tests.cpp -o /tmp/bittensor-convert-tests && /tmp/bittensor-convert-tests
//
// With URNW_BITTENSOR_CONVERT_TESTS_SDK the mirrored ids and the snapshot's
// fields are compared with the generated SDK header (urnetwork_sdk.hpp); see
// bittensor-key-tests.cpp for its include paths.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "BittensorConvertPresentation.h"

#if defined(URNW_BITTENSOR_CONVERT_TESTS_SDK)
#include "urnetwork_sdk.hpp"
#endif

using namespace urnw::btconvert;

namespace {

int gFailures = 0;
int gCases = 0;
std::string gCurrentCase;

void Check(bool condition, const std::string& message) {
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL [" << gCurrentCase << "] " << message << "\n";
}

void Case(const char* name) {
  gCurrentCase = name;
  ++gCases;
}

// The form with an amount and its estimate.
Snapshot Form() {
  Snapshot s;
  s.screen = "form";
  s.amountText = "1.5";
  s.amountGeneration = 1;
  s.balanceText = "3 SN25α";
  s.receiveText = "0.02 TAO";
  s.minimumText = "0.019 TAO";
  s.feeText = "0.0001 TAO";
  s.priceText = "0.0134 TAO";
  s.action = "confirm";
  s.actionLabelId = "bittensor_convert_confirm";
  s.actionEnabled = true;
  return s;
}

void TestTexts() {
  Case("every text is drawn with its values, and none without one");
  Snapshot none;
  Snapshot all = Form();
  all.remainderText = "0.0004 SN25α";
  all.errorText = "0.01 SN25α";
  all.soldText = "1.5 SN25α";
  all.receivedText = "0.02 TAO";
  std::set<std::string_view> keys;
  for (TextRow const& row : kTexts) {
    Check(keys.insert(row.key).second, "one row for " + std::string(row.key));
    const Text text = TextFor(row.key, all);
    Check(text.key == row.key && text.arg == row.arg, "drawn: " + std::string(row.key));
    Check(TextFor(row.key, none).empty() == (row.arg != Arg::None), "without its value: " + std::string(row.key));
  }
  Case("an id this build has no text for draws nothing");
  Check(TextFor("", all).empty() && TextFor("bittensor_convert_from_a_newer_sdk", all).empty(), "no text");
}

void TestButton() {
  Case("each action, and no button for one this build doesn't know");
  Check(ActionFor("confirm") == Action::Confirm && ActionFor("start_over") == Action::StartOver &&
            ActionFor("retry") == Action::Retry && ActionFor("done") == Action::Done,
        "the sdk's four");
  Check(ActionFor("") == Action::None && ActionFor("sell") == Action::None, "anything else");

  Case("Convert confirms the figures that were read, and no others");
  const Snapshot drawn = Form();
  Check(ConfirmsDrawn(drawn, drawn), "the same figures");
  for (std::string Snapshot::*figure : {&Snapshot::amountText, &Snapshot::receiveText, &Snapshot::minimumText,
                                        &Snapshot::feeText, &Snapshot::priceText, &Snapshot::remainderText}) {
    Snapshot now = drawn;
    now.*figure = "9";
    Check(!ConfirmsDrawn(drawn, now), "a figure changed after it was read");
  }
  Snapshot off = drawn;
  off.actionEnabled = false;
  Check(!ConfirmsDrawn(drawn, off), "the button is off now");
  Snapshot busy = drawn;
  busy.busy = true;
  Check(!ConfirmsDrawn(drawn, busy), "it is being sent already");
  Snapshot sent = drawn;
  sent.screen = "waiting";
  sent.action.clear();
  Check(!ConfirmsDrawn(drawn, sent), "it was sent already");
}

void TestForm() {
  Case("the form is laid out while loading, and only then and on the form");
  for (auto const& [screen, shows] : std::vector<std::pair<std::string, bool>>{
           {"loading", true}, {"form", true}, {"no_key", false}, {"unavailable", false}, {"sending", false},
           {"waiting", false}, {"done", false}, {"failed", false}, {"unknown", false}, {"", false}}) {
    Snapshot s;
    s.screen = screen;
    Check(ShowsForm(s) == shows, "the form on " + screen);
  }

  Case("a figure on its way is a placeholder, and one without an amount no row");
  Snapshot s;
  s.screen = "loading";
  Check(BalanceFigure(s) == Figure::Placeholder, "the balance while loading");
  s.screen = "form";
  Check(BalanceFigure(s) == Figure::Hidden && EstimateFigure("", s) == Figure::Hidden, "no amount yet");
  s.estimating = true;
  Check(EstimateFigure("", s) == Figure::Placeholder, "a new estimate");
  Check(EstimateFigure("0.02 TAO", s) == Figure::Shown, "an estimate");
}

void TestAmountField() {
  Case("the user's typing stays the user's");
  AmountField field;
  Snapshot s;
  Check(!field.Read(s), "an empty field opens empty");
  Check(field.Typed("1") == "1", "typed, and told to the sdk");
  s.amountText = "1";
  Check(!field.Read(s), "its echo");
  Check(field.Typed("1.") == "1.", "typed on");
  Check(!field.Read(s), "an echo of the text before never comes back");

  Case("Max and Start over replace it, once");
  s.amountGeneration = 1;
  s.amountText = "3.25";
  Check(field.Read(s) == "3.25", "the sdk set it");
  Check(!field.Typed("3.25"), "the sheet's own write is no edit");
  Check(!field.Read(s), "once");
  Check(field.Typed("3.2") == "3.2", "edited after it");
  Check(!field.Read(s), "and left alone");
  s.amountGeneration = 2;
  s.amountText.clear();
  Check(field.Read(s) == "", "Start over empties it");

  Case("a sheet opened over an amount the sdk holds shows it");
  AmountField reopened;
  s.amountText = "2";
  Check(reopened.Read(s) == "2", "the first snapshot");
}

#if defined(URNW_BITTENSOR_CONVERT_TESTS_SDK)
void TestAgainstSdkHeader() {
  Case("the mirrored ids are the sdk's");
  struct Pair {
    std::string_view mirrored;
    std::string_view sdk;
  };
  for (Pair const& pair : std::vector<Pair>{
           {kActionConfirm, urnet::BittensorConvertActionConfirm},
           {kActionStartOver, urnet::BittensorConvertActionStartOver},
           {kActionRetry, urnet::BittensorConvertActionRetry},
           {kActionDone, urnet::BittensorConvertActionDone},
           {kScreenLoading, urnet::BittensorConvertScreenLoading},
           {kScreenForm, urnet::BittensorConvertScreenForm},
       }) {
    Check(pair.mirrored == pair.sdk, std::string(pair.mirrored) + " is " + std::string(pair.sdk));
  }

  Case("the snapshot's fields are the ones read");
  urnet::BittensorConvertSnapshot sdk;
  sdk.screen = "form";
  sdk.amount_text = "1.5";
  sdk.amount_generation = 3;
  sdk.can_edit = true;
  const Snapshot read = From(sdk);
  Check(read.screen == "form" && read.amountText == "1.5" && read.amountGeneration == 3 && read.canEdit, "they arrive");
}
#endif

}  // namespace

int main() {
  TestTexts();
  TestButton();
  TestForm();
  TestAmountField();
#if defined(URNW_BITTENSOR_CONVERT_TESTS_SDK)
  TestAgainstSdkHeader();
#endif
  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
