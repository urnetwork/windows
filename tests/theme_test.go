// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"testing"
)

// The light theme and the Appearance setting (owner, 2026-12-07: "All the
// mocks look good. Go ahead and fully implement on all apps"). The light theme
// changes colors only: every UI color is a token with a dark and a light value
// (UrColors.h), the dark ones the app shipped as the dark theme review
// (2026-12-08) amended them. These read the sources, with comments blanked so
// prose cannot satisfy a contract:
//   - the dark values of the tokens, of App.xaml's brushes and of its dark
//     theme dictionary are the shipped ones, as the dark review amended them
//     (dark_palette_test.go has its floors);
//   - the light values the map gives (Palette.dc.html's dim column) are the
//     map's, and the derived ones read: text at least 4.5:1 and icons at least
//     3:1 on the light page, chip text on its tint, words on their fills;
//   - App.xaml's light dictionary has every key of the dark one, and every Ur*
//     brush is one the theme recolors;
//   - every ContentDialog takes the theme, the window's root carries it, and
//     the tray's menus and the window's frame follow it;
//   - Auto follows Windows's app mode, live on WM_SETTINGCHANGE
//     "ImmersiveColorSet"; the choice is the sdk's (LocalState appearance), Auto
//     by default, written off the UI thread;
//   - the Settings page's Appearance row is Dark | Light | Auto in the app's
//     segmented control, with the note under it, in the store's words.

// themeColor is an ARGB color.
type themeColor struct{ a, r, g, b uint8 }

func (c themeColor) String() string {
	if c.a == 0xFF {
		return fmt.Sprintf("#%02X%02X%02X", c.r, c.g, c.b)
	}
	return fmt.Sprintf("#%02X%02X%02X%02X", c.a, c.r, c.g, c.b)
}

// parseHexColor reads #RRGGBB or #AARRGGBB.
func parseHexColor(t *testing.T, hex string) themeColor {
	t.Helper()
	digits := strings.TrimPrefix(hex, "#")
	value, err := strconv.ParseUint(digits, 16, 32)
	if err != nil || (len(digits) != 6 && len(digits) != 8) {
		t.Fatalf("%q is not a #RRGGBB or #AARRGGBB color", hex)
	}
	if len(digits) == 6 {
		value |= 0xFF000000
	}
	return themeColor{uint8(value >> 24), uint8(value >> 16), uint8(value >> 8), uint8(value)}
}

// parseColorParts reads "255, 0x10, 0x10, 0x10", a winrt::Windows::UI::Color's
// A, R, G, B.
func parseColorParts(t *testing.T, parts string) themeColor {
	t.Helper()
	fields := strings.Split(parts, ",")
	if len(fields) != 4 {
		t.Fatalf("%q is not four color channels", parts)
	}
	var channels [4]uint8
	for i, field := range fields {
		value, err := strconv.ParseUint(strings.TrimSpace(field), 0, 8)
		if err != nil {
			t.Fatalf("%q: channel %q: %v", parts, field, err)
		}
		channels[i] = uint8(value)
	}
	return themeColor{channels[0], channels[1], channels[2], channels[3]}
}

type themeToken struct{ dark, light themeColor }

var themeTokenPattern = regexp.MustCompile(
	`inline constexpr ThemeColor (k\w+)\{\{([^}]*)\}, \{([^}]*)\}\};`)
var themeTokenAliasPattern = regexp.MustCompile(`inline constexpr ThemeColor (k\w+) = (k\w+);`)

// UrColors.h's tokens by name.
func themeTokens(t *testing.T) map[string]themeToken {
	t.Helper()
	header := StripComments(ReadAppSource(t, "UrColors.h"))
	tokens := map[string]themeToken{}
	for _, match := range themeTokenPattern.FindAllStringSubmatch(header, -1) {
		tokens[match[1]] = themeToken{parseColorParts(t, match[2]), parseColorParts(t, match[3])}
	}
	for _, match := range themeTokenAliasPattern.FindAllStringSubmatch(header, -1) {
		target, ok := tokens[match[2]]
		if !ok {
			t.Fatalf("UrColors.h: %s names %s, which is not a token", match[1], match[2])
		}
		tokens[match[1]] = target
	}
	if len(tokens) == 0 {
		t.Fatal("UrColors.h declares no ThemeColor tokens; update this contract")
	}
	return tokens
}

// WCAG 2 relative luminance and contrast, over opaque colors.
func themeLuminance(c themeColor) float64 {
	channel := func(v uint8) float64 {
		x := float64(v) / 255
		if x <= 0.04045 {
			return x / 12.92
		}
		return math.Pow((x+0.055)/1.055, 2.4)
	}
	return 0.2126*channel(c.r) + 0.7152*channel(c.g) + 0.0722*channel(c.b)
}

func themeContrast(a, b themeColor) float64 {
	la, lb := themeLuminance(a), themeLuminance(b)
	if la < lb {
		la, lb = lb, la
	}
	return (la + 0.05) / (lb + 0.05)
}

// over composes c, at its own alpha, over the opaque surface.
func themeOver(c, surface themeColor) themeColor {
	mix := func(x, y uint8) uint8 {
		return uint8((uint32(x)*uint32(c.a) + uint32(y)*uint32(255-c.a) + 127) / 255)
	}
	return themeColor{0xFF, mix(c.r, surface.r), mix(c.g, surface.g), mix(c.b, surface.b)}
}

// The dark values the app shipped before the light theme (UrColors.h and
// App.xaml at 258a8444), as the dark theme review (owner, 2026-12-08: "All of
// it"; DESIGNSTYLE.md at mmm c8d8df713) amended them, and the dark value of
// each token added for a role a review splits off: the value of the color that
// role wore. A token not listed here fails, so a new one is checked against
// what it replaces.
var themeShippedDark = map[string]string{
	"kBackground":  "#101010",
	"kSheet":       "#151515",
	"kCard":        "#1C1C1C",
	"kCardHover":   "#242424",
	"kCardPressed": "#2A2A2A",
	"kBorder":      "#1FFFFFFF",
	// the dark review: the primary text white, faint text the secondary's
	// grey, the one danger red the coral
	"kText":              "#FFFFFF",
	"kTextMuted":         "#989898",
	"kTextFaint":         "#989898",
	"kDanger":            "#FF6C58",
	"kInverseText":       "#101010",
	"kAccent":            "#EFF7BB",
	"kToggleAccent":      "#638BFC",
	"kProGold":           "#FFC400",
	"kProGoldLight":      "#FFE082",
	"kReferralGold":      "#F5B93C",
	"kReferralGoldLight": "#FFD76A",
	"kReferralGoldPale":  "#FFE38A",
	"kReferralGoldInk":   "#241A05",
	"kStatusConnecting":  "#E6EA23",
	"kStatusIdle":        "#2A60FF",
	"kUrGreen":           "#87FB67",
	"kUrPink":            "#ED8FFF",
	"kUrCoral":           "#FF6C58",
	// the dark review: blue series take the status dot's #2A60FF
	"kSeriesBlue":   "#2A60FF",
	"kUrLightBlue":  "#D6E6F4",
	"kUrYellow":     "#E6EA23",
	"kUrMutedCoral": "#C8604F",
	"kUrAmber":      "#F5C242",
	// roles split off for the light theme, at the dark value they wore
	"kRowFill":              "#1C1C1C",   // UrPaneRowButtonStyle's hover, UrCardBrush
	"kBorderStrong":         "#38FFFFFF", // the edge a step up
	"kSkeleton":             "#14FFFFFF", // UrSkeletonStyle, the hero's orbits
	"kWash":                 "#0AFFFFFF", // the hero's connector wash
	"kScrim":                "#F5101010", // the referral crowning's cover
	"kScrimWell":            "#59000000", // its code box
	"kPillFill":             "#000000",   // the slow pill, the kill switch notice
	"kOnAction":             "#101010",   // UrPaneActionPrimaryStyle's words
	"kOnStatusFill":         "#101010",   // kInverseText on a status fill
	"kDangerFill":           "#FF6C58",   // the filled coral destructive button
	"kAccentFill":           "#EFF7BB",   // AccentBrush as a fill
	"kActionText":           "#638BFC",   // kToggleAccent as words
	"kProGoldFill":          "#FFC400",
	"kProGoldLightFill":     "#FFE082",
	"kReferralGoldFill":     "#F5B93C",
	"kReferralGoldPaleFill": "#FFE38A",
	"kErrorText":            "#FF6C58", // UrErrorTextBrush, coral as words
	"kConnectCore":          "#0039DE", // the hero's electric blue
	"kProviderGreen":        "#87FB67", // kUrGreen: the added provider dots, the connected status dot
	// roles the light theme review split off (2026-12-07), at the dark value
	// they wore, and the two it gives a dark value of its own
	"kSheetCard":      "#1C1C1C",   // kCard: a card inside a sheet
	"kChipFill":       "#2B2B2B",   // the dark review's chip fill, off the hover color
	"kControlOutline": "#59FFFFFF", // the dark review's control outline, white at 35%
	"kControlOff":     "#59FFFFFF", // DESIGNSTYLE "Controls": a part that is off
	"kSwitchThumb":    "#FFFFFF",   // the switch's thumb, on and off
	"kChosenSegment":  "#33384A",   // a chosen segment or chip
	"kSnackbarFill":   "#1C1C1C",   // the dark InfoBar's fill
	"kSnackbarText":   "#FFFFFF",   // the dark theme's primary text
	"kFocusRing":      "#D6E6F4",   // the review's dark focus ring
	"kOnImageText":    "#FFFFFF",   // the sign-in carousel's words over its photographs
	// the connect pill stack (owner, 2026-12-21; pro-quality-speed-pill.html):
	// the mock's hairline, and its toast, the other theme's card and text
	"kHairline":  "#333333",
	"kToastFill": "#E9EBEF",
	"kToastText": "#101010",
	// the role the dark review split off faint text: decoration, at the
	// faint grey it wore
	"kDecoration": "#5A5A5A",
	// the compute balance's bar, at the dark kUrPink and kUrAmber
	"kComputeUsed":     "#ED8FFF",
	"kComputeSetAside": "#F5C242",
	// the storage a plan includes: kUrGreen, and a green of its own for what is left
	"kComputeStorageUsed": "#87FB67",
	"kComputeStorageLeft": "#1B8308",
}

// The light theme's surfaces (Palette.dc.html, dim): the page, the raised
// surface (the sheet, the nav pane, a pane's header) and the card.
var (
	themeLightPage   = themeColor{0xFF, 0xDC, 0xDF, 0xE4}
	themeLightRaised = themeColor{0xFF, 0xE9, 0xEB, 0xEF}
)

// Every token's dark value is the shipped one, as the dark review amended it.
func TestThemeTokensKeepTheShippedDarkValues(t *testing.T) {
	tokens := themeTokens(t)
	for _, name := range sortedThemeTokenNames(tokens) {
		want, ok := themeShippedDark[name]
		if !ok {
			t.Errorf("UrColors.h: %s has no shipped dark value in this contract: add it with the dark value of the color it replaces", name)
			continue
		}
		if got := tokens[name].dark; got != parseHexColor(t, want) {
			t.Errorf("UrColors.h: %s's dark value is %s, the dark palette's is %s", name, got, want)
		}
	}
	for name := range themeShippedDark {
		if _, ok := tokens[name]; !ok {
			t.Errorf("UrColors.h no longer declares %s; update this contract", name)
		}
	}
}

func sortedThemeTokenNames(tokens map[string]themeToken) []string {
	names := make([]string, 0, len(tokens))
	for name := range tokens {
		names = append(names, name)
	}
	sort.Strings(names)
	return names
}

// The light values the map gives are the map's: the page #DCDFE4, the raised
// surfaces #E9EBEF, cards #DCDFE4, primary text #101010, secondary #4A4D52, the
// button blue #2A60FF, the link pink #A417B4, the coral #E5351D, and the
// connect circle and the status dot in the button blue.
func TestThemeTokensTakeTheMapsLightValues(t *testing.T) {
	tokens := themeTokens(t)
	for name, want := range map[string]string{
		"kBackground":   "#DCDFE4",
		"kSheet":        "#E9EBEF",
		"kCard":         "#E9EBEF",
		"kText":         "#101010",
		"kTextMuted":    "#4A4D52",
		"kToggleAccent": "#2A60FF",
		"kStatusIdle":   "#2A60FF",
		"kConnectCore":  "#2A60FF",
		"kUrPink":       "#A417B4",
		"kUrCoral":      "#E5351D",
	} {
		if got := tokens[name].light; got != parseHexColor(t, want) {
			t.Errorf("UrColors.h: %s's light value is %s, the map's is %s", name, got, want)
		}
	}
}

// The derived light values read: text at least 4.5:1 on the light page and
// the raised surface, the text of a chip on its 14% tint as well; icons and
// graphics at least 3:1; and words on a fill at least 4.5:1 on that fill.
func TestThemeTokensLightContrast(t *testing.T) {
	tokens := themeTokens(t)
	light := func(name string) themeColor {
		token, ok := tokens[name]
		if !ok {
			t.Fatalf("UrColors.h no longer declares %s; update this contract", name)
		}
		return token.light
	}
	text := []string{"kText", "kTextMuted", "kTextFaint", "kDanger", "kErrorText", "kAccent", "kActionText",
		"kProGold", "kProGoldLight", "kReferralGold", "kReferralGoldLight", "kReferralGoldPale", "kUrGreen",
		"kUrPink", "kUrAmber", "kUrLightBlue", "kSeriesBlue", "kUrMutedCoral"}
	for _, name := range text {
		for _, surface := range []themeColor{themeLightPage, themeLightRaised} {
			if ratio := themeContrast(light(name), surface); ratio < 4.5 {
				t.Errorf("%s's light value %s is %.2f:1 on %s, text needs 4.5:1", name, light(name), ratio, surface)
			}
		}
	}
	// a chip's words are its color on 36/255 of it (StatsSheets MakeChip)
	for _, name := range []string{"kUrGreen", "kUrAmber", "kTextMuted", "kErrorText", "kAccent"} {
		tint := light(name)
		tint.a = 36
		if ratio := themeContrast(light(name), themeOver(tint, themeLightPage)); ratio < 4.5 {
			t.Errorf("%s's light value %s is %.2f:1 on its chip's tint, chip text needs 4.5:1", name, light(name), ratio)
		}
	}
	for _, name := range []string{"kUrCoral", "kStatusConnecting", "kStatusIdle", "kToggleAccent", "kUrYellow",
		"kConnectCore", "kTextFaint", "kProviderGreen"} {
		if ratio := themeContrast(light(name), themeLightPage); ratio < 3 {
			t.Errorf("%s's light value %s is %.2f:1 on the light page, an icon needs 3:1", name, light(name), ratio)
		}
	}
	for _, pair := range [][2]string{
		{"kOnAction", "kToggleAccent"},
		{"kInverseText", "kAccentFill"},
		{"kOnStatusFill", "kUrGreen"},
		{"kOnStatusFill", "kUrAmber"},
		{"kOnStatusFill", "kDangerFill"},
		{"kOnStatusFill", "kTextMuted"},
		{"kInverseText", "kProGoldFill"},
		{"kInverseText", "kProGoldLightFill"},
		{"kReferralGoldInk", "kReferralGoldFill"},
		{"kReferralGoldInk", "kReferralGoldPaleFill"},
	} {
		if ratio := themeContrast(light(pair[0]), light(pair[1])); ratio < 4.5 {
			t.Errorf("%s on %s is %.2f:1 in the light theme, words need 4.5:1", pair[0], pair[1], ratio)
		}
	}
}

// The ResourceDictionary at `key` inside App.xaml's theme dictionaries.
func themeDictionary(t *testing.T, appXaml, key string) string {
	t.Helper()
	open := `<ResourceDictionary x:Key="` + key + `">`
	start := strings.Index(appXaml, open)
	if start < 0 {
		t.Fatalf("App.xaml has no %s theme dictionary", key)
	}
	end := strings.Index(appXaml[start:], "</ResourceDictionary>")
	if end < 0 {
		t.Fatalf("App.xaml's %s theme dictionary does not end", key)
	}
	return appXaml[start : start+end]
}

var themeBrushPattern = regexp.MustCompile(`<SolidColorBrush x:Key="(\w+)" Color="([^"]+)" />`)
var themeKeyPattern = regexp.MustCompile(`x:Key="(\w+)"`)

// The dark theme dictionary is the shipped one, and the light one has every
// key of it (a key it lacked would fall back to WinUI's stock light value), in
// the light values of the tokens those keys mirror.
func TestThemeDictionariesAreTheDarkOneAndItsLightTwin(t *testing.T) {
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	dark := themeDictionary(t, appXaml, "Default")
	light := themeDictionary(t, appXaml, "Light")

	shipped := map[string]string{
		// the dialog primaries in the action blue (the light theme review;
		// before it, the lime #EFF7BB, #F5FBD1, #D9E3A3, #33EFF7BB), darkening
		// under the pointer and the press (the dark review; before it, the
		// lighter #7FA0FC and #5378E0)
		"AccentButtonBackground":                          "#638BFC",
		"AccentButtonBackgroundPointerOver":               "#5C81E9",
		"AccentButtonBackgroundPressed":                   "#597CE0",
		"AccentButtonBackgroundDisabled":                  "#33638BFC",
		"AccentButtonForeground":                          "#101010",
		"AccentButtonForegroundPointerOver":               "#101010",
		"AccentButtonForegroundPressed":                   "#101010",
		"AccentButtonForegroundDisabled":                  "#66101010",
		"AccentButtonBorderBrush":                         "Transparent",
		"AccentButtonBorderBrushPointerOver":              "Transparent",
		"AccentButtonBorderBrushPressed":                  "Transparent",
		"TextFillColorPrimaryBrush":                       "#FFFFFF",
		"NavigationViewContentBackground":                 "Transparent",
		"NavigationViewContentGridBorderBrush":            "#1FFFFFFF",
		"NavigationViewDefaultPaneBackground":             "#101010",
		"NavigationViewExpandedPaneBackground":            "#101010",
		"NavigationViewTopPaneBackground":                 "#101010",
		"SplitViewPaneBackground":                         "#101010",
		"NavigationViewItemSeparatorForeground":           "#1FFFFFFF",
		"NavigationViewSelectionIndicatorForeground":      "#ED8FFF",
		"NavigationViewItemBackgroundSelected":            "#242424",
		"NavigationViewItemBackgroundSelectedPointerOver": "#2A2A2A",
		"NavigationViewItemBackgroundSelectedPressed":     "#2A2A2A",
		"NavigationViewItemBackgroundPointerOver":         "#1C1C1C",
		"NavigationViewItemBackgroundPressed":             "#242424",
		"NavigationViewItemForeground":                    "#989898",
		"NavigationViewItemForegroundSelected":            "#FFFFFF",
		"NavigationViewItemForegroundPointerOver":         "#FFFFFF",
		"NavigationViewItemForegroundPressed":             "#FFFFFF",
		"NavigationViewItemForegroundSelectedPointerOver": "#FFFFFF",
		"NavigationViewItemForegroundSelectedPressed":     "#FFFFFF",
		"InfoBarSuccessSeverityBackgroundBrush":           "#1C1C1C",
		"InfoBarSuccessSeverityIconBackground":            "#87FB67",
		"InfoBarErrorSeverityBackgroundBrush":             "#1C1C1C",
		"InfoBarErrorSeverityIconBackground":              "#FF6C58",
		"InfoBarWarningSeverityBackgroundBrush":           "#1C1C1C",
		"InfoBarWarningSeverityIconBackground":            "#F5C242",
		"SelectorBarItemPillFill":                         "#638BFC",
		"SelectorBarItemBackgroundSelected":               "#26638BFC",
		// the action blue's hover and press: the fill darkens (the dark review)
		"UrActionHoverFill":   "#5C81E9",
		"UrActionPressedFill": "#597CE0",
		// the review's dark focus ring and the floating surfaces' hairline
		"SystemControlFocusVisualPrimaryBrush":   "#D6E6F4",
		"SystemControlFocusVisualSecondaryBrush": "Transparent",
		"FlyoutBorderThemeBrush":                 "#1FFFFFFF",
		"MenuFlyoutPresenterBorderBrush":         "#1FFFFFFF",
		"ContentDialogBorderBrush":               "#1FFFFFFF",
	}
	darkBrushes := map[string]string{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(dark, -1) {
		darkBrushes[match[1]] = match[2]
	}
	for key, want := range shipped {
		if got := darkBrushes[key]; got != want {
			t.Errorf("App.xaml's dark theme dictionary has %s = %q, the dark palette's is %q", key, got, want)
		}
	}
	if len(darkBrushes) != len(shipped) {
		t.Errorf("App.xaml's dark theme dictionary has %d brushes, the app shipped %d", len(darkBrushes), len(shipped))
	}

	keys := func(dictionary string) []string {
		found := []string{}
		for _, match := range themeKeyPattern.FindAllStringSubmatch(dictionary, -1) {
			found = append(found, match[1])
		}
		sort.Strings(found)
		return found
	}
	darkKeys, lightKeys := keys(dark), keys(light)
	// the dictionaries' own keys ("Default", "Light") lead each block
	if strings.Join(darkKeys, ",") != strings.Join(replaceThemeKey(lightKeys, "Light", "Default"), ",") {
		t.Errorf("App.xaml's light theme dictionary does not have the dark one's keys:\n dark  %v\n light %v", darkKeys, lightKeys)
	}

	lightBrushes := map[string]string{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(light, -1) {
		lightBrushes[match[1]] = match[2]
	}
	for key, want := range map[string]string{
		// the map's: the raised surface, the inactive and active tab, text
		"NavigationViewDefaultPaneBackground":        "#E9EBEF",
		"NavigationViewExpandedPaneBackground":       "#E9EBEF",
		"NavigationViewTopPaneBackground":            "#E9EBEF",
		"SplitViewPaneBackground":                    "#E9EBEF",
		"NavigationViewItemForeground":               "#4A4D52",
		"NavigationViewSelectionIndicatorForeground": "#C320D9",
		"NavigationViewItemForegroundSelected":       "#101010",
		"TextFillColorPrimaryBrush":                  "#101010",
		"SelectorBarItemPillFill":                    "#2A60FF",
		"InfoBarWarningSeverityBackgroundBrush":      "#E9EBEF",
	} {
		if got := lightBrushes[key]; got != want {
			t.Errorf("App.xaml's light theme dictionary has %s = %q, want %q", key, got, want)
		}
	}
	// what a light control's text reads on: the light page
	for _, key := range []string{"TextFillColorPrimaryBrush",
		"NavigationViewItemForeground", "NavigationViewItemForegroundSelected"} {
		if ratio := themeContrast(parseHexColor(t, lightBrushes[key]), themeLightPage); ratio < 4.5 {
			t.Errorf("App.xaml's light %s is %.2f:1 on the light page, text needs 4.5:1", key, ratio)
		}
	}
	if ratio := themeContrast(parseHexColor(t, lightBrushes["NavigationViewSelectionIndicatorForeground"]), themeLightRaised); ratio < 3 {
		t.Errorf("the light selection indicator is %.2f:1 on the nav pane, an icon needs 3:1", ratio)
	}
}

func replaceThemeKey(keys []string, from, to string) []string {
	out := []string{}
	for _, key := range keys {
		if key == from {
			key = to
		}
		out = append(out, key)
	}
	sort.Strings(out)
	return out
}

var xamlCommentPattern = regexp.MustCompile(`(?s)<!--.*?-->`)

func stripXamlComments(source string) string {
	return xamlCommentPattern.ReplaceAllStringFunc(source, func(comment string) string {
		return strings.Repeat("\n", strings.Count(comment, "\n"))
	})
}

var themeXamlBrushEntryPattern = regexp.MustCompile(
	`\{L"(Ur\w+)", colors::(?:(k\w+)|WithAlpha\(colors::(k\w+), (0x[0-9A-Fa-f]+)\))\}`)

// Every Ur* brush of App.xaml's palette is a token the theme recolors in place
// (Theme.cpp kXamlBrushes), written in its token's dark value, so a
// StaticResource that names one follows the theme and the dark theme is the
// shipped one.
func TestAppXamlBrushesAreTokensTheThemeRecolors(t *testing.T) {
	tokens := themeTokens(t)
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	paletteStart := strings.Index(appXaml, "</ResourceDictionary.MergedDictionaries>")
	if paletteStart < 0 {
		t.Fatal("App.xaml no longer merges its dictionaries before the palette; update this contract")
	}
	palette := map[string]themeColor{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(appXaml[paletteStart:], -1) {
		if strings.HasPrefix(match[1], "Ur") {
			palette[match[1]] = parseHexColor(t, match[2])
		}
	}
	theme := StripComments(ReadAppSource(t, "Theme.cpp"))
	table := map[string]themeToken{}
	for _, match := range themeXamlBrushEntryPattern.FindAllStringSubmatch(theme, -1) {
		name := match[2]
		if name == "" {
			name = match[3]
		}
		token, ok := tokens[name]
		if !ok {
			t.Errorf("Theme.cpp gives %s the token %s, which UrColors.h does not declare", match[1], name)
			continue
		}
		if match[4] != "" {
			alpha, err := strconv.ParseUint(match[4], 0, 8)
			if err != nil {
				t.Fatalf("Theme.cpp %s: %v", match[1], err)
			}
			token.dark.a, token.light.a = uint8(alpha), uint8(alpha)
		}
		table[match[1]] = token
	}
	for key, color := range palette {
		token, ok := table[key]
		if !ok {
			t.Errorf("App.xaml's %s is not in Theme.cpp's kXamlBrushes: it would keep its dark color in the light theme", key)
			continue
		}
		if color != token.dark {
			t.Errorf("App.xaml's %s is %s, its token's dark value is %s", key, color, token.dark)
		}
	}
	for key := range table {
		if _, ok := palette[key]; !ok {
			t.Errorf("Theme.cpp's kXamlBrushes names %s, which App.xaml does not define", key)
		}
	}
	// the styles spend the palette: no literal color outside it and the
	// theme dictionaries but the invariant white and black of URButton and
	// the sign-in buttons
	styles := appXaml[paletteStart:]
	for _, match := range regexp.MustCompile(`Value="(#[0-9A-Fa-f]{6,8})"`).FindAllStringSubmatch(styles, -1) {
		t.Errorf("App.xaml sets the literal color %s in a style; name a palette brush", match[1])
	}
}

// The light theme's words where they sit on a color of their own: the
// primary action's on the button blue.
func TestThemeActionWordsReadOnTheirFills(t *testing.T) {
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	primary := regexp.MustCompile(`(?s)<Style x:Key="UrPaneActionPrimaryStyle".*?</Style>`).FindString(appXaml)
	ProvideRequire(t, "App.xaml UrPaneActionPrimaryStyle", primary,
		`<Setter Property="Background" Value="{StaticResource UrBlueMediumBrush}" />`,
		`<Setter Property="Foreground" Value="{StaticResource UrOnActionBrush}" />`)
	rowButton := regexp.MustCompile(`(?s)<Style x:Key="UrPaneRowButtonStyle".*?</Style>`).FindString(appXaml)
	ProvideRequire(t, "App.xaml UrPaneRowButtonStyle", rowButton,
		`<Setter Target="Root.Background" Value="{StaticResource UrRowFillBrush}" />`)
}

var themeDialogConstructionPattern = regexp.MustCompile(
	`\bContentDialog\s+\w+\s*;|\bContentDialog\(\)|\bContentDialog\s+\w+\s*\{\s*\}`)

// A ContentDialog is hosted in a popup outside the window's tree and does not
// inherit the root's theme: every one the app makes takes it from the theme
// (theme::Track) in the function that makes it.
func TestEveryContentDialogTakesTheTheme(t *testing.T) {
	made := 0
	for name, source := range appSourceFiles(t, ".cpp") {
		code := StripComments(source)
		for _, match := range themeDialogConstructionPattern.FindAllStringIndex(code, -1) {
			made++
			end := definitionEnd.FindStringIndex(code[match[0]:])
			body := code[match[0]:]
			if end != nil {
				body = code[match[0] : match[0]+end[0]]
			}
			if !strings.Contains(body, "theme::Track(") {
				line := strings.Count(code[:match[0]], "\n") + 1
				t.Errorf("%s:%d makes a ContentDialog that never takes the theme (theme::Track)", name, line)
			}
		}
	}
	if made == 0 {
		t.Fatal("no ContentDialog constructions found; update this contract")
	}
	settings := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	quitRequireSequence(t, "rows::MakeSheet",
		DefinitionBody(t, "SettingsSheets.cpp", settings, "ContentDialog MakeSheet(XamlRoot const& root, hstring const& title,"),
		regexp.QuoteMeta("ContentDialog dialog;"), regexp.QuoteMeta("theme::Track(dialog);"), regexp.QuoteMeta("return dialog;"))
}

// The window's root carries the theme to everything in the window; the
// frame, the caption buttons and the tray's menus follow it.
func TestThemeReachesTheWindowAndTheTray(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	quitRequireSequence(t, "MainWindow::MainWindow",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "MainWindow::MainWindow() {"),
		regexp.QuoteMeta("InitializeComponent();"),
		regexp.QuoteMeta("urnw::theme::Track(root);"),
		regexp.QuoteMeta("ApplyThemeSurfaces();"),
		regexp.QuoteMeta("themeSurfaces_ = urnw::theme::Subscribe("))

	shell := StripComments(ReadAppSource(t, "WindowShell.cpp"))
	signOutRequireInOrder(t, "shell::ApplyNativeShell",
		DefinitionBody(t, "WindowShell.cpp", shell, "bool ApplyNativeShell("),
		regexp.QuoteMeta("ApplyCaptionButtonColors(appWindow);"),
		regexp.QuoteMeta("ApplyFrameTheme(hwnd);"),
		regexp.QuoteMeta("chromeTheme = urnw::theme::Subscribe("),
		regexp.QuoteMeta("ApplyCaptionButtonColors(window);"),
		regexp.QuoteMeta("ApplyFrameTheme(hwnd);"))
	ProvideRequire(t, "WindowShell.cpp ApplyFrameTheme", shell,
		"constexpr DWORD kUseImmersiveDarkMode = 20;",
		"::DwmSetWindowAttribute(hwnd, kUseImmersiveDarkMode, &dark, sizeof(dark));")

	tray := StripComments(ReadAppSource(t, "TrayIcon.cpp"))
	ProvideRequire(t, "TrayIcon::Create", DefinitionBody(t, "TrayIcon.cpp", tray, "bool TrayIcon::Create("),
		"theme::SetMenuOwner(hwnd_);")

	theme := StripComments(ReadAppSource(t, "Theme.cpp"))
	menus := DefinitionBody(t, "Theme.cpp", theme, "void ApplyMenuTheme(bool light, HWND owner) {")
	quitRequireSequence(t, "ApplyMenuTheme", menus,
		regexp.QuoteMeta("api.setPreferredAppMode(light ? PreferredAppMode::ForceLight : PreferredAppMode::ForceDark);"),
		regexp.QuoteMeta("api.flushMenuThemes();"))
	ProvideRequire(t, "Theme.cpp MenuTheme", theme,
		"MAKEINTRESOURCEA(135)", "MAKEINTRESOURCEA(136)", "constexpr uint32_t kFirstBuildWithAppMode = 18362;")
	colors := DefinitionBody(t, "Theme.cpp", theme, "void ApplyColors(bool light) {")
	quitRequireSequence(t, "ApplyColors", colors,
		regexp.QuoteMeta("colors::detail::lightShown.store(light, std::memory_order_release);"),
		regexp.QuoteMeta("brush.Color(ColorOf(key, light));"),
		regexp.QuoteMeta("element.RequestedTheme(requested);"),
		regexp.QuoteMeta("ApplyMenuTheme(light, state.menuOwner);"))
}

// Auto follows Windows's app mode: read at start and again, live, on each
// WM_SETTINGCHANGE "ImmersiveColorSet" the tray's window receives.
func TestAutoFollowsWindowsAppMode(t *testing.T) {
	tray := StripComments(ReadAppSource(t, "TrayIcon.cpp"))
	quitRequireSequence(t, "TrayIcon::WndProc", tray,
		regexp.QuoteMeta("case WM_SETTINGCHANGE:"),
		regexp.QuoteMeta(`L"ImmersiveColorSet") == 0) {`),
		regexp.QuoteMeta("theme::OnSystemColorsChanged();"))

	theme := StripComments(ReadAppSource(t, "Theme.cpp"))
	ProvideRequire(t, "theme::SystemPrefersLight",
		DefinitionBody(t, "Theme.cpp", theme, "bool SystemPrefersLight() {"),
		`L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"`,
		`L"AppsUseLightTheme"`,
		"if (read != ERROR_SUCCESS) return true;",
		"return value != 0;")
	quitRequireSequence(t, "theme::OnSystemColorsChanged",
		DefinitionBody(t, "Theme.cpp", theme, "void OnSystemColorsChanged() {"),
		regexp.QuoteMeta("const bool systemLight = SystemPrefersLight();"),
		regexp.QuoteMeta("state.systemLight = systemLight;"),
		`Apply\(\s*false\);`)
	quitRequireSequence(t, "theme::Start",
		DefinitionBody(t, "Theme.cpp", theme, "void Start(Store store) {"),
		regexp.QuoteMeta("state.choice = state.store.read();"),
		regexp.QuoteMeta("state.systemLight = SystemPrefersLight();"),
		regexp.QuoteMeta("AdoptXamlBrushes();"),
		`Apply\(\s*true\);`)
	ProvideRequire(t, "theme::Apply", DefinitionBody(t, "Theme.cpp", theme, "void Apply(bool force) {"),
		"appearance::ShowsLight(state.choice, state.systemLight)")
}

// The rule and the stored words, compiled and run (tools/appearance-tests.cpp):
// Auto by default, Light and Auto-under-a-light-Windows light, Dark dark, and
// a word this build does not know read as Auto.
func TestAppearanceRule(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the appearance tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "appearance-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "appearance-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the appearance tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("appearance: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="Theme.cpp" />`, `<ClInclude Include="Theme.h" />`,
		`<ClInclude Include="Appearance.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj is missing %s", item)
		}
	}
}

// The choice is the sdk's (LocalState appearance, kept across a sign-out): read
// once at start through the read handle, which waits on no pass, and written
// on the file worker, because the sdk's write takes its auth lock. The sdk's
// listener follows the local state, and a choice the app stored itself is not
// told back.
func TestAppearanceIsTheSdks(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	read := DefinitionBody(t, "SdkHost.cpp", host, "std::string SdkHost::StoredAppearance() const {")
	signOutRequireInOrder(t, "SdkHost::StoredAppearance", read,
		regexp.QuoteMeta("LocalStateForRead();"),
		regexp.QuoteMeta("if (!localState) return urnet::AppearanceDark;"),
		regexp.QuoteMeta("return localState->getAppearance();"),
		regexp.QuoteMeta("return urnet::AppearanceDark;"))
	quitForbid(t, "SdkHost::StoredAppearance", read, "the app is dark until the user chooses (owner, 2026-12-07)",
		"AppearanceAuto")
	quitForbid(t, "SdkHost::StoredAppearance", read, "a pass holds mutex_ through a whole bring-up", "mutex_")

	write := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetAppearance(std::string appearance) {")
	quitRequireSequence(t, "SdkHost::SetAppearance", write,
		regexp.QuoteMeta(`PostFileWork("the appearance", [this, appearance = std::move(appearance)] {`),
		regexp.QuoteMeta("storingAppearance = true;"),
		regexp.QuoteMeta("localState->setAppearance(appearance);"),
		regexp.QuoteMeta("storingAppearance = false;"))
	if strings.Count(host, "setAppearance(") != 1 {
		t.Error("SdkHost.cpp writes the appearance outside SetAppearance's file worker job")
	}

	watch := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::WatchAppearanceLocked() {")
	quitRequireSequence(t, "SdkHost::WatchAppearanceLocked", watch,
		regexp.QuoteMeta("localState_->addAppearanceChangeListener("),
		regexp.QuoteMeta("if (storingAppearance) return;"),
		regexp.QuoteMeta("TellAppearance(std::move(appearance));"),
		regexp.QuoteMeta("std::scoped_lock lock(appearanceMutex_);"))
	published := regexp.MustCompile(`PublishLocalStateReadLocked\(\);\s*WatchAppearanceLocked\(\);`).FindAllStringIndex(host, -1)
	if publishes := strings.Count(host, "PublishLocalStateReadLocked();"); len(published) != publishes {
		t.Errorf("SdkHost.cpp publishes the local state %d times and watches its appearance after %d of them", publishes, len(published))
	}
	ProvideRequire(t, "SdkHost::ApplyNetworkServer",
		DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::ApplyNetworkServer("),
		"TellAppearance(StoredAppearance());")

	controller := StripComments(ReadAppSource(t, "AppController.cpp"))
	start := DefinitionBody(t, "AppController.cpp", controller, "void AppController::Start() {")
	quitRequireSequence(t, "AppController::Start", start,
		regexp.QuoteMeta("if (!sdk_.Initialize()) {"),
		regexp.QuoteMeta("sdk_.SetAppearanceHandler("),
		regexp.QuoteMeta("theme::OnStoredChoice(appearance::FromName(stored));"),
		regexp.QuoteMeta("theme::Start(theme::Store{"),
		regexp.QuoteMeta(".read = [this] { return appearance::FromName(sdk_.StoredAppearance()); },"),
		regexp.QuoteMeta("sdk_.SetAppearance(std::string(appearance::NameOf(choice)));"))
	for _, word := range []string{"Dark", "Light", "Auto"} {
		ProvideRequire(t, "AppController.cpp", controller,
			"static_assert(std::string_view(urnet::Appearance"+word+") == appearance::NameOf(appearance::Choice::"+word+"));")
	}
}

// Settings > General: Appearance, Dark | Light | Auto in the app's segmented
// control (a SelectorBar, as Connect options' window type), Dark by default,
// the note saying what Auto does, in the store's words. A tap goes to the
// theme, which stores it and applies it; the bar follows the theme's choice
// without echoing it back as a tap.
func TestAppearanceSettingsRow(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	general := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {")
	quitRequireSequence(t, "SettingsPage::BuildGeneralSection", general,
		regexp.QuoteMeta("auto card = Card(host);"),
		regexp.QuoteMeta("BuildAppearanceRow(card);"),
		regexp.QuoteMeta("productUpdatesRows_ = StackPanel();"))

	row := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildAppearanceRow(Panel const& host) {")
	quitRequireSequence(t, "SettingsPage::BuildAppearanceRow", row,
		regexp.QuoteMeta(`title.Text(Loc("appearance"));`),
		regexp.QuoteMeta("appearanceBar_ = SelectorBar();"),
		regexp.QuoteMeta(`appearanceDark_.Text(Loc("appearance_dark"));`),
		regexp.QuoteMeta(`appearanceLight_.Text(Loc("appearance_light"));`),
		regexp.QuoteMeta(`appearanceAuto_.Text(Loc("window_type_auto"));`),
		regexp.QuoteMeta("appearanceBar_.Items().Append(appearanceDark_);"),
		regexp.QuoteMeta("appearanceBar_.Items().Append(appearanceLight_);"),
		regexp.QuoteMeta("appearanceBar_.Items().Append(appearanceAuto_);"),
		regexp.QuoteMeta("OnAppearanceChanged();"),
		regexp.QuoteMeta(`note.Text(Loc("appearance_auto_note"));`),
		regexp.QuoteMeta("ApplyAppearanceChoice();"),
		regexp.QuoteMeta("appearanceSubscription_ = theme::Subscribe("))

	apply := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyAppearanceChoice() {")
	quitRequireSequence(t, "SettingsPage::ApplyAppearanceChoice", apply,
		regexp.QuoteMeta("SelectorBarItem item = appearanceAuto_;"),
		regexp.QuoteMeta("switch (theme::CurrentChoice()) {"),
		regexp.QuoteMeta("applyingAppearance_ = true;"),
		regexp.QuoteMeta("appearanceBar_.SelectedItem(item);"),
		regexp.QuoteMeta("applyingAppearance_ = false;"))
	changed := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnAppearanceChanged() {")
	quitRequireSequence(t, "SettingsPage::OnAppearanceChanged", changed,
		regexp.QuoteMeta("if (applyingAppearance_) return;"),
		regexp.QuoteMeta("appearance::Choice choice = appearance::Choice::Auto;"),
		regexp.QuoteMeta("theme::SetChoice(choice);"))

	appearance := StripComments(ReadAppSource(t, "Appearance.h"))
	ProvideRequire(t, "Appearance.h", appearance, "inline constexpr Choice kDefault = Choice::Dark;",
		`if (name == "auto") return Choice::Auto;`)
	theme := StripComments(ReadAppSource(t, "Theme.cpp"))
	ProvideRequire(t, "Theme.cpp State", theme, "appearance::Choice choice = appearance::kDefault;")
	quitRequireSequence(t, "theme::SetChoice", DefinitionBody(t, "Theme.cpp", theme, "void SetChoice(appearance::Choice choice) {"),
		regexp.QuoteMeta("state.choice = choice;"),
		regexp.QuoteMeta("if (state.store.write) state.store.write(choice);"),
		`Apply\(\s*false\);`)
}

// Dark from the very first frame (owner, 2026-12-07: "The default app should
// be dark mode"): the application's theme is Dark before anything has read
// the setting, the colors start on their dark values, and nothing stored reads
// as Dark (Appearance.h kDefault, run by TestAppearanceRule), so a fresh
// install never shows the light theme or follows Windows.
func TestDarkFromTheFirstFrame(t *testing.T) {
	appXaml := ReadAppSource(t, "App.xaml")
	if !regexp.MustCompile(`<Application\s[^>]*RequestedTheme="Dark"`).MatchString(appXaml) {
		t.Error(`App.xaml: the application's RequestedTheme is not "Dark": the first frame must be dark`)
	}
	colors := StripComments(ReadAppSource(t, "UrColors.h"))
	ProvideRequire(t, "UrColors.h", colors, "inline std::atomic<bool> lightShown{false};")
	theme := StripComments(ReadAppSource(t, "Theme.cpp"))
	ProvideRequire(t, "Theme.cpp State", theme, "appearance::Choice choice = appearance::kDefault;")
}

// The appearance in the account menu (owner, 2026-12-07: "We need an easy
// light mode/dark mode/auto toggle under the profile in the account screen.
// it should be a simple toggle under profile image pull out menu"): right
// under the profile in the avatar's menu, the setting's title and Dark, Light
// and Auto as the menu's exclusive choice, the choice shown checked; a pick is
// the same sdk setting as Settings' Appearance row (theme::SetChoice), stored
// and applied at once.
func TestAppearanceInTheAccountMenu(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "AuthSheets.cpp"))
	menu := DefinitionBody(t, "AuthSheets.cpp", sheets, "void ShowAccountMenu(FrameworkElement const& anchor, SdkHost& sdk,")
	signOutRequireInOrder(t, "ShowAccountMenu", menu,
		regexp.QuoteMeta("flyout.Items().Append(identity);"),
		regexp.QuoteMeta("flyout.Items().Append(MenuFlyoutSeparator());"),
		regexp.QuoteMeta(`appearanceTitle.Text(Loc("appearance"));`),
		regexp.QuoteMeta("flyout.Items().Append(appearanceTitle);"),
		regexp.QuoteMeta("const appearance::Choice shown = theme::CurrentChoice();"),
		regexp.QuoteMeta(`{appearance::Choice::Dark, "appearance_dark"},`),
		regexp.QuoteMeta(`{appearance::Choice::Light, "appearance_light"},`),
		regexp.QuoteMeta(`{appearance::Choice::Auto, "window_type_auto"},`),
		regexp.QuoteMeta("RadioMenuFlyoutItem item;"),
		regexp.QuoteMeta("item.Text(Loc(key));"),
		regexp.QuoteMeta(`item.GroupName(L"appearance");`),
		regexp.QuoteMeta("item.IsChecked(choice == shown);"),
		regexp.QuoteMeta("theme::SetChoice(choice);"),
		regexp.QuoteMeta("flyout.Items().Append(item);"),
		regexp.QuoteMeta("flyout.Items().Append(MenuFlyoutSeparator());"),
		regexp.QuoteMeta(`share.Text(Loc("share_urnetwork"));`),
		regexp.QuoteMeta(`signOut.Text(Loc("sign_out"));`))
}

var themeLocalTokenPattern = regexp.MustCompile(
	`constexpr (?:urnw::)?colors::ThemeColor (k\w+)\{\{([^}]*)\}, \{([^}]*)\}\};`)

// The tokens a file keeps for a role of its own: the dark value each had
// before the light theme, and whether its light value is words (4.5:1 on the
// light page), a mark (3:1) or a fill or wash (none).
var themeLocalTokens = map[string]struct {
	dark string
	role string
}{
	"ConnectCanvas.cpp:kGlobeOnPage":      {"#1C1C1C", "fill"},   // the page lifted 0x0C
	"ConnectCanvas.cpp:kGlobeOnPageHover": {"#242424", "fill"},   // the page lifted 0x14
	"ConnectCanvas.cpp:kGlobeEdgeHover":   {"#1FFFFFFF", "fill"}, // kBorder: the shape's edge
	"ConnectCanvas.cpp:kGridGroove":       {"#101010", "fill"},   // the page's color, cut into the globe
	"ConnectCanvas.cpp:kGridDot":          {"#EFF7BB", "fill"},   // kAccent, a dot under evaluation
	"ConnectCanvas.cpp:kNotAddedDot":      {"#6B7280", "fill"},   // the dark review's grey: not added is not failed
	"ConnectCanvas.cpp:kBlobRing":         {"#00000000", "fill"}, // nothing: the connected circles had no ring
	"CryptoPayViews.cpp:kMark":            {"#FFFFFF", "mark"},   // kMarkOnDark
	"PlanPicker.cpp:kTrialText":           {"#FFE082", "text"},   // kProGoldLight
	"ProtocolBoard.cpp:kBadgeFill":        {"#1C1C1C", "fill"},   // CardBrush
	"Onboarding.cpp:kRouteYou":            {"#E6D6E6F4", "text"}, // WithAlpha(kUrLightBlue, 0xE6)
	"Onboarding.cpp:kWalkerGlow":          {"#40F8F8F8", "fill"}, // the off-white #F8F8F8 at 0x40
	"ProviderGlobe.cpp:kGraticuleColor":   {"#60CCCCCC", "fill"},
	"ProviderGlobe.cpp:kLandColor":        {"#F8F8F8", "mark"},
	"ReferralCard.cpp:kPanelDetailText":   {"#D9D6E6F4", "text"}, // WithAlpha(kUrLightBlue, 0xD9)
	"ReferralCard.cpp:kPanelNoteText":     {"#B3D6E6F4", "text"}, // WithAlpha(kUrLightBlue, 0xB3)
	"ReferralCard.cpp:kPanelLabelText":    {"#99D6E6F4", "text"}, // WithAlpha(kUrLightBlue, 0x99)
	"WalletPage.cpp:kSortedTileWash":      {"#2E87FB67", "fill"}, // kUrGreen at 46
}

// The light connect screen as the owner settled it (2026-12-07: "actually use
// a white connector shape, and use the dimmer dot colors. below it use the
// green dot next to \"connected to N providers\" should match the dot color
// in the connector shape, dim green. only the cover colors should remain the
// undimmed brand colors"): the white connect shape #E9EBEF, a step lighter
// under the pointer; on it the theme's colors: the connect circle #2A60FF,
// the added provider dots in the dim green #1B8308, the failed ones in the
// dim red #E5351D, and the grid (its grooves and the dots under evaluation)
// light grey #C9CCD1; the connected status dot under the shape in the added
// dots' own green; only the connected state's circles in the undimmed brand
// colors. The words read at 4.5:1, the circle and the dots at 3:1.
func TestConnectShapeOnTheLightTheme(t *testing.T) {
	canvas := StripComments(ReadAppSource(t, "ConnectCanvas.cpp"))
	shapes := map[string]themeToken{}
	for _, match := range themeLocalTokenPattern.FindAllStringSubmatch(canvas, -1) {
		shapes[match[1]] = themeToken{parseColorParts(t, match[2]), parseColorParts(t, match[3])}
	}
	tokens := themeTokens(t)
	for name, want := range map[string]string{
		"kGlobeOnPage":      "#E9EBEF",
		"kGlobeOnPageHover": "#F1F3F7",
		"kGridGroove":       "#C9CCD1",
		"kGridDot":          "#A9AEB6",
		"kNotAddedDot":      "#A9AEB6",
		"kBlobRing":         "#3D101010",
	} {
		token, ok := shapes[name]
		if !ok {
			t.Fatalf("ConnectCanvas.cpp no longer declares %s; update this contract", name)
		}
		if token.light != parseHexColor(t, want) {
			t.Errorf("ConnectCanvas.cpp: %s's light value is %s, want %s", name, token.light, want)
		}
	}
	for name, want := range map[string]string{"kConnectCore": "#2A60FF", "kProviderGreen": "#1B8308", "kUrCoral": "#E5351D"} {
		if got := tokens[name].light; got != parseHexColor(t, want) {
			t.Errorf("UrColors.h: %s's light value is %s, want %s", name, got, want)
		}
	}
	for _, name := range []string{"kGlobeOnPage", "kGlobeOnPageHover"} {
		shape := shapes[name].light
		if ratio := themeContrast(tokens["kText"].light, shape); ratio < 4.5 {
			t.Errorf("kText on %s's light value is %.2f:1, words need 4.5:1", name, ratio)
		}
		for _, mark := range []string{"kConnectCore", "kProviderGreen", "kUrCoral"} {
			if ratio := themeContrast(tokens[mark].light, shape); ratio < 3 {
				t.Errorf("%s on %s's light value is %.2f:1, a mark needs 3:1", mark, name, ratio)
			}
		}
	}
	build := DefinitionBody(t, "ConnectCanvas.cpp", canvas, "void ConnectCanvas::BuildVisuals(Grid const& host) {")
	ProvideRequire(t, "ConnectCanvas::BuildVisuals", build,
		"equator_.Fill(colors::MakeBrush(kGridGroove));",
		"meridian_.Stroke(colors::MakeBrush(kGridGroove));",
		"coreHalo_.Stroke(colors::MakeBrush(colors::WithAlpha(colors::kConnectCore, 0x59)));",
		"pulse_.Fill(colors::MakeBrush(colors::kConnectCore));",
		"coreRing_.Stroke(colors::MakeBrush(colors::kConnectCore));",
		"core_.Fill(colors::MakeBrush(colors::kConnectCore));")
	states := DefinitionBody(t, "ConnectCanvas.cpp", canvas,
		"winrt::Windows::UI::Color ConnectCanvas::ColorForPointState(PointState state) {")
	ProvideRequire(t, "ConnectCanvas::ColorForPointState", states,
		"case PointState::InEvaluation: return kGridDot;",
		"case PointState::EvaluationFailed: return colors::kUrCoral;",
		"case PointState::NotAdded: return kNotAddedDot;",
		"case PointState::Added: return colors::kProviderGreen;")
	quitForbid(t, "ConnectCanvas::BuildVisuals and ColorForPointState", build+states,
		"only the connected state's circles keep the undimmed brand colors", "InShape(")
	// the connected status dot under the shape: the added dots' green, this
	// page's colour for the sdk's connected tone (owner, 2026-12-08)
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	if !regexp.MustCompile(`case Health::Connected:[^}]*?text = Loc\("connected"\);\s*dot = toneDot;`).MatchString(page) ||
		!regexp.MustCompile(`if \(tone == urnet::ConnectDotToneConnected\) return urnw::colors::kProviderGreen;`).MatchString(page) {
		t.Error("ConnectPage.cpp: the connected status dot is not kProviderGreen, the connect globe's added dots' green")
	}
	// the shape's outer edge, after the mask so all of it shows, and only the
	// silhouette: the hairline (kBorder, ink at 16%, a light grey on the page)
	// at rest, the 24% edge under the pointer; the dark theme's stays its 12%
	// white (owner, 2026-12-07: "a light gray outline around the connect
	// shape")
	signOutRequireInOrder(t, "ConnectCanvas::BuildVisuals", build,
		regexp.QuoteMeta("globe_.Children().Append(mask_);"),
		regexp.QuoteMeta("globeOutline_ = ParsePath(kGlobePath);"),
		regexp.QuoteMeta("globeOutline_.Fill(nullptr);"),
		regexp.QuoteMeta("globeOutline_.Stroke(colors::BorderBrush());"),
		regexp.QuoteMeta("globeOutline_.StrokeThickness(1);"),
		regexp.QuoteMeta("globe_.Children().Append(globeOutline_);"))
	ProvideRequire(t, "ConnectCanvas::SetHovered",
		DefinitionBody(t, "ConnectCanvas.cpp", canvas, "void ConnectCanvas::SetHovered(bool hovered) {"),
		"globeOutline_.Stroke(colors::MakeBrush(hovered ? kGlobeEdgeHover : colors::kBorder));")
	edge, ok := shapes["kGlobeEdgeHover"]
	if !ok {
		t.Fatal("ConnectCanvas.cpp no longer declares kGlobeEdgeHover; update this contract")
	}
	if edge.light != parseHexColor(t, "#3D101010") || edge.dark != tokens["kBorder"].dark {
		t.Errorf("ConnectCanvas.cpp: kGlobeEdgeHover is %s / %s, want kBorder's dark value and #3D101010", edge.dark, edge.light)
	}
	if got := tokens["kBorder"].light; got != parseHexColor(t, "#29101010") {
		t.Errorf("UrColors.h: kBorder's light value is %s, the shape's hairline is #29101010", got)
	}
	if rim := themeOver(tokens["kBorder"].light, themeLightPage); themeContrast(rim, themeLightPage) < 1.3 {
		t.Errorf("the connect shape's light hairline %s does not read on the page", rim)
	}
	blobs := DefinitionBody(t, "ConnectCanvas.cpp", canvas, "void ConnectCanvas::ShuffleBlobs() {")
	for _, brand := range []string{"kUrCoral", "kUrGreen", "kUrLightBlue", "kAccent", "kUrPink"} {
		if !strings.Contains(blobs, "InShape(colors::"+brand+")") {
			t.Errorf("ConnectCanvas::ShuffleBlobs: the connected circles' %s is not its undimmed brand color (InShape)", brand)
		}
	}
}

// A file's own tokens keep their shipped dark values, and their light ones
// read as what they are.
func TestThemeFileTokensKeepTheShippedDarkValues(t *testing.T) {
	seen := map[string]bool{}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "UrColors.h" {
			continue
		}
		for _, match := range themeLocalTokenPattern.FindAllStringSubmatch(StripComments(source), -1) {
			id := name + ":" + match[1]
			seen[id] = true
			want, ok := themeLocalTokens[id]
			if !ok {
				t.Errorf("%s is a theme token this contract does not know: add its shipped dark value and its role", id)
				continue
			}
			dark, light := parseColorParts(t, match[2]), parseColorParts(t, match[3])
			if dark != parseHexColor(t, want.dark) {
				t.Errorf("%s's dark value is %s, the app shipped %s", id, dark, want.dark)
			}
			over := themeOver(light, themeLightPage)
			switch want.role {
			case "text":
				if ratio := themeContrast(over, themeLightPage); ratio < 4.5 {
					t.Errorf("%s's light value %s is %.2f:1 on the light page, text needs 4.5:1", id, light, ratio)
				}
			case "mark":
				if ratio := themeContrast(over, themeLightPage); ratio < 3 {
					t.Errorf("%s's light value %s is %.2f:1 on the light page, a mark needs 3:1", id, light, ratio)
				}
			}
		}
	}
	for id := range themeLocalTokens {
		if !seen[id] {
			t.Errorf("%s is no longer declared; update this contract", id)
		}
	}
}

var themePlainColorPattern = regexp.MustCompile(
	`Windows::UI::Color(?:\s+\w+)?\s*\{\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*\}`)

// Every UI color in the code is a token. A plain color written out is
// transparent, or one of these, which are the same in both themes on purpose.
var themeInvariantColors = map[string]string{
	"CryptoPayViews.cpp #101010":                "a QR code's dark modules: scanned, so black on white in both themes",
	"CryptoPayViews.cpp #FFFFFF":                "a QR code's light modules",
	"ExtenderSheets.cpp #101010":                "a QR code's dark modules",
	"ExtenderSheets.cpp #FFFFFF":                "a QR code's light modules",
	"LoginCarousel.cpp #000000":                 "the shadow behind the carousel's words, shown on the light theme only",
	"Sidecar/Areas/Compute/PayCode.cpp #101010": "a QR code's dark modules",
	"Sidecar/Areas/Compute/PayCode.cpp #FFFFFF": "a QR code's light modules",
	"SessionsPage.cpp #FFFFFF":                  "a device's logo on its own colored dot",
	"SsoButton.cpp #000000":                     "the Apple and X logos, on the white sign-in buttons",
	"ProviderGlobe.cpp #0099FF":                 "a provider with no country's dot, a data color (mobile parity)",
	"ProviderLocationsSheet.cpp #0099FF":        "a provider with no country's dot, a data color (mobile parity)",
}

func TestUiColorsAreThemeTokens(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "UrColors.h" {
			continue
		}
		for _, match := range themePlainColorPattern.FindAllStringSubmatch(StripComments(source), -1) {
			color := parseColorParts(t, strings.Join(match[1:], ","))
			if color.a == 0 {
				continue
			}
			if _, ok := themeInvariantColors[name+" "+color.String()]; !ok {
				t.Errorf("%s writes out the color %s: a UI color is a theme token (UrColors.h), or a deliberate "+
					"constant listed in this contract", name, color)
			}
		}
	}
	// the markup: the palette's brushes, and only the Solana mark's gradient,
	// the crowning's gold glow and the black marks on the white sign-in tiles
	// written out
	window := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	allowed := map[string]bool{"#FF9945FF": true, "#FF8752F3": true, "#FF5497D5": true, "#FF43B4CA": true,
		"#FF28E0B9": true, "#FF19FB9B": true, "#47F5B93C": true, "#00F5B93C": true}
	for _, match := range regexp.MustCompile(`"(#[0-9A-Fa-f]{6,8})"`).FindAllStringSubmatch(window, -1) {
		if !allowed[match[1]] {
			t.Errorf("MainWindow.xaml writes out the color %s: name a palette brush", match[1])
		}
	}
	if blacks := strings.Count(window, `Fill="Black"`); blacks != 2 {
		t.Errorf("MainWindow.xaml fills %d marks black, the two sign-in tiles' marks on their white", blacks)
	}
}

// The ResourceDictionary at `key` of App.xaml's controls block: the second of that
// name, after the theme's.
func controlsDictionary(t *testing.T, appXaml, key string) map[string]string {
	t.Helper()
	open := `<ResourceDictionary x:Key="` + key + `">`
	at := strings.LastIndex(appXaml, open)
	if at < 0 {
		t.Fatalf("App.xaml has no %s theme dictionary", key)
	}
	body, _, _ := strings.Cut(appXaml[at+len(open):], "</ResourceDictionary>")
	out := map[string]string{}
	for _, match := range themeBrushPattern.FindAllStringSubmatch(body, -1) {
		out[match[1]] = match[2]
	}
	return out
}

// mmm DESIGNSTYLE.md "Controls": one look for each kind. The platform's switch,
// check box, slider and field take it through their theme keys, in every state and
// both themes; a contrast theme gets none of those keys, only system colours.
func TestControlsHaveOneLook(t *testing.T) {
	appXaml := stripXamlComments(ReadAppSource(t, "App.xaml"))
	dark := controlsDictionary(t, appXaml, "Default")
	light := controlsDictionary(t, appXaml, "Light")
	contrast := controlsDictionary(t, appXaml, "HighContrast")
	if len(dark) == 0 || len(dark) != len(light) {
		t.Fatalf("the controls' dictionaries differ: %d dark, %d light", len(dark), len(light))
	}
	for key := range dark {
		if light[key] == "" {
			t.Errorf("%s has no light value", key)
		}
	}
	for key, value := range contrast {
		if !strings.HasPrefix(key, "Ur") || !strings.HasPrefix(value, "{ThemeResource SystemColor") {
			t.Errorf("the contrast theme's %s is %s: a control keeps the system's colours", key, value)
		}
	}
	// rest, under the pointer, pressed, not available (38%)
	off := [2][4]string{{"#59FFFFFF", "#67FFFFFF", "#6DFFFFFF", "#22FFFFFF"}, {"#7A7F87", "#72767D", "#6D7279", "#617A7F87"}}
	blue := [2][4]string{{"#638BFC", "#5C81E9", "#597CE0", "#61638BFC"}, {"#2A60FF", "#2152E6", "#1A47CC", "#612A60FF"}}
	thumb := [2][4]string{{"#FFFFFF", "#FFFFFF", "#FFFFFF", "#61FFFFFF"}, {"#F1F3F7", "#F1F3F7", "#F1F3F7", "#61F1F3F7"}}
	none := [2][4]string{{"Transparent", "Transparent", "Transparent", "Transparent"}, {"Transparent", "Transparent", "Transparent", "Transparent"}}
	for key, values := range map[string][2][4]string{
		"ToggleSwitchFillOff": off, "ToggleSwitchStrokeOff": none, "ToggleSwitchFillOn": blue,
		"ToggleSwitchKnobFillOff": thumb, "ToggleSwitchKnobFillOn": thumb,
		"CheckBoxCheckBackgroundStrokeUnchecked": off, "CheckBoxCheckBackgroundFillUnchecked": none,
		"CheckBoxCheckBackgroundFillChecked": blue,
		"SliderTrackFill":                    off, "SliderTrackValueFill": blue, "SliderThumbBackground": blue,
	} {
		for theme, brushes := range []map[string]string{dark, light} {
			for state, suffix := range []string{"", "PointerOver", "Pressed", "Disabled"} {
				if got := brushes[key+suffix]; got != values[theme][state] {
					t.Errorf("%s%s is %q in theme %d, the guide says %s", key, suffix, got, theme, values[theme][state])
				}
			}
		}
	}
	for theme, brushes := range []map[string]string{dark, light} {
		for key, want := range map[string][2]string{
			"TextControlBorderBrush":           {"#59FFFFFF", "#59101010"},
			"TextControlBorderBrushFocused":    {"#638BFC", "#2A60FF"},
			"TextControlBackground":            {"Transparent", "Transparent"},
			"TextControlForeground":            {"#FFFFFF", "#101010"},
			"TextControlPlaceholderForeground": {"#989898", "#5C6066"},
		} {
			if brushes[key] != want[theme] {
				t.Errorf("%s is %q in theme %d, not %s", key, brushes[key], theme, want[theme])
			}
		}
	}
	// the choice rows and the segments are the app's own templates
	for _, want := range []string{
		`<Style TargetType="RadioButton" BasedOn="{StaticResource UrChoiceRowStyle}" />`,
		`<Setter Target="Check.Opacity" Value="1" />`,
		`<Setter Target="ChosenFill.Opacity" Value="1" />`,
		`<x:Double x:Key="CheckBoxBorderThickness">2</x:Double>`,
	} {
		if !strings.Contains(appXaml, want) {
			t.Errorf("App.xaml is missing %s", want)
		}
	}
}

// No screen gives a platform control a look of its own: a choice's look is the
// app's or the kit's, and what stands here says why it is otherwise.
func TestNoScreenDrawsItsOwnControl(t *testing.T) {
	exceptions := map[string]string{
		`CryptoPayViews.cpp UrTabStyle`:                   "tabs: their words with a line (owner, 2026-12-23)",
		`EarningsSheets.cpp UrTabStyle`:                   "the emoji groups' tabs",
		`Sidecar/Shell/MessageField.cpp TextControl`:      "a message field inside its own frame",
		`Sidecar/Kit/Kit.cpp TextControl`:                 "the kit's field, inside its frame",
		`Sidecar/Areas/Bot/FilePageField.cpp TextControl`: "a document's own form field, a rich text box",
	}
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	look := regexp.MustCompile(`L"(UrTabStyle)"|L"(TextControl|ToggleSwitch|CheckBox|RadioButton|Slider)[A-Za-z]*(?:Brush|Fill|Stroke|Background|Thickness|ThicknessFocused)\w*"|<x?:?\w+ x:Key="(?:TextControl|ToggleSwitch|CheckBox|RadioButton|Slider)`)
	used := map[string]bool{}
	err := filepath.WalkDir(app, func(path string, entry os.DirEntry, err error) error {
		extension := filepath.Ext(path)
		if err != nil || entry.IsDir() || extension != ".cpp" && extension != ".h" && extension != ".xaml" {
			return err
		}
		name, err := filepath.Rel(app, path)
		if err != nil {
			return err
		}
		name = filepath.ToSlash(name)
		if name == "App.xaml" {
			return nil
		}
		source := ReadAppSource(t, name)
		if extension == ".xaml" {
			source = stripXamlComments(source)
		} else {
			source = StripComments(source)
		}
		for _, match := range look.FindAllStringSubmatch(source, -1) {
			kind := match[1] + match[2]
			if exceptions[name+" "+kind] == "" {
				t.Errorf("%s gives a control a look of its own: %s", name, match[0])
			}
			used[name+" "+kind] = true
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	for id := range exceptions {
		if !used[id] {
			t.Errorf("the exception %s is not needed", id)
		}
	}
}

// On or off is always a switch, also in a form that a button saves: a check box
// only marks lines of a list, or the yes to a text.
func TestOnOrOffIsASwitch(t *testing.T) {
	markup := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	var boxes []string
	for _, match := range regexp.MustCompile(`<CheckBox x:Name="(\w+)"`).FindAllStringSubmatch(markup, -1) {
		boxes = append(boxes, match[1])
	}
	if got := strings.Join(boxes, " "); got != "TermsCheck InstantTermsCheck" {
		t.Errorf("MainWindow.xaml's check boxes are %s: only the yes to the terms is one", got)
	}
}

// A switch whose change is on its way stays the same element, and only its
// drawing gives way to a spinner after a second (DESIGNSTYLE "Controls").
func TestSwitchOnItsWayStays(t *testing.T) {
	kit := StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.cpp"))
	ProvideRequire(t, "Kit.cpp's row", kit,
		"if (row.end.kind == End::Kind::Busy && kind_ == Touch::Toggle && row.key == row_.key) {",
		"if (row.end.working) return;",
		"if (row_.end.working) name_ = JoinSpoken({name_, Loc(\"loading\")});",
		"wait_.Interval(std::chrono::seconds(1));",
		"shownSwitch_.Opacity(0);")
	for _, name := range []string{"WalletPage.cpp", "ProtocolBoard.cpp"} {
		source := StripComments(ReadAppSource(t, name))
		if strings.Contains(source, "Toggle_.IsEnabled(!") {
			t.Errorf("%s turns a switch off while its change is on its way: the focus leaves it", name)
		}
	}
}
