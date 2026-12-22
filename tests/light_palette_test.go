// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The light palette as the light theme review decided it (owner, 2026-12-07:
// "All of it"; theme-review-1207.md, sections 2b and 3): one value per role,
// a card on the page the raised #E9EBEF and a card in a sheet the page's
// #DCDFE4, a neutral hover one step up the ladder #DCDFE4 > #E4E7EB > #E9EBEF
// > #F1F3F7 and never past it, the hairline ink at 16% (a card under the
// pointer 24%, a control's outline 35%), filled controls darkening to #2152E6
// and #1A47CC, the focus ring #0039DE (#D6E6F4 on the dark theme), the
// snackbar #101010 under #E9EBEF, and white left to other brands. Text holds
// 4.5:1 and marks 3:1 on both light surfaces.
func TestLightPaletteAsReviewed(t *testing.T) {
	tokens := themeTokens(t)
	for name, want := range map[string]string{
		"kBackground":        "#DCDFE4",
		"kSheet":             "#E9EBEF",
		"kCard":              "#E9EBEF",
		"kSheetCard":         "#DCDFE4",
		"kCardHover":         "#F1F3F7",
		"kCardPressed":       "#F1F3F7",
		"kRowFill":           "#E4E7EB",
		"kChipFill":          "#E9EBEF",
		"kBorder":            "#29101010",
		"kBorderStrong":      "#3D101010",
		"kControlOutline":    "#59101010",
		"kFocusRing":         "#0039DE",
		"kPillFill":          "#F1F3F7",
		"kSecondaryFill":     "#F1F3F7",
		"kSnackbarFill":      "#101010",
		"kSnackbarText":      "#E9EBEF",
		"kText":              "#101010",
		"kTextMuted":         "#4A4D52",
		"kTextFaint":         "#5C6066",
		"kDanger":            "#A0221A",
		"kErrorText":         "#A0221A",
		"kUrGreen":           "#185710",
		"kActionText":        "#0039DE",
		"kUrLightBlue":       "#245785",
		"kUrAmber":           "#734A00",
		"kProGold":           "#6A5100",
		"kProGoldLight":      "#6A5100",
		"kReferralGold":      "#6A5100",
		"kReferralGoldLight": "#6A5100",
		"kReferralGoldPale":  "#6A5100",
		"kStatusConnecting":  "#9C7000",
		"kUrMutedCoral":      "#A04030",
		"kUrCoral":           "#E5351D",
		"kToggleAccent":      "#2A60FF",
		"kConnectCore":       "#2A60FF",
		"kProviderGreen":     "#1B8308",
	} {
		token, ok := tokens[name]
		if !ok {
			t.Errorf("UrColors.h no longer declares %s; update this contract", name)
			continue
		}
		if token.light != parseHexColor(t, want) {
			t.Errorf("UrColors.h: %s's light value is %s, the review decided %s", name, token.light, want)
		}
	}
	if got := tokens["kFocusRing"].dark; got != parseHexColor(t, "#D6E6F4") {
		t.Errorf("UrColors.h: kFocusRing's dark value is %s, the review decided #D6E6F4", got)
	}
	if got := tokens["kBorder"].dark; got != parseHexColor(t, "#1FFFFFFF") {
		t.Errorf("UrColors.h: kBorder's dark value is %s, the review decided #FFFFFF at 12%%", got)
	}

	surfaces := map[string]themeColor{"the page #DCDFE4": themeLightPage, "the raised #E9EBEF": themeLightRaised}
	for _, name := range []string{"kText", "kTextMuted", "kTextFaint", "kDanger", "kErrorText", "kUrGreen", "kActionText",
		"kUrLightBlue", "kUrAmber", "kProGold", "kProGoldLight", "kReferralGold", "kReferralGoldLight",
		"kReferralGoldPale", "kUrMutedCoral"} {
		for where, surface := range surfaces {
			if ratio := themeContrast(tokens[name].light, surface); ratio < 4.5 {
				t.Errorf("%s's light value %s is %.2f:1 on %s, text needs 4.5:1", name, tokens[name].light, ratio, where)
			}
		}
	}
	for _, name := range []string{"kUrCoral", "kStatusConnecting", "kProviderGreen", "kConnectCore", "kToggleAccent",
		"kFocusRing"} {
		for where, surface := range surfaces {
			if ratio := themeContrast(tokens[name].light, surface); ratio < 3 {
				t.Errorf("%s's light value %s is %.2f:1 on %s, a mark needs 3:1", name, tokens[name].light, ratio, where)
			}
		}
	}
	if ratio := themeContrast(tokens["kSnackbarText"].light, tokens["kSnackbarFill"].light); ratio < 4.5 {
		t.Errorf("the light snackbar's words are %.2f:1 on its fill, text needs 4.5:1", ratio)
	}

	// the dictionaries: the action blue for dialog primaries, darkening under
	// the pointer and the press, the switch the same, the nav's hover one step
	// up, the focus ring, the floating surfaces' hairline
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	light := map[string]string{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(themeDictionary(t, appXaml, "Light"), -1) {
		light[match[1]] = match[2]
	}
	for key, want := range map[string]string{
		"AccentButtonBackground":                  "#2A60FF",
		"AccentButtonBackgroundPointerOver":       "#2152E6",
		"AccentButtonBackgroundPressed":           "#1A47CC",
		"AccentButtonForeground":                  "#FFFFFF",
		"AccentButtonForegroundPointerOver":       "#FFFFFF",
		"AccentButtonForegroundPressed":           "#FFFFFF",
		"ToggleSwitchFillOnPointerOver":           "#2152E6",
		"ToggleSwitchFillOnPressed":               "#1A47CC",
		"UrActionHoverFill":                       "#2152E6",
		"UrActionPressedFill":                     "#1A47CC",
		"NavigationViewItemBackgroundPointerOver": "#F1F3F7",
		"NavigationViewItemSeparatorForeground":   "#29101010",
		"SystemControlFocusVisualPrimaryBrush":    "#0039DE",
		"FlyoutBorderThemeBrush":                  "#29101010",
		"MenuFlyoutPresenterBorderBrush":          "#29101010",
		"ContentDialogBorderBrush":                "#29101010",
		"InfoBarSuccessSeverityIconBackground":    "#185710",
	} {
		if got := light[key]; got != want {
			t.Errorf("App.xaml's light %s is %q, the review decided %q", key, got, want)
		}
	}
	white := parseHexColor(t, "#FFFFFF")
	for _, key := range []string{"AccentButtonBackground", "AccentButtonBackgroundPointerOver", "AccentButtonBackgroundPressed",
		"UrActionHoverFill", "UrActionPressedFill"} {
		if ratio := themeContrast(white, parseHexColor(t, light[key])); ratio < 4.5 {
			t.Errorf("white words are %.2f:1 on App.xaml's light %s, text needs 4.5:1", ratio, key)
		}
	}

	// the styles: the action blue's own template; lime for earnings with the
	// hairline; the app's secondary off white, with the hairline; the outlined
	// action at a control's outline
	for _, want := range []string{
		`<ControlTemplate x:Key="UrActionButtonTemplate" TargetType="Button">`,
		`<Setter Target="Root.Background" Value="{ThemeResource UrActionHoverFill}" />`,
		`<Setter Target="Root.Background" Value="{ThemeResource UrActionPressedFill}" />`,
	} {
		if !strings.Contains(appXaml, want) {
			t.Errorf("App.xaml is missing %s", want)
		}
	}
	style := func(key string) string {
		start := strings.Index(appXaml, `<Style x:Key="`+key+`"`)
		if start < 0 {
			t.Fatalf("App.xaml no longer has %s; update this contract", key)
		}
		end := strings.Index(appXaml[start:], "</Style>")
		return appXaml[start : start+end]
	}
	for key, wants := range map[string][]string{
		"UrPrimaryButtonStyle":       {`Value="{StaticResource UrActionButtonTemplate}"`},
		"UrPaneActionPrimaryStyle":   {`Value="{StaticResource UrActionButtonTemplate}"`},
		"UrPaneActionEarningsStyle":  {`Value="{StaticResource UrButtonBaseTemplate}"`, `Value="{StaticResource UrAccentBrush}"`, `<Setter Property="BorderBrush" Value="{StaticResource UrBorderBrush}" />`},
		"UrPaneActionSecondaryStyle": {`Value="{StaticResource UrButtonBaseTemplate}"`, `Value="{StaticResource UrControlOutlineBrush}"`},
		"UrSecondaryButtonStyle":     {`Value="{StaticResource UrSecondaryFillBrush}"`, `<Setter Property="BorderBrush" Value="{StaticResource UrBorderBrush}" />`},
	} {
		body := style(key)
		for _, want := range wants {
			if !strings.Contains(body, want) {
				t.Errorf("App.xaml's %s is missing %s", key, want)
			}
		}
	}

	// the code: a card in a sheet on its own role, the chip on its fill, the
	// country colors darkened, the snackbar's light surface
	for file, wants := range map[string][]string{
		"AuthSheets.cpp":             {"cell.Background(colors::SheetCardBrush());"},
		"BittensorKeySheets.cpp":     {"cell.Background(colors::SheetCardBrush());"},
		"EarningsSheets.cpp":         {"field.Background(colors::SheetCardBrush());"},
		"StatsSheets.cpp":            {"banner.Background(colors::SheetCardBrush());", "colors::DataColor("},
		"PlanPicker.cpp":             {"colors::SheetCardBrush()"},
		"ConnectPage.cpp":            {"chip.Background(colors::MakeBrush(colors::kChipFill));", "urnw::colors::DataColor("},
		"LocationSheets.cpp":         {"colors::DataColor("},
		"ProviderLocationsSheet.cpp": {"colors::DataColor("},
		"UrComponents.cpp":           {"ApplySnackbarSurface(bar_);", "urnw::colors::kSnackbarFill.light", "urnw::colors::kSnackbarText.light"},
		"ConnectCanvas.cpp":          {"focusRing_.Stroke(colors::MakeBrush(colors::kFocusRing));", "SizeSquare(focusRing_, side_ + 6);", "blob.shape.Stroke(colors::MakeBrush(kBlobRing));"},
	} {
		code := StripComments(ReadAppSource(t, file))
		for _, want := range wants {
			if !strings.Contains(code, want) {
				t.Errorf("%s is missing %s", file, want)
			}
		}
	}
	if strings.Contains(StripComments(ReadAppSource(t, "ConnectPage.cpp")), "chip.Background(colors::MakeBrush(colors::kCardHover));") {
		t.Error("ConnectPage.cpp: the Advanced chip rests on the hover color")
	}
	if regexp.MustCompile(`cell\.Background\(colors::CardBrush\(\)\);`).MatchString(StripComments(ReadAppSource(t, "AuthSheets.cpp"))) {
		t.Error("AuthSheets.cpp: a card in a sheet is the page's card")
	}
}

// The country colors in both themes, compiled and run
// (tools/data-colors-tests.cpp): on the light theme each sdk color's HSL
// lightness lowered 2% at a time until it is 3:1 on the page and the raised
// surface, android's rule; on the dark theme raised the same way until it is
// 3:1 on a card #1C1C1C and a card under the pointer #242424 (the dark theme
// review, 2026-12-08: Germany #663F46 becomes #985E69).
func TestDataColorsOnBothThemes(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the data color tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "data-colors-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "data-colors-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the data color tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("data colors: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	colors := StripComments(ReadAppSource(t, "UrColors.h"))
	ProvideRequire(t, "UrColors.h DataColor", colors, `#include "DataColors.h"`,
		"datacolor::LightenedForDark(datacolor::Rgb{sdk.R, sdk.G, sdk.B});",
		"datacolor::DarkenedForLight(datacolor::Rgb{sdk.R, sdk.G, sdk.B});",
		"return ThemeColor{winrt::Windows::UI::Color{sdk.A, dark.r, dark.g, dark.b},")
	project := ReadAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="DataColors.h" />`) {
		t.Error("App.vcxproj is missing DataColors.h")
	}
}
