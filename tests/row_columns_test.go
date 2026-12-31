package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// Row has two forms, a card's and a settings pane's, and ValueActionRow widens the last column of what it gets. The
// pane's form once gave the part for the trailing control, which has no columns: the app died while it built its window.
func TestARowGivesTheGridOfItsColumns(t *testing.T) {
	root := filepath.Join("..", "app", "src", "App")
	source, err := os.ReadFile(filepath.Join(root, "SettingsSheets.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	_, body, found := strings.Cut(string(source), "Grid Row(Panel const& host, IconElement const& leading, hstring const& label,\n")
	if !found {
		t.Fatal("SettingsSheets.cpp has no Row with a leading mark")
	}
	body, _, _ = strings.Cut(body, "\n}\n")
	var given []string
	for _, m := range regexp.MustCompile(`return ([^;]+);`).FindAllStringSubmatch(body, -1) {
		given = append(given, m[1])
	}
	if want := []string{"pane.root.Child().as<Grid>()", "row"}; !slices.Equal(given, want) {
		t.Errorf("Row gives %q, want the grids that hold the columns: %q", given, want)
	}

	// columns of what a helper gives, not of a grid made in the same place: only Row's are known to be there
	taken := regexp.MustCompile(`(\w+)\([^;{}]*\)\s*\.(Column|Row)Definitions\(\)`)
	err = filepath.WalkDir(root, func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for _, m := range taken.FindAllStringSubmatch(string(source), -1) {
			if m[1] != "Row" {
				t.Errorf("%s takes columns or rows from what %s gives; does every form of it have them?", path, m[1])
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
}
