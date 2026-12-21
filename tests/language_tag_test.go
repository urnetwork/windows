// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the portable language tag spec: the first language of
// MRT's semicolon-separated Language qualifier.
func TestLanguageTag(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("language tag tests require a C++20 compiler: ", err)
	}
	appDir := filepath.Join(RepositoryRoot(t), "app")
	program := filepath.Join(t.TempDir(), "language-tag-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(appDir, "src", "App"),
		filepath.Join(appDir, "tools", "language-tag-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build language tag tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("language tag: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The Windows app's events never reached the server: PrimaryLanguage returned
// MRT's Language qualifier as it is, the user's languages separated by
// semicolons, and the client events carried that list as their locale, which
// the server refuses (POST /client/events: a locale is one token), finally.
// PrimaryLanguage returns the list's first language.
func TestPrimaryLanguageIsTheQualifierListsFirstLanguage(t *testing.T) {
	localization := ReadAppSource(t, "Localization.cpp")
	definition := strings.Index(localization, "std::string PrimaryLanguage() {")
	if definition < 0 {
		t.Fatal("Localization.cpp does not define PrimaryLanguage")
	}
	body := localization[definition:]
	body = body[:strings.Index(body, "\n}\n")]
	if !strings.Contains(localization, `#include "LanguageTag.h"`) {
		t.Fatal("Localization.cpp does not include LanguageTag.h")
	}
	lookup := strings.Index(body, `QualifierValues().Lookup(L"Language")`)
	if lookup < 0 {
		t.Fatal("PrimaryLanguage no longer reads MRT's Language qualifier")
	}
	if !strings.Contains(body[lookup:], "FirstLanguageTag(Narrow(std::wstring{value}))") {
		t.Fatal("PrimaryLanguage returns MRT's Language qualifier list instead of its first language")
	}
	if strings.Contains(body, "return Narrow(std::wstring{value});") {
		t.Fatal("PrimaryLanguage still returns the whole Language qualifier")
	}
}
