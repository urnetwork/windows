// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"bytes"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"
)

// The browser approval ("Continue in browser") is removed from the Windows app
// (owner, 2026-12-09). Its page was served from a host that is retired, and the app
// must not name that host, ask its page for a descriptor, or carry the switch that
// turned the action on. The words below were the approval's alone: the retired host
// and the paths of its page, the build flag and the constants of the page's origin,
// and the sdk's fetch of the descriptor. None may appear anywhere in the app's
// source (app/: the sources, the project files, the installer, the scripts and the
// tools' specs), comments included, because a comment that names the host is a host
// someone copies back. The browser sign-in sheet's paste flow, which opens ur.io, is
// not the approval and is pinned in browser_sign_in_sheet_test.go.
var browserApprovalWords = []string{
	"beta.app.ur.network",    // the retired host the approval page was served from
	"/login-app",             // the approval page
	"approval-contract.json", // the page's descriptor
	"kBrowserApprovalEnabled",
	"URN_APPROVAL_ORIGIN",
	"URN_APPROVAL_TEST_ORIGIN",
	"kApprovalOriginIsATest",
	"kApprovalPageUrl",
	"kApprovalDescriptorUrl",
	"kApprovalHost",
	"urnet_fetch_approval_page_descriptor",
}

// The approval's own files: deleted, and named by no project file, include or script.
var browserApprovalFiles = []string{
	"app/src/App/UrIoApproval.h",
	"app/src/App/ApprovalCheck.h",
	"app/src/App/ApprovalCheck.cpp",
	"app/src/App/ApprovalDescriptor.h",
	"app/src/App/ApprovalNetwork.h",
	"app/src/App/ApprovalUnseal.h",
	"app/src/App/BrowserApprovalSheet.h",
	"app/src/App/BrowserApprovalSheet.cpp",
	"app/tools/ur-io-approval-tests.cpp",
	"app/tools/approval-descriptor-tests.cpp",
	"app/tools/approval-network-tests.cpp",
	"app/tools/approval-interop-tests.cpp",
	"app/tools/approval-vector.h",
}

// Directories under app/ that hold no source of the app's own: build output, packages,
// and the third-party trees, where fetch-deps.ps1 also puts the sdk's built header.
var browserApprovalSkippedDirs = map[string]bool{
	"Generated Files": true, "x64": true, "ARM64": true, "bin": true, "obj": true, "build": true,
	"packages": true, "vcpkg_installed": true, ".vs": true, "third_party": true,
}

// The text files under app/, keyed by their slash-separated path from the repository
// root. A file with a NUL byte in its first 8,000 bytes is binary (an icon, a font) and
// is not text that names anything; a build log is not source.
func browserApprovalAppFiles(t *testing.T) map[string][]byte {
	t.Helper()
	root := repositoryRoot(t)
	files := map[string][]byte{}
	err := filepath.WalkDir(filepath.Join(root, "app"), func(path string, entry os.DirEntry, walkErr error) error {
		if walkErr != nil {
			return walkErr
		}
		if entry.IsDir() {
			if browserApprovalSkippedDirs[entry.Name()] {
				return filepath.SkipDir
			}
			return nil
		}
		if strings.EqualFold(filepath.Ext(path), ".log") {
			return nil
		}
		data, err := os.ReadFile(path)
		if err != nil {
			return err
		}
		if bytes.IndexByte(data[:min(len(data), 8000)], 0) >= 0 {
			return nil
		}
		relative, err := filepath.Rel(root, path)
		if err != nil {
			return err
		}
		files[filepath.ToSlash(relative)] = data
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if len(files) < 400 {
		t.Fatalf("only %d text files were found under app/; update this contract", len(files))
	}
	return files
}

// The words of `words` that `data` names, whatever their case.
func browserApprovalWordsIn(data []byte, words []string) []string {
	text := bytes.ToLower(data)
	var found []string
	for _, word := range words {
		if bytes.Contains(text, []byte(strings.ToLower(word))) {
			found = append(found, word)
		}
	}
	return found
}

// No source of the app names the retired host, the approval page's paths, the build
// flag, the constants of the page's origin or the sdk's descriptor fetch.
func TestBrowserApprovalWordsAreGoneFromTheApp(t *testing.T) {
	files := browserApprovalAppFiles(t)
	names := make([]string, 0, len(files))
	for name := range files {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		for _, word := range browserApprovalWordsIn(files[name], browserApprovalWords) {
			t.Errorf("%s names %q: the browser approval was removed (owner, 2026-12-09), and its host is retired", name, word)
		}
	}

	// the check itself: it finds each word in the line that had it, in any case, and passes the lines that stay
	for _, word := range browserApprovalWords {
		line := "inline constexpr char kSomething[] = \"" + strings.ToUpper(word) + "\";"
		if found := browserApprovalWordsIn([]byte(line), []string{word}); len(found) != 1 {
			t.Errorf("the check does not find %q in %q", word, line)
		}
	}
	for _, line := range []string{
		`constexpr const wchar_t* kManualSignInUrl = L"https://ur.io";`,
		`hstring ActionText() { return Adv("adv_open_ur_io", L"Open ur.io"); }`,
		`if (url.rfind("urnetwork://onboarding/", 0) == 0) {`,
		`inline constexpr const char* kWalletConnectProjectId = "";`,
	} {
		if found := browserApprovalWordsIn([]byte(line), browserApprovalWords); len(found) != 0 {
			t.Errorf("the check flags %q: %v", line, found)
		}
	}
}

// The approval's files are deleted, and nothing under app/ (App.vcxproj, an include, a
// script) names one of them.
func TestBrowserApprovalFilesAreGone(t *testing.T) {
	root := repositoryRoot(t)
	var baseNames []string
	for _, file := range browserApprovalFiles {
		if _, err := os.Stat(filepath.Join(root, filepath.FromSlash(file))); err == nil {
			t.Errorf("%s exists: it was the browser approval's, which was removed (owner, 2026-12-09)", file)
		} else if !os.IsNotExist(err) {
			t.Error(err)
		}
		baseNames = append(baseNames, filepath.Base(file))
	}
	files := browserApprovalAppFiles(t)
	names := make([]string, 0, len(files))
	for name := range files {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		for _, base := range browserApprovalWordsIn(files[name], baseNames) {
			t.Errorf("%s names %s, a file of the removed browser approval", name, base)
		}
	}
	// the sheet that stays is the browser sign-in sheet, in its own file, and the project lists it
	project := lf(readAppSource(t, "App.vcxproj"))
	provideRequire(t, "App.vcxproj", project,
		`<ClCompile Include="BrowserSignInSheet.cpp" />`, `<ClInclude Include="BrowserSignInSheet.h" />`)
}
