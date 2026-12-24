// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The Earnings wallet card's Disconnect wallet (WalletDisconnectSheet) runs
// its steps through App/WalletDisconnectFlow.h: the code request, the code, a
// refusal, a wrong or expired code, no wallet to disconnect, and the
// disconnect. Both calls are keyed (windows audit WIN-7, WIN-8; owner
// 2026-12-14): the disconnect goes through the sdk's re-check, so a wallet
// gone is a disconnect, never "code expired", and a code request whose answer
// was lost opens the code step and waits before another code voids the
// first. The spec runs here with negative controls, and the sheet's wiring is
// read with every comment blanked.

func TestWalletDisconnectFlow(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "wallet-disconnect-tests.cpp")
}

// The negative control: a flow that keeps an expired code's step, where no
// code can work, is caught.
func TestWalletDisconnectFlowCatchesAnExpiredCodeKept(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "wallet-disconnect-tests.cpp", "WalletDisconnectFlow.h", func(source string) string {
		return replaceApiOnce(t, "WalletDisconnectFlow.h", source,
			"if (answer.codeExpired) {", "if (false) {")
	}, "FAIL an expired code goes back to Email me a code")
}

// WIN-7's root cause: a flow that reads the call's failure over the sdk's
// re-check says a disconnect that happened failed, and the next tap reads
// "code expired".
func TestWalletDisconnectFlowCatchesAFailureReadOverTheRecheck(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "wallet-disconnect-tests.cpp", "WalletDisconnectFlow.h", func(source string) string {
		return replaceApiOnce(t, "WalletDisconnectFlow.h", source,
			"const bool done = answer.outcome == apierror::kRecheckDone;",
			"const bool done = answer.outcome == apierror::kRecheckDone && !answer.failure.Failed();")
	}, "FAIL a disconnect the re-check found is done, never code expired")
}

// WIN-8's root cause: a flow that lets a new code go at once voids a code
// that may still be on its way.
func TestWalletDisconnectFlowCatchesANewCodeAtOnce(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "wallet-disconnect-tests.cpp", "WalletDisconnectFlow.h", func(source string) string {
		return replaceApiOnce(t, "WalletDisconnectFlow.h", source,
			"return codeUnconfirmed_ && (!resendAt_ || now_() >= *resendAt_);",
			"return codeUnconfirmed_;")
	}, "FAIL a new code waits for the cooldown")
}

// The resend wait is a setting, a minute by default.
func TestWalletDisconnectResendWaitIsASetting(t *testing.T) {
	header := StripComments(ReadAppSource(t, "WalletDisconnectFlow.h"))
	for _, want := range []string{
		"int64_t codeResendAfterUnknownMillis = 0;",
		".codeResendAfterUnknownMillis = 60000};",
		"resendAt_ = now_() + std::chrono::milliseconds(settings_.codeResendAfterUnknownMillis);",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("WalletDisconnectFlow.h: missing %s", want)
		}
	}
}

// The sheet draws the flow and makes its calls through
// SdkWalletDisconnectSession; the steps are no longer the sheet's own, and the
// Earnings page still reads how it ended.
func TestWalletDisconnectSheetRunsTheFlow(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	for _, c := range []struct {
		signature string
		wants     []string
	}{
		{"void WalletDisconnectSheet::Build(", []string{
			"flow_ = walletdisconnect::WalletDisconnectFlow::Create(",
			"std::make_shared<SdkWalletDisconnectSession>(sdk_, dialog_.DispatcherQueue())",
			"self->dialog_.Hide();",
			"self->flow_->Close();",
		}},
		{"void WalletDisconnectSheet::SendCode()", []string{
			"if (!flow_->CanSendCode()) return;",
			"if (!sdk_.api().hasNetworkCredential()) {",
			"flow_->ShowLine(apierror::kSignInAgainKey);",
			"flow_->SendCode();",
		}},
		{"void WalletDisconnectSheet::Disconnect()", []string{
			"if (!flow_->CanDisconnect()) return;",
			"if (!sdk_.api().hasNetworkCredential()) {",
			"flow_->Disconnect(typed);",
		}},
		{"void WalletDisconnectSheet::Render()", []string{
			"WalletDisconnectLineText(flow_->line())",
			"renderedCode_ = flow_->CodeGeneration();",
			"Loc(walletdisconnect::kSendAgainKey)",
			"dialog_.IsSecondaryButtonEnabled(flow_->CanSendCode());",
			"flow_->NextUnlockMillis()",
		}},
		{"class SdkWalletDisconnectSession", []string{
			"answer.noWallet = result.error->code == urnet::SnWalletDisconnectErrorCodeNoWallet;",
			"answer.noWallet = result->error->code == urnet::SnWalletDisconnectErrorCodeNoWallet;",
			"urnet::snWalletDisconnectable(result)",
			"sdk_.api().snWalletDisconnectAndRecheck(code,",
			"answer.failure = apierror::FailureOfRecheck(*recheck);",
			"answer.failure = apierror::FailureOf(err);",
		}},
	} {
		body := functionBody(sheets, c.signature)
		if body == "" {
			t.Errorf("SettingsSheets.cpp no longer defines %s", c.signature)
			continue
		}
		for _, want := range c.wants {
			if !strings.Contains(body, want) {
				t.Errorf("%s: missing %s", c.signature, want)
			}
		}
	}
	session := functionBody(sheets, "class SdkWalletDisconnectSession")
	requireNone(t, "SdkWalletDisconnectSession", session,
		"snWalletDisconnect(code", "= *err", "value_or(*err", "err ? *err")
	// a disconnect answered after the dialog closed reaches the Earnings page
	if !strings.Contains(functionBody(sheets, "void WalletDisconnectSheet::Build("), "if (onLate) onLate(outcome);") {
		t.Error("WalletDisconnectSheet::Build: a late disconnect does not reach the page")
	}
	page := StripComments(ReadAppSource(t, "WalletPage.cpp"))
	open := functionBody(page, "winrt::fire_and_forget WalletPage::OnDisconnectWallet(")
	for _, want := range []string{
		"window->wallet().ApplyDisconnectOutcome(outcome);",
		"page.ApplyDisconnectOutcome(outcome);",
	} {
		if !strings.Contains(open, want) {
			t.Errorf("WalletPage::OnDisconnectWallet: missing %s", want)
		}
	}
	apply := functionBody(page, "void WalletPage::ApplyDisconnectOutcome(")
	for _, want := range []string{"clearSnWalletCache();", "LoadSnWallet();"} {
		if !strings.Contains(apply, want) {
			t.Errorf("WalletPage::ApplyDisconnectOutcome: missing %s", want)
		}
	}
	header := StripComments(ReadAppSource(t, "SettingsSheets.h"))
	if !strings.Contains(header, "using Outcome = walletdisconnect::Outcome;") {
		t.Error("SettingsSheets.h: WalletDisconnectSheet::Outcome is no longer the flow's")
	}
	requireNone(t, "SettingsSheets.h", header, "void ApplySendCode(", "void ApplyDisconnect(")
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="WalletDisconnectFlow.h" />`) {
		t.Error(`App.vcxproj: missing <ClInclude Include="WalletDisconnectFlow.h" />`)
	}
}
