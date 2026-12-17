// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path/filepath"
	"regexp"
	"testing"
)

// The identity key section names its key plainly (owner, 2026-12-09: "Rename
// to "Identity key" now"). Settings and its identity sheet show a fingerprint of
// this device's identity key, a classical Ed25519 key, but both were titled
// "Post Quantum Provider Identity", in every language:
//   - the section heading and the sheet's title are the post_quantum_identity
//     resource;
//   - it reads "Identity key" in the neutral catalog, and no catalog's says
//     post-quantum.

// "quantum" in the catalogs' languages, as their post-quantum strings spell it
var identityKeyTitleQuantum = regexp.MustCompile(`(?i)quant|kvant|kwant|kuant|cuánt|quânt|κβαντ|квант|كموم|کوانتوم|קוונט|क्वांटम|量子|양자|ควอนตัม|lượng tử`)

func TestIdentityKeyTitleIsTheResource(t *testing.T) {
	page := stripComments(readAppSource(t, "SettingsPage.cpp"))
	section := definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::BuildIdentitySection(Panel const& host) {")
	provideRequire(t, "SettingsPage::BuildIdentitySection", section, `Heading(host, Loc("post_quantum_identity"), hstring{});`)
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	build := definitionBody(t, "SettingsSheets.cpp", sheets, "void PostQuantumIdentitySheet::Build(XamlRoot const& root) {")
	provideRequire(t, "PostQuantumIdentitySheet::Build", build, `dialog_ = MakeSheet(root, Loc("post_quantum_identity"));`)
}

func TestIdentityKeyTitleInEveryCatalog(t *testing.T) {
	root := repositoryRoot(t)
	catalogs, err := filepath.Glob(filepath.Join(root, "app", "src", "App", "Strings", "*", "Resources.resw"))
	if err != nil {
		t.Fatal(err)
	}
	if len(catalogs) < 2 {
		t.Fatalf("found %d catalogs", len(catalogs))
	}
	for _, catalog := range catalogs {
		locale := filepath.Base(filepath.Dir(catalog))
		title := reswValue(t, root, locale, "post_quantum_identity")
		if title == "" {
			t.Errorf("%s: no post_quantum_identity", locale)
		}
		if identityKeyTitleQuantum.MatchString(title) {
			t.Errorf("%s: the identity key title says post-quantum: %s", locale, title)
		}
	}
	if title := reswValue(t, root, "en", "post_quantum_identity"); title != "Identity key" {
		t.Errorf("en: the identity key title is %q", title)
	}
}
