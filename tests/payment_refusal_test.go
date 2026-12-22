// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The app's own payment screens word the server's refusal by its code
// (App/PaymentRefusal.h, the rule of ur.io's src/lib/paymentFailure.js): the
// upgrade sheet's hosted checkout session and Manage subscription in Settings.
// The C++ spec runs here, alone and against the generated sdk header; the two
// screens cannot be built off Windows, so their use of it is read from their
// sources.

// The keys of the codes' own lines (PaymentRefusal.h).
var paymentRefusalCodeKeys = []string{
	"site_payment_error_already_subscribed",
	"site_payment_error_plan_unavailable",
	"checkout_error_unavailable",
	"checkout_error_incorrect_cvc",
	"checkout_error_card_declined",
	"site_subscription_error_no_customer",
	"site_subscription_error_store_unavailable",
}

// The code of a source without its whitespace, so a statement reads the same
// however it is wrapped.
func paymentRefusalCode(source string) string {
	return strings.Join(strings.Fields(StripComments(source)), "")
}

// A code with a line of its own reads that line alone; invalid_request and
// start_failed read the screen's own line alone; any other code, or none (an
// older server), reads the screen's own line with the server's words under it.
func TestPaymentRefusalText(t *testing.T) {
	t.Parallel()
	RunPaymentRefusalTests(t, BuildPaymentRefusalTests(t))
}

// The negative control for the crypto invoice (windows audit WIN-9): a start
// or requote whose call failed that puts the call's text under its line
// again is caught.
func TestCryptoInvoiceFailureCatchesTheCallsText(t *testing.T) {
	t.Parallel()
	header := ReadAppSource(t, "PaymentRefusal.h")
	const fixed = `if (apierror::MayHaveTakenEffect(code)) return {kCryptoInvoiceOutcomeUnknownKey, ""};`
	// the requote's rule and the start's
	if strings.Count(header, fixed) != 2 {
		t.Fatalf("PaymentRefusal.h no longer has exactly two of %q; update this control", fixed)
	}
	dir := t.TempDir()
	mutated := strings.Replace(header, fixed,
		`if (apierror::MayHaveTakenEffect(code)) return {kCryptoInvoiceOutcomeUnknownKey, message};`, -1)
	if err := os.WriteFile(filepath.Join(dir, "PaymentRefusal.h"), []byte(mutated), 0600); err != nil {
		t.Fatal(err)
	}
	// -iquote: the spec's quoted include finds the mutated header ahead of the app's -I
	program := BuildPaymentRefusalTests(t, "-iquote", dir)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output),
		"FAIL the crypto invoice's outcome_unknown: it may have opened, never the call's text") {
		t.Fatalf("the call's text under the crypto invoice's line was not caught: %v\n%s", err, output)
	}
}

// The crypto invoice's two screens word its failure with
// CryptoInvoiceFailureTextFor, and a start's with CryptoStartFailureTextFor,
// alone, never the controller's message as such.
func TestCryptoInvoiceFailureSites(t *testing.T) {
	views := paymentRefusalCode(ReadAppSource(t, "CryptoPayViews.cpp"))
	if !strings.Contains(views, "constPaymentRefusalTextrefusal=CryptoInvoiceFailureTextFor(view.errorCode,view.errorMessage);") {
		t.Error("CryptoPayViews.cpp does not word the invoice's failure with CryptoInvoiceFailureTextFor")
	}
	sheets := paymentRefusalCode(functionBody(ReadAppSource(t, "BalanceSheets.cpp"), "void UpgradeSheet::RefuseCryptoStart("))
	if !strings.Contains(sheets, "constPaymentRefusalTextrefusal=CryptoStartFailureTextFor(view.errorCode,view.errorMessage);") {
		t.Error("UpgradeSheet::RefuseCryptoStart does not word the start's failure with CryptoStartFailureTextFor")
	}
	for name, code := range map[string]string{"CryptoPayViews.cpp": views, "UpgradeSheet::RefuseCryptoStart": sheets} {
		for _, unwanted := range []string{"PaymentRefusalTextFor(view.errorCode", "H(view.errorMessage)", "Widen(view.errorMessage)"} {
			if strings.Contains(code, unwanted) {
				t.Errorf("%s: has %s", name, unwanted)
			}
		}
	}
}

// No failed payment of the upgrade sheet reads "Something went wrong.", which
// leaves the reader to guess whether money was taken (owner 2026-12-22): the
// sheet's own line is that nothing was charged, and a finished card payment the
// server refuses for a reason without a line of its own is an unknown outcome.
func TestFailedPaymentsSayWhetherMoneyMoved(t *testing.T) {
	t.Parallel()
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	if strings.Contains(sheets, `"something_went_wrong"`) {
		t.Error("BalanceSheets.cpp: a failed payment reads something_went_wrong")
	}
	if count := strings.Count(sheets, "Loc(kPaymentNotChargedKey)"); count != 3 {
		t.Errorf("BalanceSheets.cpp: %d failures before anything was paid read kPaymentNotChargedKey, want 3 (not signed in, the checkout's fallbacks used up, a crypto start that could not be asked for)", count)
	}
	balance := paymentRefusalCode(ReadAppSource(t, "SubscriptionBalance.cpp"))
	if !strings.Contains(balance, "PurchaseReportRefusalFor(*result,kPaymentOutcomeUnknownKey,urnet::stripeTrialRefusalKey(result))") {
		t.Error("SubscriptionBalance.cpp: a refused payment report doesn't read kPaymentOutcomeUnknownKey")
	}
	header := ReadAppSource(t, "PaymentRefusal.h")
	for constant, key := range map[string]string{
		"kPaymentNotChargedKey":     "payment_failed_not_charged",
		"kPaymentOutcomeUnknownKey": "payment_outcome_unknown",
		"kCheckoutStartUnknownKey":  "site_payment_error_outcome_unknown",
	} {
		if !strings.Contains(header, "inline constexpr const char* "+constant+" = \""+key+"\";") {
			t.Errorf("PaymentRefusal.h: %s is not %s", constant, key)
		}
	}
}

// The upgrade sheet's hosted checkout session words the server's refusal with
// PaymentRefusal.h. A guest still goes to the add-sign-in flow first, an
// embedded session's refusal still falls through to the hosted session, and a
// failure with no answer from the server reads by its kind (busy, sign in
// again, else the sheet's line), never the call's text; the server's words are
// never the whole line.
func TestUpgradeSheetWordsTheHostedRefusal(t *testing.T) {
	sheets := ReadAppSource(t, "BalanceSheets.cpp")
	body := paymentRefusalCode(functionBody(sheets, "void UpgradeSheet::RequestSession("))
	if body == "" {
		t.Fatal("BalanceSheets.cpp no longer defines UpgradeSheet::RequestSession")
	}
	if !strings.Contains(sheets, `#include "PaymentRefusal.h"`) {
		t.Error(`BalanceSheets.cpp does not include "PaymentRefusal.h"`)
	}
	refusalText := `refusalText=refused?PaymentRefusalTextFor(*result->error,kPaymentNotChargedKey):PaymentRefusalText{};`
	shown := `self->ShowCheckoutError(hstring{PaymentRefusalMessage(Localized(refusalText.key),Widen(refusalText.detail))});`
	for _, want := range []string{
		"constboolrefused=result&&result->error;",
		refusalText,
		// an embedded session's refusal retries as hosted
		"if(!refused&&!callFailed&&!clientSecret.empty()){self->OpenEmbedded(clientSecret);}else{self->RequestSession(false);}",
		"if(refused){" + shown + "return;}",
		// no answer from the server: by the call's kind, never its text
		// (CallFailureWords.h; owner decision 5)
		`self->ShowCheckoutError(Loc(callwords::KeyOr(callFailure,kCheckoutStartUnknownKey)));`,
	} {
		if !strings.Contains(body, want) {
			t.Errorf("UpgradeSheet::RequestSession: missing %s", want)
		}
	}
	order := []string{"self->RefuseForGuest();", "self->RequestSession(false);", shown, "self->LaunchHosted(url);"}
	for index := 1; index < len(order); index++ {
		before, after := strings.Index(body, order[index-1]), strings.Index(body, order[index])
		if before < 0 || after < 0 || after < before {
			t.Errorf("UpgradeSheet::RequestSession: %s must come before %s", order[index-1], order[index])
		}
	}
	// the server's words reach the line only through PaymentRefusal.h
	if strings.Contains(body, "error->message") {
		t.Error("UpgradeSheet::RequestSession reads the refusal's message itself")
	}
	// the call's own text never reaches it (owner decision 5)
	if strings.Contains(body, "H(callFailure.text)") || strings.Contains(body, "H(*err)") {
		t.Error("UpgradeSheet::RequestSession shows the call's own text")
	}
}

// Manage subscription on the Account plan pane words the billing portal's
// refusal with PaymentRefusal.h; a portal url still opens first, and a failure
// with no answer from the server is worded by the sdk's kind, never the
// call's text (owner decision 5). Both show on the window-level bar
// (TestSubscriptionRowsReportOnTheWindowLevelBar).
func TestManageSubscriptionWordsThePortalRefusal(t *testing.T) {
	settings := ReadAppSource(t, "SettingsPage.cpp")
	body := paymentRefusalCode(functionBody(settings, "winrt::fire_and_forget SettingsPage::OpenCustomerPortal("))
	if body == "" {
		t.Fatal("SettingsPage.cpp no longer defines SettingsPage::OpenCustomerPortal")
	}
	if !strings.Contains(settings, `#include "PaymentRefusal.h"`) {
		t.Error(`SettingsPage.cpp does not include "PaymentRefusal.h"`)
	}
	shown := `page.accountSnackbar_.Show(hstring{PaymentRefusalMessage(Localized(refusal->key),Widen(refusal->detail))},InfoBarSeverity::Error);`
	// a failure with no answer is worded by the sdk's kind, never its text
	// (owner decision 5)
	unanswered := `page.accountSnackbar_.Show(Loc(failureKey),InfoBarSeverity::Error);`
	for _, want := range []string{
		`if(result&&result->error){refusal=PaymentRefusalTextFor(*result->error,"something_went_wrong");}elseif(err){`,
		`if(constchar*shared=apierror::SharedKeyFor(apierror::FailureOf(err).kind)){failureKey=shared;}`,
		"if(refusal){" + shown + "return;}",
		unanswered,
	} {
		if !strings.Contains(body, want) {
			t.Errorf("SettingsPage::OpenCustomerPortal: missing %s", want)
		}
	}
	order := []string{"page.LaunchCustomerPortal(url);", shown, unanswered}
	for index := 1; index < len(order); index++ {
		before, after := strings.Index(body, order[index-1]), strings.Index(body, order[index])
		if before < 0 || after < 0 || after < before {
			t.Errorf("SettingsPage::OpenCustomerPortal: %s must come before %s", order[index-1], order[index])
		}
	}
	if strings.Contains(body, "error->message") {
		t.Error("SettingsPage::OpenCustomerPortal reads the refusal's message itself")
	}
	if strings.Contains(body, "to_hstring(error)") || strings.Contains(body, "error=*err;") {
		t.Error("SettingsPage::OpenCustomerPortal shows the call's own text")
	}
}

// The header is part of the app build, and every line a refusal can read (the
// codes' own lines, the screens' own line, and the refused card's Try again)
// is in the catalog in every language.
func TestPaymentRefusalLinesAreTranslated(t *testing.T) {
	root := RepositoryRoot(t)
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="PaymentRefusal.h" />`) {
		t.Error("App.vcxproj does not list PaymentRefusal.h")
	}
	refusalSource := StripComments(ReadAppSource(t, "PaymentRefusal.h"))
	for _, name := range paymentRefusalCodeKeys {
		if !strings.Contains(refusalSource, `"`+name+`"`) {
			t.Errorf("PaymentRefusal.h does not name %s", name)
		}
	}
	entries, err := os.ReadDir(filepath.Join(root, "app", "src", "App", "Strings"))
	if err != nil {
		t.Fatal(err)
	}
	lineKeys := append([]string{"something_went_wrong", "try_again"}, paymentRefusalCodeKeys...)
	for _, name := range lineKeys {
		englishValue := ReswValue(t, root, "en", name)
		if englishValue == "" {
			t.Errorf("en/Resources.resw has no %s", name)
			continue
		}
		for _, entry := range entries {
			if !entry.IsDir() || entry.Name() == "en" {
				continue
			}
			if value := ReswValue(t, root, entry.Name(), name); value == "" {
				t.Errorf("%s/Resources.resw has no %s", entry.Name(), name)
			} else if value == englishValue {
				t.Errorf("%s/Resources.resw %s is English", entry.Name(), name)
			}
		}
	}
}
