// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The delete-account sheet's warning about store subscriptions (owner
// 2026-12-08: "Restore re-links + warn on delete"). A subscription keeps
// billing after its account is deleted, so before the confirmation the sheet
// draws the sdk's AccountDeletionViewController (sdk 49747186), opened on the
// session's Api with the sheet and closed with it: the primary waits while it
// checks, a failed check shows the general caution, and each subscription
// that will bill the network again shows when it renews, whether deleting the
// account cancels it (the App Store's never), and a Cancel subscription link
// to the page the controller gives (a Stripe billing portal is made on
// click). The sheet deleted the account without a word about a subscription.
// The sheet is WinUI and can't run here, so this reads its source.

func deleteSubscriptionsSheet(t *testing.T) string {
	t.Helper()
	return StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
}

func TestDeleteAccountSheetOpensTheSdksController(t *testing.T) {
	sheets := deleteSubscriptionsSheet(t)
	create := DefinitionBody(t, "SettingsSheets.cpp", sheets, "std::shared_ptr<DeleteAccountSheet> DeleteAccountSheet::Create(")
	if !strings.Contains(create, "sheet->OpenSubscriptions();") {
		t.Error("the sheet does not check the subscriptions as it opens")
	}
	open := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::OpenSubscriptions() {")
	for _, want := range []string{
		"deletionVc_.emplace(sdk_.api().openAccountDeletionViewController());",
		"deletionSub_.emplace(deletionVc_->addAccountDeletionListener(",
		"if (auto self = weak.lock()) self->ApplySubscriptions(snapshot);",
		"deletionVc_->start();",
	} {
		if !strings.Contains(open, want) {
			t.Errorf("OpenSubscriptions: missing %s", want)
		}
	}
	// no session: the general caution, never a primary that waits for a
	// check that never runs
	if !strings.Contains(open, "failed.check_failed = true;") {
		t.Error("OpenSubscriptions: without a session the primary would wait for good")
	}
	// the sheet's end closes the controller
	if !strings.Contains(sheets, "DeleteAccountSheet::~DeleteAccountSheet() { CloseSubscriptions(); }") {
		t.Error("the controller outlives the sheet")
	}
	closeBody := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::CloseSubscriptions() {")
	if strings.Index(closeBody, "deletionSub_.reset();") < 0 || strings.Index(closeBody, "deletionVc_->close();") < strings.Index(closeBody, "deletionSub_.reset();") {
		t.Error("CloseSubscriptions does not drop the listener before it closes the controller")
	}
}

// The primary waits while the sdk checks, at the gate and at the commit.
func TestDeleteAccountPrimaryWaitsForTheSubscriptionCheck(t *testing.T) {
	sheets := deleteSubscriptionsSheet(t)
	gate := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::UpdateGate() {")
	if !strings.Contains(gate, "!deleting_ && !checking_ && !networkName_.empty()") {
		t.Error("the primary does not wait while the subscriptions are checked")
	}
	submit := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::Submit() {")
	if !strings.Contains(submit, "if (deleting_ || checking_ || !sdk_.IsLoggedIn()) return;") {
		t.Error("Submit does not refuse a deletion while the subscriptions are checked")
	}
	apply := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::ApplySubscriptions(")
	if i, j := strings.Index(apply, "checking_ = snapshot.checking;"), strings.Index(apply, "UpdateGate();"); i < 0 || j < i {
		t.Error("ApplySubscriptions does not gate the primary on the snapshot's checking")
	}
}

// The snapshot drawn: checking, the caution, each subscription's lines and its
// Cancel subscription link, all the sdk's.
func TestDeleteAccountSheetDrawsTheSubscriptions(t *testing.T) {
	sheets := deleteSubscriptionsSheet(t)
	apply := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::ApplySubscriptions(")
	for _, want := range []string{
		"if (snapshot.checking) {",
		`Loc("delete_account_subscriptions_checking")`,
		"} else if (snapshot.check_failed) {",
		`Loc("delete_account_subscriptions_check_failed")`,
		"} else if (snapshot.show_warning && snapshot.subscriptions) {",
		"Widen(FormatLocalDate(subscription.period_end_time))",
		"DeleteAccountSubscriptionLine(subscription.store, date)",
		`subscription.deletion_cancels ? Loc("delete_account_subscription_cancelled")`,
		`Loc("delete_account_subscription_not_cancelled")`,
		`Loc("site_sub_cancel")`,
		"self->OpenCancelPage(store);",
	} {
		if !strings.Contains(apply, want) {
			t.Errorf("ApplySubscriptions: missing %s", want)
		}
	}
	line := DefinitionBody(t, "SettingsSheets.cpp", sheets, "std::wstring DeleteAccountSubscriptionLine(")
	for _, want := range []string{
		"if (store == urnet::SubscriptionStoreApple) {",
		`Format("delete_account_subscription_app_store", date)`,
		"if (store == urnet::SubscriptionStoreGoogle) {",
		`Format("delete_account_subscription_google_play", date)`,
		`Format("delete_account_subscription_stripe", date)`,
	} {
		if !strings.Contains(line, want) {
			t.Errorf("DeleteAccountSubscriptionLine: missing %s", want)
		}
	}
}

// The cancel page is the controller's, launched at once, and a launch that
// failed says so.
func TestDeleteAccountCancelPageIsTheControllers(t *testing.T) {
	sheets := deleteSubscriptionsSheet(t)
	open := DefinitionBody(t, "SettingsSheets.cpp", sheets, "void DeleteAccountSheet::OpenCancelPage(std::string store) {")
	for _, want := range []string{
		"deletionVc_->cancelPage(store, [queue, weak](std::string url, std::string errorId) {",
		"if (errorId != urnet::AccountDeletionCancelPageErrorNone) url.clear();",
		"const std::string failureKey = errorId == urnet::AccountDeletionCancelPageErrorSignInAgain",
		"? std::string(apierror::kSignInAgainKey)",
		`: std::string("subscription_portal_open_failed");`,
		"self->LaunchCancelPage(url, failureKey);",
	} {
		if !strings.Contains(open, want) {
			t.Errorf("OpenCancelPage: missing %s", want)
		}
	}
	launch := DefinitionBody(t, "SettingsSheets.cpp", sheets, "winrt::fire_and_forget DeleteAccountSheet::LaunchCancelPage(std::string url, std::string failureKey) {")
	for _, want := range []string{
		"co_await winrt::Windows::System::Launcher::LaunchUriAsync(",
		// the controller's sign_in_again reads the sign-in-again line, never
		// the portal's try-again line (owner 2026-12-17)
		`pageError_.Text(Loc(url.empty() ? failureKey : std::string("subscription_portal_open_failed")));`,
	} {
		if !strings.Contains(launch, want) {
			t.Errorf("LaunchCancelPage: missing %s", want)
		}
	}
	// no request of the sheet's own, and the portal's session is never logged
	for _, own := range []string{"stripeCreateCustomerPortal", "getSubscriptionDetails"} {
		if strings.Contains(open+launch, own) {
			t.Errorf("the cancel page makes its own request: %s", own)
		}
	}
	if strings.Contains(launch, "LogWarn(\"settings: the cancel page launch failed: {}\", url") {
		t.Error("the cancel page's url is logged")
	}
}
