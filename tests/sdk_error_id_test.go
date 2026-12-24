// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The C ABI's internal error id (URNET_ERROR_ID_INTERNAL: what an sdk
// error-id function answers when the call could not run) has one copy in the
// app, App/SdkErrorId.h. It was mirrored twice, as vless::kErrorInternal and
// kSdkErrorIdInternal, and two mirrors of one sdk value can drift apart
// unseen: both map an unknown id to something_went_wrong anyway.

// The app's sources and the harnesses, comments stripped, spell the id as a
// string literal exactly once: SdkErrorId.h's definition. Anything else that
// needs it names kSdkErrorIdInternal.
func TestSdkInternalErrorIdHasOneCopy(t *testing.T) {
	root := RepositoryRoot(t)
	definition := SdkInternalErrorIdDefinition.FindStringSubmatch(
		StripComments(ReadAppSource(t, "SdkErrorId.h")))
	if definition == nil {
		t.Fatal("App/SdkErrorId.h no longer defines kSdkErrorIdInternal; update this contract")
	}
	literal := definition[1]
	home := filepath.Join("app", "src", "App", "SdkErrorId.h")
	copies := 0
	for _, dir := range append([]string{
		filepath.Join("app", "src", "App"),
		filepath.Join("app", "src", "Common"),
		filepath.Join("app", "src", "Service"),
		filepath.Join("app", "tools"),
	}, sidecarSourceDirs(t)...) {
		entries, err := os.ReadDir(filepath.Join(root, dir))
		if err != nil {
			t.Fatal(err)
		}
		checked := 0
		for _, entry := range entries {
			switch filepath.Ext(entry.Name()) {
			case ".cpp", ".h", ".hpp", ".idl":
			default:
				continue
			}
			if entry.IsDir() {
				continue
			}
			name := filepath.Join(dir, entry.Name())
			source, err := os.ReadFile(filepath.Join(root, name))
			if err != nil {
				t.Fatal(err)
			}
			checked++
			count := strings.Count(StripComments(string(source)), literal)
			copies += count
			if count > 0 && name != home {
				t.Errorf("%s spells the sdk's internal error id %s %d time(s); name kSdkErrorIdInternal "+
					"(SdkErrorId.h), the app's one copy", name, literal, count)
			}
		}
		if checked == 0 {
			t.Errorf("%s: no C++ sources found; update this check", dir)
		}
	}
	if copies == 0 {
		t.Error("the scan found not even SdkErrorId.h's own definition; update this check")
	}
	// the former mirrors, by their names
	requireNone(t, "VlessPresentation.h", StripComments(ReadAppSource(t, "VlessPresentation.h")),
		"kErrorInternal")
	requireNone(t, "ExtenderPresentation.h", StripComments(ReadAppSource(t, "ExtenderPresentation.h")),
		"kSdkErrorIdInternal =")
	// SDK-free and dependency-free: the harnesses that include it build on any host
	if strings.Contains(StripComments(ReadAppSource(t, "SdkErrorId.h")), "#include") {
		t.Error("SdkErrorId.h must include nothing, so every harness can name it")
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="SdkErrorId.h" />`) {
		t.Error("App.vcxproj does not list SdkErrorId.h")
	}
}
