// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"testing"
)

// The sidecar's screens against mmm's DESIGNSTYLE.md, "Type, spacing and shape",
// "Buttons", "Surfaces" and "Colour palettes": the kit holds the tables' values,
// and a screen writes no size, radius or colour of its own. What does stands here
// with its reason.

// space, and the hairline
var styleSpaces = []float64{0, 1, 4, 8, 12, 16, 24, 32}

// the type styles' sizes, the pointer's column
var styleTypeSizes = []string{"11", "12", "13", "14", "15", "20", "32"}

// Setters that stand off the tables, by "file:style.property".
var styleExceptions = map[string]string{
	"Kit.xaml:KitPrimaryButtonStyle.FontSize":     "a button's words, the guide's Button style",
	"Kit.xaml:KitSecondaryButtonStyle.FontSize":   "a button's words, the guide's Button style",
	"Kit.xaml:KitRowIconStyle.FontSize":           "a glyph: an icon in a row is 24",
	"Kit.xaml:KitCheckStyle.FontSize":             "a glyph: the mark beside a chosen row's words",
	"Kit.xaml:KitIconButtonStyle.FontSize":        "a glyph",
	"Kit.xaml:KitFieldShowStyle.FontSize":         "a glyph",
	"Burner.xaml:BurnerSenderIconStyle.FontSize":  "a glyph in a sender's circle",
	"Burner.xaml:BurnerActIconStyle.FontSize":     "a glyph",
	"Bot.xaml:BotFileRowTextStyle.FontSize":       "a document's own paragraphs",
	"Bot.xaml:BotFileRowBoxStyle.FontSize":        "a document's own paragraphs, while written in",
	"Bot.xaml:BotFileLabelStyle.FontSize":         "beside a document's paragraphs, at their size",
	"Kit.xaml:KitTrackStyle.CornerRadius":         "full: half of its 6",
	"Kit.xaml:KitSearchFrameStyle.CornerRadius":   "full: half of its 36",
	"Kit.xaml:KitIconButtonStyle.CornerRadius":    "full: an icon alone is round",
	"Bot.xaml:BotNewestButtonStyle.CornerRadius":  "full: an icon alone is round",
	"Bot.xaml:BotPillStyle.CornerRadius":          "full: half of its 32",
	"Burner.xaml:BurnerSenderStyle.CornerRadius":  "full: an avatar",
	"Kit.xaml:KitFieldShowStyle.CornerRadius":     "in a field's frame of 8, 2 off its edge",
	"Kit.xaml:KitCardMoreBelowStyle.CornerRadius": "square, with the card's last corners",
	"Bot.xaml:BotPaperMarkStyle.CornerRadius":     "a mark on a document's page",
	"Kit.xaml:KitMoreBelowStyle.Padding":          "2 over and under one line of Detail, in its 32",
}

type xamlStyle struct {
	basedOn string
	setters map[string]string
}

// Every style of the sidecar's dictionaries, by key, and the file it is in.
func sidecarStyles(t *testing.T) (map[string]xamlStyle, map[string]string) {
	t.Helper()
	styles, files := map[string]xamlStyle{}, map[string]string{}
	style := regexp.MustCompile(`(?s)<Style x:Key="(\w+)" TargetType="[\w:]+"(?: BasedOn="\{StaticResource (\w+)\}")?\s*(?:/>|>(.*?)</Style>)`)
	setter := regexp.MustCompile(`<Setter Property="([\w.]+)" Value="([^"]*)" />`)
	for _, name := range []string{"App.xaml", "Sidecar/Kit/Kit.xaml", "Sidecar/Areas/Bot/Bot.xaml",
		"Sidecar/Areas/Burner/Burner.xaml", "Sidecar/Areas/Programs/Programs.xaml", "Sidecar/Areas/Support/Support.xaml"} {
		for _, match := range style.FindAllStringSubmatch(stripXamlComments(ReadAppSource(t, name)), -1) {
			found := xamlStyle{basedOn: match[2], setters: map[string]string{}}
			for _, each := range setter.FindAllStringSubmatch(match[3], -1) {
				found.setters[each[1]] = each[2]
			}
			styles[match[1]] = found
			files[match[1]] = filepath.Base(name)
		}
	}
	return styles, files
}

func styleValue(styles map[string]xamlStyle, key, property string) string {
	for key != "" {
		if value, ok := styles[key].setters[property]; ok {
			return value
		}
		key = styles[key].basedOn
	}
	return ""
}

func TestSidecarKitHoldsTheGuidesTables(t *testing.T) {
	styles, files := sidecarStyles(t)
	want := func(key, property, value string) {
		t.Helper()
		if got := styleValue(styles, key, property); got != value {
			t.Errorf("%s's %s is %q, the guide says %s", key, property, got, value)
		}
	}
	for key, size := range map[string][2]string{
		"KitTitleTextStyle": {"15", "20"}, "KitHeadingTextStyle": {"20", "28"}, "KitFigureTextStyle": {"32", "32"},
		"KitBodyTextStyle": {"14", "20"}, "KitDetailTextStyle": {"12", "16"}, "KitSectionTextStyle": {"12", "16"},
		"KitCaptionTextStyle": {"11", "16"}, "KitChipNeutralTextStyle": {"11", "16"}, "KitChipInfoTextStyle": {"11", "16"},
		"KitChipGoodTextStyle": {"11", "16"}, "KitChipCautionTextStyle": {"11", "16"}, "KitChipDangerTextStyle": {"11", "16"},
		"KitPillPlainTextStyle": {"11", "16"}, "KitCodeTextStyle": {"13", "20"}, "KitRowCodeTextStyle": {"13", "20"},
		"KitFactCodeTextStyle": {"13", "20"},
	} {
		want(key, "FontSize", size[0])
		want(key, "LineHeight", size[1])
	}
	want("KitTitleTextStyle", "FontWeight", "SemiBold")
	want("KitHeadingTextStyle", "FontFamily", "{StaticResource UrHeadingFontFamily}")
	want("KitFigureTextStyle", "FontFamily", "{StaticResource UrHeadingCondensedFontFamily}")
	// code is 13 wherever it is the platform's monospace face
	for key := range styles {
		if files[key] != "App.xaml" && styleValue(styles, key, "FontFamily") == "Consolas" {
			want(key, "FontSize", "13")
		}
	}
	// the three weights of a button: heights, radius, words and edges
	for _, key := range []string{"KitPrimaryButtonStyle", "KitPrimaryDangerButtonStyle", "KitSecondaryButtonStyle", "KitSecondaryDangerButtonStyle"} {
		want(key, "MinHeight", "36")
		want(key, "CornerRadius", "12")
		want(key, "FontFamily", "{StaticResource UrWordmarkFontFamily}")
		want(key, "FontSize", "24")
		want(key, "FontWeight", "Bold")
		want(key, "Padding", "15,3")
	}
	want("KitPrimaryButtonStyle", "Template", "{StaticResource KitFilledButtonTemplate}")
	want("KitSecondaryButtonStyle", "Background", "Transparent")
	want("KitSecondaryButtonStyle", "BorderBrush", "{ThemeResource KitOutlineBrush}")
	want("KitTextButtonStyle", "FontWeight", "Normal")
	want("KitTextButtonStyle", "FontFamily", "{StaticResource UrBodyFontFamily}")
	want("KitTextButtonStyle", "FontSize", "14")
	want("KitTextButtonStyle", "Padding", "7,7")
	want("KitTextButtonStyle", "BorderBrush", "Transparent")
	want("KitIconButtonStyle", "Width", "36")
	want("KitIconButtonStyle", "Foreground", "{ThemeResource KitMutedBrush}")
	for _, key := range []string{"KitRowButtonStyle", "KitRowToggleStyle", "KitRowRadioStyle"} {
		want(key, "MinHeight", "48")
	}
	for _, key := range []string{"KitFilterStyle", "KitFieldShowStyle", "KitMoreBelowStyle", "BotPillStyle"} {
		want(key, "MinHeight", "32")
	}
	for _, key := range []string{"KitCardStyle", "KitSheetCardStyle"} {
		want(key, "CornerRadius", "12")
	}
	for _, key := range []string{"KitCodeStyle", "KitPanelStyle", "KitChipStyle", "KitFieldFrameStyle", "KitSkeletonStyle"} {
		want(key, "CornerRadius", "8")
	}
	want("KitDialogStyle", "Background", "{ThemeResource KitSheetBrush}")
	rules := ReadAppSource(t, "Sidecar/Kit/KitRules.h")
	for name, value := range map[string]string{
		"kHairline": "1", "kSpaceXs": "4", "kSpaceS": "8", "kSpaceM": "12", "kSpaceL": "16", "kSpaceXl": "24", "kSpaceXxl": "32",
		"kRadiusInner": "8", "kRadiusCard": "12", "kRowHeight": "48", "kControlHeight": "36", "kPointerTarget": "32",
		"kSegmentGap": "2", "kDotSize": "8", "kDetailSize": "12", "kBodyLine": "20", "kQuestionWidth": "440", "kSheetWidth": "560",
	} {
		if !strings.Contains(rules, "inline constexpr double "+name+" = "+value+";") {
			t.Errorf("KitRules.h's %s is not %s", name, value)
		}
	}
}

func TestSidecarMarkupTakesTheKit(t *testing.T) {
	styles, files := sidecarStyles(t)
	used := map[string]bool{}
	for key, style := range styles {
		file := files[key]
		if file == "App.xaml" {
			continue
		}
		for property, value := range style.setters {
			if strings.HasPrefix(value, "{") {
				continue
			}
			fits := true
			switch property {
			case "FontSize":
				fits = slices.Contains(styleTypeSizes, value)
			case "CornerRadius":
				fits = value == "0" || value == "8" || value == "12"
			case "Padding", "Margin":
				// a side is a space, or one less its edge
				edge, _ := strconv.ParseFloat(strings.Split(styleValue(styles, key, "BorderThickness"), ",")[0], 64)
				for _, side := range strings.Split(value, ",") {
					number, err := strconv.ParseFloat(side, 64)
					fits = fits && err == nil && (slices.Contains(styleSpaces, number) || slices.Contains(styleSpaces, number+edge))
				}
			case "Foreground", "Background", "BorderBrush", "Fill", "Stroke":
				fits = value == "Transparent" || file == "Bot.xaml" && key == "BotPaperStyle" && value == "White"
			}
			id := file + ":" + key + "." + property
			if _, named := styleExceptions[id]; named && !fits {
				used[id] = true
			} else if !fits {
				t.Errorf("%s is %q, which the kit's tables don't have", id, value)
			}
		}
	}
	for id := range styleExceptions {
		if !used[id] {
			t.Errorf("the exception %s is not needed", id)
		}
	}
	// no colour is written outside the theme dictionaries; a sender's circle has its own
	for _, name := range []string{"Sidecar/Areas/Bot/Bot.xaml", "Sidecar/Areas/Programs/Programs.xaml", "Sidecar/Areas/Support/Support.xaml"} {
		if found := regexp.MustCompile(`"#[0-9A-Fa-f]{6,8}"`).FindString(stripXamlComments(ReadAppSource(t, name))); found != "" {
			t.Errorf("%s writes the colour %s", name, found)
		}
	}
}

// Numbers that code lays out with and that are a part's own, by "file name": a
// picture's, a drawing's or a document's measure, or one the shipped screen has.
var codeExceptions = map[string]string{
	"BotParts.h kLowHeight":                      "a height of the window under which the Bot lays out tighter",
	"BotParts.h kShortHeight":                    "a height of the window under which the Bot lays out tighter",
	"Conversation.cpp kCutHeight":                "a fade over the thread, and how much of it stays in view",
	"Conversation.cpp kMoreInView":               "a fade over the thread, and how much of it stays in view",
	"FileDocumentParts.cpp kPictureEdge":         "a document's picture",
	"FileDocumentParts.cpp kBlurredEdge":         "a document's picture",
	"FileDocumentParts.cpp colour":               "a document's own colour, and more of it",
	"FileGrid.cpp kRowHeight":                    "a sheet's own grid",
	"FileGrid.cpp kNumbersWidth":                 "a sheet's own grid",
	"FileGrid.cpp kLineName":                     "a sheet's own grid",
	"FilePage.cpp kPageWidth":                    "a document's page and its lines",
	"FilePageRow.cpp kIndent":                    "a document's page and its lines",
	"FilePageRow.cpp kLineHeight":                "a document's page and its lines",
	"FilePageSelection.cpp kDragFrom":            "marking with a finger or the mouse",
	"FilePageSelection.cpp kDragEdge":            "marking with a finger or the mouse",
	"FilePageSelection.cpp kDragScroll":          "marking with a finger or the mouse",
	"FilePageSelection.cpp kGrip":                "marking with a finger or the mouse",
	"FilePageSelection.cpp kGripDot":             "marking with a finger or the mouse",
	"FilePdf.cpp kPageWidth":                     "a PDF file's page, and what is written on it",
	"FilePdf.cpp kMostPageWidth":                 "a PDF file's page, and what is written on it",
	"FilePdf.cpp kFormWidth":                     "a PDF file's page, and what is written on it",
	"FilePdf.cpp kWideFrom":                      "a PDF file's page, and what is written on it",
	"FilePdf.cpp kMostZoom":                      "a PDF file's page, and what is written on it",
	"FilePdf.cpp kSignHeight":                    "a PDF file's page, and what is written on it",
	"FilePdf.cpp kSignPart":                      "a PDF file's page, and what is written on it",
	"FilePdf.cpp kLeastSign":                     "a PDF file's page, and what is written on it",
	"FilePdf.cpp kNoteSize":                      "a PDF file's page, and what is written on it",
	"FilePdf.cpp kFieldPart":                     "a PDF file's page, and what is written on it",
	"FilePdf.cpp kFieldLetters":                  "a PDF file's page, and what is written on it",
	"FilePicture.cpp kMostZoom":                  "a picture, its zoom and its marking",
	"FilePicture.cpp kHighlight":                 "a picture, its zoom and its marking",
	"FilePicture.cpp kStep":                      "a picture, its zoom and its marking",
	"FilePicture.cpp kLargeStep":                 "a picture, its zoom and its marking",
	"RunHead.cpp kWideHead":                      "a width or height of the window from which a part is laid out another way",
	"RunHead.cpp kOneLineHead":                   "a width or height of the window from which a part is laid out another way",
	"Kit.cpp kWidePane":                          "a width or height of the window from which a part is laid out another way",
	"ReadThrough.cpp kWordsFrom":                 "a width or height of the window from which a part is laid out another way",
	"ProgramScreen.cpp kDrawnWidth":              "a width or height of the window from which a part is laid out another way",
	"ComposeScreen.cpp kLinesHeight":             "the most or least one part takes: a size of its own, not a space",
	"QuickLogin.cpp kWidthDips":                  "the most or least one part takes: a size of its own, not a space",
	"QuickLogin.cpp kHeightDips":                 "the most or least one part takes: a size of its own, not a space",
	"SentBody.cpp kUnknownWidth":                 "the most or least one part takes: a size of its own, not a space",
	"SentBody.cpp kUnknownHeight":                "the most or least one part takes: a size of its own, not a space",
	"Kit.cpp kLinesWidth":                        "the most or least one part takes: a size of its own, not a space",
	"Parts.cpp kLeastFoot":                       "the most or least one part takes: a size of its own, not a space",
	"ProgramRules.h kGraphCell":                  "the most or least one part takes: a size of its own, not a space",
	"ProgramRules.h kCellWidth":                  "the most or least one part takes: a size of its own, not a space",
	"SupportLogText.cpp kPartHeight":             "the most or least one part takes: a size of its own, not a space",
	"SupportParts.cpp kFarSide":                  "the most or least one part takes: a size of its own, not a space",
	"FileDocumentPlaces.h kLeast":                "the most or least one part takes: a size of its own, not a space",
	"FileDocumentPlaces.h kSides":                "the most or least one part takes: a size of its own, not a space",
	"SupportComposer.cpp kReadableWidth":         "Support's conversation is wider than a column of settings",
	"SupportForm.cpp kReadableWidth":             "Support's conversation is wider than a column of settings",
	"SupportParts.cpp kReadableWidth":            "Support's conversation is wider than a column of settings",
	"SupportComposer.cpp kLinesShare":            "a share of a whole",
	"SupportForm.cpp kLinesShare":                "a share of a whole",
	"Parts.cpp kFootShare":                       "a share of a whole",
	"EndSeen.h kShare":                           "a share of a whole",
	"CodeText.cpp kArrow":                        "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"CodeText.cpp kArrowGap":                     "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"CodeText.cpp kTurn":                         "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"CodeText.cpp kHead":                         "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionIcon.cpp kWaiting":                   "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionIcon.cpp kReach":                     "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionIcon.cpp kCenter":                    "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionIcon.cpp kStartSeconds":              "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionIcon.cpp kStepSeconds":               "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionMotion.h kStep":                      "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionDrawing.h kTinyUnderPixels":          "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SectionDrawing.h kSectionDrawingBox":        "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"ProgramGraph.cpp kArrowSize":                "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"ProgramGraph.cpp kDash":                     "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"PillPanel.h kUnder":                         "a drawing: the code's own arrow, a section's icon, an agents' graph",
	"SpendChart.cpp kHeight":                     "a chart",
	"SpendChart.cpp kLeast":                      "a chart",
	"PayCode.cpp kLargestSide":                   "the code to pay with is as large as a camera reads",
	"ComputeBar.cpp kDotGap":                     "as the transfer balance's key above it (UsageBar.cpp)",
	"Kit.cpp kSwitchWidth":                       "WinUI's own size",
	"SidecarShell.cpp kIconSize":                 "WinUI's own size",
	"SidecarShell.cpp kEmptyIconSize":            "an empty side's large glyph, and a pane",
	"SidecarShell.cpp kMostPaneLength":           "an empty side's large glyph, and a pane",
	"WindowedList.cpp kAtNewest":                 "how near the end a list counts as at it, and a finger's reach",
	"ReadThrough.cpp kFinger":                    "how near the end a list counts as at it, and a finger's reach",
	"TemplateResultsScreen.cpp kMillisPerMinute": "not a size",
	"FileDocumentWords.h colour":                 "a document's own colour",
	"FilePdfDraw.cpp colour":                     "the ink a page of a PDF file is drawn with",
}

func TestSidecarCodeTakesTheKit(t *testing.T) {
	app := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	calls := regexp.MustCompile(`\b(Spacing|ColumnSpacing|RowSpacing|FromLengths|FromUniformLength|FromUniformRadius|FromRadii|FontSize)\(`)
	number := regexp.MustCompile(`(?:^|[^\w.'])(\d+(?:\.\d+)?)\b`)
	measure := regexp.MustCompile(`constexpr (?:double|float) (k\w+) = ([^;]*);`)
	colour := regexp.MustCompile(`Colors::\w+|ColorF::\w+|Color\{[^}]*[1-9][^}]*\}|L"#[0-9A-Fa-f]{6,8}"`)
	used := map[string]bool{}
	err := filepath.WalkDir(filepath.Join(app, "Sidecar"), func(path string, entry os.DirEntry, err error) error {
		extension := filepath.Ext(path)
		if err != nil || entry.IsDir() || extension != ".cpp" && extension != ".h" {
			return err
		}
		name, err := filepath.Rel(app, path)
		if err != nil {
			return err
		}
		file := filepath.Base(path)
		source := StripComments(ReadAppSource(t, name))
		check := func(id, found string) {
			if _, named := codeExceptions[id]; named {
				used[id] = true
				return
			}
			t.Errorf("%s: %s is not from the kit (%s)", name, found, id)
		}
		for _, at := range calls.FindAllStringSubmatchIndex(source, -1) {
			depth, end := 1, at[1]
			for ; end < len(source) && 0 < depth; end++ {
				switch source[end] {
				case '(':
					depth++
				case ')':
					depth--
				}
			}
			arguments := source[at[1] : end-1]
			for _, each := range number.FindAllStringSubmatch(arguments, -1) {
				// 0, a hairline, and a half or a share of one of the kit's
				if each[1] == "0" || each[1] == "1" || each[1] == "1.0" || strings.Contains(arguments, "/ "+each[1]) {
					continue
				}
				check(file+" "+source[at[2]:at[3]]+" "+each[1], source[at[2]:at[3]]+"("+arguments+")")
			}
		}
		if file != "KitRules.h" {
			for _, match := range measure.FindAllStringSubmatch(source, -1) {
				for _, each := range number.FindAllStringSubmatch(match[2], -1) {
					if each[1] != "0" && each[1] != "1" {
						check(file+" "+match[1], match[0])
						break
					}
				}
			}
		}
		if found := colour.FindString(source); found != "" {
			check(file+" colour", found)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	for id := range codeExceptions {
		if !used[id] {
			t.Errorf("the exception %s is not needed", id)
		}
	}
}

// mmm DESIGNSTYLE.md "Colour palettes": the five ramps, the two ladders, the mixed
// roles and white and black. A role with an alpha is one of these at that strength.
var guidePalette = strings.Fields(`
	E5F2FD D6E6F4 A4C4F4 638BFC 2A60FF 0039DE 1000CD 1B119A 1A1460
	FAE7FF F5CEFF ED8FFF E974FE DC40F5 C320D9 A417B4 721778 4B0151
	FFE5E1 FFCEC7 FFABA0 FF6C58 F8523B E5351D C12914 7B2215 421006
	F9FFCF EFF7BB E9F37D E6EA23 D7DC00 BFC300 9B9E00 797C00 444600
	D6FFC8 B0FF97 87FB67 53F12A 31D70B 21AC04 1B8308 185710 063102
	101010 151515 1C1C1C 242424 2A2A2A 2B2B2B 989898 5A5A5A
	DCDFE4 E4E7EB E9EBEF F1F3F7 C9CCD1 A9AEB6 4A4D52 5C6066 C8C8C8
	A0221A 245785 F5C242 734A00 FFC400 6A5100 4F5C00 9C7000 2152E6 1A47CC
	FFE082 F5B93C FFD76A 6B7280
	FFFFFF 000000`)

// Tokens of UrColors.h that have a value the guide doesn't: the screens from before
// the sidecar wear them (plan/finish/style-windows.md).
var paletteExceptions = map[string]string{
	"kDangerFill":           "light #C42B1C for #A0221A; the kit's own dangerous fill is the guide's",
	"kUrMutedCoral":         "blocked packets in the transport bar",
	"kAccentFill":           "light #E2EE8A, the earnings action's pale lime",
	"kHairline":             "the connect pills' hairline, opaque",
	"kReferralGoldPale":     "the referral panel's",
	"kReferralGoldPaleFill": "the referral panel's",
	"kReferralGoldInk":      "the referral panel's",
}

func TestSidecarPaletteIsTheGuides(t *testing.T) {
	colors := StripComments(ReadAppSource(t, "UrColors.h"))
	used := map[string]bool{}
	tokens := regexp.MustCompile(`constexpr ThemeColor (k\w+)\{`).FindAllStringSubmatch(colors, -1)
	if len(tokens) == 0 {
		t.Fatal("UrColors.h has no token")
	}
	for _, token := range tokens {
		value := kitThemeToken(t, colors, token[1])
		for _, hex := range value {
			if slices.Contains(guidePalette, hex[len(hex)-6:]) {
				continue
			}
			if _, named := paletteExceptions[token[1]]; named {
				used[token[1]] = true
			} else {
				t.Errorf("%s has %s, which the guide's palettes don't", token[1], hex)
			}
		}
	}
	for name := range paletteExceptions {
		if !used[name] {
			t.Errorf("the exception %s is not needed", name)
		}
	}
	// the kit's, and what a sidecar dictionary adds (a sender's circle is its own)
	markup := stripXamlComments(ReadAppSource(t, "Sidecar/Kit/Kit.xaml"))
	for _, match := range regexp.MustCompile(`Color="#([0-9A-Fa-f]{6,8})"`).FindAllStringSubmatch(markup, -1) {
		if rgb := strings.ToUpper(match[1][len(match[1])-6:]); !slices.Contains(guidePalette, rgb) {
			t.Errorf("Kit.xaml has #%s, which the guide's palettes don't", match[1])
		}
	}
}
