// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// The kit's rules (App/Sidecar/Kit/KitRules.h) as a C++ spec over the vectors
// every app runs, and that the copy here is Android's file.

const kitVectorsPath = "tests/testdata/kit-vectors.json"

func TestSidecarKitRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar kit spec requires a C++20 compiler: ", err)
	}
	// the committed nlohmann/json.hpp (app/third_party/README.md)
	jsonDir := filepath.Join(root, "app", "third_party", "vendor-include")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App")}
	// as a system directory: its warnings are not ours
	args = append(args, "-isystem", jsonDir)
	program := filepath.Join(t.TempDir(), "sidecar-kit-tests")
	args = append(args, filepath.Join(root, "app", "tools", "sidecar-kit-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-kit-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program, filepath.Join(root, kitVectorsPath)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar kit: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// The vectors are Android's: a rule changes there first, and the copy follows.
func TestSidecarKitVectorsAreAndroids(t *testing.T) {
	root := RepositoryRoot(t)
	sibling := filepath.Join(filepath.Dir(root), "android", "app", "app", "src", "test", "resources", "kit", "kit-vectors.json")
	theirs, err := os.ReadFile(sibling)
	if os.IsNotExist(err) {
		t.Skipf("no android checkout with the kit's vectors beside this repo (%s)", sibling)
	}
	if err != nil {
		t.Fatal(err)
	}
	ours, err := os.ReadFile(filepath.Join(root, kitVectorsPath))
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(ours, theirs) {
		t.Errorf("%s is not Android's: copy %s over it and follow what changed", kitVectorsPath, sibling)
	}
}

// The kit's dictionary for one theme: its brushes by key.
func kitThemeBrushes(t *testing.T, markup, theme string) map[string]string {
	t.Helper()
	_, rest, found := strings.Cut(markup, `<ResourceDictionary x:Key="`+theme+`">`)
	if !found {
		t.Fatalf("Kit.xaml has no %s dictionary", theme)
	}
	dictionary, _, _ := strings.Cut(rest, "</ResourceDictionary>")
	brushes := map[string]string{}
	for _, entry := range regexp.MustCompile(`<SolidColorBrush x:Key="(\w+)" Color="([^"]+)" />`).FindAllStringSubmatch(dictionary, -1) {
		brushes[entry[1]] = entry[2]
	}
	for _, entry := range regexp.MustCompile(`<LinearGradientBrush x:Key="(\w+)"`).FindAllStringSubmatch(dictionary, -1) {
		brushes[entry[1]] = "gradient"
	}
	return brushes
}

// A token of UrColors.h as Kit.xaml writes it, dark then light.
func kitThemeToken(t *testing.T, colors, name string) [2]string {
	t.Helper()
	value := `\{(\w+), (\w+), (\w+), (\w+)\}`
	match := regexp.MustCompile(`constexpr ThemeColor ` + name + `\{` + value + `, ` + value + `\};`).FindStringSubmatch(colors)
	if match == nil {
		t.Fatalf("UrColors.h has no token %s", name)
	}
	var out [2]string
	for theme := range out {
		text := "#"
		for channel := 0; channel < 4; channel++ {
			number, err := strconv.ParseUint(match[1+4*theme+channel], 0, 8)
			if err != nil {
				t.Fatal(err)
			}
			if channel == 0 && number == 255 {
				continue
			}
			text += strings.ToUpper(strconv.FormatUint(0x100|number, 16)[1:])
		}
		out[theme] = text
	}
	return out
}

// The kit has no palette of its own: its dark and light brushes are the app's
// tokens, and a contrast theme has every brush in the system's colours.
func TestSidecarKitColors(t *testing.T) {
	markup := stripXamlComments(ReadAppSource(t, "Sidecar/Kit/Kit.xaml"))
	colors := StripComments(ReadAppSource(t, "UrColors.h"))
	dark, light, contrast := kitThemeBrushes(t, markup, "Default"), kitThemeBrushes(t, markup, "Light"),
		kitThemeBrushes(t, markup, "HighContrast")
	if len(dark) == 0 {
		t.Fatal("Kit.xaml has no brushes")
	}
	for key := range dark {
		if light[key] == "" || contrast[key] == "" {
			t.Errorf("%s is not in every theme's dictionary", key)
		}
		// a shade over words is left out there
		if (key == "KitCutBrush" || strings.HasPrefix(key, "KitFade")) && contrast[key] == "Transparent" {
			continue
		}
		if value := contrast[key]; value != "gradient" && !strings.HasPrefix(value, "{ThemeResource SystemColor") {
			t.Errorf("%s in a contrast theme is %s, not a system colour", key, value)
		}
	}
	if len(light) != len(dark) || len(contrast) != len(dark) {
		t.Errorf("the dictionaries differ: %d dark, %d light, %d contrast", len(dark), len(light), len(contrast))
	}
	for key, token := range map[string]string{
		"KitPageBrush": "kBackground", "KitCardBrush": "kCard", "KitSheetCardBrush": "kSheetCard", "KitSheetBrush": "kSheet",
		"KitRowHoverBrush": "kCardHover", "KitRowPressedBrush": "kCardPressed", "KitRowSelectedBrush": "kCardHover",
		"KitLineBrush": "kBorder", "KitOutlineBrush": "kControlOutline", "KitFocusBrush": "kFocusRing",
		"KitTextBrush": "kText", "KitMutedBrush": "kTextMuted", "KitFaintBrush": "kTextFaint", "KitActionBrush": "kActionText",
		"KitDangerBrush": "kDanger", "KitFillBrush": "kToggleAccent", "KitOnFillBrush": "kOnAction",
		"KitOnDangerFillBrush": "kOnStatusFill", "KitTrackBrush": "kBorder",
		"KitChosenBrush": "kChosenSegment", "KitOnChosenBrush": "kText",
		"KitSkeletonBrush": "kSkeleton", "KitFilledStateBrush": "kInverseText",
	} {
		value := kitThemeToken(t, colors, token)
		if dark[key] != value[0] || light[key] != value[1] {
			t.Errorf("%s is %s and %s; %s is %s and %s", key, dark[key], light[key], token, value[0], value[1])
		}
	}
	// the guide's dangerous fill (#FF6C58, and #A0221A under white words in light) and
	// its panel in a card
	for key, values := range map[string][2]string{
		"KitDangerFillBrush": {"#FF6C58", "#A0221A"},
		"KitPanelBrush":      {"#2A2A2A", "#DCDFE4"},
		"KitSheetPanelBrush": {"#2A2A2A", "#E9EBEF"},
	} {
		if dark[key] != values[0] || light[key] != values[1] {
			t.Errorf("%s is %s and %s, not %s and %s", key, dark[key], light[key], values[0], values[1])
		}
	}
	// the others are a token's colour too, some as a tint
	for theme, brushes := range map[string]map[string]string{"dark": dark, "light": light} {
		for key, value := range brushes {
			if !strings.HasPrefix(value, "#") {
				continue
			}
			rgb := value[len(value)-6:]
			channels := "0x" + rgb[:2] + ", 0x" + rgb[2:4] + ", 0x" + rgb[4:]
			if !strings.Contains(colors, channels) {
				t.Errorf("%s's %s is %s, which no token of UrColors.h has", theme, key, value)
			}
		}
	}
}

// A button that is off is at 38% (DESIGNSTYLE "Buttons"), in every one of the kit's
// templates; a filled one darkens under the pointer, one with no fill takes the hover
// fill.
func TestSidecarKitButtonStates(t *testing.T) {
	markup := stripXamlComments(ReadAppSource(t, "Sidecar/Kit/Kit.xaml"))
	for template, under := range map[string]string{
		"KitButtonTemplate":       "KitRowHoverBrush",
		"KitBareButtonTemplate":   "KitRowHoverBrush",
		"KitFilledButtonTemplate": "KitFilledStateBrush",
	} {
		_, rest, found := strings.Cut(markup, `<ControlTemplate x:Key="`+template+`"`)
		if !found {
			t.Fatalf("Kit.xaml has no %s", template)
		}
		body, _, _ := strings.Cut(rest, "</ControlTemplate>")
		_, off, _ := strings.Cut(body, `<VisualState x:Name="Disabled">`)
		if !strings.Contains(off, `Target="Root.Opacity" Value="0.38"`) {
			t.Errorf("%s that is off isn't at 38%%", template)
		}
		if !strings.Contains(body, `Background="{ThemeResource `+under+`}"`) {
			t.Errorf("%s under the pointer isn't drawn in %s", template, under)
		}
	}
}

// A style is looked up by its key at run time, where a wrong one throws: each key
// the kit and the shell name is in Kit.xaml or App.xaml, and none there is idle.
func TestSidecarKitStyleKeys(t *testing.T) {
	kit := stripXamlComments(ReadAppSource(t, "Sidecar/Kit/Kit.xaml"))
	defined := map[string]bool{}
	keys := regexp.MustCompile(`x:Key="(\w+)"`)
	for _, match := range keys.FindAllStringSubmatch(kit, -1) {
		defined[match[1]] = true
	}
	shipped := map[string]bool{}
	for _, match := range keys.FindAllStringSubmatch(stripXamlComments(ReadAppSource(t, "App.xaml")), -1) {
		shipped[match[1]] = true
	}
	used := map[string]bool{}
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	err := filepath.WalkDir(filepath.Join(app, "Sidecar"), func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) == ".xaml" {
			return err
		}
		name, err := filepath.Rel(app, path)
		if err != nil {
			return err
		}
		for _, match := range regexp.MustCompile(`L"((?:Kit|Ur)[A-Z]\w*(?:Style|Panel|Brush|Template))"`).FindAllStringSubmatch(StripComments(ReadAppSource(t, name)), -1) {
			used[match[1]] = true
			if !defined[match[1]] && !shipped[match[1]] {
				t.Errorf("%s names %s, which neither Kit.xaml nor App.xaml has", name, match[1])
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	// a brush of the kit's may be named by an area's dictionary
	areas := ""
	for _, name := range []string{"Bot/Bot.xaml", "Burner/Burner.xaml", "Programs/Programs.xaml", "Support/Support.xaml"} {
		areas += stripXamlComments(ReadAppSource(t, "Sidecar/Areas/"+name))
	}
	for key := range defined {
		inMarkup := strings.Contains(kit+areas, "Resource "+key+"}")
		if strings.HasPrefix(key, "Kit") && !used[key] && !inMarkup {
			t.Errorf("Kit.xaml's %s is used nowhere", key)
		}
	}
}
