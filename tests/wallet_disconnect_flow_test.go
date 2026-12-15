// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The Earnings wallet card's Disconnect wallet (WalletDisconnectSheet) runs
// its steps through App/WalletDisconnectFlow.h: the code request, the code, a
// refusal, a wrong or expired code, no wallet to disconnect, and the
// disconnect. The spec runs here with a negative control, and the sheet's
// wiring is read with every comment blanked.

func TestWalletDisconnectFlow(t *testing.T) {
	requireApiSpecPasses(t, "wallet-disconnect-tests.cpp")
}

// The negative control: a flow that keeps an expired code's step, where no
// code can work, is caught.
func TestWalletDisconnectFlowCatchesAnExpiredCodeKept(t *testing.T) {
	requireApiSpecFailure(t, "wallet-disconnect-tests.cpp", "WalletDisconnectFlow.h", func(source string) string {
		return replaceApiOnce(t, "WalletDisconnectFlow.h", source,
			"if (answer.codeExpired) {", "if (false) {")
	}, "FAIL an expired code goes back to Email me a code")
}

// The sheet draws the flow and makes its calls through
// SdkWalletDisconnectSession; the steps are no longer the sheet's own, and the
// Earnings page still reads how it ended.
func TestWalletDisconnectSheetRunsTheFlow(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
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
			"flow_->SendCode();",
		}},
		{"void WalletDisconnectSheet::Disconnect()", []string{
			"if (!flow_->CanDisconnect()) return;",
			"flow_->Disconnect(typed);",
		}},
		{"void WalletDisconnectSheet::Render()", []string{
			"WalletDisconnectLineText(flow_->line())",
			"renderedCode_ = flow_->CodeGeneration();",
		}},
		{"class SdkWalletDisconnectSession", []string{
			"answer.noWallet = result->error->code == urnet::SnWalletDisconnectErrorCodeNoWallet;",
			"urnet::snWalletDisconnectable(result)",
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
	header := stripComments(readAppSource(t, "SettingsSheets.h"))
	if !strings.Contains(header, "using Outcome = walletdisconnect::Outcome;") {
		t.Error("SettingsSheets.h: WalletDisconnectSheet::Outcome is no longer the flow's")
	}
	requireNone(t, "SettingsSheets.h", header, "void ApplySendCode(", "void ApplyDisconnect(")
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="WalletDisconnectFlow.h" />`) {
		t.Error(`App.vcxproj: missing <ClInclude Include="WalletDisconnectFlow.h" />`)
	}
}
