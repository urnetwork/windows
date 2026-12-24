// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path"
	"regexp"
	"strings"
	"testing"
)

// The drawings of Burner's and Bot's icons (sidecar/DESIGN-ICON.md, the still icons): the app
// draws the paths of the approved files, unmodified, at the strength and by the fill rule
// that those files give.

var sectionIconPath = regexp.MustCompile(`<path d="([^"]+)" fill="white"([^>]*)/>`)

func sectionIconConstant(t *testing.T, header, name string) string {
	t.Helper()
	_, rest, found := strings.Cut(header, "const wchar_t* "+name+" =")
	if !found {
		t.Fatalf("SectionPaths.h has no %s", name)
	}
	value, _, _ := strings.Cut(rest, ";")
	text := ""
	for _, part := range regexp.MustCompile(`L"([^"]*)"`).FindAllStringSubmatch(value, -1) {
		text += part[1]
	}
	return text
}

func TestSidecarSectionIconPaths(t *testing.T) {
	header := stripComments(readAppSource(t, "Sidecar/Kit/SectionPaths.h"))
	for file, names := range map[string][]string{
		"bot.svg":         {"kBotPath"},
		"bot-tiny.svg":    {"kBotTinyPath"},
		"burner.svg":      {"kBurnerFadedPath", "kBurnerActivePath"},
		"burner-tiny.svg": {"kBurnerTinyFadedPath", "kBurnerTinyActivePath"},
	} {
		svg := readAppSource(t, path.Join("Assets/SectionIcons", file))
		if !strings.Contains(svg, `viewBox="0 0 32 32"`) {
			t.Errorf("%s is not on the box of 32 that kSectionDrawingBox draws", file)
		}
		drawn := sectionIconPath.FindAllStringSubmatch(svg, -1)
		if len(drawn) != len(names) || strings.Count(svg, "<path") != len(names) {
			t.Fatalf("%s has %d paths, and %d are drawn", file, strings.Count(svg, "<path"), len(names))
		}
		for i, name := range names {
			if sectionIconConstant(t, header, name) != drawn[i][1] {
				t.Errorf("%s is not the path of %s", name, file)
			}
			if faded := strings.Contains(drawn[i][2], `fill-opacity="0.8"`); faded != strings.Contains(name, "Faded") {
				t.Errorf("%s: %s and its strength in %s disagree", file, name, drawn[i][2])
			}
			if len(names) == 2 && !strings.Contains(drawn[i][2], `fill-rule="evenodd"`) {
				t.Errorf("%s doesn't fill even-odd", file)
			}
		}
	}
	source := stripComments(readAppSource(t, "Sidecar/Kit/SectionIcon.cpp"))
	for _, want := range []string{
		"constexpr double kWaiting = 0.8;",
		"{kBurnerTinyFadedPath, kWaiting}, {kBurnerTinyActivePath}",
		"{kBurnerFadedPath, kWaiting}, {kBurnerActivePath}",
		// even-odd, or the eyes and mouths close up
		`Data='F0 " +`,
		"canvas_.FlowDirection(xaml::FlowDirection::LeftToRight);",
	} {
		if !strings.Contains(source, want) {
			t.Errorf("SectionIcon.cpp has no %q", want)
		}
	}
}

// The tabs' icons are 20 while the sidecar is open, and the shipped app's own keep the size
// they have: the control's box is set at the open and taken back at the close.
func TestSidecarSectionIconWiring(t *testing.T) {
	shell := stripComments(readAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	for signature, wants := range map[string][]string{
		"void SidecarShell::BuildNavigation()": {
			"kit::SectionIcon::Make(section, kIconSize)",
			"frame_.nav.Resources().Insert(winrt::box_value(kIconBoxHeight), winrt::box_value(kIconSize));",
		},
		"std::string SidecarShell::End()": {
			"frame_.nav.Resources().Remove(winrt::box_value(kIconBoxHeight));",
		},
	} {
		body := definitionBody(t, "SidecarShell.cpp", shell, signature)
		for _, want := range wants {
			if !strings.Contains(body, want) {
				t.Errorf("%s has no %q", signature, want)
			}
		}
	}
	if !strings.Contains(shell, `L"NavigationViewItemOnLeftIconBoxHeight"`) {
		t.Error("the box of a tab's icon has another name")
	}
	// the flame and the robot
	for name, source := range appSourceFiles(t, ".h", ".cpp", ".xaml") {
		for _, glyph := range []string{`\xECAD`, `\xE99A`, "&#xECAD;", "&#xE99A;"} {
			if strings.Contains(name, "Sidecar") && strings.Contains(source, glyph) {
				t.Errorf("%s still draws %s", name, glyph)
			}
		}
	}
}
