// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The dark theme's surfaces: the page (and the navigation rail), the sheet
// (drawer, modal sheets, dialogs), a card, and a card under the pointer.
var (
	themeDarkPage      = themeColor{0xFF, 0x10, 0x10, 0x10}
	themeDarkSheet     = themeColor{0xFF, 0x15, 0x15, 0x15}
	themeDarkCard      = themeColor{0xFF, 0x1C, 0x1C, 0x1C}
	themeDarkCardHover = themeColor{0xFF, 0x24, 0x24, 0x24}
)

// The dark palette as the dark theme review decided it (owner, 2026-12-08:
// "All of it"; theme-review-dark-1208.md, section 3; DESIGNSTYLE.md at mmm
// c8d8df713): the primary text white, faint text the secondary's grey #989898
// with #5A5A5A left to decoration (disabled content, tracks, an empty state's
// glyph; a row's arrow is faint text, TestRowArrowsAreReadable), one danger
// red, the coral; the chip on #2B2B2B, off the hover
// color; a control's outline and a field's resting edge white at 35%; blue
// series in the status dot's #2A60FF, the electric blue #0039DE a fill only
// (the connect circle the owner's exception); the rail the page's #101010
// behind a hairline, its selection the active tab's pink; filled controls
// darkening under the pointer and the press, #101010 at 8% and 12%, dialogs
// too; the providers not added grey, not the failed coral. Text holds 4.5:1
// and marks 3:1 on the page, the sheet, a card and a card under the pointer.
func TestDarkPaletteAsReviewed(t *testing.T) {
	tokens := themeTokens(t)
	dark := func(name string) themeColor {
		token, ok := tokens[name]
		if !ok {
			t.Fatalf("UrColors.h no longer declares %s; update this contract", name)
		}
		return token.dark
	}
	for name, want := range map[string]string{
		"kBackground":        "#101010",
		"kSheet":             "#151515",
		"kCard":              "#1C1C1C",
		"kSheetCard":         "#1C1C1C",
		"kCardHover":         "#242424",
		"kCardPressed":       "#2A2A2A",
		"kRowFill":           "#1C1C1C",
		"kChipFill":          "#2B2B2B",
		"kBorder":            "#1FFFFFFF",
		"kControlOutline":    "#59FFFFFF",
		"kControlOff":        "#59FFFFFF",
		"kSwitchThumb":       "#FFFFFF",
		"kChosenSegment":     "#33384A",
		"kFocusRing":         "#D6E6F4",
		"kPillFill":          "#000000",
		"kSnackbarFill":      "#1C1C1C",
		"kSnackbarText":      "#FFFFFF",
		"kText":              "#FFFFFF",
		"kTextMuted":         "#989898",
		"kTextFaint":         "#989898",
		"kDecoration":        "#5A5A5A",
		"kDanger":            "#FF6C58",
		"kErrorText":         "#FF6C58",
		"kDangerFill":        "#FF6C58",
		"kUrCoral":           "#FF6C58",
		"kUrGreen":           "#87FB67",
		"kProviderGreen":     "#87FB67",
		"kUrPink":            "#ED8FFF",
		"kAccent":            "#EFF7BB",
		"kToggleAccent":      "#638BFC",
		"kActionText":        "#638BFC",
		"kUrLightBlue":       "#D6E6F4",
		"kUrAmber":           "#F5C242",
		"kProGold":           "#FFC400",
		"kProGoldLight":      "#FFE082",
		"kReferralGold":      "#F5B93C",
		"kReferralGoldLight": "#FFD76A",
		"kStatusConnecting":  "#E6EA23",
		"kStatusIdle":        "#2A60FF",
		"kSeriesBlue":        "#2A60FF",
		"kConnectCore":       "#0039DE",
	} {
		if got := dark(name); got != parseHexColor(t, want) {
			t.Errorf("UrColors.h: %s's dark value is %s, the review decided %s", name, got, want)
		}
	}

	// the floors, on every dark surface
	surfaces := map[string]themeColor{"the page #101010": themeDarkPage, "the sheet #151515": themeDarkSheet,
		"a card #1C1C1C": themeDarkCard, "a card under the pointer #242424": themeDarkCardHover}
	for _, name := range []string{"kText", "kTextMuted", "kTextFaint", "kDanger", "kErrorText", "kUrGreen", "kActionText",
		"kUrLightBlue", "kUrAmber", "kProGold", "kProGoldLight", "kReferralGold", "kReferralGoldLight",
		"kReferralGoldPale", "kUrPink", "kAccent"} {
		for where, surface := range surfaces {
			if ratio := themeContrast(dark(name), surface); ratio < 4.5 {
				t.Errorf("%s's dark value %s is %.2f:1 on %s, text needs 4.5:1", name, dark(name), ratio, where)
			}
		}
	}
	for _, name := range []string{"kUrCoral", "kStatusIdle", "kStatusConnecting", "kProviderGreen", "kToggleAccent",
		"kFocusRing", "kSeriesBlue", "kUrMutedCoral", "kUrYellow"} {
		for where, surface := range surfaces {
			if ratio := themeContrast(dark(name), surface); ratio < 3 {
				t.Errorf("%s's dark value %s is %.2f:1 on %s, a mark needs 3:1", name, dark(name), ratio, where)
			}
		}
	}
	// a control's outline and a field's resting edge, over each surface
	for where, surface := range surfaces {
		if ratio := themeContrast(themeOver(dark("kControlOutline"), surface), surface); ratio < 3 {
			t.Errorf("the dark control outline is %.2f:1 on %s, a control's edge needs 3:1", ratio, where)
		}
	}
	// decoration only: #5A5A5A does not read as text on a card
	if ratio := themeContrast(dark("kDecoration"), themeDarkCard); 3 <= ratio {
		t.Errorf("kDecoration's dark value is %.2f:1 on a card; the review's decoration grey is #5A5A5A, 2.5:1", ratio)
	}
	// words on their fills, and on the chip and the snackbar
	for _, pair := range [][2]string{
		{"kOnAction", "kToggleAccent"},
		{"kInverseText", "kAccentFill"},
		{"kOnStatusFill", "kUrGreen"},
		{"kOnStatusFill", "kUrAmber"},
		{"kOnStatusFill", "kDangerFill"},
		{"kOnStatusFill", "kTextMuted"},
		{"kUrLightBlue", "kChipFill"},
		{"kTextMuted", "kChipFill"},
		{"kSnackbarText", "kSnackbarFill"},
	} {
		if ratio := themeContrast(dark(pair[0]), dark(pair[1])); ratio < 4.5 {
			t.Errorf("%s on %s is %.2f:1 in the dark theme, words need 4.5:1", pair[0], pair[1], ratio)
		}
	}

	// the providers not added: grey, 3:1 on the connect shape at rest and
	// under the pointer, never the failed coral
	canvas := StripComments(ReadAppSource(t, "ConnectCanvas.cpp"))
	shapes := map[string]themeToken{}
	for _, match := range themeLocalTokenPattern.FindAllStringSubmatch(canvas, -1) {
		shapes[match[1]] = themeToken{parseColorParts(t, match[2]), parseColorParts(t, match[3])}
	}
	notAdded, ok := shapes["kNotAddedDot"]
	if !ok {
		t.Fatal("ConnectCanvas.cpp no longer declares kNotAddedDot; update this contract")
	}
	if notAdded.dark != parseHexColor(t, "#6B7280") {
		t.Errorf("ConnectCanvas.cpp: kNotAddedDot's dark value is %s, the review decided #6B7280", notAdded.dark)
	}
	for _, name := range []string{"kGlobeOnPage", "kGlobeOnPageHover"} {
		if ratio := themeContrast(notAdded.dark, shapes[name].dark); ratio < 3 {
			t.Errorf("the dark not-added dots are %.2f:1 on %s, a mark needs 3:1", ratio, name)
		}
	}

	// the dictionary: dialog primaries, switches and the action template
	// darken; the primary text white; fields at the control outline with
	// placeholders in the faint text; the rail the page's color behind a
	// hairline, its selection pink
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	dictionary := themeDictionary(t, appXaml, "Default")
	brushes := map[string]string{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(dictionary, -1) {
		brushes[match[1]] = match[2]
	}
	// and the controls' own keys (TestControlsHaveOneLook)
	for key, value := range controlsDictionary(t, appXaml, "Default") {
		brushes[key] = value
	}
	for key, want := range map[string]string{
		"AccentButtonBackground":                      "#638BFC",
		"AccentButtonBackgroundPointerOver":           "#5C81E9",
		"AccentButtonBackgroundPressed":               "#597CE0",
		"ToggleSwitchFillOnPointerOver":               "#5C81E9",
		"ToggleSwitchFillOnPressed":                   "#597CE0",
		"ToggleSwitchStrokeOnPointerOver":             "#5C81E9",
		"ToggleSwitchStrokeOnPressed":                 "#597CE0",
		"UrActionHoverFill":                           "#5C81E9",
		"UrActionPressedFill":                         "#597CE0",
		"TextFillColorPrimaryBrush":                   "#FFFFFF",
		"TextControlBorderBrush":                      "#59FFFFFF",
		"TextControlBorderBrushPointerOver":           "#59FFFFFF",
		"TextControlPlaceholderForeground":            "#989898",
		"TextControlPlaceholderForegroundPointerOver": "#989898",
		"TextControlPlaceholderForegroundFocused":     "#989898",
		"NavigationViewDefaultPaneBackground":         "#101010",
		"NavigationViewExpandedPaneBackground":        "#101010",
		"NavigationViewTopPaneBackground":             "#101010",
		"SplitViewPaneBackground":                     "#101010",
		"NavigationViewContentGridBorderBrush":        "#1FFFFFFF",
		"NavigationViewSelectionIndicatorForeground":  "#ED8FFF",
		"NavigationViewItemForegroundSelected":        "#FFFFFF",
	} {
		if got := brushes[key]; got != want {
			t.Errorf("App.xaml's dark %s is %q, the review decided %q", key, got, want)
		}
	}
	for _, want := range []string{
		`<Thickness x:Key="NavigationViewContentGridBorderThickness">1,0,0,0</Thickness>`,
		`<x:Double x:Key="UrActionHoverLayerOpacity">0</x:Double>`,
		`<x:Double x:Key="UrActionPressedLayerOpacity">0</x:Double>`,
	} {
		if !strings.Contains(dictionary, want) {
			t.Errorf("App.xaml's dark theme dictionary is missing %s", want)
		}
	}
	blue := parseHexColor(t, "#638BFC")
	white := parseHexColor(t, "#FFFFFF")
	ink := parseHexColor(t, "#101010")
	for _, key := range []string{"AccentButtonBackgroundPointerOver", "AccentButtonBackgroundPressed", "UrActionHoverFill",
		"UrActionPressedFill", "ToggleSwitchFillOnPointerOver", "ToggleSwitchFillOnPressed"} {
		fill := parseHexColor(t, brushes[key])
		if themeLuminance(blue) <= themeLuminance(fill) {
			t.Errorf("App.xaml's dark %s %s is not darker than the action blue: a filled control never lightens", key, fill)
		}
		// a white label is 24 px bold (large text, 3:1); a smaller one is the ink
		if ratio := themeContrast(white, fill); ratio < 3 {
			t.Errorf("a white label is %.2f:1 on App.xaml's dark %s, large text needs 3:1", ratio, key)
		}
		if ratio := themeContrast(ink, fill); ratio < 4.5 {
			t.Errorf("the ink is %.2f:1 on App.xaml's dark %s, text needs 4.5:1", ratio, key)
		}
	}
	if ratio := themeContrast(parseHexColor(t, brushes["NavigationViewSelectionIndicatorForeground"]), themeDarkPage); ratio < 3 {
		t.Errorf("the dark selection indicator is %.2f:1 on the rail, a mark needs 3:1", ratio)
	}
	for _, key := range []string{"TextControlPlaceholderForeground", "NavigationViewItemForeground"} {
		for where, surface := range surfaces {
			if ratio := themeContrast(parseHexColor(t, brushes[key]), surface); ratio < 4.5 {
				t.Errorf("App.xaml's dark %s is %.2f:1 on %s, text needs 4.5:1", key, ratio, where)
			}
		}
	}

	// the styles: an empty state's glyph is decoration; a row's arrow, a
	// status field's label and a table's column heading are faint text
	style := func(key string) string {
		start := strings.Index(appXaml, `<Style x:Key="`+key+`"`)
		if start < 0 {
			t.Fatalf("App.xaml no longer has %s; update this contract", key)
		}
		end := strings.Index(appXaml[start:], "</Style>")
		return appXaml[start : start+end]
	}
	for key, want := range map[string]string{
		"UrChevronIconStyle":      `<Setter Property="Foreground" Value="{StaticResource UrTextFaintBrush}" />`,
		"UrEmptyGlyphStyle":       `<Setter Property="Foreground" Value="{StaticResource UrDecorationBrush}" />`,
		"UrStatusFieldLabelStyle": `<Setter Property="Foreground" Value="{StaticResource UrTextFaintBrush}" />`,
		"UrPaneColumnTextStyle":   `<Setter Property="Foreground" Value="{StaticResource UrTextFaintBrush}" />`,
	} {
		if !strings.Contains(style(key), want) {
			t.Errorf("App.xaml's %s is missing %s", key, want)
		}
	}

	// the code: decoration where it is decoration, blue series in the series
	// blue, the not-added grey on its state
	for file, wants := range map[string][]string{
		"UsageBar.cpp": {"MakeLegendEntry(colors::kSeriesBlue,", "{0, colors::kSeriesBlue},",
			"MakeLegendEntry(colors::kDecoration,", "{0, colors::kDecoration},"},
		"BalanceSheets.cpp": {`MakeDataInfoRow(Loc("used_data_key"), colors::kSeriesBlue,`,
			`MakeDataInfoRow(Loc("available_data_key"), colors::kDecoration,`},
		"TransportBar.cpp": {"if (transportType == urnet::TransportTypeP2p) return colors::kSeriesBlue;",
			"return colors::kDecoration;"},
		"WalletPage.cpp":     {"pointsTrack_.Fill(colors::DecorationBrush());"},
		"ProtocolBoard.cpp":  {"track_.Fill(colors::DecorationBrush());"},
		"UrComponents.cpp":   {"icon.Foreground(urnw::colors::DecorationBrush());"},
		"CryptoPayViews.cpp": {"coin.available ? colors::TextBrush() : colors::DecorationBrush()"},
		"Onboarding.cpp":     {": colors::MakeBrush(colors::kDecoration));"},
		"ConnectPage.cpp":    {"urnw::colors::WithAlpha(urnw::colors::kDecoration, 102)"},
		"ConnectCanvas.cpp":  {"case PointState::NotAdded: return kNotAddedDot;"},
		"Theme.cpp":          {`{L"UrDecorationBrush", colors::kDecoration},`},
	} {
		code := StripComments(ReadAppSource(t, file))
		for _, want := range wants {
			if !strings.Contains(code, want) {
				t.Errorf("%s is missing %s", file, want)
			}
		}
	}
	// no track, chevron or blue series left on the text greys or the
	// electric blue
	for file, gones := range map[string][]string{
		"WalletPage.cpp":    {"pointsTrack_.Fill(colors::FaintBrush());"},
		"ProtocolBoard.cpp": {"track_.Fill(colors::FaintBrush());"},
		"UsageBar.cpp":      {"kTextFaint", "kUrElectricBlue"},
		"TransportBar.cpp":  {"kUrElectricBlue"},
	} {
		code := StripComments(ReadAppSource(t, file))
		for _, gone := range gones {
			if strings.Contains(code, gone) {
				t.Errorf("%s still has %s", file, gone)
			}
		}
	}
	if regexp.MustCompile(`\bkOffWhite\b`).MatchString(StripComments(ReadAppSource(t, "UrColors.h"))) {
		t.Error("UrColors.h still has kOffWhite: the primary text is kText, white")
	}
}

// A row's arrow reads (owner, 2026-12-08: "Readable gray on all"): every
// chevron the app draws, in the markup's UrChevronIconStyle or in code, is the
// faint text, #989898 in the dark theme and #5C6066 in the light one, never
// the decoration grey; an empty state's glyph stays decoration.
func TestRowArrowsAreReadable(t *testing.T) {
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	style := func(key string) string {
		start := strings.Index(appXaml, `<Style x:Key="`+key+`"`)
		if start < 0 {
			t.Fatalf("App.xaml no longer has %s; update this contract", key)
		}
		end := strings.Index(appXaml[start:], "</Style>")
		return appXaml[start : start+end]
	}
	if body := style("UrChevronIconStyle"); !strings.Contains(body,
		`<Setter Property="Foreground" Value="{StaticResource UrTextFaintBrush}" />`) {
		t.Errorf("App.xaml's UrChevronIconStyle is not the faint text:\n%s", body)
	}
	if body := style("UrEmptyGlyphStyle"); !strings.Contains(body,
		`<Setter Property="Foreground" Value="{StaticResource UrDecorationBrush}" />`) {
		t.Errorf("App.xaml's UrEmptyGlyphStyle is not decoration:\n%s", body)
	}
	for file, want := range map[string]string{
		"AdvancedSheet.cpp":     "FontIcon icon = Glyph(kChevronGlyph, 12, colors::FaintBrush());",
		"BittensorKeyViews.cpp": "auto chevron = Glyph(kChevronGlyph, 12, colors::FaintBrush());",
		"SettingsSheets.cpp":    "chevron.Foreground(colors::FaintBrush());",
		"ConnectPage.cpp":       "caret.Foreground(urnw::colors::FaintBrush());",
		"TransportBar.cpp":      "chevron.Foreground(faintBrush_);",
		"UrComponents.cpp":      "icon.Foreground(urnw::colors::DecorationBrush());",
	} {
		if !strings.Contains(StripComments(ReadAppSource(t, file)), want) {
			t.Errorf("%s is missing %s", file, want)
		}
	}
	// the markup's chevrons: the style, or the faint text set on the icon
	window := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	chevrons := 0
	for _, icon := range regexp.MustCompile(`(?s)<FontIcon\b[^>]*>`).FindAllString(window, -1) {
		if !regexp.MustCompile(`Glyph="&#x(E76C|E70D|E70E);"`).MatchString(icon) {
			continue
		}
		chevrons++
		if !strings.Contains(icon, `Style="{StaticResource UrChevronIconStyle}"`) &&
			!strings.Contains(icon, `Foreground="{StaticResource UrTextFaintBrush}"`) {
			t.Errorf("MainWindow.xaml draws a row's arrow that is not the faint text: %s", strings.Join(strings.Fields(icon), " "))
		}
	}
	if chevrons < 7 {
		t.Errorf("MainWindow.xaml has %d chevrons, want the 7 rows' arrows; update this contract", chevrons)
	}
	// no chevron anywhere on another grey
	arrow := regexp.MustCompile(`(?:Glyph\(kChevronGlyph, \d+, ([^)]*\)?)\)|(?:chevron|caret)\.Foreground\(([^;]*)\);)`)
	for name, source := range appSourceFiles(t, ".cpp") {
		for _, match := range arrow.FindAllStringSubmatch(StripComments(source), -1) {
			brush := match[1] + match[2]
			if !strings.Contains(brush, "FaintBrush()") && brush != "faintBrush_" {
				t.Errorf("%s draws a row's arrow in %s, not the faint text", name, brush)
			}
		}
	}
	tokens := themeTokens(t)
	if faint := tokens["kTextFaint"]; faint.dark != parseHexColor(t, "#989898") || faint.light != parseHexColor(t, "#5C6066") {
		t.Errorf("UrColors.h: kTextFaint is %s / %s, the readable faint text is #989898 / #5C6066", faint.dark, faint.light)
	}
}
