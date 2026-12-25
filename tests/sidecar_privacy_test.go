// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Settings > Privacy with a long list (T40): it can be searched, and a decision names the row
// and not its place, which is another one while something narrows the list.
func TestSidecarPrivacyActsOnTheRowItShows(t *testing.T) {
	const name = "PrivacyScreen.cpp"
	page := stripComments(readAppSource(t, "Sidecar/Areas/Settings/"+name))

	provideRequire(t, name, page, "index = found.Index](bool keep, bool all) {", "c.decide(version, index, keep, all);",
		"index = secret.Index, version = shown_->version] {", "c.erase(version, index);")
	for _, place := range []string{"- found.begin()", "- saved.begin()"} {
		if strings.Contains(page, place) {
			t.Errorf("%s acts on a row by its place in the list (%s)", name, place)
		}
	}

	// the field stays while something narrows the list, also once the list is short again
	provideRequireOrder(t, name, page, "if (!shown_->now.Split && !Narrows()) return;", ".part = kit::Search{")
	provideRequire(t, name, page, "c.setSearch(query);", "c.setSection(section);", "if (Narrows()) Narrow();",
		`"private_no_matches"`)
}
