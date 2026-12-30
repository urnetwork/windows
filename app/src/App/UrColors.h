// URnetwork brand palette (single source for code; App.xaml mirrors these for
// markup). Every UI color is a theme token: its value in the dark theme and its
// value in the light (dim) theme (owner, 2026-12-07: Palette.dc.html's dim
// column), as mmm DESIGNSTYLE.md's role table gives them (the dark theme
// review, owner 2026-12-08: "All of it"). The light theme changes colors only;
// no layout, shape or size depends on the theme.
//
// A token converts to its color in the theme the app shows now. A brush made
// from a token (MakeBrush, TextBrush, ...) is the token's live brush: one
// brush per token, shared by every element that wears it and recolored in
// place when the theme changes (Theme.h), so nothing is rebuilt. A brush made
// from a plain color keeps that color. Light values the map does not give are
// derived: text at least 4.5:1 and icons at least 3:1 on the light page
// (#DCDFE4), and on its 14% tint where a token is a chip's text. In the dark
// theme text holds 4.5:1 and marks 3:1 on the page #101010, the sheet #151515,
// a card #1C1C1C and a card under the pointer #242424. tests/theme_test.go,
// light_palette_test.go and dark_palette_test.go pin both palettes and their
// floors.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <cstdint>

#include "DataColors.h"

#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace urnw {
namespace colors {

namespace detail {
// Whether the app shows its light theme. Written by the theme (Theme.cpp) on
// the UI thread; read by every token conversion, on any thread.
inline std::atomic<bool> lightShown{false};
}  // namespace detail

// Whether the app shows its light theme now.
inline bool LightShown() noexcept { return detail::lightShown.load(std::memory_order_acquire); }

// A UI color with its value in each theme. A plain color converts to a token
// that is the same in both.
struct ThemeColor {
  winrt::Windows::UI::Color dark{};
  winrt::Windows::UI::Color light{};

  constexpr ThemeColor() noexcept = default;
  constexpr ThemeColor(winrt::Windows::UI::Color both) noexcept : dark(both), light(both) {}
  constexpr ThemeColor(winrt::Windows::UI::Color darkValue, winrt::Windows::UI::Color lightValue) noexcept
      : dark(darkValue), light(lightValue) {}

  // the value in the theme the app shows now
  operator winrt::Windows::UI::Color() const noexcept { return LightShown() ? light : dark; }
};

// ---- surfaces ----
// app background; light: the page
inline constexpr ThemeColor kBackground{{255, 0x10, 0x10, 0x10}, {255, 0xDC, 0xDF, 0xE4}};
// sheet background (android SheetBlack = Black.lighten(0.03)). Sheets must sit
// ABOVE the page, not flush with it: dialogs drawn in kBackground lose their
// edge against the window behind them. Compose's lighten() lerps in Oklab, so
// the 0.03 lift off #101010 lands on #151515, not the naive #171717. Light:
// the raised surface, as android's drawer and bottom bar are.
inline constexpr ThemeColor kSheet{{255, 0x15, 0x15, 0x15}, {255, 0xE9, 0xEB, 0xEF}};
// card background (tintedBackgroundBase); light: a card on the page is the
// raised surface, the same step off the page as the dark theme's (owner,
// 2026-12-07, the light theme review)
inline constexpr ThemeColor kCard{{255, 0x1C, 0x1C, 0x1C}, {255, 0xE9, 0xEB, 0xEF}};
// a card inside a sheet: the sheet is the raised surface, so the card is the
// page's color in the light theme (the review's "modal sheet / its cards")
inline constexpr ThemeColor kSheetCard{{255, 0x1C, 0x1C, 0x1C}, {255, 0xDC, 0xDF, 0xE4}};
// card hover / pressed (desktop affordance). Spent by the UrCardButton template
// in App.xaml (UrCardHoverBrush / UrCardPressedBrush) rather than by code:
// hover and press are control states, so the platform draws them. Light: a
// neutral hover lightens one step up the ladder #DCDFE4 > #E4E7EB > #E9EBEF >
// #F1F3F7 and never goes past #F1F3F7.
inline constexpr ThemeColor kCardHover{{255, 0x24, 0x24, 0x24}, {255, 0xF1, 0xF3, 0xF7}};
inline constexpr ThemeColor kCardPressed{{255, 0x2A, 0x2A, 0x2A}, {255, 0xF1, 0xF3, 0xF7}};
// a pane row's hover and selection fill, and a box set a step off the page:
// the card's color in the dark theme; light: the step up from the page
inline constexpr ThemeColor kRowFill{{255, 0x1C, 0x1C, 0x1C}, {255, 0xE4, 0xE7, 0xEB}};
// a chip at rest (the Advanced row's): a step off its surface, never the hover
// color (the dark review: #2B2B2B, where it had rested on the card's hover
// #242424); light: the raised surface
inline constexpr ThemeColor kChipFill{{255, 0x2B, 0x2B, 0x2B}, {255, 0xE9, 0xEB, 0xEF}};
// the hairline (border / chart axis): white at 12% alpha; light: ink at 16%
inline constexpr ThemeColor kBorder{{0x1F, 0xFF, 0xFF, 0xFF}, {0x29, 0x10, 0x10, 0x10}};
// the same edge a step up, for a card under the pointer; light: ink at 24%
inline constexpr ThemeColor kBorderStrong{{0x38, 0xFF, 0xFF, 0xFF}, {0x3D, 0x10, 0x10, 0x10}};
// a control's outline (the outlined pane action) and a field's resting edge:
// white at 35% (3.2:1 on the page; the dark review, where it had been the
// hovered hairline at 22%); light: ink at 35%
inline constexpr ThemeColor kControlOutline{{0x59, 0xFF, 0xFF, 0xFF}, {0x59, 0x10, 0x10, 0x10}};
// "Control off" (DESIGNSTYLE "Controls"): a switch's track, a check box's edge,
// the rest of a slider
inline constexpr ThemeColor kControlOff{{0x59, 0xFF, 0xFF, 0xFF}, {255, 0x7A, 0x7F, 0x87}};
// "Switch thumb": the same on and off
inline constexpr ThemeColor kSwitchThumb{{255, 0xFF, 0xFF, 0xFF}, {255, 0xF1, 0xF3, 0xF7}};
// the chosen segment of a segmented control, and a chosen filter chip
inline constexpr ThemeColor kChosenSegment{{255, 0x33, 0x38, 0x4A}, {255, 0xC9, 0xD5, 0xF2}};
// the keyboard focus ring: 2 px with a gap (the review: #0039DE in light,
// #D6E6F4 in dark)
inline constexpr ThemeColor kFocusRing{{255, 0xD6, 0xE6, 0xF4}, {255, 0x00, 0x39, 0xDE}};
// a placeholder's bar (UrSkeletonStyle) and the hero's orbits: white at 8%
inline constexpr ThemeColor kSkeleton{{0x14, 0xFF, 0xFF, 0xFF}, {0x14, 0x10, 0x10, 0x10}};
// the faint wash over a surface (the hero's connector layer): white at 4%
inline constexpr ThemeColor kWash{{0x0A, 0xFF, 0xFF, 0xFF}, {0x0A, 0x10, 0x10, 0x10}};
// the cover of a full-window celebration
inline constexpr ThemeColor kScrim{{0xF5, 0x10, 0x10, 0x10}, {0xF5, 0xDC, 0xDF, 0xE4}};
// a well in that cover (the celebration's code box)
inline constexpr ThemeColor kScrimWell{{0x59, 0x00, 0x00, 0x00}, {0x59, 0xFF, 0xFF, 0xFF}};
// a readout pill's fill (the slow pill, the kill switch notice): black under
// the dark page; light: the raised surface, with the hairline, since white
// belongs to other brands (the review)
inline constexpr ThemeColor kPillFill{{255, 0x00, 0x00, 0x00}, {255, 0xE9, 0xEB, 0xEF}};
// the snackbar: one floating surface, dark with light words in the light theme
// too (#101010 under #E9EBEF, 15.9:1); the dark theme's words the primary
// text's white (17.0:1)
inline constexpr ThemeColor kSnackbarFill{{255, 0x1C, 0x1C, 0x1C}, {255, 0x10, 0x10, 0x10}};
inline constexpr ThemeColor kSnackbarText{{255, 0xFF, 0xFF, 0xFF}, {255, 0xE9, 0xEB, 0xEF}};
// the connect pill stack's hairline (pro-quality-speed-pill.html): the mode
// and post-quantum pills' 1 px outline and the rule before the Auto tag
inline constexpr ThemeColor kHairline{{255, 0x33, 0x33, 0x33}, {255, 0xC2, 0xC6, 0xCD}};
// the pill stack's toast (the same mock): the light theme's card under the
// dark page, the dark theme's card under the light one, its words the other
// theme's primary text (#101010 on #E9EBEF 15.9:1, white on #1C1C1C 17.0:1)
inline constexpr ThemeColor kToastFill{{255, 0xE9, 0xEB, 0xEF}, {255, 0x1C, 0x1C, 0x1C}};
inline constexpr ThemeColor kToastText{{255, 0x10, 0x10, 0x10}, {255, 0xFF, 0xFF, 0xFF}};

// ---- text ----
// the primary text: white (the dark review: 19.0:1 on the page, 17.0:1 on a
// card, where it had been android's off-white #F8F8F8); light: #101010
inline constexpr ThemeColor kText{{255, 0xFF, 0xFF, 0xFF}, {255, 0x10, 0x10, 0x10}};
// secondary text and inactive icons; light: android's inactive tab color
inline constexpr ThemeColor kTextMuted{{255, 0x98, 0x98, 0x98}, {255, 0x4A, 0x4D, 0x52}};
// faint text, placeholders, a row's arrow (its chevron; owner, 2026-12-08:
// "Readable gray on all") and the icons that carry meaning: in the dark theme
// the secondary #989898 (the dark review: #5A5A5A was 2.5:1 on a card, so it
// is decoration only, kDecoration); light: 4.7:1 on the page
inline constexpr ThemeColor kTextFaint{{255, 0x98, 0x98, 0x98}, {255, 0x5C, 0x60, 0x66}};
// decoration, never text nor a mark that carries meaning: disabled content,
// progress tracks, a placeholder's dots, an empty state's glyph. #5A5A5A in
// the dark theme, 2.5:1 on a card; light: the faint grey
inline constexpr ThemeColor kDecoration{{255, 0x5A, 0x5A, 0x5A}, {255, 0x5C, 0x60, 0x66}};
// danger and error words: the one red of the dark theme, the coral (the dark
// review: 6.8:1 on the page, where #F8523B was 4.3:1 on its own tint)
inline constexpr ThemeColor kDanger{{255, 0xFF, 0x6C, 0x58}, {255, 0xA0, 0x22, 0x1A}};
// text on the pale accent and the bright fills, which stay bright in the
// light theme
inline constexpr ThemeColor kInverseText{{255, 0x10, 0x10, 0x10}, {255, 0x10, 0x10, 0x10}};
// text on the action blue: the dark ink on #638BFC, and white on the light
// theme's #2A60FF (5.0:1, where the ink is 3.8:1)
inline constexpr ThemeColor kOnAction{{255, 0x10, 0x10, 0x10}, {255, 0xFF, 0xFF, 0xFF}};
// text on a status fill (a chip, a pill, a tick or a button filled with green,
// amber, coral, the danger fill or a muted grey): the dark ink on the dark
// theme's bright fills, white on the light theme's deep ones
inline constexpr ThemeColor kOnStatusFill{{255, 0x10, 0x10, 0x10}, {255, 0xFF, 0xFF, 0xFF}};
// the coral as a filled destructive action under kOnStatusFill; light: the
// danger red, under white
inline constexpr ThemeColor kDangerFill{{255, 0xFF, 0x6C, 0x58}, {255, 0xA0, 0x22, 0x1A}};

// ---- accents ----
// pale yellow: highlight marks, strokes and figures. Light: the lime as ink,
// dark enough to read as text.
inline constexpr ThemeColor kAccent{{255, 0xEF, 0xF7, 0xBB}, {255, 0x4F, 0x5C, 0x00}};
// the pale yellow as a fill under kInverseText (the earnings action, a
// highlighted chip, dialog primaries): a pale lime in the light theme too
inline constexpr ThemeColor kAccentFill{{255, 0xEF, 0xF7, 0xBB}, {255, 0xE2, 0xEE, 0x8A}};
// toggle/switch on-state blue, the action blue: buttons, switches, checks.
// Light: the button blue.
inline constexpr ThemeColor kToggleAccent{{255, 0x63, 0x8B, 0xFC}, {255, 0x2A, 0x60, 0xFF}};
// the action blue as text and links; light: the electric blue (5.95:1)
inline constexpr ThemeColor kActionText{{255, 0x63, 0x8B, 0xFC}, {255, 0x00, 0x39, 0xDE}};

// ---- entitlement ----
// Pro gold. Android reserves this for the Pro entitlement across the whole
// product -- the profile ring, the network-name button on ur.io -- and for
// NOTHING else, so that gold reads as "this account is Pro" rather than as
// decoration. Do not reuse it for warnings, highlights or chrome; kAccent /
// kUrAmber cover those. Light: a dark gold, since it is also the plan's words.
inline constexpr ThemeColor kProGold{{255, 0xFF, 0xC4, 0x00}, {255, 0x6A, 0x51, 0x00}};
inline constexpr ThemeColor kProGoldLight{{255, 0xFF, 0xE0, 0x82}, {255, 0x6A, 0x51, 0x00}};
// the golds as fills, bright in both themes, kInverseText reading on both (the
// plan picker's halo and gold wash)
inline constexpr ThemeColor kProGoldFill{{255, 0xFF, 0xC4, 0x00}, {255, 0xFF, 0xC4, 0x00}};
inline constexpr ThemeColor kProGoldLightFill{{255, 0xFF, 0xE0, 0x82}, {255, 0xFF, 0xE0, 0x82}};

// ---- referral royalty ----
// Referral gold. The ur.io referral-panel palette (#F5B93C family), used only
// for the referral king-frog moments -- deliberately a warmer gold than
// kProGold so the Pro ring keeps its meaning while referral royalty gets its
// own. (Also distinct from kUrAmber #F5C242, which is a status color.) These
// are its ink, edges and glows; light: a dark gold.
inline constexpr ThemeColor kReferralGold{{255, 0xF5, 0xB9, 0x3C}, {255, 0x6A, 0x51, 0x00}};
inline constexpr ThemeColor kReferralGoldLight{{255, 0xFF, 0xD7, 0x6A}, {255, 0x6A, 0x51, 0x00}};
inline constexpr ThemeColor kReferralGoldPale{{255, 0xFF, 0xE3, 0x8A}, {255, 0x6A, 0x51, 0x00}};
// the golds as fills under kReferralGoldInk: bright in both themes
inline constexpr ThemeColor kReferralGoldFill{{255, 0xF5, 0xB9, 0x3C}, {255, 0xF5, 0xB9, 0x3C}};
inline constexpr ThemeColor kReferralGoldPaleFill{{255, 0xFF, 0xE3, 0x8A}, {255, 0xFF, 0xE3, 0x8A}};
// text on gold surfaces (the site's ink)
inline constexpr ThemeColor kReferralGoldInk{{255, 0x24, 0x1A, 0x05}, {255, 0x24, 0x1A, 0x05}};

// ---- connect status ----
// The dot beside the connect status line, from android's
// circle_indicator_{green,yellow,blue} drawables. The connecting yellow is
// Yellow400 (NOT the pale kAccent) and the idle blue is Blue500 (neither
// kToggleAccent/Blue400 nor the electric blue Blue600), which the dark theme's
// blue series take too (kSeriesBlue). Light: the idle blue stays (3.7:1, an
// icon), the yellow darkens to a gold an icon reads in.
inline constexpr ThemeColor kStatusConnecting{{255, 0xE6, 0xEA, 0x23}, {255, 0x9C, 0x70, 0x00}};
inline constexpr ThemeColor kStatusIdle{{255, 0x2A, 0x60, 0xFF}, {255, 0x2A, 0x60, 0xFF}};

// ---- chart / series semantics ----
// bytes / contract / local / "on"
// Light: the success text green (#185710, the review's one value)
inline constexpr ThemeColor kUrGreen{{255, 0x87, 0xFB, 0x67}, {255, 0x18, 0x57, 0x10}};
// A provider carrying traffic: the connect globe's added provider dots and the
// connected status dot under it, one resource so the two cannot drift. The
// brand green on the dark theme; on the light one a dim green that reads on
// the white connect shape (4.1:1) and on the page (3.7:1) (owner, 2026-12-07:
// "the green dot next to \"connected to N providers\" should match the dot
// color in the connector shape, dim green").
inline constexpr ThemeColor kProviderGreen{{255, 0x87, 0xFB, 0x67}, {255, 0x1B, 0x83, 0x08}};
// packets / companion; light: the link pink
inline constexpr ThemeColor kUrPink{{255, 0xED, 0x8F, 0xFF}, {255, 0xA4, 0x17, 0xB4}};
// blocked bytes; light: the location globe's coral (3.2:1, an icon color, so
// never text: kErrorText is the coral as text)
inline constexpr ThemeColor kUrCoral{{255, 0xFF, 0x6C, 0x58}, {255, 0xE5, 0x35, 0x1D}};
// the coral as text (URInlineErrorText, a blocked chip); light: a red that reads
inline constexpr ThemeColor kErrorText{{255, 0xFF, 0x6C, 0x58}, {255, 0xA0, 0x22, 0x1A}};
// a blue chart series: used balance (the usage bar) and the P2P transport
// segment. The status dot's #2A60FF in the dark theme, 3.4:1 on a card (the
// dark review: the electric blue #0039DE is a fill only there, 2.1:1 on a
// card); light: the electric blue
inline constexpr ThemeColor kSeriesBlue{{255, 0x2A, 0x60, 0xFF}, {255, 0x00, 0x39, 0xDE}};
// the connect hero's disc, ring, pulse and halo: the electric blue in the dark
// theme, android's connect circle blue in the light one. The dark theme's one
// use of #0039DE that is not a plain fill, 2.1:1 on the shape: the owner keeps
// each app's blue for the connect circle (2026-12-08)
inline constexpr ThemeColor kConnectCore{{255, 0x00, 0x39, 0xDE}, {255, 0x2A, 0x60, 0xFF}};
// ---- the compute balance's bar ----
// Under the usage bar, whose blue and coral stay that bar's: what was used in the
// brand pink, light the active tab's; what is set aside in amber, light the dark
// gold of kUrYellow. What is available is the usage bar's own track (kDecoration).
// The storage that a plan includes comes first, in the brand green and a deeper one.
inline constexpr ThemeColor kComputeStorageUsed{{255, 0x87, 0xFB, 0x67}, {255, 0x18, 0x57, 0x10}};
inline constexpr ThemeColor kComputeStorageLeft{{255, 0x1B, 0x83, 0x08}, {255, 0x1B, 0x83, 0x08}};
inline constexpr ThemeColor kComputeUsed{{255, 0xED, 0x8F, 0xFF}, {255, 0xC3, 0x20, 0xD9}};
inline constexpr ThemeColor kComputeSetAside{{255, 0xF5, 0xC2, 0x42}, {255, 0x9C, 0x70, 0x00}};
// ---- transport bar (TRANSPORTSTATS) ----
// The two brand tokens the transport distribution bar needs that nothing else on
// windows used yet: urLightBlue (H1) and urYellow (whodis pump), byte-matched to
// the apple/android assets. The other transports reuse tokens above: H3 kUrGreen,
// whodis kUrPink, P2P kSeriesBlue, queued kDecoration (dark, so it cannot be
// confused with the pale H1 blue). Coral is deliberately NOT a transport color
// -- the Blocked chart next to the bar is coral.
// light: the info blue (#245785, the review's one value for chip text and H1)
inline constexpr ThemeColor kUrLightBlue{{255, 0xD6, 0xE6, 0xF4}, {255, 0x24, 0x57, 0x85}};
inline constexpr ThemeColor kUrYellow{{255, 0xE6, 0xEA, 0x23}, {255, 0x9C, 0x70, 0x00}};
// blocked packets (maroon reads as near-black against the dark background)
inline constexpr ThemeColor kUrMutedCoral{{255, 0xC8, 0x60, 0x4F}, {255, 0xA0, 0x40, 0x30}};
// idle / none status (0 network peers): amber
inline constexpr ThemeColor kUrAmber{{255, 0xF5, 0xC2, 0x42}, {255, 0x73, 0x4A, 0x00}};

// Words over a photograph or an illustration that stays dark (the sign-in
// carousel's): white on the dark theme, the brand pink on the light one, never
// the light theme's black (owner, 2026-12-07: "if there was white text and it
// is over a dark image, use pink not black"). On the light theme a dark shadow
// behind the letters makes them read (LoginCarousel.cpp kHalo*).
inline constexpr ThemeColor kOnImageText{{255, 0xFF, 0xFF, 0xFF}, {255, 0xED, 0x8F, 0xFF}};

constexpr winrt::Windows::UI::Color WithAlpha(winrt::Windows::UI::Color c, uint8_t a) {
  c.A = a;
  return c;
}
// the token at alpha `a` in both themes
constexpr ThemeColor WithAlpha(ThemeColor c, uint8_t a) {
  c.dark.A = a;
  c.light.A = a;
  return c;
}

// A brush of one color, never shared: its owner may recolor it.
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush MakeBrush(
    winrt::Windows::UI::Color c) {
  return winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(c);
}

// The token's live brush (Theme.cpp), on the UI thread. It is shared and the
// theme recolors it, so its users never recolor it. A token that is the same
// in both themes gets a brush of its own.
winrt::Microsoft::UI::Xaml::Media::SolidColorBrush MakeBrush(ThemeColor c);

inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush TextBrush() {
  return MakeBrush(kText);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush MutedBrush() {
  return MakeBrush(kTextMuted);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush FaintBrush() {
  return MakeBrush(kTextFaint);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush DecorationBrush() {
  return MakeBrush(kDecoration);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush DangerBrush() {
  return MakeBrush(kDanger);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush BorderBrush() {
  return MakeBrush(kBorder);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush CardBrush() {
  return MakeBrush(kCard);
}
// a card inside a sheet (kSheetCard)
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush SheetCardBrush() {
  return MakeBrush(kSheetCard);
}

// A data color, a country's from the sdk, as a theme color: lightened until it
// is 3:1 on the dark theme's cards on the dark one, darkened until it is 3:1
// on the light theme's surfaces on the light one (DataColors.h); a color that
// passes stays the sdk's. Read where it is drawn, as a token is.
inline ThemeColor DataColor(winrt::Windows::UI::Color sdk) {
  const datacolor::Rgb dark = datacolor::LightenedForDark(datacolor::Rgb{sdk.R, sdk.G, sdk.B});
  const datacolor::Rgb light = datacolor::DarkenedForLight(datacolor::Rgb{sdk.R, sdk.G, sdk.B});
  return ThemeColor{winrt::Windows::UI::Color{sdk.A, dark.r, dark.g, dark.b},
                    winrt::Windows::UI::Color{sdk.A, light.r, light.g, light.b}};
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush BackgroundBrush() {
  return MakeBrush(kBackground);
}
// every ContentDialog in the app: sheets sit above the page, not flush with it
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush SheetBrush() {
  return MakeBrush(kSheet);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush ProGoldBrush() {
  return MakeBrush(kProGold);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush ReferralGoldBrush() {
  return MakeBrush(kReferralGold);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush ReferralGoldLightBrush() {
  return MakeBrush(kReferralGoldLight);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush ReferralGoldInkBrush() {
  return MakeBrush(kReferralGoldInk);
}
inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush AccentBrush() {
  return MakeBrush(kAccent);
}

}  // namespace colors
}  // namespace urnw
