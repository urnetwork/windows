# Review: the checkout page gives the payment page room for its own button

Branch `fix/pay-sheet-room-1207`, from main 6fb879c1. Held for the owner's
review because it changes the upgrade sheet's checkout page (payment UI). It
does not change what is sold, the price, the plan, the payment sheet or
checkout requests, the report or the confirmation. Its twin on the ur.io pay
page is mmm `fix/pay-sheet-room-1207` (one CSS rule and a wrapper), which
reaches every Windows build already installed on the next ur.io deploy; this
branch is the app's half. Neither is merged.

## What went wrong, 2026-12-02 to 12-07

One Windows pay page in 60 was submitted, and Stripe's captcha stopped it.
Read-only, from the stored client events, Stripe (support's restricted key),
the api's logs and the pay page's page views:

- 46 Windows networks started a card purchase (69 starts; build 2026.11.22 for
  most, 11.28, 12.3 and 10.27 for the rest). The server answered 60 payment sheets
  (56 yearly SetupIntents, 4 monthly PaymentIntents). No confirmation of 59
  of them ever reached Stripe, and the last one failed Stripe's captcha. So
  none got a card, and none got Pro; the abandoned-sheet sweep cancels them a
  day later.
- The sheet was closed a median 21 s after the start (Close, Escape or the
  header's X): the purchase.cancelled event.
- The pay page loads in the sheet (its page views line up with the sheets), and
  with Stripe's real Payment Element (setup mode, the live publishable key,
  nothing created at Stripe) at the sheet's 432 dip it measures, down to the
  bottom of its "Start free trial" button:
  - about 490 dip for a card-only billing country (China: no postal code, no
    Link), 420 without 12.3's disclosure line;
  - about 920-1030 dip elsewhere (a postal code, Link's save-my-details form,
    and in the US more payment method tabs), 840 and up without the line.

  The web view was 480 dip high in every window size, under the dialog's own
  Close button. Outside China no part of the page's button was in view, nothing
  said to scroll inside the web view, and Close was the one button on screen.
  In China the button's bottom edge was cut off on 12.3's page (the sdk's
  disclosure line above the form) and fully in view on 11.22's.
- Not a new break. The Windows pay page attached a card for 5 of about 237
  networks that opened it from 11-10 to 11-30 (2.1%); at that rate the 58 since
  12-01 would give about 1.2. Of the 43 networks with a Windows device that
  started Stripe Pro from 11-20, 38 did it through Stripe Checkout (those
  checked, on ur.io in a browser), 5 through this page.
- The audience. 32 of the 46 networks are in mainland China and 6 in Iran
  (their onboarding country), and the page was loaded from there: the purchase
  happens in onboarding, before the first connect. On every host of this page a
  card trial almost never lands for them (payment sheets since 11-09: China 7 of
  476 networks, Iran 1 of 172, Russia 1 of 127; elsewhere 102 of 1237). This
  change does not alter that; it makes the button reachable for everyone who
  has a card to enter.

## The change

- `CheckoutPageFit.h` (new, WinRT-free): the checkout page's web view height,
  all the dialog can give below the page's header (the root's height up to
  WinUI's ContentDialog maximum of 756, less 120 for the dialog's padding, the
  header row and a margin), never past the window; the scroll viewer's height
  for that page; and whether the dialog shows its own Close button (never over
  a payment page).
- `BalanceSheets.cpp` `UpgradeSheet::Build`: the web view slot takes
  `checkoutfit::ViewHeight` instead of `sheetfit::Height(root, 480, 120)`; the
  sheet's scroll viewer is kept (`scroll_`) with two heights, the sheet's
  (`sheetfit::Height(root, 560)`, as before) and the checkout page's.
- `UpgradeSheet::ShowPage`: on the checkout page (the pay page or the checkout
  bridge) the dialog shows no Close button and the scroll viewer takes the
  checkout page's height; every other page gets Close and the old height back.
  The ways out stay: the header's X goes back to the plans, Escape closes the
  sheet, and both still send purchase.cancelled as before.

## What a user sees after

In the default window (480x760) the pay page fills the sheet, 636 dip instead
of 480, with nothing under it but the window. China's card-only form is in view
down to its button. A longer form scrolls inside the view while the page keeps
its failure line and "Start free trial" at the bottom of the view (the mmm
half; without it the button is still a scroll away there). The floor window
(400x480) keeps the 360 dip view it had. The other pages are unchanged.

## Tests

- `tests/checkout_page_fit_test.go` (new):
  - `TestCheckoutPageFitsThePaymentPage` compiles and runs
    `app/tools/checkout-page-fit-tests.cpp` (855 cases): the default window's
    view holds the card-only page down to its button (the old 480 did not), the
    dialog never passes the window or WinUI's maximum for any window height
    from 480 to 2160, the view is never shorter than before, an unsized root
    gets 480, and no dialog button over a payment page.
  - `TestCheckoutPageWebViewTakesTheDialogsHeight`: `Build` sizes the slot by
    `checkoutfit::ViewHeight`, no 480 cap, and keeps both scroll heights.
  - `TestCheckoutPageShowsNoDialogButtonOverThePaymentPage`: `ShowPage`
    toggles Close and the scroll height by page, in that order, after
    `page_ = page`; MakeDialog still gives Close; the X and the dismissal still
    send purchase.cancelled.

  On origin/main 6fb879c1 all three fail: the spec does not build (no
  `CheckoutPageFit.h`); "the payment page's web view is still capped at 480
  dip"; "missing const bool paymentPage = page == Page::Checkout".
- The whole `tests` package passes on the branch (`go test -timeout 30m
  -parallel 2 ./tests`, as test.sh runs it, 1335 s), the sheet's other
  contracts (`crypto_pay_test.go`, `trial_card_refusal_test.go`,
  `payment_window_test.go`, `data_info_test.go`, `balance_gate_test.go`)
  among them.

The WinRT code is not built here (no Windows host; the owner's rule skips app
suites). The sizes are computed from WinUI's defaults (ContentDialog maximum
756, padding 24, which the app does not override), not watched on a screen.
Before landing, on a Windows machine: the default window and the 400x480
floor show the whole sheet, the dialog does not clip, Escape closes it, the X
goes back to the plans, and the other pages show Close.

## Found on the way, not changed here

1. The confirmation's 2-minute give-up (support inbox 8826). When a sheet does
   succeed, the server credits the trial only once Stripe has copied the card
   onto the subscription. The setup_intent webhook and the app's reports at
   0, 1, 6 and 36 s can find no card there, and the sdk's next report is 5
   minutes later (`PurchaseReportBackoffMillis`). Of the 111 payment sheets
   credited since 11-09, 22 were credited more than 3 minutes after opening,
   13 of them 15-60 minutes after (the hourly sweep). A Windows sheet on 11-30
   was reported seconds after its card was saved, answered pending, and
   credited about 6 minutes later, at the sdk's 5-minute retry; the app's
   120 s wait had run out by then, on "We couldn't confirm your purchase yet",
   which does say not to buy again and turns to Success if the sheet is still
   open when the credit lands. Options, for the owner: the server judges a
   pending sheet by its succeeded SetupIntent's card when the subscription has
   none yet (Stripe's ordering to be checked in test mode first), or the sdk
   reports again at 60 and 120 s before its 5-minute cap.
2. Linux's card purchases fail at the payment sheet request itself
   ("transport", 13 of the 15 starts in the last 14 days), a different
   defect. Its web view
   is at least 560 px and expands with the window.

## To land it

Merge `fix/pay-sheet-room-1207` into main with `--no-ff` once approved, with
or after the mmm half (the page's pinned button needs no app release). Remove
this file in the merge or right after.
