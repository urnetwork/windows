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

// Each of `wants` comes in the text after the one before it.
func sectionIconInOrder(t *testing.T, where, text string, wants ...string) {
	t.Helper()
	for _, want := range wants {
		_, rest, found := strings.Cut(text, want)
		if !found {
			t.Errorf("%s has no %q in its place", where, want)
			return
		}
		text = rest
	}
}

func TestSidecarSectionIconPaths(t *testing.T) {
	header := StripComments(ReadAppSource(t, "Sidecar/Kit/SectionPaths.h"))
	for file, names := range map[string][]string{
		"bot.svg":         {"kBotPath"},
		"bot-tiny.svg":    {"kBotTinyPath"},
		"burner.svg":      {"kBurnerFadedPath", "kBurnerActivePath"},
		"burner-tiny.svg": {"kBurnerTinyFadedPath", "kBurnerTinyActivePath"},
	} {
		svg := ReadAppSource(t, path.Join("Assets/SectionIcons", file))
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
	source := StripComments(ReadAppSource(t, "Sidecar/Kit/SectionIcon.cpp"))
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

// The wheel's six heads and the ring, while it moves, are those of the approved file, in its
// order, and a dot is the ring's rim filled.
func TestSidecarSectionIconFaces(t *testing.T) {
	header := StripComments(ReadAppSource(t, "Sidecar/Kit/SectionPaths.h"))
	svg := ReadAppSource(t, "Assets/SectionIcons/burner-faces.svg")
	drawn := regexp.MustCompile(`<path id="(\w+)" d="([^"]+)" fill="white" fill-rule="evenodd"/>`).FindAllStringSubmatch(svg, -1)
	if len(drawn) != 7 || strings.Count(svg, "<path") != 7 || drawn[0][1] != "ring" {
		t.Fatalf("burner-faces.svg has other paths than the ring and six heads: %d", len(drawn))
	}
	if ring := sectionIconConstant(t, header, "kFaceRingPath"); ring != drawn[0][2] {
		t.Error("kFaceRingPath is not the ring")
	}
	rim, _, _ := strings.Cut(drawn[0][2], "Z")
	if sectionIconConstant(t, header, "kFaceDotPath") != rim+"Z" {
		t.Error("kFaceDotPath is not the ring's rim")
	}
	_, heads, _ := strings.Cut(header, "const wchar_t* kFacePaths[] = {")
	heads, _, _ = strings.Cut(heads, "};")
	faces := strings.Split(heads, "\",\n")
	if len(faces) != 6 {
		t.Fatalf("the wheel has %d heads", len(faces))
	}
	for i, face := range faces {
		text := ""
		for _, part := range regexp.MustCompile(`L"([^"]*)"?`).FindAllStringSubmatch(face, -1) {
			text += part[1]
		}
		if text != drawn[i+1][2] {
			t.Errorf("head %d is not %s", i, drawn[i+1][1])
		}
	}
}

// An agent that waits for the person puts a dot on Bot's icon by the sdk's word alone, beside
// the work's movement and without a number, and the tab's name says it (PORTING-LOST-DEVICE, H).
func TestSidecarSectionNeedsYouIsADot(t *testing.T) {
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	sectionIconInOrder(t, "the tabs", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::ShowTabs()"),
		"bool needsYou = false;",
		"needsYou = tab.needs_you;",
		"SetWorking(working && seen);",
		`if (needsYou) name = name + L", " + Loc("programs_group_needs_you");`,
		"AutomationProperties::SetName(item, name);",
		"if (text.empty() && !needsYou) {",
		"item.InfoBadge(nullptr);",
		`text.empty() ? L"KitDotBadgeStyle" : L"KitBadgeStyle"`)
	if kit := ReadAppSource(t, "Sidecar/Kit/Kit.xaml"); !strings.Contains(kit, `x:Key="KitDotBadgeStyle"`) {
		t.Error("the dot has no style")
	}
}

// Movement means work, so an icon moves by the sdk's word alone, only in a window that can
// be seen, and never where the system's animations are off. The tab says it in words too.
func TestSidecarSectionIconMotion(t *testing.T) {
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	sectionIconInOrder(t, "the tabs", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::ShowTabs()"),
		"const bool seen = sight_.shown && !sight_.minimized;",
		"working = tab.working;",
		"SetWorking(working && seen);",
		`if (working) name = name + L", " + Loc("program_status_working");`,
		"AutomationProperties::SetName(item, name);")
	if sight := DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::SetSight(const Sight& sight)"); !strings.Contains(sight, "ShowTabs();") {
		t.Error("a window that goes or comes back leaves the icons as they are")
	}
	icon := StripComments(ReadAppSource(t, "Sidecar/Kit/SectionIcon.cpp"))
	sectionIconInOrder(t, "the icon", DefinitionBody(t, "SectionIcon.cpp", icon, "void SectionIcon::Move()"),
		"const bool moves = MotionAllowed();",
		"spiral_ = {};",
		"ShowBusy(working_, moves);",
		"if (!moves) {",
		"wheel_.SetWorking(false);")
	// what stands still costs nothing: no picture is drawn between two faces, nor at rest
	sectionIconInOrder(t, "the wheel's wait", DefinitionBody(t, "SectionIcon.cpp", icon, "void SectionIcon::WaitForFace()"),
		"if (wheel_.moves()) {",
		"CompositionTarget::Rendering(",
		"StopRolling();",
		"if (!wheel_.working()) return;")
	project := ReadAppSource(t, "App.vcxproj")
	for _, picture := range []string{"bot-busy.png", "bot-tiny-busy.png"} {
		if !strings.Contains(project, `<CopyFileToFolders Include="Assets\SectionIcons\`+picture+`">`) {
			t.Errorf("%s doesn't come with the app", picture)
		}
		if !strings.Contains(icon, "ms-appx:///Assets/SectionIcons/"+picture) {
			t.Errorf("%s is not drawn", picture)
		}
	}
}

// The tabs' icons are 20 while the sidecar is open, and the shipped app's own keep the size
// they have: the control's box is set at the open and taken back at the close.
func TestSidecarSectionIconWiring(t *testing.T) {
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	for signature, wants := range map[string][]string{
		"void SidecarShell::BuildNavigation()": {
			"kit::SectionIcon::Make(section, kIconSize)",
			"frame_.nav.Resources().Insert(winrt::box_value(kIconBoxHeight), winrt::box_value(kIconSize));",
		},
		"std::string SidecarShell::End()": {
			"frame_.nav.Resources().Remove(winrt::box_value(kIconBoxHeight));",
		},
	} {
		body := DefinitionBody(t, "SidecarShell.cpp", shell, signature)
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
