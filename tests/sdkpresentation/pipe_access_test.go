// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os/exec"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

func pipeJsonFlags(t *testing.T) []string {
	t.Helper()
	return []string{"-isystem", jsonIncludeDir(t, tests.RepositoryRoot(t))}
}

// Execute the connection spec (Common/PipeLines.h behind the gate): every verb
// from a refused client, a read included, is answered with the refusal and
// never reaches the handler; the controller is served every verb.
func TestControlPipeRefusesEveryVerbFromAnotherUser(t *testing.T) {
	t.Parallel()
	program := tests.PipeTestProgram(t, "pipe-lines-tests.cpp", nil, pipeJsonFlags(t)...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("pipe lines: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The defect at the connection: a handler reached before (or without) the
// screen. Skip the screen and the proof of concept must reach the handler.
func TestControlPipeLinesRejectsServingBeforeTheScreen(t *testing.T) {
	t.Parallel()
	tests.RequirePipeSpecFailure(t, "pipe-lines-tests.cpp", map[string]func(string) string{
		"PipeLines.h": func(source string) string {
			return strings.Replace(source,
				"if (!pipeaccess::Admitted(admission)) {",
				"if (false) {", 1)
		},
	}, "no request of the other user reached the handler", pipeJsonFlags(t)...)
}
