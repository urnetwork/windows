// Executable spec for the rules of Support's screens (App/Sidecar/Areas/Support/
// SupportRules.h, SupportDraft.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-support-tests.cpp -o /tmp/t && /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Support/SupportDraft.h"
#include "Sidecar/Areas/Support/SupportRules.h"

namespace {

using namespace urnw::sidecar::support;
using namespace std::chrono;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

void DayCases() {
  const year_month_day today = 2026y / December / 23d;
  Check(DayNameOf(today, today) == DayName::Today, "the same day is today");
  Check(DayNameOf(2026y / December / 22d, today) == DayName::Yesterday, "the day before is yesterday");
  Check(DayNameOf(2026y / December / 21d, today) == DayName::Date, "two days back is a date");
  Check(DayNameOf(2026y / December / 24d, today) == DayName::Date, "a day to come is a date");
  Check(DayNameOf(2026y / December / 31d, 2027y / January / 1d) == DayName::Yesterday, "yesterday over a year's end");
  Check(DayNameOf(2028y / February / 29d, 2028y / March / 1d) == DayName::Yesterday, "yesterday over a leap day");
}

void PictureCases() {
  Check(ScaledTo({1920, 1080}, 3200) == ImageSize{1920, 1080}, "a picture within the bound keeps its size");
  Check(ScaledTo({3200, 100}, 3200) == ImageSize{3200, 100}, "a picture at the bound keeps its size");
  Check(ScaledTo({6400, 3600}, 3200) == ImageSize{3200, 1800}, "a wide one is scaled by its width");
  Check(ScaledTo({3000, 6000}, 3200) == ImageSize{1600, 3200}, "a tall one is scaled by its height");
  Check(ScaledTo({100'000, 2}, 3200) == ImageSize{3200, 1}, "a side is never nothing");
  Check(ScaledTo({4'000'000'000, 4'000'000'000}, 3200) == ImageSize{3200, 3200}, "sizes past 32 bits when multiplied");
  Check(ScaledTo({0, 0}, 3200) == ImageSize{0, 0}, "no picture stays none");
}

void FormCases() {
  const auto says = [](const char* state, const char* error, bool offline, std::string_view key, const char* what) {
    Check(FormWordsKey(state, error, offline) == key, what);
  };
  says("writing", "", false, "", "a form being written in says nothing");
  says("sending", "", false, "", "nor does one on its way");
  says("sent", "", false, "sent_thanks_for_your_feedback", "a message that arrived is thanked for");
  says("writing", "failed", false, "feedback_send_failed", "one that wasn't sent says so");
  says("writing", "unknown", false, "feedback_send_outcome_unknown", "one with no answer may have arrived");
  says("writing", "", true, "support_form_offline", "without a network the message waits");
  says("writing", "failed", true, "support_form_offline", "and that is why it wasn't sent");
  says("writing", "unknown", true, "feedback_send_outcome_unknown", "but one that may have arrived is never told as waiting");
  says("writing", "newer", false, "feedback_send_failed", "an error this app doesn't know is one");
}

void DraftCases() {
  const auto gives = [](const char* text, const char* proposed, const char* draft, const char* what) {
    Check(WithProposed(text, proposed) == draft, what);
  };
  gives("", "The move stopped.", "The move stopped.", "an empty field takes the proposed text");
  gives(" \n", "The move stopped.", "The move stopped.", "and so does one with nothing but spaces");
  gives("Hello", "The move stopped.", "Hello\n\nThe move stopped.", "what the person wrote stays, and stands first");
  gives("Hello\n\nThe move stopped.", "The move stopped.", "Hello\n\nThe move stopped.", "a second press adds nothing");
}

}  // namespace

int main() {
  DayCases();
  FormCases();
  PictureCases();
  DraftCases();
  std::cout << "sidecar support: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
