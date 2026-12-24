// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The release list and last-result.json readers (Common/ReleaseJson.h and
// Common/UpdateResultJson.h), compiled and run by app/tools/update-json-tests.cpp.
// It builds with the committed nlohmann/json, as the provide protocol harness
// does.

// The Common headers the program includes.
var updateJsonHeaders = []string{
	"ReleaseJson.h", "ReleaseSelection.h", "UpdateFormats.h", "UpdateResult.h", "UpdateResultJson.h",
	"VersionGrammar.h",
}

func updateJsonTestProgram(t *testing.T, header string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("update json tests require a C++20 compiler: ", err)
	}
	jsonFlags := provideJsonFlags(t)
	root := tests.RepositoryRoot(t)
	includeDir := t.TempDir()
	for _, name := range updateJsonHeaders {
		data, err := os.ReadFile(filepath.Join(root, "app", "src", "Common", name))
		if err != nil {
			t.Fatal(err)
		}
		source := string(data)
		if name == header {
			changed := mutate(source)
			if changed == source {
				t.Fatalf("negative control did not change %s", header)
			}
			source = changed
		}
		if err := os.WriteFile(filepath.Join(includeDir, name), []byte(source), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(includeDir, "update-json-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}
	args = append(args, jsonFlags...)
	args = append(args, filepath.Join(root, "app", "tools", "update-json-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build update-json-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestUpdateJson(t *testing.T) {
	t.Parallel()
	program := updateJsonTestProgram(t, "", nil)
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("update json: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// A reader that trusts a field's type, takes one time for another, reads a
// mark that is not there as false, skips a check of the report, or a feed that
// is not urnetwork/windows's releases, fails a named check. Each control builds
// from its own copy of the headers, one after another.
func TestUpdateJsonRejectsLooserReaders(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name, header, old, replacement, want string
	}{
		{"immutable from any value", "ReleaseJson.h",
			`release.immutable = json_detail::Flag(item, "immutable");`,
			`release.immutable = item.contains("immutable");`,
			"a tag and an immutable mark of the wrong type read as empty and as not immutable"},
		{"immutable never read", "ReleaseJson.h",
			`release.immutable = json_detail::Flag(item, "immutable");`, "",
			"a published immutable release reads as one"},
		{"the publication time never read", "ReleaseJson.h",
			`release.publishedAt = json_detail::Text(item, "published_at");`, "",
			"its publication time is published_at"},
		{"the draft's creation time taken for the publication time", "ReleaseJson.h",
			`release.publishedAt = json_detail::Text(item, "published_at");`,
			`release.publishedAt = json_detail::Text(item, "created_at");`,
			"its publication time is published_at"},
		{"a publication time of any type", "ReleaseJson.h",
			`release.publishedAt = json_detail::Text(item, "published_at");`,
			`release.publishedAt = item.contains("published_at") ? item["published_at"].dump() : std::string{};`,
			"a null published_at reads as none"},
		{"the time of the last change never read", "ReleaseJson.h",
			`release.updatedAt = json_detail::Text(item, "updated_at");`, "",
			"its last change is updated_at"},
		{"the publication time taken for the last change", "ReleaseJson.h",
			`release.updatedAt = json_detail::Text(item, "updated_at");`,
			`release.updatedAt = json_detail::Text(item, "published_at");`,
			"its last change is updated_at"},
		{"a time of the last change of any type", "ReleaseJson.h",
			`release.updatedAt = json_detail::Text(item, "updated_at");`,
			`release.updatedAt = item.contains("updated_at") ? item["updated_at"].dump() : std::string{};`,
			"an updated_at that is not a string reads as none"},
		{"the package's upload time never read", "ReleaseJson.h",
			`.updatedAt = json_detail::Text(asset, "updated_at")});`, `.updatedAt = {}});`,
			"its assets keep their upload times"},
		{"the package's creation time taken for its upload", "ReleaseJson.h",
			`.updatedAt = json_detail::Text(asset, "updated_at")});`,
			`.updatedAt = json_detail::Text(asset, "created_at")});`,
			"its assets keep their upload times"},
		{"a release without a prerelease mark read as a release", "ReleaseJson.h",
			`release.prerelease = json_detail::NotFalse(item, "prerelease");`,
			`release.prerelease = json_detail::Flag(item, "prerelease");`,
			"a release without a prerelease mark is not offered"},
		{"a release without a draft mark read as published", "ReleaseJson.h",
			`release.draft = json_detail::NotFalse(item, "draft");`,
			`release.draft = json_detail::Flag(item, "draft");`,
			"a release without a draft mark is not offered"},
		{"a mark of another type read as false", "ReleaseJson.h",
			"return it == object.end() || !it->is_boolean() || it->get<bool>();",
			"return it == object.end() || (it->is_boolean() && it->get<bool>());",
			"a prerelease mark that is not the boolean false is a prerelease: null"},
		{"a missing mark read as false", "ReleaseJson.h",
			"return it == object.end() || !it->is_boolean() || it->get<bool>();",
			"return it != object.end() && (!it->is_boolean() || it->get<bool>());",
			"a release without the two marks reads as a draft and a prerelease"},
		{"report code from a string", "UpdateResultJson.h",
			"!code->is_number_unsigned() ||", "", `not a report: {"tag":"v2026.10.1-1060587890","code":"1060587890"`},
		{"the official feed back on urnetwork/build's nightlies", "ReleaseSelection.h",
			`.repo = "windows",`, `.repo = "build",`,
			"a nightly's URL on urnetwork/build is not the official feed's"},
		{"report not checked", "UpdateResultJson.h",
			"if (!IsWellFormed(result, tagPrefix)) return std::nullopt;", "(void)tagPrefix;",
			"not a report: {\"tag\":\"latest\""},
	}
	for _, c := range cases {
		program := updateJsonTestProgram(t, c.header, func(source string) string {
			if strings.Count(source, c.old) != 1 {
				return source
			}
			return strings.Replace(source, c.old, c.replacement, 1)
		})
		output, err := exec.Command(program).CombinedOutput()
		if err == nil || !strings.Contains(string(output), c.want) {
			t.Errorf("%s: negative control was not detected (want %q): %v\n%s", c.name, c.want, err, output)
		}
	}
}
