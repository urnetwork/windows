// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// "Still working…" beside a keyed call's busy control (owner decision 8: the
// sdk retries a keyed call for up to a minute and its deadline is the only
// cut-off; the app puts no timer of its own on the call, and says "Still
// working…" after about 10 s). The sign-up steps draw theirs on their page's
// tick (sign_up_flow_test.go); every other keyed call a person starts keeps an
// App/StillWorkingLine.h, started as its call starts and stopped on its
// answer or as its sheet closes.

// Each sheet places the line under or beside its busy control, starts it as
// its call starts (before the call, where the call may answer at once) and
// stops it on the answer, and the flows' sheets stop it as they close.
func TestKeyedCallSheetsSayStillWorkingWhileTheirCallRuns(t *testing.T) {
	sources := map[string]string{}
	for _, name := range []string{
		"SettingsSheets.cpp", "ApiKeysPage.cpp", "SettingsPage.cpp", "BittensorKeySheets.cpp", "BalanceSheets.cpp",
	} {
		sources[name] = StripComments(ReadAppSource(t, name))
	}
	for _, c := range []struct {
		file      string
		signature string
		// in order
		wants []string
	}{
		// the sign-in code sheet: under Create and its ring
		{"SettingsSheets.cpp", "void AuthCodeSheet::Build(", []string{
			"content.Children().Append(actionRow);", "content.Children().Append(stillWorking_.Line());"}},
		{"SettingsSheets.cpp", "void AuthCodeSheet::Create(", []string{
			"creating_ = true;", "stillWorking_.Start();", "sdk_.api().authCodeCreate(args,"}},
		{"SettingsSheets.cpp", "void AuthCodeSheet::ApplyResult(", []string{
			"creating_ = false;", "stillWorking_.Stop();"}},
		// the email change, both steps: under the sheet's line, stopped when
		// the flow is no longer busy (its answer redraws the sheet) and as the
		// sheet closes, whose late answer the flow keeps from the sheet
		{"SettingsSheets.cpp", "void EmailChangeSheet::Build(", []string{
			"content.Children().Append(errorText_);", "content.Children().Append(stillWorking_.Line());",
			"self->stillWorking_.Stop();", "self->flow_->Close();"}},
		{"SettingsSheets.cpp", "void EmailChangeSheet::SendCodes()", []string{
			"flow_->Send(email);", "if (flow_->Busy()) stillWorking_.Start();", "Render();"}},
		{"SettingsSheets.cpp", "void EmailChangeSheet::Confirm()", []string{
			"flow_->Confirm(", "if (flow_->Busy()) stillWorking_.Start();", "Render();"}},
		{"SettingsSheets.cpp", "void EmailChangeSheet::Render()", []string{
			"const bool busy = flow_->Busy();", "if (!busy) stillWorking_.Stop();"}},
		// the payout wallet disconnect, the code request and the disconnect
		{"SettingsSheets.cpp", "void WalletDisconnectSheet::Build(", []string{
			"content.Children().Append(errorText_);", "content.Children().Append(stillWorking_.Line());",
			"self->stillWorking_.Stop();", "self->flow_->Close();"}},
		{"SettingsSheets.cpp", "void WalletDisconnectSheet::SendCode()", []string{
			"flow_->SendCode();", "if (flow_->Busy()) stillWorking_.Start();", "Render();"}},
		{"SettingsSheets.cpp", "void WalletDisconnectSheet::Disconnect()", []string{
			"flow_->Disconnect(typed);", "if (flow_->Busy()) stillWorking_.Start();", "Render();"}},
		{"SettingsSheets.cpp", "void WalletDisconnectSheet::Render()", []string{
			"const bool busy = flow_->Busy();", "if (!busy) stillWorking_.Stop();"}},
		// the API key create: under its ring, started before the call, whose
		// failure to start answers at once, and stopped when the sheet closes
		{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Build(", []string{
			"namePanel_.Children().Append(ring_);", "namePanel_.Children().Append(stillWorking_.Line());"}},
		{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Submit()", []string{
			"if (!name) return;", "stillWorking_.Start();", "try {", "Sdk().api().createApiKey(args,"}},
		{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Apply(", []string{
			"stillWorking_.Stop();", "flow_.Apply(outcome);"}},
		{"ApiKeysPage.cpp", "void ApiKeyCreateSheet::Clear()", []string{
			"flow_.Close();", "stillWorking_.Stop();"}},
		// the feedback send: under Send, in the answer the window's weak
		// reference resolves
		{"SettingsPage.cpp", "void SettingsPage::OnSendFeedback(", []string{
			"SetFeedbackSending(true);", "feedbackStillWorking_.Start();", "Sdk().api().sendFeedback(",
			"if (!self) return;", "page.SetFeedbackSending(false);", "page.feedbackStillWorking_.Stop();"}},
		// Claim now: under its button while it runs, started before the call,
		// which answers at once without a device
		{"BittensorKeySheets.cpp", "void ClaimRelaySheet::ApplyState(", []string{
			"children.Append(claim);", "if (claiming_) children.Append(stillWorking_.Line());"}},
		{"BittensorKeySheets.cpp", "void ClaimRelaySheet::StartClaimNow(", []string{
			"claiming_ = true;", "stillWorking_.Start();", "claimNow_(", "if (!self) return;",
			"self->claiming_ = false;", "self->stillWorking_.Stop();"}},
		// a signing that holds the Key screen: under its notice and under the two
		// words' button
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::BuildMain(", []string{
			`Loc("bittensor_key_signing")`, "children.Append(stillWorking_.Line());", "break;"}},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::BuildConfirm(", []string{
			"children.Append(confirmButton_);", "children.Append(stillWorking_.Line());"}},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::Refresh(", []string{
			"BuildMain();", "BuildConfirm();", "if (screen_.busy) {", "stillWorking_.Start();", "stillWorking_.Stop();"}},
		{"BittensorKeySheets.cpp", "void BittensorKeySheet::Build(", []string{
			"self->closed_ = true;", "self->stillWorking_.Stop();"}},
		// the balance code redeem: under the code
		{"BalanceSheets.cpp", "void RedeemCodeSheet::Build(", []string{
			"formPanel_.Children().Append(errorText_);", "formPanel_.Children().Append(stillWorking_.Line());"}},
		{"BalanceSheets.cpp", "void RedeemCodeSheet::Submit(", []string{
			"redeeming_ = true;", "stillWorking_.Start();", "sdk_.api().redeemBalanceCodeAndClassify("}},
		{"BalanceSheets.cpp", "void RedeemCodeSheet::ApplyResult(", []string{
			"redeeming_ = false;", "stillWorking_.Stop();"}},
		// the answer to the trial question, which holds the upgrade sheet: under
		// its ring
		{"BalanceSheets.cpp", "void UpgradeSheet::Build(", []string{
			"trialPanel_.Children().Append(trialRing_);", "trialPanel_.Children().Append(trialStillWorking_.Line());"}},
		{"BalanceSheets.cpp", "void UpgradeSheet::ApplyTrialQuestion(", []string{
			"if (!trialquestion::Answering(view)) {", "trialStillWorking_.Stop();",
			"} else if (!trialquestion::Answering(trialView_)) {", "trialStillWorking_.Start();",
			"trialView_ = std::move(view);"}},
		{"BalanceSheets.cpp", "void UpgradeSheet::LeaveTrialQuestion(", []string{
			"trialStillWorking_.Stop();", "EndTrialQuestion();"}},
	} {
		body := functionBody(sources[c.file], c.signature)
		if body == "" {
			t.Errorf("%s no longer defines %s", c.file, c.signature)
			continue
		}
		at := 0
		for _, want := range c.wants {
			next := strings.Index(body[at:], want)
			if next < 0 {
				t.Errorf("%s: missing, or out of order: %s", c.signature, want)
				break
			}
			at += next + len(want)
		}
	}

	// the sheets keep one each; the feedback form's is the markup's line,
	// under Send
	for _, c := range []struct {
		file   string
		member string
		count  int
	}{
		{"SettingsSheets.h", "StillWorkingLine stillWorking_;", 3},
		{"ApiKeysPage.h", "StillWorkingLine stillWorking_;", 1},
		{"BittensorKeySheets.h", "StillWorkingLine stillWorking_;", 2},
		{"BalanceSheets.h", "StillWorkingLine stillWorking_;", 1},
		{"BalanceSheets.h", "StillWorkingLine trialStillWorking_;", 1},
		{"SettingsPage.h", "urnw::StillWorkingLine feedbackStillWorking_;", 1},
	} {
		header := StripComments(ReadAppSource(t, c.file))
		if got := strings.Count(header, c.member); got != c.count {
			t.Errorf("%s declares %s %d times, want %d", c.file, c.member, got, c.count)
		}
		if !strings.Contains(header, `#include "StillWorkingLine.h"`) {
			t.Errorf(`%s does not include "StillWorkingLine.h"`, c.file)
		}
	}
	if !strings.Contains(sources["SettingsPage.cpp"], "feedbackStillWorking_(window.FeedbackStillWorkingText())") {
		t.Error("SettingsPage's feedback line is not the markup's FeedbackStillWorkingText")
	}
	markup := ReadAppSource(t, "MainWindow.xaml")
	send := strings.Index(markup, `<Button x:Name="SendFeedbackButton"`)
	line := strings.Index(markup, `<TextBlock x:Name="FeedbackStillWorkingText"`)
	info := strings.Index(markup, `<muxc:InfoBar x:Name="SupportInfo"`)
	if send < 0 || line < 0 || info < 0 || !(send < line && line < info) {
		t.Error("MainWindow.xaml: FeedbackStillWorkingText must sit under the Send button, ahead of the feedback's bar")
	} else if tag := markup[line : line+strings.Index(markup[line:], "/>")]; !strings.Contains(tag, `Visibility="Collapsed"`) {
		t.Error("MainWindow.xaml: FeedbackStillWorkingText takes room before it shows")
	}
}

// The line reads the setting and the key, never a delay of its own; its one
// timer only draws it, holds it weakly and stops with its owner; and nothing
// in it ends, repeats or cancels a call.
func TestStillWorkingLineOnlyDrawsItsLine(t *testing.T) {
	helper := StripComments(ReadAppSource(t, "StillWorkingLine.h"))
	for _, want := range []string{
		`#include "ApiErrorKind.h"`,
		"apierror::DefaultKeyedCallProgressSettings()",
		"apierror::ShowStillWorking(true, *state->startedAt, now, state->settings)",
		"Localized(apierror::kStillWorkingKey)",
		"std::chrono::milliseconds(state->settings.stillWorkingAfterMillis)",
		"state->timer.IsRepeating(false);",
		"[weak = std::weak_ptr<State>(state)]",
		"if (auto locked = weak.lock()) Draw(locked);",
	} {
		if !strings.Contains(helper, want) {
			t.Errorf("StillWorkingLine.h: missing %s", want)
		}
	}
	for _, c := range []struct {
		signature string
		wants     []string
	}{
		// a call already running keeps its start
		{"void Start()", []string{"if (state_->startedAt) return;", "state_->startedAt = std::chrono::steady_clock::now();"}},
		{"void Stop()", []string{"state_->startedAt.reset();", "state_->timer.Stop();", "Show(*state_, false);"}},
		{"~StillWorkingLine()", []string{"state_->timer.Stop();"}},
	} {
		body := functionBody(helper, c.signature)
		if body == "" {
			t.Errorf("StillWorkingLine.h no longer defines %s", c.signature)
			continue
		}
		for _, want := range c.wants {
			if !strings.Contains(body, want) {
				t.Errorf("StillWorkingLine::%s: missing %s", c.signature, want)
			}
		}
	}
	// nothing ends, repeats or cancels a call: the line knows none
	for _, forbidden := range []string{
		"Sdk(", "api()", "flow_", "Cancel", "Retry", "Continue", "Hide(", "IsRepeating(true)",
		"stillWorkingAfterMillis =",
	} {
		if strings.Contains(helper, forbidden) {
			t.Errorf("StillWorkingLine.h: %s; the line must only draw itself", forbidden)
		}
	}
	if literal := regexp.MustCompile(`(?:milliseconds|seconds)\s*[({]\s*\d`).FindString(helper); literal != "" {
		t.Errorf("StillWorkingLine.h waits a literal %s...; the delay is the setting's", literal)
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="StillWorkingLine.h" />`) {
		t.Error(`App.vcxproj does not list <ClInclude Include="StillWorkingLine.h" />`)
	}
}
