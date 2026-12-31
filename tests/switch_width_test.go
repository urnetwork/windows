package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// A switch without words is as wide as its track. WinUI's template keeps the words' room, 154, even at a minimum width
// of 0: the switch then stood 110 left of its row's end, and the row's words were cut for it.
func TestSwitchesWithoutWordsAreAsWideAsTheirTrack(t *testing.T) {
	root := filepath.Join("..", "app", "src", "App")
	source, err := os.ReadFile(filepath.Join(root, "App.xaml"))
	if err != nil {
		t.Fatal(err)
	}
	_, style, found := strings.Cut(string(source), `<Style x:Key="UrSwitchToggleStyle"`)
	if !found {
		t.Fatal("App.xaml has no UrSwitchToggleStyle")
	}
	style, _, _ = strings.Cut(style, "</Style>")
	if !strings.Contains(style, `<Setter Property="Width" Value="44" />`) {
		t.Error("UrSwitchToggleStyle gives no width of 44")
	}

	made := regexp.MustCompile(`(\w+)\.OnContent\(winrt::box_value\((?:winrt::)?hstring\(L""\)\)\)`)
	err = filepath.WalkDir(root, func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for _, m := range made.FindAllStringSubmatch(string(source), -1) {
			if !strings.Contains(string(source), m[1]+".Width(") {
				t.Errorf("%s makes the switch %s without words and gives it no width", path, m[1])
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
}
