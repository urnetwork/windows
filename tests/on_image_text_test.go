// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"image"
	_ "image/jpeg"
	_ "image/png"
	"math"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// Words that were white over a photograph or an illustration that stays dark
// stay light on the light theme: the brand pink #ED8FFF there, never the
// theme's black, and white on the dark theme as they shipped (owner,
// 2026-12-07: "first screen, the text over the image needs to be pink not
// black. if there was white text and it is over a dark image, use pink not
// black"). On the light theme a dark shadow behind the letters makes them read
// over the photograph, which is not darkened (owner, 2026-12-07: "Shadow
// behind the letters"). The sign-in carousel's headline and its "with
// URnetwork" are the app's words over an image: the referral frog, the
// onboarding walker, the identicons and the coin marks sit beside their words,
// and the connect and provider globes take the theme themselves.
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

	carousel := stripComments(readAppSource(t, "LoginCarousel.cpp"))
	build := definitionBody(t, "LoginCarousel.cpp", carousel, "void LoginCarousel::Build() {")
	// each line over its shadow, in a cell that moves and fades both, and the
	// shadow on the light theme only
	signOutRequireInOrder(t, "LoginCarousel::Build", build,
		regexp.QuoteMeta("headline_.Foreground(colors::MakeBrush(colors::kOnImageText));"),
		regexp.QuoteMeta("headlineCell_.Children().Append(headlineHaloHost);"),
		regexp.QuoteMeta("headlineCell_.Children().Append(headline_);"),
		regexp.QuoteMeta("headlineCell_.RenderTransform(headlineShift_);"),
		regexp.QuoteMeta("AttachHalo(headline_, headlineHaloHost, headlineHalo_);"),
		regexp.QuoteMeta("bottomLine_.Foreground(colors::MakeBrush(colors::kOnImageText));"),
		regexp.QuoteMeta("bottomCell_.Children().Append(bottomHaloHost);"),
		regexp.QuoteMeta("bottomCell_.Children().Append(bottomLine_);"),
		regexp.QuoteMeta("bottomCell_.RenderTransform(bottomShift_);"),
		regexp.QuoteMeta("AttachHalo(bottomLine_, bottomHaloHost, bottomHalo_);"),
		regexp.QuoteMeta("haloTheme_ = theme::Subscribe([this] { ApplyHaloTheme(); });"))
	attach := definitionBody(t, "LoginCarousel.cpp", carousel,
		"void LoginCarousel::AttachHalo(TextBlock const& text, Grid const& host, Halo& halo) {")
	provideRequire(t, "LoginCarousel::AttachHalo", attach,
		"compositor.CreateDropShadow();", "shadow.Opacity(kHaloOpacity);", "sprite.Shadow(shadow);",
		"add(kHaloTightBlur, static_cast<float>(kHaloTightOffset * std::cos(angle)),",
		"for (float blur : kHaloSoftBlurs) add(blur, 0.0f, 0.0f);",
		"ElementCompositionPreview::SetElementChildVisual(host, halo.root);")
	provideRequire(t, "LoginCarousel::RefreshHalo",
		definitionBody(t, "LoginCarousel.cpp", carousel, "void LoginCarousel::RefreshHalo(TextBlock const& text, Halo& halo) {"),
		"text.GetAlphaMask();", "shadow.Mask(mask);", "sprite.Size(size);")
	provideRequire(t, "LoginCarousel::ApplyHaloTheme",
		definitionBody(t, "LoginCarousel.cpp", carousel, "void LoginCarousel::ApplyHaloTheme() {"),
		"colors::LightShown() ? 1.0f : 0.0f")
	// the text's slide and fade move its shadow with it
	for _, animated := range []string{`Anim(headlineCell_, L"Opacity"`, `Anim(bottomCell_, L"Opacity"`} {
		if strings.Count(carousel, animated) != 2 {
			t.Errorf("LoginCarousel.cpp fades %s %d times, want 2 (out and in): the words and their shadow fade as one",
				animated, strings.Count(carousel, animated))
		}
	}
	quitForbid(t, "LoginCarousel.cpp", carousel, "the photograph is not darkened, and its words are kOnImageText",
		"Scrim", "scrim", "TextBrush()", "MutedBrush()", "colors::kText", "Color{255, 0xFF, 0xFF, 0xFF}",
		`Anim(headline_, L"Opacity"`, `Anim(bottomLine_, L"Opacity"`)
	if strings.Contains(stripComments(readAppSource(t, "UrColors.h")), "kOnImageScrim") {
		t.Error("UrColors.h still declares kOnImageScrim: the light theme's photographs are not darkened")
	}
}

// The halo, measured: the light theme's pink words over every carousel
// photograph, at the photograph's own brightness where the words sit, read at
// 4.5:1 or more under the letters and on every pixel within 1 DIP of them.
//
// The words' masks (testdata/carousel-words-<slide>-<side>.png) are the
// headline and "with URnetwork" in the carousel's faces (Assets/Fonts), at two
// pixels per DIP, laid out as ApplyMetrics lays them out in the largest globe
// (220 DIP, 24.4 px type) and the smallest (108 DIP, 12 px): centered, a line
// 1.25 type sizes tall, the photograph filling the globe's box. Each of the
// halo's shadows (kHalo* in LoginCarousel.cpp) is the mask under a Gaussian
// blur of a standard deviation of half its blur radius (CSS's reading of a
// shadow's blur), moved by its offset, in black at its opacity; the shadows
// compose over the photograph and each other in the photograph's own color
// space, as XAML composes them.
func TestWordsOverImagesReadOnTheLightTheme(t *testing.T) {
	tokens := themeTokens(t)
	pinkLuminance := themeLuminance(tokens["kOnImageText"].light)
	source := stripComments(readAppSource(t, "LoginCarousel.cpp"))
	number := func(name string) float64 {
		match := regexp.MustCompile(`constexpr float ` + name + ` = ([0-9.]+)f;`).FindStringSubmatch(source)
		if match == nil {
			t.Fatalf("LoginCarousel.cpp no longer sets %s; update this contract", name)
		}
		value, err := strconv.ParseFloat(match[1], 64)
		if err != nil {
			t.Fatal(err)
		}
		return value
	}
	opacity := number("kHaloOpacity")
	tightBlur := number("kHaloTightBlur")
	tightOffset := number("kHaloTightOffset")
	softMatch := regexp.MustCompile(`constexpr std::array<float, \d+> kHaloSoftBlurs\{([^}]*)\};`).FindStringSubmatch(source)
	if softMatch == nil {
		t.Fatal("LoginCarousel.cpp no longer sets kHaloSoftBlurs; update this contract")
	}
	type layer struct{ blur, dx, dy float64 }
	layers := []layer{}
	for i := 0; i < 8; i++ {
		angle := float64(i) * math.Pi / 4
		layers = append(layers, layer{tightBlur, tightOffset * math.Cos(angle), tightOffset * math.Sin(angle)})
	}
	for _, field := range strings.Split(softMatch[1], ",") {
		value, err := strconv.ParseFloat(strings.TrimSuffix(strings.TrimSpace(field), "f"), 64)
		if err != nil {
			t.Fatalf("kHaloSoftBlurs: %v", err)
		}
		layers = append(layers, layer{value, 0, 0})
	}
	photos := regexp.MustCompile(`L"ms-appx:///Assets/(LoginCarousel(\d+)\.jpg)"`).FindAllStringSubmatch(source, -1)
	if len(photos) != 3 {
		t.Fatalf("LoginCarousel.cpp shows %d photographs, the contract measures three", len(photos))
	}
	const scale = 2 // pixels per DIP in the masks
	root := repositoryRoot(t)
	for _, photo := range photos {
		picture := decodeImage(t, filepath.Join(root, "app", "src", "App", "Assets", photo[1]))
		for _, side := range []int{220, 108} {
			maskName := "carousel-words-" + photo[2] + "-" + strconv.Itoa(side) + ".png"
			maskImage := decodeImage(t, filepath.Join(root, "tests", "testdata", maskName))
			size := side * scale
			if maskImage.Bounds().Dx() != size || maskImage.Bounds().Dy() != size {
				t.Fatalf("%s is %v, want %dx%d", maskName, maskImage.Bounds().Size(), size, size)
			}
			mask := make([]float64, size*size)
			for y := 0; y < size; y++ {
				for x := 0; x < size; x++ {
					v, _, _, _ := maskImage.At(maskImage.Bounds().Min.X+x, maskImage.Bounds().Min.Y+y).RGBA()
					mask[y*size+x] = float64(v) / 0xFFFF
				}
			}
			// what of the photograph each pixel keeps under the shadows
			keep := make([]float64, size*size)
			for i := range keep {
				keep[i] = 1
			}
			blurred := map[float64][]float64{}
			for _, l := range layers {
				b, ok := blurred[l.blur]
				if !ok {
					b = gaussianBlur(mask, size, l.blur/2*scale)
					blurred[l.blur] = b
				}
				dx, dy := int(math.Round(l.dx*scale)), int(math.Round(l.dy*scale))
				for y := 0; y < size; y++ {
					for x := 0; x < size; x++ {
						sx, sy := x-dx, y-dy
						if sx < 0 || sy < 0 || sx >= size || sy >= size {
							continue
						}
						keep[y*size+x] *= 1 - opacity*b[sy*size+sx]
					}
				}
			}
			// the letters, and every pixel within 1 DIP of them
			under := make([]bool, size*size)
			for i, v := range mask {
				under[i] = v > 0.5
			}
			worstUnder, worstAround := math.Inf(1), math.Inf(1)
			bounds := picture.Bounds()
			for y := 0; y < size; y++ {
				for x := 0; x < size; x++ {
					i := y*size + x
					around := false
					if !under[i] {
						for dy := -scale; dy <= scale && !around; dy++ {
							for dx := -scale; dx <= scale; dx++ {
								xx, yy := x+dx, y+dy
								if xx >= 0 && yy >= 0 && xx < size && yy < size && under[yy*size+xx] {
									around = true
									break
								}
							}
						}
					}
					if !under[i] && !around {
						continue
					}
					// the photograph fills the globe's box
					px := bounds.Min.X + (x*bounds.Dx())/size
					py := bounds.Min.Y + (y*bounds.Dy())/size
					r, g, b, _ := picture.At(px, py).RGBA()
					k := keep[i]
					pixel := themeColor{0xFF, uint8(float64(r>>8)*k + 0.5), uint8(float64(g>>8)*k + 0.5),
						uint8(float64(b>>8)*k + 0.5)}
					ratio := (pinkLuminance + 0.05) / (themeLuminance(pixel) + 0.05)
					if under[i] {
						worstUnder = math.Min(worstUnder, ratio)
					} else {
						worstAround = math.Min(worstAround, ratio)
					}
				}
			}
			if worstUnder < 4.5 || worstAround < 4.5 {
				t.Errorf("%s, %d DIP globe: the light theme's words are %.2f:1 under the letters and %.2f:1 within 1 DIP "+
					"of them at the photograph's brightest; words need 4.5:1: strengthen the halo (kHalo*)",
					photo[1], side, worstUnder, worstAround)
			} else {
				t.Logf("%s, %d DIP globe: %.2f:1 under the letters, %.2f:1 within 1 DIP of them", photo[1], side,
					worstUnder, worstAround)
			}
		}
	}
}

func decodeImage(t *testing.T, path string) image.Image {
	t.Helper()
	file, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer file.Close()
	picture, _, err := image.Decode(file)
	if err != nil {
		t.Fatalf("decode %s: %v", path, err)
	}
	return picture
}

// gaussianBlur blurs a square size x size field with standard deviation sigma
// (in pixels), as three box blurs (the usual approximation), with nothing
// outside the field.
func gaussianBlur(field []float64, size int, sigma float64) []float64 {
	// the box widths whose three passes give sigma
	ideal := math.Sqrt(12*sigma*sigma/3 + 1)
	lower := int(math.Floor(ideal))
	if lower%2 == 0 {
		lower--
	}
	upper := lower + 2
	m := int(math.Round((12*sigma*sigma - 3*float64(lower*lower) - 12*float64(lower) - 9) /
		(-4*float64(lower) - 4)))
	out := append([]float64(nil), field...)
	scratch := make([]float64, len(field))
	for pass := 0; pass < 3; pass++ {
		width := upper
		if pass < m {
			width = lower
		}
		radius := (width - 1) / 2
		boxBlurPass(out, scratch, size, radius, true)
		boxBlurPass(scratch, out, size, radius, false)
	}
	return out
}

// boxBlurPass averages each pixel over 2*radius+1 pixels along a row
// (horizontal) or a column, counting pixels outside the field as zero.
func boxBlurPass(in, out []float64, size, radius int, horizontal bool) {
	width := float64(2*radius + 1)
	for line := 0; line < size; line++ {
		at := func(i int) float64 {
			if i < 0 || i >= size {
				return 0
			}
			if horizontal {
				return in[line*size+i]
			}
			return in[i*size+line]
		}
		sum := 0.0
		for i := -radius; i <= radius; i++ {
			sum += at(i)
		}
		for i := 0; i < size; i++ {
			if horizontal {
				out[line*size+i] = sum / width
			} else {
				out[i*size+line] = sum / width
			}
			sum += at(i+radius+1) - at(i-radius)
		}
	}
}
