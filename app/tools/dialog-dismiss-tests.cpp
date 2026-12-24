// Executable spec for which click outside a dialog closes it
// (App/DialogDismissPolicy.h): not the click that opened the dialog, and not the
// one that only brought the app to the front.
//
//   c++ -std=c++20 -I ../src/App dialog-dismiss-tests.cpp -o /tmp/dialog-dismiss-tests && /tmp/dialog-dismiss-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "DialogDismissPolicy.h"

using urnw::dismiss::kNever;
using urnw::dismiss::OutsideClick;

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

constexpr int64_t kOpening = 500;  // the double-click time

}  // namespace

int main() {
  {
    OutsideClick click;
    click.Shown(kOpening, 1000);
    Check(!click.Tapped(kNever), "a click whose press was not outside closes nothing");
    click.Pressed(1499);
    Check(!click.Tapped(kNever), "nor does the second half of the double click that opened it");
    click.Pressed(1500);
    Check(click.Tapped(kNever), "a click outside closes the dialog");
    Check(!click.Tapped(kNever), "once");
  }
  {
    OutsideClick click;
    click.Shown(kOpening, 1000);
    click.Pressed(60299);
    Check(!click.Tapped(/*returnedAt=*/60000), "the click that brought the app back closes nothing");
    click.Pressed(60300);
    Check(click.Tapped(60000), "the next one is meant for the dialog");
    click.Pressed(70000);
    Check(!click.Tapped(70005), "nor one whose press comes before the app's return is told");
  }
  {
    OutsideClick click;
    click.Shown(kOpening, 1000);
    click.Pressed(5000);
    click.Shown(kOpening, 6000);
    Check(!click.Tapped(kNever), "a press on the dialog before it is no click on this one");
  }

  std::cout << (gCases - gFailures) << "/" << gCases << " dialog dismiss checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
