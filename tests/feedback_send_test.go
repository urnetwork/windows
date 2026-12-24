// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the feedback Send button spec (App/FeedbackSendState.h):
// while the request is out the button must read "Sending…" and stay disabled,
// not sit as a dead "Send".
func TestFeedbackSendButton(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("feedback send tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "feedback-send-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "feedback-send-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build feedback send tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("feedback send button: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The negative control: a header that words a send whose outcome is unknown as
// a plain failure, which invites a second feedback, is caught.
func TestFeedbackSendFailureCatchesAnUnknownOutcomeAsAFailure(t *testing.T) {
	t.Parallel()
	requireApiSpecFailure(t, "feedback-send-tests.cpp", "FeedbackSendState.h", func(source string) string {
		return replaceApiOnce(t, "FeedbackSendState.h", source,
			`if (apierror::MayHaveTakenEffect(callKind)) return {"feedback_send_outcome_unknown", true};`,
			`if (apierror::MayHaveTakenEffect(callKind)) return {"error_sending_feedback", false};`)
	}, "FAIL failure: outcome_unknown says it couldn't confirm the feedback was sent")
	if !strings.Contains(StripComments(ReadAppSource(t, "FeedbackSendState.h")), `#include "ApiErrorKind.h"`) {
		t.Error("FeedbackSendState.h does not read the sdk's kinds (ApiErrorKind.h)")
	}
}
