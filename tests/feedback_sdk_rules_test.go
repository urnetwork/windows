// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The feedback form follows the sdk's rules (owner, 2026-12-08: "Fix now,
// through the SDK"), read from SettingsPage.cpp with its comments blanked so
// prose can neither satisfy nor fail a check:
//   - Send is enabled for text or a rating (urnet::feedbackSendEnabled), and
//     every edit of either reads it again. It was enabled for an empty form,
//     which sent feedback with no text and no stars.
//   - what goes out is the sdk's (urnet::feedbackSendArgsForForm), which
//     sends no rating as star_count 0. The RatingControl's -1 went out as is.
//   - a failure is the sdk's kind (urnet::feedbackSendErrorKindFor), shown as
//     the app's own line by the call's kind (apierror::FailureOf,
//     FeedbackSendFailureFor). The transport error's text was shown raw.
//   - the email reason clears through the sdk's rule
//     (urnet::feedbackEmailReasonAfterSend), not the page's own copy.

func feedbackSettingsSource(t *testing.T) string {
	t.Helper()
	return StripComments(ReadAppSource(t, "SettingsPage.cpp"))
}

func TestFeedbackSendEnabledIsTheSdksRule(t *testing.T) {
	source := feedbackSettingsSource(t)
	apply := DefinitionBody(t, "SettingsPage.cpp", source, "void SettingsPage::ApplyFeedbackSendButton()")
	if !strings.Contains(apply, "urnet::feedbackSendEnabled(") {
		t.Error("ApplyFeedbackSendButton does not ask the sdk (urnet::feedbackSendEnabled) whether the form can be sent")
	}
	if !strings.Contains(apply, "FeedbackSendButtonFor(feedbackSending_, formSendable)") {
		t.Error("the Send button is not gated on the sdk's answer (FeedbackSendButtonFor(feedbackSending_, formSendable))")
	}
	constructor := DefinitionBody(t, "SettingsPage.cpp", source, "SettingsPage::SettingsPage(")
	for _, edit := range []string{"FeedbackText().TextChanged(", "FeedbackRating().ValueChanged("} {
		at := strings.Index(constructor, edit)
		if at < 0 {
			t.Errorf("the constructor does not re-read Send on %s", edit)
			continue
		}
		registration := constructor[at:]
		if end := strings.Index(registration, ";"); 0 <= end {
			registration = registration[:end]
		}
		if !strings.Contains(registration, "ApplyFeedbackSendButton()") {
			t.Errorf("%s does not re-apply the Send button", edit)
		}
	}
}

func TestFeedbackSendGoesOutAsTheSdkBuildsIt(t *testing.T) {
	source := feedbackSettingsSource(t)
	send := DefinitionBody(t, "SettingsPage.cpp", source, "void SettingsPage::OnSendFeedback(")
	if !strings.Contains(send, "urnet::feedbackSendArgsForForm(") {
		t.Error("OnSendFeedback does not build the feedback with the sdk (urnet::feedbackSendArgsForForm)")
	}
	// the page's own copy of the star mapping sent the control's -1
	if strings.Contains(send, "star_count =") || strings.Contains(send, "FeedbackRating().Value()") {
		t.Error("OnSendFeedback sets star_count from the rating control itself")
	}
	if strings.Contains(send, "needs.other") {
		t.Error("OnSendFeedback builds the feedback's text itself")
	}
}

func TestFeedbackSendFailureIsTheSdksKind(t *testing.T) {
	source := feedbackSettingsSource(t)
	send := DefinitionBody(t, "SettingsPage.cpp", source, "void SettingsPage::OnSendFeedback(")
	if !strings.Contains(send, "urnet::feedbackSendErrorKindFor(") {
		t.Error("OnSendFeedback does not judge the answer with the sdk (urnet::feedbackSendErrorKindFor)")
	}
	for _, raw := range []string{"to_hstring(error", "to_hstring(*err", "to_hstring(err", "Widen(error", "Widen(*err"} {
		if strings.Contains(send, raw) {
			t.Errorf("OnSendFeedback shows the transport error's text (%s)", raw)
		}
	}
	for _, want := range []string{
		"const apierror::ApiFailure failure = apierror::FailureOf(err);",
		"FeedbackSendFailureFor(failure.kind);",
		"Loc(failureLine.lineKey)",
	} {
		if !strings.Contains(send, want) {
			t.Errorf("a failed send does not show the app's own line by the call's kind (%s)", want)
		}
	}
	if !strings.Contains(StripComments(ReadAppSource(t, "FeedbackSendState.h")), `"error_sending_feedback"`) {
		t.Error(`FeedbackSendState.h no longer words a failed send (error_sending_feedback)`)
	}
}

func TestFeedbackEmailReasonClearsByTheSdksRule(t *testing.T) {
	source := feedbackSettingsSource(t)
	send := DefinitionBody(t, "SettingsPage.cpp", source, "void SettingsPage::OnSendFeedback(")
	if !strings.Contains(send, "urnet::feedbackEmailReasonAfterSend(") {
		t.Error("OnSendFeedback does not clear the email reason through the sdk (urnet::feedbackEmailReasonAfterSend)")
	}
	if strings.Contains(send, "feedbackEmailReason_.clear()") || strings.Contains(send, "feedbackEmailReason_ == ") {
		t.Error("OnSendFeedback keeps its own copy of the email reason's clearing")
	}
}
