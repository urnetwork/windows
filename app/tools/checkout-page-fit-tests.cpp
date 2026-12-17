// Executable spec for the upgrade sheet's checkout page (App/CheckoutPageFit.h):
// the web view a payment page shows in takes the height the window gives the
// dialog, never past the window or WinUI's dialog maximum, and the dialog shows
// no Close button of its own over it.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App checkout-page-fit-tests.cpp -o /tmp/checkout-page-fit-tests && /tmp/checkout-page-fit-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

#include "CheckoutPageFit.h"

namespace checkoutfit = urnw::checkoutfit;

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

std::string Dip(double value) { return std::to_string(static_cast<int>(std::lround(value))); }

// The window's default and floor heights (WindowShell.h kDefaultHeightDips,
// kMinHeightDips). The window draws into its title bar
// (ExtendsContentIntoTitleBar), so the root is the window's height.
constexpr double kDefaultRootHeight = 760;
constexpr double kFloorRootHeight = 480;
// The dialog's padding around its content, 24 above and 24 below (WinUI's
// ContentDialogPadding).
constexpr double kDialogPadding = 48;
// The pay page (mmm PaySheet) down to the bottom of its button, with Stripe's
// Payment Element in setup mode at the sheet's 432 dip: a card-only billing
// country, the disclosure line above the form. The other countries' forms run
// 950-1070 dip, which the page's own pinned button covers.
constexpr double kCardOnlyPayPageHeight = 491;

// The web view's height before: sheetfit::Height(root, 480, 120).
double OldViewHeight(double rootHeight) { return (std::min)(480.0, rootHeight - 120); }

}  // namespace

int main() {
  // the default window shows the card-only pay page down to its button, which
  // the 480 dip view cut off
  const double defaultView = checkoutfit::ViewHeight(kDefaultRootHeight);
  Check(kCardOnlyPayPageHeight <= defaultView,
        "the default window's view (" + Dip(defaultView) + ") holds the card-only pay page and its button (" +
            Dip(kCardOnlyPayPageHeight) + ")");
  Check(OldViewHeight(kDefaultRootHeight) < kCardOnlyPayPageHeight,
        "the old view (" + Dip(OldViewHeight(kDefaultRootHeight)) + ") is the one that cut the button off");
  Check(defaultView ==
            (std::min)(kDefaultRootHeight, checkoutfit::kDialogMaxHeight) - checkoutfit::kViewReserve,
        "the default window's view is all the dialog can give, less the reserve: " + Dip(defaultView));

  // never past the window or the dialog's maximum, never shorter than before
  for (double root = kFloorRootHeight; root <= 2160; root += 8) {
    const double view = checkoutfit::ViewHeight(root);
    const double scroll = checkoutfit::ScrollHeight(root);
    const double dialog = kDialogPadding + scroll;
    Check(dialog <= root, "the dialog (" + Dip(dialog) + ") fits a root of " + Dip(root));
    Check(dialog <= checkoutfit::kDialogMaxHeight,
          "the dialog (" + Dip(dialog) + ") stays under WinUI's maximum at a root of " + Dip(root));
    Check(OldViewHeight(root) <= view,
          "the view (" + Dip(view) + ") is no shorter than before (" + Dip(OldViewHeight(root)) + ") at a root of " +
              Dip(root));
    Check(scroll == view + checkoutfit::kHeaderHeight,
          "the sheet's scroll viewer holds the header and the view at a root of " + Dip(root));
  }
  // a large window gives the dialog's whole maximum, no more
  Check(checkoutfit::ViewHeight(2160) == checkoutfit::kDialogMaxHeight - checkoutfit::kViewReserve,
        "a large window's view is the dialog's maximum less the reserve");
  // the floor window keeps the view it had
  Check(checkoutfit::ViewHeight(kFloorRootHeight) == OldViewHeight(kFloorRootHeight),
        "the floor window's view is the one it had");

  // a root that reports no size yet (not laid out) gets the old fixed height,
  // never nothing
  for (const double unsized : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
    Check(checkoutfit::ViewHeight(unsized) == checkoutfit::kUnsizedViewHeight,
          "an unsized root's view is " + Dip(checkoutfit::kUnsizedViewHeight));
  }
  // a tiny root never gets a negative view
  Check(checkoutfit::ViewHeight(40) == 0, "a root shorter than the reserve gets no view, not a negative one");

  // the dialog's own Close shows on every page but a payment page's
  Check(!checkoutfit::ShowsDialogButton(true), "no dialog button over a payment page");
  Check(checkoutfit::ShowsDialogButton(false), "the dialog's Close on the other pages");

  std::cout << (gCases - gFailures) << "/" << gCases << " checkout page fit cases passed\n";
  return gFailures == 0 ? 0 : 1;
}
