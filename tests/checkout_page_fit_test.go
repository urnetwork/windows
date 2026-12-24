// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The upgrade sheet's checkout page shows a payment page (the ur.io pay page,
// the checkout bridge) that goes on only by its own button, at the end of a
// form taller than the 480 dip the web view had under the dialog's Close
// button: the page's button sat below the view while Close was the one button
// on screen (2026-12-02 to 12-07: one Windows pay page in 60 was submitted).
// The view now takes the height the window gives the dialog, and the
// dialog shows no Close of its own over the page (CheckoutPageFit.h, compiled
// and run here); the sheet's code applies both.

// The upgrade sheet's code without comments and whitespace, by definition.
func checkoutPageSheetBody(t *testing.T, signature string) string {
	t.Helper()
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	return cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, signature))
}

// The view's height: all the dialog can give below the page's header, never
// past the window or WinUI's dialog maximum, never shorter than before; and
// the dialog's own Close shows on every page but a payment page's.
func TestCheckoutPageFitsThePaymentPage(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("checkout page fit tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "checkout-page-fit-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "checkout-page-fit-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build checkout page fit tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("checkout page fit: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="CheckoutPageFit.h" />`) {
		t.Error("App.vcxproj does not list CheckoutPageFit.h")
	}
}

// The sheet sizes the payment page's web view by CheckoutPageFit.h, not the
// 480 dip cap, and its scroll viewer holds the header and the view while the
// checkout page shows.
func TestCheckoutPageWebViewTakesTheDialogsHeight(t *testing.T) {
	sheets := ReadAppSource(t, "BalanceSheets.cpp")
	if !strings.Contains(sheets, `#include "CheckoutPageFit.h"`) {
		t.Error(`BalanceSheets.cpp: missing #include "CheckoutPageFit.h"`)
	}
	code := cryptoPayCode(sheets)
	if strings.Contains(code, "webviewSlot_.Height(sheetfit::Height(root,480,120));") {
		t.Error("UpgradeSheet::Build: the payment page's web view is still capped at 480 dip")
	}
	build := checkoutPageSheetBody(t, "void UpgradeSheet::Build(")
	requireCryptoPayOrder(t, "UpgradeSheet::Build", build,
		"webviewSlot_.MinWidth(sheetfit::Width(root,440));",
		"webviewSlot_.Height(checkoutfit::ViewHeight(root.Size().Height));",
		"sheetScrollHeight_=sheetfit::Height(root,560);",
		"checkoutScrollHeight_=checkoutfit::ScrollHeight(root.Size().Height);",
		"scroll_=ScrollViewer();",
		"scroll_.Content(content);",
		"scroll_.MaxHeight(sheetScrollHeight_);",
		"dialog_.Content(scroll_);")
}

// Over a payment page the dialog shows no Close of its own: the page's own
// button is the way on and the header's X goes back to the plans. Escape and a
// click outside leave it (dialog_dismiss_test.go); a hide to the tray closes the
// sheet, with purchase.cancelled from Closed. Every other page shows Close again.
func TestCheckoutPageShowsNoDialogButtonOverThePaymentPage(t *testing.T) {
	show := checkoutPageSheetBody(t, "void UpgradeSheet::ShowPage(")
	requireCryptoPayOrder(t, "UpgradeSheet::ShowPage", show,
		"page_=page;",
		"constboolpaymentPage=page==Page::Checkout;",
		`dialog_.CloseButtonText(checkoutfit::ShowsDialogButton(paymentPage)?Loc("close"):hstring{});`,
		"scroll_.MaxHeight(paymentPage?checkoutScrollHeight_:sheetScrollHeight_);",
		"checkoutPanel_.Visibility(page==Page::Checkout?Visibility::Visible:Visibility::Collapsed);")

	// the dialog starts with its Close, which the other pages keep
	makeDialog := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", StripComments(ReadAppSource(t, "BalanceSheets.cpp")),
		"ContentDialog MakeDialog("))
	requireCryptoPay(t, "MakeDialog", makeDialog, `dialog.CloseButtonText(Loc("close"));`)

	// the ways out of the payment page stay: the header's X back to the plans,
	// and a dismissed dialog's cancel
	build := checkoutPageSheetBody(t, "void UpgradeSheet::Build(")
	requireCryptoPayOrder(t, "UpgradeSheet::Build", build,
		"checkoutClose.Click(",
		`if(self->page_==Page::Checkout&&!self->purchaseEmitted_){self->EmitPurchase("cancelled");self->purchaseEmitted_=true;}self->ShowPage(Page::Products);`,
		"dialog_.Closed(",
		`if(self->page_==Page::Checkout&&!self->purchaseEmitted_){self->EmitPurchase("cancelled");self->purchaseEmitted_=true;}`)
}
