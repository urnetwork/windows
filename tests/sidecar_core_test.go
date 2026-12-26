// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The platform-neutral half of the sidecar's screens (App/Sidecar/Core) as a C++
// spec, with negative controls that rewrite a copy of one header.

const sidecarCoreDir = "app/src/App/Sidecar/Core"

// Every folder of App/Sidecar that has C++, from the repo's root: for the checks
// that read the app's sources folder by folder.
func sidecarSourceDirs(t *testing.T) []string {
	t.Helper()
	root := RepositoryRoot(t)
	var dirs []string
	err := filepath.WalkDir(filepath.Join(root, "app", "src", "App", "Sidecar"), func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) != ".cpp" && filepath.Ext(path) != ".h" {
			return err
		}
		dir, err := filepath.Rel(root, filepath.Dir(path))
		if err == nil && (len(dirs) == 0 || dirs[len(dirs)-1] != dir) {
			dirs = append(dirs, dir)
		}
		return err
	})
	if err != nil || len(dirs) == 0 {
		t.Fatalf("no sources under App/Sidecar: %v", err)
	}
	return dirs
}

// Builds the spec over the production headers, one of them rewritten.
func sidecarCoreProgram(t *testing.T, header string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar core spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	dir := t.TempDir()
	// every header beside the rewritten one, so that includes by "Name.h" find it
	copied := filepath.Join(dir, "Sidecar", "Core")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	headers, err := filepath.Glob(filepath.Join(root, sidecarCoreDir, "*.h"))
	if err != nil || len(headers) == 0 {
		t.Fatalf("no headers in %s: %v", sidecarCoreDir, err)
	}
	for _, path := range headers {
		source, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if mutate != nil && filepath.Base(path) == header {
			content = mutate(content)
			if content == string(source) {
				t.Fatalf("negative control did not change the production %s", header)
			}
		}
		if err := os.WriteFile(filepath.Join(copied, filepath.Base(path)), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(dir, "sidecar-core-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-I" + dir}
	if mutate != nil {
		// a rule taken out leaves what it read unused
		arguments = append(arguments, "-Wno-unused-parameter", "-Wno-unused-variable")
	}
	build := exec.Command(compiler, append(arguments,
		filepath.Join(root, "app", "tools", "sidecar-core-tests.cpp"), "-o", program)...)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-core-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarCore(t *testing.T) {
	output, err := exec.Command(sidecarCoreProgram(t, "", nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar core: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Every file under Sidecar is in the project: one left out compiles nowhere, and a
// screen that is in no build is missed only on Windows.
func TestSidecarProjectMembership(t *testing.T) {
	project := ReadAppSource(t, "App.vcxproj")
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	items := map[string]string{".h": "ClInclude", ".cpp": "ClCompile", ".xaml": "Page"}
	count := 0
	err := filepath.WalkDir(filepath.Join(app, "Sidecar"), func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		name, err := filepath.Rel(app, path)
		if err != nil {
			return err
		}
		item := items[filepath.Ext(path)]
		if item == "" {
			t.Errorf("%s: no project item is known for it", name)
			return nil
		}
		count += 1
		if !strings.Contains(project, `<`+item+` Include="`+strings.ReplaceAll(name, "/", `\`)+`"`) {
			t.Errorf("App.vcxproj does not list %s", name)
		}
		return nil
	})
	if err != nil || count == 0 {
		t.Fatalf("no files under App/Sidecar: %v", err)
	}
}

// Each control breaks one rule a screen depends on, and the spec must say which.
func TestSidecarCoreRejects(t *testing.T) {
	for _, control := range []struct {
		name, header, old, replacement, want string
	}{
		{"looking for a daemon behind a closed gate", "Gate.h",
			"connection_.SetSignIn(isOpen() ? signIn_ : std::nullopt);", "connection_.SetSignIn(signIn_);",
			"FAIL gate: closed, no daemon is looked for"},
		{"an answer of an earlier sign-in", "Gate.h", "    snapshot_ = {};\n    Follow();\n", "    Follow();\n",
			"FAIL gate: another sign-in starts closed, at once"},
		{"drawing after the close", "ControllerHolder.h", "    held->deliver = nullptr;\n", "",
			"FAIL holder: nothing is drawn after the page went"},
		{"losing the last change", "ControllerHolder.h", "          held->changed = true;\n", "",
			"FAIL holder: and the last one is never lost"},
		{"asking for everything each time", "ControllerHolder.h", "ReadSince(*held->controller, held->drawnVersion)",
			"ReadSince(*held->controller, 0)", "FAIL holder: each read is asked from the version drawn last"},
		{"a code in the page's direction", "LeftToRight.h", "own += HasLetter(text) ? std::wstring(text) : LeftToRightText(text);",
			"own += std::wstring(text);", "FAIL a code, a day, a count and a phone number keep their order"},
		{"asking at every pixel", "ListWindow.h", "if (!atEdge || !more || asked == edgeKey) return false;",
			"if (!atEdge || !more) return false;", "FAIL edges: asked once while it scrolls"},
		{"following from above the end", "ListWindow.h", "view.rowCount - 1 <= view.lastVisibleIndex",
			"view.rowCount - 2 <= view.lastVisibleIndex", "FAIL edges: one row up does not"},
		{"a new state read as working", "StateWords.h", `return fallback ? fallback : "sidecar_state_unavailable";`,
			`return fallback ? fallback : "sidecar_state_online";`, "FAIL words: a_newer_state/"},
		{"a tab that forgets", "Navigator.h", "if (section == section_) StackOf(section).clear();",
			"StackOf(section).clear();", "FAIL nav: a section is found as it was left"},
		{"a feed over itself", "Navigator.h", "if (twoPanes_) return;", "", "FAIL side: the feed is there already"},
		{"a Back that finds the feed", "Navigator.h", "while (twoPanes_ && IsSide(stack.back())) stack.pop_back();", "",
			"FAIL side: "},
		{"faces that run together on a plain screen", "SectionDrawing.h", "return size * scale < kTinyUnderPixels;",
			"return size < kTinyUnderPixels / 2;", "FAIL icons: a tab's is tiny on a plain screen"},
		{"a spiral that stops where it is", "SectionMotion.h", "return left <= 0 ? 360 : 360 - left;", "return angle_;",
			"FAIL spiral: it always rests in the same place"},
		{"a wheel that stops between two faces", "SectionMotion.h", "    if (at_ == std::floor(at_)) return;", "    return;",
			"FAIL wheel: where it rests"},
		{"a window's width that stops the page", "InSight.h", "if (before && before != list && before != page)", "if (before)",
			"another form is no leave for the page"},
		{"a second feed in the narrow window", "Navigator.h", "== InfoFor(panes.section).side ? Standing::Side", "== \"\" ? Standing::Side",
			"the feed is one screen in both places"},
		{"a minimized window that draws on", "InSight.h", "return !sight.shown || !sight.minimized || showsSecret;", "return true;",
			"FAIL secret: a minimized page reads and draws nothing"},
		{"a secret that waits in a minimized window", "InSight.h", "!sight.minimized || showsSecret;", "!sight.minimized;",
			"FAIL secret: it hides at its own time in a minimized window"},
		{"a secret in the taskbar's picture", "InSight.h", "return sight.minimized || sight.behind;", "return sight.minimized;",
			"FAIL cover: away is behind another window or minimized"},
		{"a page that goes blank behind another window", "InSight.h", "return locked || (IsAway(sight) && showsSecret);",
			"return locked || IsAway(sight);", "FAIL cover: a page without one stays in sight behind another window"},
		{"a stop that isn't drawn", "InSight.h", "return !sight.shown || !sight.minimized", "return !sight.minimized",
			"FAIL secret: what a stop clears leaves a page that waited"},
		{"a window that is back with the old page", "ControllerHolder.h",
			"if (!drawing || held->reading || !held->changed) return;", "return;",
			"FAIL secret: back, it reads and draws once for all of it"},
	} {
		t.Run(control.name, func(t *testing.T) {
			// each builds the spec anew, most of a minute on a busy machine
			t.Parallel()
			program := sidecarCoreProgram(t, control.header, func(source string) string {
				return replaceSlowOnce(t, control.header, source, control.old, control.replacement)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil {
				t.Fatalf("negative control was not detected:\n%s", output)
			}
			if !strings.Contains(string(output), control.want) {
				t.Errorf("negative control did not fail %q:\n%s", control.want, output)
			}
		})
	}
}
