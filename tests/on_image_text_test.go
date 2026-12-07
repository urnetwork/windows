// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"image"
	_ "image/jpeg"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"testing"
)

// Words that were white over a photograph or an illustration that stays dark
// stay light on the light theme: the brand pink #ED8FFF there, never the
// theme's black, and white on the dark theme as they shipped (owner,
// 2026-12-07: "first screen, the text over the image needs to be pink not
// black. if there was white text and it is over a dark image, use pink not
// black"). The sign-in carousel's headline and its "with URnetwork" are the
// app's words over an image: the referral frog, the onboarding walker, the
// identicons and the coin marks sit beside their words, and the connect and
// provider globes take the theme themselves.
func TestWordsOverImagesTakeTheOnImageColor(t *testing.T) {
	tokens := themeTokens(t)
	text, ok := tokens["kOnImageText"]
	if !ok {
		t.Fatal("UrColors.h no longer declares kOnImageText; update this contract")
	}
	if text.dark != parseHexColor(t, "#FFFFFF") || text.light != parseHexColor(t, "#ED8FFF") {
		t.Errorf("kOnImageText is %s on the dark theme and %s on the light one, want #FFFFFF and #ED8FFF",
			text.dark, text.light)
	}
	scrim, ok := tokens["kOnImageScrim"]
	if !ok {
		t.Fatal("UrColors.h no longer declares kOnImageScrim; update this contract")
	}
	if scrim.dark.a != 0 {
		t.Errorf("kOnImageScrim's dark value is %s: the dark theme's photographs stay as they shipped, under nothing",
			scrim.dark)
	}

	carousel := stripComments(readAppSource(t, "LoginCarousel.cpp"))
	build := definitionBody(t, "LoginCarousel.cpp", carousel, "void LoginCarousel::Build() {")
	// the scrim over both photographs and under the words, the words in the
	// on-image color
	signOutRequireInOrder(t, "LoginCarousel::Build", build,
		regexp.QuoteMeta("host_.Children().Append(currentImage_);"),
		regexp.QuoteMeta("host_.Children().Append(nextImage_);"),
		regexp.QuoteMeta("scrim_.Fill(colors::MakeBrush(colors::kOnImageScrim));"),
		regexp.QuoteMeta("host_.Children().Append(scrim_);"),
		regexp.QuoteMeta("headline_.Foreground(colors::MakeBrush(colors::kOnImageText));"),
		regexp.QuoteMeta("bottomLine_.Foreground(colors::MakeBrush(colors::kOnImageText));"),
		regexp.QuoteMeta("host_.Children().Append(text);"))
	metrics := definitionBody(t, "LoginCarousel.cpp", carousel, "void LoginCarousel::ApplyMetrics() {")
	provideRequire(t, "LoginCarousel::ApplyMetrics", metrics, "scrim_.Width(side);", "scrim_.Height(side);")
	quitForbid(t, "LoginCarousel.cpp", carousel, "its words are over a photograph: kOnImageText",
		"TextBrush()", "MutedBrush()", "colors::kText", "Color{255, 0xFF, 0xFF, 0xFF}")
}

// At least 4.5:1: the light theme's pink over every part of each carousel
// photograph its words can cover, under the light theme's scrim, at the scale
// of a glyph's stroke (a 5 px box at the photographs' 256 px). The words are
// centered in the globe the photograph fills, no wider than
// kHeadlineWidthRatio of it, and four lines at most of type a ninth of it
// (ApplyMetrics): the middle three fifths of its height.
func TestWordsOverImagesReadOnTheLightTheme(t *testing.T) {
	tokens := themeTokens(t)
	pink := tokens["kOnImageText"].light
	scrim := tokens["kOnImageScrim"].light
	source := stripComments(readAppSource(t, "LoginCarousel.cpp"))
	ratioMatch := regexp.MustCompile(`constexpr double kHeadlineWidthRatio = ([0-9.]+);`).FindStringSubmatch(source)
	if ratioMatch == nil {
		t.Fatal("LoginCarousel.cpp no longer sets kHeadlineWidthRatio; update this contract")
	}
	widthRatio, err := strconv.ParseFloat(ratioMatch[1], 64)
	if err != nil || widthRatio <= 0 || widthRatio > 1 {
		t.Fatalf("kHeadlineWidthRatio %q is not a fraction of the globe", ratioMatch[1])
	}
	photos := regexp.MustCompile(`L"ms-appx:///Assets/(LoginCarousel\d+\.jpg)"`).FindAllStringSubmatch(source, -1)
	if len(photos) != 3 {
		t.Fatalf("LoginCarousel.cpp shows %d photographs, the contract measures three", len(photos))
	}
	pinkLuminance := themeLuminance(pink)
	for _, photo := range photos {
		file, err := os.Open(filepath.Join(repositoryRoot(t), "app", "src", "App", "Assets", photo[1]))
		if err != nil {
			t.Fatal(err)
		}
		picture, _, err := image.Decode(file)
		file.Close()
		if err != nil {
			t.Fatalf("decode %s: %v", photo[1], err)
		}
		bounds := picture.Bounds()
		width, height := bounds.Dx(), bounds.Dy()
		// each pixel under the scrim, composed as XAML composes it
		luminance := make([]float64, width*height)
		for y := 0; y < height; y++ {
			for x := 0; x < width; x++ {
				r, g, b, _ := picture.At(bounds.Min.X+x, bounds.Min.Y+y).RGBA()
				pixel := themeColor{0xFF, uint8(r >> 8), uint8(g >> 8), uint8(b >> 8)}
				luminance[y*width+x] = themeLuminance(themeOver(scrim, pixel))
			}
		}
		left := int(float64(width) * (1 - widthRatio) / 2)
		right := width - left
		top, bottom := height/5, height-height/5
		brightest := 0.0
		for y := top; y < bottom; y++ {
			for x := left; x < right; x++ {
				sum, count := 0.0, 0
				for dy := -2; dy <= 2; dy++ {
					for dx := -2; dx <= 2; dx++ {
						xx, yy := x+dx, y+dy
						if xx < 0 || yy < 0 || xx >= width || yy >= height {
							continue
						}
						sum += luminance[yy*width+xx]
						count++
					}
				}
				if mean := sum / float64(count); mean > brightest {
					brightest = mean
				}
			}
		}
		ratio := (pinkLuminance + 0.05) / (brightest + 0.05)
		if ratio < 4.5 {
			t.Errorf("%s: the light theme's %s words are %.2f:1 over the brightest part they cover under the %s scrim, "+
				"words need 4.5:1: darken kOnImageScrim", photo[1], pink, ratio, scrim)
		} else {
			t.Logf("%s: %.2f:1 at the brightest part the words cover", photo[1], ratio)
		}
	}
}
