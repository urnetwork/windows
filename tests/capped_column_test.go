package tests

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// A scroller centres a capped child by the width it asked for and then gives it the whole cap: with short rows Invite
// friends and Sessions stood aside and ran out of the window. A grid between the two fills, and centres the child.
func TestNoCappedColumnIsAScrollersOwnChild(t *testing.T) {
	comment := regexp.MustCompile(`(?s)<!--.*?-->`)
	child := regexp.MustCompile(`<ScrollViewer\b[^>]*[^/>]>\s*(<[\w:]+\b[^>]*>)`)
	seen := 0
	err := filepath.WalkDir(filepath.Join("..", "app", "src", "App"), func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".xaml" {
			return err
		}
		source, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		for _, m := range child.FindAllStringSubmatch(comment.ReplaceAllString(string(source), ""), -1) {
			seen++
			// one that isn't stretched keeps the width it asked for
			if strings.Contains(m[1], " MaxWidth=") && !regexp.MustCompile(`\sHorizontalAlignment="(Left|Center|Right)"`).MatchString(m[1]) {
				t.Errorf("%s: put a Grid between the ScrollViewer and %s", path, m[1])
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if seen == 0 {
		t.Error("no ScrollViewer with a child was found")
	}
}
