// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Settings' Change email (EmailChangeSheet) runs its steps through
// App/EmailChangeFlow.h: the request, the two codes, a refusal, a wrong code,
// a change that ended, and what closing the sheet does. Both calls are keyed,
// and the sheet makes them through the sdk's re-check helpers, so an answer
// that was lost is read from the change's state (windows audit WIN-5, WIN-6;
// owner 2026-12-14): a change that completed is done, never "ended before it
// was confirmed", and a change that waits goes to its codes rather than being
// asked for again. The spec runs here with negative controls, and the sheet's
// wiring is read with every comment blanked.

func TestEmailChangeFlow(t *testing.T) {
	t.Parallel()
	requireApiSpecPasses(t, "email-change-tests.cpp")
}

// The negative control: a flow that leaves the waiting change when the sheet
// closes at the codes step, whose codes would still work, is caught.
func TestEmailChangeFlowCatchesAClosedSheetThatLeavesTheChange(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "email-change-tests.cpp", "EmailChangeFlow.h", func(source string) string {
		return replaceApiOnce(t, "EmailChangeFlow.h", source,
			"if (step_ == Step::Codes || (step_ == Step::NewEmail && sendUnknown_)) session_->Cancel();", "")
	}, "FAIL closing at the codes step cancels the waiting change")
}

// WIN-5's root cause: a flow that trusts the call's failure over the sdk's
// re-check reads a change that completed as a failure, and the next answer
// says it ended.
func TestEmailChangeFlowCatchesAFailureReadOverTheRecheck(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "email-change-tests.cpp", "EmailChangeFlow.h", func(source string) string {
		return replaceApiOnce(t, "EmailChangeFlow.h", source,
			"answer.outcome == apierror::kRecheckDone && answer.hasResult && answer.complete;",
			"answer.outcome == apierror::kRecheckDone && answer.hasResult && answer.complete && !answer.failure.Failed();")
	}, "FAIL a confirmation the re-check found complete is done, never ended")
}

// WIN-6: a flow that forgets a request whose outcome was unknown leaves the
// change that may wait when the sheet closes.
func TestEmailChangeFlowCatchesAnUnknownRequestLeftWaiting(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "email-change-tests.cpp", "EmailChangeFlow.h", func(source string) string {
		return replaceApiOnce(t, "EmailChangeFlow.h", source,
			"(step_ == Step::NewEmail && sendUnknown_)", "false")
	}, "FAIL closing the sheet after it cancels the change that may wait")
}

// The sheet draws the flow and makes its calls through SdkEmailChangeSession;
// the steps are no longer the sheet's own.
func TestEmailChangeSheetRunsTheFlow(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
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
			"void ReadEmail(std::function<void(std::string)> done) override {",
			"sdk_.api().getNetworkUser(",
			"email = urnet::networkUserEmailSignIn(result->network_user);",
			"void Cancel() override {",
			"authEmailChangeCancel(",
			"sdk_.api().authEmailChangeAndRecheck(args,",
			"sdk_.api().authEmailChangeConfirmAndRecheck(",
			"args, newEmail,",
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
	// the keyed calls go only through the re-check helpers, and an answer
	// carries the sdk's kind, never the call's text (the answers have no field
	// for it: only a refusal's code and message)
	session := functionBody(sheets, "class SdkEmailChangeSession")
	requireNone(t, "SdkEmailChangeSession", session,
		"authEmailChange(args", "authEmailChangeConfirm(args", "= *err", "value_or(*err")
	if !strings.Contains(sheets, `#include "ApiErrorKindSdk.h"`) {
		t.Error(`SettingsSheets.cpp does not include "ApiErrorKindSdk.h"`)
	}
	// no step of the sheet's own is left beside the flow's
	requireNone(t, "SettingsSheets.h", StripComments(ReadAppSource(t, "SettingsSheets.h")),
		"void ApplySendCodes(", "void ApplyConfirm(std::optional<urnet::AuthEmailChangeConfirmResult>")
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="EmailChangeFlow.h" />`) {
		t.Error(`App.vcxproj: missing <ClInclude Include="EmailChangeFlow.h" />`)
	}
}
