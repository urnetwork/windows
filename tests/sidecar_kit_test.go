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
	root := repositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar kit spec requires a C++20 compiler: ", err)
	}
	jsonDir, found := jsonIncludeDir(root)
	if !found {
		t.Skip("nlohmann/json is not installed: set URNETWORK_JSON_INCLUDE to run the kit's vectors")
	}
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App")}
	if jsonDir != "" {
		// as a system directory: its warnings are not ours
		args = append(args, "-isystem", jsonDir)
	}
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
	root := repositoryRoot(t)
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
	markup := stripXamlComments(readAppSource(t, "Sidecar/Kit/Kit.xaml"))
	colors := stripComments(readAppSource(t, "UrColors.h"))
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
		if key == "KitCutBrush" && contrast[key] == "Transparent" {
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
		"KitPageBrush": "kBackground", "KitCardBrush": "kCard", "KitSheetCardBrush": "kSheetCard", "KitWellBrush": "kWash",
		"KitRowHoverBrush": "kCardHover", "KitRowPressedBrush": "kCardPressed", "KitRowSelectedBrush": "kCardHover",
		"KitLineBrush": "kBorder", "KitOutlineBrush": "kControlOutline", "KitFocusBrush": "kFocusRing",
		"KitTextBrush": "kText", "KitMutedBrush": "kTextMuted", "KitFaintBrush": "kTextFaint", "KitActionBrush": "kActionText",
		"KitDangerBrush": "kDanger", "KitFillBrush": "kToggleAccent", "KitOnFillBrush": "kOnAction",
		"KitDangerFillBrush": "kDangerFill", "KitOnDangerFillBrush": "kOnStatusFill", "KitTrackBrush": "kBorder",
		"KitSkeletonBrush": "kSkeleton", "KitOffFillBrush": "kBorder", "KitOffTextBrush": "kTextMuted",
	} {
		value := kitThemeToken(t, colors, token)
		if dark[key] != value[0] || light[key] != value[1] {
			t.Errorf("%s is %s and %s; %s is %s and %s", key, dark[key], light[key], token, value[0], value[1])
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

// A button that is off can still be read: quiet words on a quiet fill, or on none, on
// each surface it stands on, and never the whole of it at a part of its strength.
func TestSidecarKitButtonThatIsOff(t *testing.T) {
	markup := stripXamlComments(readAppSource(t, "Sidecar/Kit/Kit.xaml"))
	for theme, surfaces := range map[string][]string{
		// the page, a card, and the dialog a sheet is
		"Default": {"#101010", "#1C1C1C", "#2B2B2B"},
		"Light":   {"#DCDFE4", "#E9EBEF", "#FFFFFF"},
	} {
		brushes := kitThemeBrushes(t, markup, theme)
		words, fill := parseHexColor(t, brushes["KitOffTextBrush"]), parseHexColor(t, brushes["KitOffFillBrush"])
		for _, hex := range surfaces {
			surface := parseHexColor(t, hex)
			for name, under := range map[string]themeColor{"its fill": themeOver(fill, surface), "no fill": surface} {
				if ratio := themeContrast(words, under); ratio < 3 {
					t.Errorf("%s: a button that is off, with %s on %s, reads at %.2f:1", theme, name, hex, ratio)
				}
			}
		}
	}
	for _, template := range []string{"KitButtonTemplate", "KitBareButtonTemplate"} {
		_, rest, found := strings.Cut(markup, `<ControlTemplate x:Key="`+template+`"`)
		if !found {
			t.Fatalf("Kit.xaml has no %s", template)
		}
		body, _, _ := strings.Cut(rest, "</ControlTemplate>")
		_, off, _ := strings.Cut(body, `<VisualState x:Name="Disabled">`)
		if !strings.Contains(off, `Target="Words.Foreground" Value="{ThemeResource KitOffTextBrush}"`) || strings.Contains(off, "Root.Opacity") {
			t.Errorf("%s that is off isn't drawn in the words' own brush", template)
		}
	}
}

// A style is looked up by its key at run time, where a wrong one throws: each key
// the kit and the shell name is in Kit.xaml or App.xaml, and none there is idle.
func TestSidecarKitStyleKeys(t *testing.T) {
	kit := stripXamlComments(readAppSource(t, "Sidecar/Kit/Kit.xaml"))
	defined := map[string]bool{}
	keys := regexp.MustCompile(`x:Key="(\w+)"`)
	for _, match := range keys.FindAllStringSubmatch(kit, -1) {
		defined[match[1]] = true
	}
	shipped := map[string]bool{}
	for _, match := range keys.FindAllStringSubmatch(stripXamlComments(readAppSource(t, "App.xaml")), -1) {
		shipped[match[1]] = true
	}
	used := map[string]bool{}
	app := filepath.Join(repositoryRoot(t), "app", "src", "App")
	err := filepath.WalkDir(filepath.Join(app, "Sidecar"), func(path string, entry os.DirEntry, err error) error {
		if err != nil || entry.IsDir() || filepath.Ext(path) == ".xaml" {
			return err
		}
		name, err := filepath.Rel(app, path)
		if err != nil {
			return err
		}
		for _, match := range regexp.MustCompile(`L"((?:Kit|Ur)[A-Z]\w*(?:Style|Panel|Brush|Template))"`).FindAllStringSubmatch(stripComments(readAppSource(t, name)), -1) {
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
	for key := range defined {
		inMarkup := strings.Contains(kit, "Resource "+key+"}")
		if strings.HasPrefix(key, "Kit") && !used[key] && !inMarkup {
			t.Errorf("Kit.xaml's %s is used nowhere", key)
		}
	}
}
