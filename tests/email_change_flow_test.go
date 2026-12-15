// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Settings' Change email (EmailChangeSheet) runs its steps through
// App/EmailChangeFlow.h: the request, the two codes, a refusal, a wrong code,
// a change that ended, and what closing the sheet does. The spec runs here with
// a negative control, and the sheet's wiring is read with every comment
// blanked.

func TestEmailChangeFlow(t *testing.T) {
	requireApiSpecPasses(t, "email-change-tests.cpp")
}

// The negative control: a flow that leaves the waiting change when the sheet
// closes at the codes step, whose codes would still work, is caught.
func TestEmailChangeFlowCatchesAClosedSheetThatLeavesTheChange(t *testing.T) {
	requireApiSpecFailure(t, "email-change-tests.cpp", "EmailChangeFlow.h", func(source string) string {
		return replaceApiOnce(t, "EmailChangeFlow.h", source,
			"if (step_ == Step::Codes) session_->Cancel();", "")
	}, "FAIL closing at the codes step cancels the waiting change")
}

// The sheet draws the flow and makes its calls through SdkEmailChangeSession;
// the steps are no longer the sheet's own.
func TestEmailChangeSheetRunsTheFlow(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	for _, c := range []struct {
		signature string
		wants     []string
	}{
		{"void EmailChangeSheet::Build(", []string{
			"flow_ = emailchange::EmailChangeFlow::Create(",
			"std::make_shared<SdkEmailChangeSession>(sdk_, dialog_.DispatcherQueue())",
			"self->flow_->Close();",
		}},
		{"void EmailChangeSheet::SendCodes()", []string{
			"if (!flow_->CanSend()) return;",
			"flow_->ShowLine(emailchange::kInvalidEmailKey);",
			"flow_->ShowLine(emailchange::kSignInRequiredKey);",
			"flow_->Send(email);",
		}},
		{"void EmailChangeSheet::Confirm()", []string{
			"if (!flow_->CanConfirm()) return;",
			"flow_->Confirm(",
		}},
		{"void EmailChangeSheet::Render()", []string{
			"EmailChangeLineText(flow_->line())",
			"renderedCodes_ = flow_->CodesGeneration();",
		}},
		{"class SdkEmailChangeSession", []string{
			"void Cancel() override {",
			"authEmailChangeCancel(",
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
	// no step of the sheet's own is left beside the flow's
	requireNone(t, "SettingsSheets.h", stripComments(readAppSource(t, "SettingsSheets.h")),
		"void ApplySendCodes(", "void ApplyConfirm(std::optional<urnet::AuthEmailChangeConfirmResult>")
	if !strings.Contains(readAppSource(t, "App.vcxproj"), `<ClInclude Include="EmailChangeFlow.h" />`) {
		t.Error(`App.vcxproj: missing <ClInclude Include="EmailChangeFlow.h" />`)
	}
}
