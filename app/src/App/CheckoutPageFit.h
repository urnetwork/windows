// The upgrade sheet's checkout page: the room its web view gets, and the
// dialog's own button while a payment page shows (BalanceSheets.cpp Build and
// ShowPage).
//
// A payment page (the ur.io pay page, the checkout bridge) goes on only by its
// own button, at the end of a form whose height the sheet does not choose.
// Stripe's Payment Element at the sheet's 432 dip runs the pay page to about
// 530 dip for a card-only billing country, and to 950-1070 where it adds a
// postal code, Link's save-my-details form or more payment methods. The web
// view used to stop at 480 dip, under the dialog's Close button: the page's
// button sat below the view, a scroll away that nothing showed, while Close
// was the one button on screen. From 2026-12-02 to 12-07 one Windows pay page
// in 60 was submitted (and stopped by Stripe's captcha).
//
// While a payment page shows:
//   - the dialog shows no button of its own: the page's header X goes back to
//     the plans and Escape closes the sheet, as before;
//   - the web view takes the height the window gives the dialog: the root's,
//     up to WinUI's ContentDialog maximum, less the dialog's padding, the
//     page's header row and a margin. The pay page keeps its own button in
//     view below that (mmm PaySheet.module.css).
//
// The other pages keep the sheet's sizes (sheetfit). Sizes are clamped at
// sheet-open time, as sheetfit's are.
//
// WinRT-free so tools/checkout-page-fit-tests.cpp runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>

namespace urnw::checkoutfit {

// WinUI's ContentDialog grows no taller than this (its ContentDialogMaxHeight
// theme resource, which the app does not override)
inline constexpr double kDialogMaxHeight = 756;
// what the dialog keeps around the web view: its padding (24 above, 24
// below), the page's header row with the panel's spacing (kHeaderHeight), and
// a margin, the reserve the 480 dip view had under the command bar
inline constexpr double kViewReserve = 120;
// the page's header row above the web view (UR Pro and its X) and the panel's
// spacing
inline constexpr double kHeaderHeight = 40;
// the web view's height while the root reports no size (not laid out yet),
// which would otherwise clamp to nothing
inline constexpr double kUnsizedViewHeight = 480;

// The checkout page's web view height for a root (the window's content) this
// tall: all the dialog can give below the header, never past the window.
inline double ViewHeight(double rootHeight) {
  if (!(0.0 < rootHeight)) return kUnsizedViewHeight;
  return (std::max)(0.0, (std::min)(rootHeight, kDialogMaxHeight) - kViewReserve);
}

// The sheet's scroll viewer while the checkout page shows: the header row and
// the web view, so the page never scrolls inside the sheet.
inline double ScrollHeight(double rootHeight) { return ViewHeight(rootHeight) + kHeaderHeight; }

// Whether the dialog shows its own Close button on a page: never over a
// payment page, whose own button is the way on.
inline bool ShowsDialogButton(bool paymentPage) { return !paymentPage; }

}  // namespace urnw::checkoutfit
