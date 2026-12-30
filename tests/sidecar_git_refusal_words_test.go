package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The sdk's ids that begin with name, without those that need no words here.
func sidecarIdsWithWords(t *testing.T, file, name string, silent ...string) []string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(sdkSourceDirectory(t), file))
	if os.IsNotExist(err) {
		t.Skipf("no sdk %s beside this repository (set URNETWORK_SDK_SOURCE)", file)
	} else if err != nil {
		t.Fatal(err)
	}
	ids := []string{}
	for _, found := range regexp.MustCompile(`(?m)^\t(`+name+`\w+) += "`).FindAllStringSubmatch(string(data), -1) {
		if !slices.Contains(silent, strings.TrimPrefix(found[1], name)) {
			ids = append(ids, found[1])
		}
	}
	return ids
}

// Each id has a row, whose words no other id has.
func requireWordsOfItsOwn(t *testing.T, source, row string, ids []string) {
	t.Helper()
	said := map[string]string{}
	for _, id := range ids {
		found := regexp.MustCompile(strings.ReplaceAll(row, "ID", id)).FindStringSubmatch(source)
		if found == nil {
			t.Errorf("%s has no words", id)
		} else if other := said[found[1]]; other != "" {
			t.Errorf("%s says %s, as %s does", id, found[1], other)
		} else {
			said[found[1]] = id
		}
	}
}

// Every refusal of Git and sign-ins has words of its own: one without them read "Something
// went wrong".
func TestSidecarGitRefusalsHaveWords(t *testing.T) {
	// HostChanged names its host, Failed is the failure itself, and only ur.io is told OwnNever
	ids := sidecarIdsWithWords(t, "sidecar_git_snapshot.go", "SidecarGitRefused", "None", "HostChanged", "Failed", "OwnNever")
	if len(ids) < 26 {
		t.Fatalf("the sdk's refusals weren't found: %v", ids)
	}
	source := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/GitWords.cpp"))
	ProvideRequire(t, "GitWords.cpp", source, `Say("git_refused_host_changed", `)
	requireWordsOfItsOwn(t, source, `urnet::ID\) return Loc\("(\w+)"\)`, ids)
}

// A run's due time says who set it, whoever that is.
func TestSidecarDeadlineSourcesHaveWords(t *testing.T) {
	ids := sidecarIdsWithWords(t, "sidecar_run_deadline_view_controller.go", "SidecarRunDue", "None")
	if len(ids) < 6 {
		t.Fatalf("the sdk's sources of a deadline weren't found: %v", ids)
	}
	requireWordsOfItsOwn(t, StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/BotWords.cpp")), `urnet::ID\) from = Loc\("(\w+)"\)`, ids)
}
