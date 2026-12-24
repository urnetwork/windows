// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The "running low on data" warning goes as soon as new data arrives (owner,
// 2026-12-04). The rule is the sdk's (lowDataWarningEndedForBalance, tested
// there); this pins how the app asks it and what it takes away, read with every
// comment blanked. Before, the warning stayed until the user closed it, and
// could still say "only 2% left" after a refill or a purchase.
func TestLowDataWarningEndsWhenNewDataArrives(t *testing.T) {
	host := SdkHostSource(t)
	ended := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::LowDataWarningEndedForBalance(")
	quitRequireSequence(t, "SdkHost::LowDataWarningEndedForBalance", ended,
		regexp.QuoteMeta("LocalStateForRead();"),
		regexp.QuoteMeta("if (!localState) return false;"),
		regexp.QuoteMeta("return urnet::lowDataWarningEndedForBalance(*localState, result);"))

	// asked after the warning, with the same balance: a warning that balance
	// returned is not over. Both are decided off the ui thread and land on it
	// after the balance's publish (low_data_warning_decision_test.go)
	decide := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::DecideLowDataWarning(")
	quitRequireSequence(t, "SdkHost::DecideLowDataWarning", decide,
		regexp.QuoteMeta("const std::optional<urnet::LowDataWarning> warning = LowDataWarningForBalance(result);"),
		regexp.QuoteMeta("const bool ended = LowDataWarningEndedForBalance(result);"),
		regexp.QuoteMeta("if (done) done(warning, ended);"))
	balance := DefinitionBody(t, "SubscriptionBalance.cpp", StripComments(ReadAppSource(t, "SubscriptionBalance.cpp")),
		"void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {")
	quitRequireSequence(t, "SubscriptionBalanceStore::Apply", balance,
		regexp.QuoteMeta("sdk_.DecideLowDataWarning("),
		regexp.QuoteMeta("if (lowDataWarning) {"),
		regexp.QuoteMeta("if (onLowDataWarning_) onLowDataWarning_(*lowDataWarning);"),
		regexp.QuoteMeta("} else if (lowDataWarningEnded && onLowDataWarningEnded_) {"),
		regexp.QuoteMeta("onLowDataWarningEnded_();"),
		regexp.QuoteMeta("Publish();"))

	app := appControllerSource(t)
	start := DefinitionBody(t, "AppController.cpp", app, "void AppController::Start() {")
	ProvideRequire(t, "AppController::Start", start,
		"balance_.SetLowDataWarningEndedHandler([this] { OnLowDataWarningEnded(); });")
	// the tray's notification, and the window's notice with its words
	over := DefinitionBody(t, "AppController.cpp", app, "void AppController::OnLowDataWarningEnded() {")
	quitRequireSequence(t, "AppController::OnLowDataWarningEnded", over,
		regexp.QuoteMeta("tray_.HideBalloon(kBalloonLowDataWarning);"),
		regexp.QuoteMeta("lowDataWarningMessage_.clear();"),
		regexp.QuoteMeta("PublishLowDataWarning();"))
	// the window shows what the controller holds, an empty message as none
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyLowDataWarning() {")
	quitRequireSequence(t, "MainWindow::ApplyLowDataWarning", apply,
		regexp.QuoteMeta("if (lowDataWarningMessage_.empty()) {"),
		regexp.QuoteMeta("bar.IsOpen(false);"))
}
