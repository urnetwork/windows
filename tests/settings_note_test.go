package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// A setting's explanation is read whole. The settings pane's row had a list row's fixed height and one trimmed line for
// it: beside a second pane every explanation of a sentence ended in an ellipsis, with no way to read the rest.
func TestASettingsExplanationWraps(t *testing.T) {
	source, err := os.ReadFile(filepath.Join("..", "app", "src", "App", "SettingsSheets.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	_, body, found := strings.Cut(string(source), "Grid Row(Panel const& host, IconElement const& leading, hstring const& label,\n")
	if !found {
		t.Fatal("SettingsSheets.cpp has no Row with a leading mark")
	}
	pane, _, _ := strings.Cut(body, "\n  Grid row;\n")
	for _, want := range []string{
		"pane.note.TextWrapping(TextWrapping::Wrap);",
		"pane.note.TextTrimming(TextTrimming::None);",
		"pane.root.MinHeight(pane.root.Height());",
		"pane.root.Height(std::numeric_limits<double>::quiet_NaN());",
	} {
		if !strings.Contains(pane, want) {
			t.Errorf("a settings pane's row lacks %s", want)
		}
	}
}
