// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ConnectCanvas.h"

#include "ConnectorGlyph.h"  // the ur connector outline, shared with the share code
#include "ProviderDotDiameter.h"  // the one dot-size rule

#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numeric>
#include <utility>

#include "UrColors.h"
#include "UrComponents.h"  // kit::kIconFontFamily

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
// NOT `using namespace ...::Shapes`: Shapes::Ellipse collides with the Win32
// GDI function ::Ellipse(HDC, int, int, int, int) from wingdi.h, and every
// unqualified use becomes ambiguous.
namespace shapes = winrt::Microsoft::UI::Xaml::Shapes;
namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;

namespace urnw {
namespace {

// The ur globe silhouette in its own 32x32 box. It is ConnectorGlyph.h's now:
// the share code's centre glyph (EXTENDER.md K7) made this the third surface
// drawing the same outline, so the string has one home. The 256-box
// GlobeMask/GlobeConnector assets are this same path times eight.
constexpr const wchar_t* kGlobePath = glyph::kConnectorPath;

// android's connect_mask, rebuilt rather than shipped: the 32x32 square with the
// globe punched out of it (F0 = EvenOdd). Filled opaque and drawn last, this is
// the mask. `F0` and the figure syntax are the XAML path mini-language, which is
// why it goes through XamlReader below — there is no runtime Geometry.Parse.
constexpr const wchar_t* kInverseGlobeRect = L"F0 M0,0 L32,0 L32,32 L0,32 Z ";

// iOS's canvas is a fixed 256pt (ConnectButtonView.canvasWidth), and every
// metric in ConnectButton/ is written against it. Everything here is expressed
// in those units and scaled by side_/kIosCanvas, so this file diffs against the
// Swift one.
constexpr double kIosCanvas = 256.0;

// A desktop window is elastic where a phone is not. The globe tracks the host
// width between these bounds: below the floor the 12x12 provider grid stops
// resolving into distinct dots, above the ceiling it becomes a billboard.
constexpr double kMinSide = 168;
constexpr double kMaxSide = 288;
constexpr double kSidePad = 4;    // horizontal breathing room inside the host
constexpr double kBandPad = 12;   // vertical, iOS's `.padding()`

// iOS metrics, in 256-space.
constexpr double kCoreD = 48;        // the electric-blue disc
constexpr double kCoreGapD = 50;     // stroke 2, in tintedBackgroundBase
constexpr double kCoreRingD = 52;    // stroke 4, in urElectricBlue
constexpr double kPulseD = 56;       // fill urElectricBlue, scales to 1.5
constexpr double kPulseScaleTo = 1.5;
constexpr double kPulseOpacityFrom = 0.5;  // = 1.5 - 1.0
constexpr int64_t kPulseMs = 1500;
constexpr double kBlobD = 180;       // the five connected-state circles
constexpr int64_t kBlobMs = 1000;    // .easeInOut(duration: 1)
constexpr double kEquatorY = 126;    // GlobeConnector "Line 1": y=127, width 2
constexpr double kEquatorH = 2;
constexpr double kMeridianW = 103;   // "Ellipse 54": rx 51.5
constexpr double kMeridianH = 254;   // ry 127
constexpr double kConnectorStroke = 2;
constexpr double kGlyphSize = 32;    // .font(.system(size: 32))
constexpr int64_t kGlyphDelayMs = 500;
constexpr int64_t kGlyphFadeMs = 300;
// `.animation(.easeInOut(duration: 0.5), value: connectionStatus)`
constexpr int64_t kStateFadeMs = 500;

// How long the idle invitation runs before the hero goes still. iOS writes
// `.repeatForever(autoreverses: false)`; see the measurements in StartIdle for
// why a tray app cannot. Bounded in BOTH directions — hovering restarts the
// burst, it does not pin it on.
constexpr double kIdlePulseBursts = 3;

// Hard cap on live dots. A grid this large is not something the SDK produces;
// the cap exists so a malformed push cannot spawn unbounded elements.
constexpr size_t kMaxPoints = 1024;

// 10 fps * 0.15 = ~0.67s to settle. iOS's grid runs at 60fps * 0.05 = 0.33s,
// but its animation is per-point-arrival and ours is sampled off the page's
// existing chart clock; a step this size keeps the grow-in legible at 10fps
// instead of snapping in five frames.
constexpr double kPointStep = 0.15;

anim::RepeatBehavior Times(double count) {
  anim::RepeatBehavior r{};
  r.Type = anim::RepeatBehaviorType::Count;
  r.Count = count;
  return r;
}

Duration Millis(int64_t ms) {
  return Duration{std::chrono::duration_cast<TimeSpan>(std::chrono::milliseconds(ms)),
                  DurationType::TimeSpan};
}

anim::EasingFunctionBase Ease(anim::EasingMode mode) {
  anim::CubicEase e;
  e.EasingMode(mode);
  return e;
}

anim::DoubleAnimation MakeDouble(double from, double to, int64_t ms, int64_t beginMs,
                                 anim::EasingFunctionBase const& ease) {
  anim::DoubleAnimation a;
  a.From(from);
  a.To(to);
  a.Duration(Millis(ms));
  if (0 < beginMs) {
    a.BeginTime(std::chrono::duration_cast<TimeSpan>(std::chrono::milliseconds(beginMs)));
  }
  if (ease) a.EasingFunction(ease);
  return a;
}

void Add(anim::Storyboard const& sb, anim::Timeline const& animation,
         DependencyObject const& target, wchar_t const* property) {
  anim::Storyboard::SetTarget(animation, target);
  anim::Storyboard::SetTargetProperty(animation, property);
  sb.Children().Append(animation);
}

void Stop(anim::Storyboard& sb) {
  if (!sb) return;
  sb.Stop();
  sb = nullptr;
}

// Path.Data's mini-language is parsed by the XAML markup compiler, not by any
// runtime API a C++ caller can reach: there is no Geometry.Parse, and
// PathGeometry takes a figure collection rather than a string. Loading a
// one-element document through XamlReader is how LoginCarousel reaches the same
// parser at run time, and it is how the globe gets here.
shapes::Path ParsePath(std::wstring const& data) {
  const std::wstring markup =
      L"<Path xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='" + data +
      L"'/>";
  auto path = Markup::XamlReader::Load(winrt::hstring{markup}).as<shapes::Path>();
  // Fill, not Uniform: the geometry box is exactly the square the element is
  // sized to, so this is an exact 1:1 map and never letterboxes.
  path.Stretch(Stretch::Fill);
  path.HorizontalAlignment(HorizontalAlignment::Center);
  path.VerticalAlignment(VerticalAlignment::Center);
  path.IsHitTestVisible(false);
  return path;
}

shapes::Ellipse MakeEllipse() {
  shapes::Ellipse e;
  e.HorizontalAlignment(HorizontalAlignment::Center);
  e.VerticalAlignment(VerticalAlignment::Center);
  e.IsHitTestVisible(false);
  return e;
}

void SizeSquare(FrameworkElement const& e, double size) {
  e.Width(size);
  e.Height(size);
}

// iOS's tintedBackgroundBase (#1C1C1C) is exactly its page background (#101010)
// lifted 0x0C on every channel. Deriving the globe from the ground rather than
// hard-coding kCard means the silhouette reads whether the hero sits on the page
// — where this returns kCard exactly, as iOS does — or inside a card.
winrt::Windows::UI::Color Lift(winrt::Windows::UI::Color c, int by) {
  auto up = [by](uint8_t v) {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(v) + by, 0, 255));
  };
  return winrt::Windows::UI::Color{c.A, up(c.R), up(c.G), up(c.B)};
}
constexpr int kGlobeLift = 0x0C;
constexpr int kGlobeLiftHover = 0x14;

bool SameColor(winrt::Windows::UI::Color a, winrt::Windows::UI::Color b) {
  return a.A == b.A && a.R == b.R && a.G == b.G && a.B == b.B;
}

// The globe on the page: in the dark theme iOS's tintedBackgroundBase, the
// page lifted 0x0C (#1C1C1C), and 0x14 under the pointer; in the light theme
// the white connect shape (#E9EBEF; owner, 2026-12-07: "actually use a white
// connector shape"), a step lighter under the pointer.
constexpr colors::ThemeColor kGlobeOnPage{{255, 0x1C, 0x1C, 0x1C}, {255, 0xE9, 0xEB, 0xEF}};
constexpr colors::ThemeColor kGlobeOnPageHover{{255, 0x24, 0x24, 0x24}, {255, 0xF1, 0xF3, 0xF7}};
// The shape's outer edge (globeOutline_): the hairline, ink at 16% on the
// light theme, a light grey on the page (owner, 2026-12-07: "i thought you
// were putting a light gray outline around the connect shape"); under the
// pointer the 24% edge a card takes. The dark theme's stays its 12% white.
constexpr colors::ThemeColor kGlobeEdgeHover{{0x1F, 0xFF, 0xFF, 0xFF}, {0x3D, 0x10, 0x10, 0x10}};

// The connected state's circles are the real brand colors in both themes, the
// dark theme's, never the light theme's dimmed ones (owner, 2026-12-07: "only
// the cover colors should remain the undimmed brand colors"). Everything else
// on the shape takes the theme: the circle, the dots, the words.
constexpr colors::ThemeColor InShape(colors::ThemeColor brand) {
  return colors::ThemeColor{brand.dark, brand.dark};
}

// The globe's grid, light grey on the light theme (owner, 2026-12-07: "use
// light gray grid not dark"): the connector's grooves, which the dark theme
// cuts in the page's color. The provider dots under evaluation, which the dark
// theme draws in the light yellow, are a darker grey on the light theme, so
// they read on the white shape (the light theme review: #A9AEB6, 1.87:1); and
// the providers not added are that grey too (owner). A provider not added did
// not fail, so the dark theme draws it grey as well, never the failed coral
// (the dark theme review: #6B7280, 3.5:1 on the shape).
constexpr colors::ThemeColor kGridGroove{{255, 0x10, 0x10, 0x10}, {255, 0xC9, 0xCC, 0xD1}};
constexpr colors::ThemeColor kGridDot{{255, 0xEF, 0xF7, 0xBB}, {255, 0xA9, 0xAE, 0xB6}};
constexpr colors::ThemeColor kNotAddedDot{{255, 0x6B, 0x72, 0x80}, {255, 0xA9, 0xAE, 0xB6}};
// a 1 px ring around each of the connected state's circles on the light
// theme, so the pale brand colors keep their edge on the white shape (owner:
// ink at 24%); none on the dark theme
constexpr colors::ThemeColor kBlobRing{{0x00, 0x00, 0x00, 0x00}, {0x3D, 0x10, 0x10, 0x10}};

// The globe's surface over `ground`: the page's own step when the hero sits on
// the page, and otherwise the ground lifted, as iOS derives it.
winrt::Windows::UI::Color GlobeBase(winrt::Windows::UI::Color ground, bool hovered) {
  if (SameColor(ground, colors::kBackground)) return hovered ? kGlobeOnPageHover : kGlobeOnPage;
  return Lift(ground, hovered ? kGlobeLiftHover : kGlobeLift);
}

}  // namespace

// ---------------------------------------------------------------------------

ConnectCanvas::ConnectCanvas(Grid const& host) {
  BuildVisuals(host);
  themeChanged_ = theme::Subscribe([this] { ApplyTheme(); });
}

ConnectCanvas::~ConnectCanvas() { StopAll(); }

bool ConnectCanvas::AnimationsEnabled() const {
  // "Show animations in Windows" off means the user wants motion gone, not
  // reduced. Every repeating storyboard honours it.
  try {
    return winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
  } catch (...) {
    return true;
  }
}

void ConnectCanvas::BuildVisuals(Grid const& host) {
  host_ = host;

  // ---- the globe container -------------------------------------------------
  // android's `Modifier.size(256.dp).clipToBounds()`. The rect clip is the half
  // of the mask that WinUI gives directly, and it is what lets the connected
  // circles start a whole canvas-width off-centre without leaking.
  globe_ = Grid();
  globe_.HorizontalAlignment(HorizontalAlignment::Center);
  globe_.VerticalAlignment(VerticalAlignment::Center);
  globe_.IsHitTestVisible(false);
  globeClip_ = RectangleGeometry();
  globe_.Clip(globeClip_);
  globeScale_ = ScaleTransform();
  globeScale_.ScaleX(1);
  globeScale_.ScaleY(1);
  globe_.RenderTransformOrigin(Point{0.5f, 0.5f});
  globe_.RenderTransform(globeScale_);
  host_.Children().Append(globe_);

  // iOS: `.background(themeManager.currentTheme.tintedBackgroundBase)` under the
  // whole ZStack, which the globe mask then cuts to shape.
  globeFill_ = ParsePath(kGlobePath);
  globeFill_.Fill(colors::CardBrush());
  globe_.Children().Append(globeFill_);

  // ---- GlobeConnector + the provider grid ---------------------------------
  // One layer, because iOS mounts them as one view and cross-fades that view.
  gridLayer_ = Grid();
  gridLayer_.IsHitTestVisible(false);
  gridLayer_.Opacity(0);
  gridLayer_.Visibility(Visibility::Collapsed);
  globe_.Children().Append(gridLayer_);

  connectorBg_ = ParsePath(kGlobePath);
  connectorBg_.Fill(colors::MakeBrush(colors::kWash));  // fill-opacity 0.04
  gridLayer_.Children().Append(connectorBg_);

  // The two connector lines are drawn in the PAGE colour, not a light one: in
  // GlobeConnector.svg they are stroke="#101010" over the 4% white wash, so they
  // read as grooves cut out of the globe rather than as lines laid on it.
  equator_ = shapes::Rectangle();
  equator_.Fill(colors::MakeBrush(kGridGroove));
  equator_.HorizontalAlignment(HorizontalAlignment::Stretch);
  equator_.VerticalAlignment(VerticalAlignment::Top);
  equator_.IsHitTestVisible(false);
  gridLayer_.Children().Append(equator_);

  meridian_ = MakeEllipse();
  meridian_.Stroke(colors::MakeBrush(kGridGroove));
  gridLayer_.Children().Append(meridian_);

  pointCanvas_ = Canvas();
  pointCanvas_.HorizontalAlignment(HorizontalAlignment::Center);
  pointCanvas_.VerticalAlignment(VerticalAlignment::Center);
  pointCanvas_.IsHitTestVisible(false);
  gridLayer_.Children().Append(pointCanvas_);

  // ---- the connected state -------------------------------------------------
  // ConnectCanvasConnectedStateView: five 180pt circles, OPAQUE, that slide in
  // from off-canvas and occlude one another. Above the grid, exactly as iOS
  // stacks them (globe -> dots -> circles).
  blobLayer_ = Grid();
  blobLayer_.IsHitTestVisible(false);
  globe_.Children().Append(blobLayer_);
  for (int i = 0; i < 5; ++i) {
    Blob blob;
    blob.shape = MakeEllipse();
    // its own brush: ShuffleBlobs, below, colors it, so it is never a token's
    // live one
    blob.fill = SolidColorBrush();
    blob.shape.Fill(blob.fill);
    blob.shape.Stroke(colors::MakeBrush(kBlobRing));
    blob.shape.StrokeThickness(1);
    blob.shift = TranslateTransform();
    blob.shape.RenderTransform(blob.shift);
    blob.shape.Visibility(Visibility::Collapsed);
    blobLayer_.Children().Append(blob.shape);
    blobs_.push_back(blob);
  }
  ShuffleBlobs();

  // ---- the disconnected state ---------------------------------------------
  idleLayer_ = Grid();
  idleLayer_.IsHitTestVisible(false);
  globe_.Children().Append(idleLayer_);

  // Static orbital structure + halo, all hairlines, all hit-test-invisible,
  // all behind the core stack. The orbits speak the pulse's sonar language
  // while it rests (bounded-burst discipline is unchanged: these are STATIC,
  // they add zero animation); the halo keeps the brand blue readable at
  // tray-app glance distance without recoloring iOS's 48/50/52 core stack.
  // They live in idleLayer_, so Fade(idleLayer_, ...) shows them only in
  // Disconnected and hides them in every other state, for free.
  orbit1_ = MakeEllipse();
  orbit1_.Fill(nullptr);
  orbit1_.Stroke(colors::MakeBrush(colors::kSkeleton));  // white@8%
  idleLayer_.Children().Append(orbit1_);

  orbit2_ = MakeEllipse();
  orbit2_.Fill(nullptr);
  orbit2_.Stroke(colors::MakeBrush(colors::kSkeleton));  // white@8%
  idleLayer_.Children().Append(orbit2_);

  coreHalo_ = MakeEllipse();
  coreHalo_.Fill(nullptr);
  coreHalo_.Stroke(colors::MakeBrush(colors::WithAlpha(colors::kConnectCore, 0x59)));  // ~35%
  idleLayer_.Children().Append(coreHalo_);

  pulse_ = MakeEllipse();
  pulse_.Fill(colors::MakeBrush(colors::kConnectCore));
  pulseScale_ = ScaleTransform();
  pulseScale_.ScaleX(1);
  pulseScale_.ScaleY(1);
  pulse_.RenderTransformOrigin(Point{0.5f, 0.5f});
  pulse_.RenderTransform(pulseScale_);
  pulse_.Opacity(0);
  idleLayer_.Children().Append(pulse_);

  // 52pt blue ring, then a 50pt ring in the base colour, then the 48pt disc:
  // the middle one is what puts a hairline of background between the disc and
  // its ring. Three elements because iOS draws three.
  coreRing_ = MakeEllipse();
  coreRing_.Stroke(colors::MakeBrush(colors::kConnectCore));
  idleLayer_.Children().Append(coreRing_);

  coreGap_ = MakeEllipse();
  coreGap_.Stroke(colors::CardBrush());
  idleLayer_.Children().Append(coreGap_);

  core_ = MakeEllipse();
  core_.Fill(colors::MakeBrush(colors::kConnectCore));
  idleLayer_.Children().Append(core_);

  // ---- error / processing --------------------------------------------------
  // Both are a single faint glyph on the bare globe: on iOS these two states
  // REPLACE the canvas rather than overlaying it, so nothing else is drawn.
  glyph_ = FontIcon();
  glyph_.FontFamily(FontFamily(kit::kIconFontFamily));
  glyph_.Glyph(L"\uE7BA");  // Segoe Fluent "Warning" (escaped: private-use area)
  glyph_.Foreground(colors::FaintBrush());
  glyph_.HorizontalAlignment(HorizontalAlignment::Center);
  glyph_.VerticalAlignment(VerticalAlignment::Center);
  glyph_.IsHitTestVisible(false);
  glyph_.Opacity(0);
  glyph_.Visibility(Visibility::Collapsed);
  globe_.Children().Append(glyph_);

  // ---- the mask, last ------------------------------------------------------
  mask_ = ParsePath(std::wstring(kInverseGlobeRect) + kGlobePath);
  mask_.Fill(colors::BackgroundBrush());
  globe_.Children().Append(mask_);

  // ---- the rim, AFTER the mask ---------------------------------------------
  // A stroke on globeFill_ would lose its outer half to the mask; drawn after
  // it, the hairline sits exactly on the silhouette boundary in every state.
  globeOutline_ = ParsePath(kGlobePath);
  globeOutline_.Fill(nullptr);
  globeOutline_.Stroke(colors::BorderBrush());
  globeOutline_.StrokeThickness(1);  // 1 physical px, unscaled (focusRing_'s rule)
  globeOutline_.IsHitTestVisible(false);
  globe_.Children().Append(globeOutline_);

  // ---- keyboard focus, OUTSIDE the mask ------------------------------------
  focusRing_ = ParsePath(kGlobePath);
  focusRing_.Fill(nullptr);
  // the app's focus ring (colors::kFocusRing), 2 px with a 2 px gap
  focusRing_.Stroke(colors::MakeBrush(colors::kFocusRing));
  focusRing_.StrokeThickness(2);
  focusRing_.Visibility(Visibility::Collapsed);
  host_.Children().Append(focusRing_);

  host_.SizeChanged([this](IInspectable const&, SizeChangedEventArgs const& args) {
    // width only: Layout() writes the host's Height, and reacting to that would
    // recurse. Height is derived from width, so this converges in one pass.
    if (std::abs(args.NewSize().Width - width_) < 0.5) return;
    width_ = args.NewSize().Width;
    Layout();
  });

  ApplyStateVisuals();
}

// ---- the ground -----------------------------------------------------------

winrt::Windows::UI::Color ConnectCanvas::ResolveGround() const {
  // Walk out until something opaque is painting behind us. The hero Button
  // itself is deliberately transparent (its chrome is suppressed in the
  // markup), so alpha is the test, not the first Background we meet.
  DependencyObject node = host_;
  for (int depth = 0; depth < 16 && node; ++depth) {
    node = VisualTreeHelper::GetParent(node);
    if (!node) break;
    Brush background{nullptr};
    if (auto panel = node.try_as<Panel>()) {
      background = panel.Background();
    } else if (auto border = node.try_as<Border>()) {
      background = border.Background();
    } else if (auto control = node.try_as<Control>()) {
      background = control.Background();
    }
    if (!background) continue;
    if (auto solid = background.try_as<SolidColorBrush>()) {
      const auto color = solid.Color();
      if (color.A == 255) return color;
    }
  }
  // Nothing opaque found (the hero is not parented yet, or the page paints
  // through to the window): the app background is what the window is cleared to.
  return colors::kBackground;
}

void ConnectCanvas::ApplyGround() {
  const auto ground = ResolveGround();
  if (SameColor(ground, ground_)) return;
  ground_ = ground;
  // The overlay must vanish into whatever is behind the hero. This is the one
  // line to change if the hero is ever moved onto a surface this walk cannot
  // see — a gradient, or an image.
  mask_.Fill(colors::MakeBrush(ground));
  const auto base = GlobeBase(ground, hovered_);
  globeFill_.Fill(colors::MakeBrush(base));
  // iOS strokes the 50pt gap ring in tintedBackgroundBase, i.e. in the globe's
  // own base colour, so it reads as a slot cut between the disc and its ring.
  coreGap_.Stroke(colors::MakeBrush(base));
}

void ConnectCanvas::ApplyTheme() {
  // the ground, read again off the tree, whose brushes have taken the theme
  ground_ = winrt::Windows::UI::Color{0, 0, 0, 0};
  ApplyGround();
  // the provider dots and their rings, at the blend they are at
  for (auto& entry : points_) ApplyPoint(entry.second);
  // the connected circles keep their shuffled colors, in this theme's values
  for (auto& blob : blobs_) blob.fill.Color(blob.color);
}

// ---- layout ---------------------------------------------------------------

void ConnectCanvas::Layout() {
  if (width_ <= 0) return;
  ApplyGround();
  side_ = std::clamp(width_ - kSidePad * 2, kMinSide, kMaxSide);
  const double s = side_ / kIosCanvas;

  // The band height is derived from the globe, not the other way round: the host
  // is stretched horizontally by its parent, so width is the driven dimension
  // and height is ours to set.
  const double bandHeight = side_ + kBandPad * 2;
  // An unset FrameworkElement.Height is NaN, and EVERY comparison against NaN is
  // false — so a plain `abs(current - target) > 0.5` guard silently never fires
  // on the first pass, and the band then auto-sizes to its tallest child.
  const double currentHeight = host_.Height();
  if (std::isnan(currentHeight) || std::abs(currentHeight - bandHeight) > 0.5) {
    host_.Height(bandHeight);
  }

  SizeSquare(globe_, side_);
  globeClip_.Rect(Rect{0, 0, static_cast<float>(side_), static_cast<float>(side_)});
  SizeSquare(globeFill_, side_);
  SizeSquare(connectorBg_, side_);
  SizeSquare(mask_, side_);
  SizeSquare(globeOutline_, side_);

  equator_.Height(kEquatorH * s);
  equator_.Margin(Thickness{0, kEquatorY * s, 0, 0});
  meridian_.Width(kMeridianW * s);
  meridian_.Height(kMeridianH * s);
  meridian_.StrokeThickness(kConnectorStroke * s);

  SizeSquare(pointCanvas_, side_);

  const double blobD = kBlobD * s;
  for (auto& blob : blobs_) {
    SizeSquare(blob.shape, blobD);
    blob.shift.X((blobsIn_ ? blob.fx : blob.ix) * side_);
    blob.shift.Y((blobsIn_ ? blob.fy : blob.iy) * side_);
  }

  SizeSquare(pulse_, kPulseD * s);
  SizeSquare(orbit1_, 128 * s);
  orbit1_.StrokeThickness(1);
  SizeSquare(orbit2_, 192 * s);
  orbit2_.StrokeThickness(1);
  SizeSquare(coreHalo_, 64 * s);
  coreHalo_.StrokeThickness(1);
  SizeSquare(coreRing_, kCoreRingD * s);
  coreRing_.StrokeThickness(4 * s);
  SizeSquare(coreGap_, kCoreGapD * s);
  coreGap_.StrokeThickness(2 * s);
  SizeSquare(core_, kCoreD * s);

  glyph_.FontSize(kGlyphSize * s);

  // the 2 px stroke centred 3 px out: a 2 px gap off the shape
  SizeSquare(focusRing_, side_ + 6);
  focusRing_.StrokeThickness(2);

  cols_ = 0 < gridWidth_ ? static_cast<int32_t>(gridWidth_) : 0;
  if (0 < gridHeight_ && cols_ < static_cast<int32_t>(gridHeight_)) {
    // iOS scales by gridWidth alone; taking the larger of the two means a
    // non-square grid still lands entirely inside the globe rather than running
    // off the bottom of it.
    cols_ = static_cast<int32_t>(gridHeight_);
  }
  cell_ = 0 < cols_ ? side_ / cols_ : 0;

  LayoutPoints();
}

double ConnectCanvas::PointDiameterFor(int64_t gridWidth, int64_t gridHeight) const {
  // the pure form of the cols_/cell_ computation in Layout(), with the iOS
  // canvas standing in for a side that has not been measured yet
  return ProviderDotDiameter(side_, gridWidth, gridHeight);
}

void ConnectCanvas::LayoutPoints() {
  if (cell_ <= 0) return;
  for (auto& entry : points_) {
    GridDot& p = entry.second;
    // ConnectCanvasConnectingStateView: centre = x * maxPointSize +
    // maxPointSize/2, and the dot's diameter IS maxPointSize, so neighbouring
    // dots touch. Nothing is culled at the rim — the mask does that now.
    const double cx = p.x * cell_ + cell_ / 2;
    const double cy = p.y * cell_ + cell_ / 2;
    // EXTENDER.md K2: with extenders the filled dot shrinks inward so the
    // OUTERMOST ring's outer edge lands on the cell edge, which is why a
    // ringed provider has exactly the same footprint as a bare one and never
    // grows into its neighbour. With no extenders this is cell_ and the dot is
    // drawn exactly as it always was.
    const ExtenderRingLayout ringLayout = ExtenderRingsFor(cell_, p.marks);
    const double dotDiameter = p.marks.empty() ? cell_ : ringLayout.dotDiameter;
    SizeSquare(p.dot, dotDiameter);
    Canvas::SetLeft(p.dot, cx - dotDiameter / 2);
    Canvas::SetTop(p.dot, cy - dotDiameter / 2);
    for (size_t i = 0; i < p.rings.size() && i < ringLayout.rings.size(); ++i) {
      const ExtenderRing& spec = ringLayout.rings[i];
      DotRing& ring = p.rings[i];
      SizeSquare(ring.shape, spec.diameter);
      ring.shape.StrokeThickness(spec.stroke);
      Canvas::SetLeft(ring.shape, cx - spec.diameter / 2);
      Canvas::SetTop(ring.shape, cy - spec.diameter / 2);
    }
    ApplyPoint(p);
  }
}

// The rings a point wears, rebuilt only when its extender set actually
// changed. Sizing is Layout's job (the cell is not known here); this owns how
// many shapes exist and what colour each carries.
void ConnectCanvas::RebuildRings(GridDot& p) {
  for (DotRing& ring : p.rings) {
    uint32_t index = 0;
    if (pointCanvas_.Children().IndexOf(ring.shape, index)) {
      pointCanvas_.Children().RemoveAt(index);
    }
  }
  p.rings.clear();
  if (p.marks.empty()) return;

  // cell_ may be 0 before the first layout, and a zero cell answers "no rings"
  // for a point that has extenders. Only the ring COUNT, the dash and the
  // colours are read here and none of the three depends on the cell, so a
  // nominal positive one stands in; LayoutPoints does every measurement.
  constexpr double kNominalCell = 64.0;
  const ExtenderRingLayout layout =
      ExtenderRingsFor(0 < cell_ ? cell_ : kNominalCell, p.marks);
  for (const ExtenderRing& spec : layout.rings) {
    DotRing ring;
    ring.shape = shapes::Ellipse();
    ring.shape.IsHitTestVisible(false);
    ring.shape.Fill(Brush{nullptr});  // hollow: the dot inside it is the fill
    // K3: the SDK computed the colour; every app draws the value as given. An
    // address the SDK sent no colour for is drawn muted rather than in a hue
    // this app invented, which would be a different extender's colour to a
    // user comparing two machines.
    ring.color = spec.hasColor ? colors::ThemeColor{winrt::Windows::UI::Color{
                                     255, spec.color.r, spec.color.g, spec.color.b}}
                               : colors::kTextMuted;
    ring.brush = SolidColorBrush(ring.color);
    ring.shape.Stroke(ring.brush);
    ring.shape.StrokeThickness(spec.stroke);
    if (spec.dashed) {
      DoubleCollection dashes;
      dashes.Append(kExtenderRingDashOn);
      dashes.Append(kExtenderRingDashOff);
      ring.shape.StrokeDashArray(dashes);
      ring.shape.StrokeDashCap(PenLineCap::Round);
    }
    ring.scale = ScaleTransform();
    ring.scale.ScaleX(0);
    ring.scale.ScaleY(0);
    ring.shape.RenderTransformOrigin(Point{0.5f, 0.5f});
    ring.shape.RenderTransform(ring.scale);
    pointCanvas_.Children().Append(ring.shape);
    p.rings.push_back(std::move(ring));
  }
}

void ConnectCanvas::RemoveDot(GridDot& p) {
  uint32_t index = 0;
  if (p.dot && pointCanvas_.Children().IndexOf(p.dot, index)) {
    pointCanvas_.Children().RemoveAt(index);
  }
  for (DotRing& ring : p.rings) {
    if (pointCanvas_.Children().IndexOf(ring.shape, index)) {
      pointCanvas_.Children().RemoveAt(index);
    }
  }
  p.rings.clear();
}

// ---- grid feed ------------------------------------------------------------

ConnectCanvas::PointState ConnectCanvas::ParsePointState(std::string const& value) {
  if (value == "Added") return PointState::Added;
  if (value == "InEvaluation") return PointState::InEvaluation;
  if (value == "EvaluationFailed") return PointState::EvaluationFailed;
  if (value == "NotAdded") return PointState::NotAdded;
  if (value == "Removed") return PointState::Removed;
  // an unrecognised state is a provider the SDK has not accepted; it must not
  // render as one that it has
  return PointState::InEvaluation;
}

winrt::Windows::UI::Color ConnectCanvas::ColorForPointState(PointState state) {
  // ConnectCanvasConnectingStateViewModel.colorForState, but one state, one
  // color (DESIGNSTYLE.md): a provider not added did not fail, so it is grey
  // in both themes where the failed one is coral.
  switch (state) {
    // urLightYellow #EFF7BB on the dark theme; the light theme's grid grey
    case PointState::InEvaluation: return kGridDot;
    case PointState::EvaluationFailed: return colors::kUrCoral;
    // grey in both themes (owner; the dark theme review)
    case PointState::NotAdded: return kNotAddedDot;
    // the connected status dot's green (UrColors.h kProviderGreen)
    case PointState::Added: return colors::kProviderGreen;
    // .urBlack.opacity(0) — the RGB matters, because the blend runs through
    // it: the page's, so the light theme's blends through its light page
    case PointState::Removed: return colors::WithAlpha(colors::kBackground, 0);
  }
  return kGridDot;
}

winrt::Windows::UI::Color ConnectCanvas::Blend(winrt::Windows::UI::Color from,
                                               winrt::Windows::UI::Color to, double t) {
  auto mix = [t](uint8_t a, uint8_t b) {
    return static_cast<uint8_t>(
        std::lround(static_cast<double>(a) + (static_cast<double>(b) - a) * t));
  };
  return winrt::Windows::UI::Color{mix(from.A, to.A), mix(from.R, to.R), mix(from.G, to.G),
                                   mix(from.B, to.B)};
}

void ConnectCanvas::SetGrid(std::vector<urnet::ProviderGridPoint> const& incoming,
                            int64_t width, int64_t height) {
  // iOS freezes the grid the moment the connection lands: the connecting view
  // stays mounted as the background layer under the connected circles, but stops
  // taking updates ("if isConnecting"). The dots are almost entirely occluded by
  // then, and freezing is also what lets the connected state settle to no work
  // at all on a machine that leaves the window open all day.
  if (state_ != State::Connecting) return;

  const bool shapeChanged = gridWidth_ != width || gridHeight_ != height;
  gridWidth_ = width;
  gridHeight_ = height;

  for (auto& entry : points_) entry.second.seen = false;

  for (auto const& point : incoming) {
    // a point with no client id is still a cell; key it by position so it is
    // diffed as one point rather than churning in and out every push
    const std::string key = point.ClientId && !point.ClientId->empty()
                                ? *point.ClientId
                                : std::to_string(point.X) + "," + std::to_string(point.Y);
    const PointState state = ParsePointState(point.State);
    // K1: the extenders carrying THIS CLIENT's live transports to that exit,
    // never extenders the provider itself may use. Usually none; one or two
    // when the route goes through one, briefly more during a migration.
    std::vector<ExtenderMark> marks =
        PairExtenderMarks(point.ExtenderIps, point.ExtenderColorHexes);
    auto it = points_.find(key);
    if (it == points_.end()) {
      if (kMaxPoints <= points_.size()) continue;
      GridDot p;
      p.dot = shapes::Ellipse();
      p.dot.IsHitTestVisible(false);
      p.brush = SolidColorBrush(ColorForPointState(state));
      p.dot.Fill(p.brush);
      p.scale = ScaleTransform();
      p.scale.ScaleX(0);
      p.scale.ScaleY(0);
      p.dot.RenderTransformOrigin(Point{0.5f, 0.5f});
      p.dot.RenderTransform(p.scale);
      p.x = point.X;
      p.y = point.Y;
      p.state = state;
      p.previous = state;
      p.colorProgress = 1;
      p.sizeProgress = 0;  // grow in
      p.seen = true;
      p.marks = std::move(marks);
      pointCanvas_.Children().Append(p.dot);
      auto inserted = points_.emplace(key, std::move(p));
      RebuildRings(inserted.first->second);
    } else {
      GridDot& p = it->second;
      p.seen = true;
      p.x = point.X;
      p.y = point.Y;
      if (p.state != state) {
        p.previous = p.state;
        p.state = state;
        p.colorProgress = 0;
      }
      // A migration swaps one extender for another without the provider ever
      // leaving the grid, so the ring set has to follow the push rather than
      // only the first sighting.
      if (p.marks != marks) {
        p.marks = std::move(marks);
        RebuildRings(p);
      }
    }
  }

  // points the SDK stopped reporting fade out through the Removed state rather
  // than disappearing between frames
  for (auto& entry : points_) {
    GridDot& p = entry.second;
    if (p.seen || p.state == PointState::Removed) continue;
    p.previous = p.state;
    p.state = PointState::Removed;
    p.colorProgress = 0;
  }

  if (shapeChanged) {
    Layout();
  } else {
    LayoutPoints();
  }

  animating_ = false;
  for (auto const& entry : points_) animating_ = animating_ || entry.second.Animating();
}

void ConnectCanvas::ApplyPoint(GridDot& p) {
  if (!p.brush || !p.scale) return;
  const auto target = ColorForPointState(p.state);
  const auto current = p.colorProgress < 1
                           ? Blend(ColorForPointState(p.previous), target, p.colorProgress)
                           : target;
  p.brush.Color(current);
  // the view model's own easeInOut, applied to the grow-in
  const double t = p.sizeProgress;
  const double eased = t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
  p.scale.ScaleX(eased);
  p.scale.ScaleY(eased);
  // The rings animate WITH the dot (K2), so they take the same eased scale and
  // the dot's alpha. The alpha is what makes a Removed provider's rings leave
  // with it: ColorForPointState(Removed) is the ground colour at alpha 0, and
  // a ring that kept its own opaque brush would hang in the air after the dot
  // it belonged to had gone.
  for (DotRing& ring : p.rings) {
    if (!ring.scale || !ring.brush) continue;
    ring.scale.ScaleX(eased);
    ring.scale.ScaleY(eased);
    const winrt::Windows::UI::Color ink = ring.color;
    ring.brush.Color(winrt::Windows::UI::Color{current.A, ink.R, ink.G, ink.B});
  }
}

void ConnectCanvas::Tick() {
  // TransferChart's rule: the per-frame path costs nothing unless something is
  // genuinely moving. Everything that repeats is a storyboard, not this.
  if (!animating_) return;

  bool stillAnimating = false;
  std::vector<std::string> settled;
  for (auto& entry : points_) {
    GridDot& p = entry.second;
    if (p.colorProgress < 1) p.colorProgress = (std::min)(1.0, p.colorProgress + kPointStep);
    if (p.sizeProgress < 1) p.sizeProgress = (std::min)(1.0, p.sizeProgress + kPointStep);
    ApplyPoint(p);
    if (p.state == PointState::Removed && !p.Animating()) {
      settled.push_back(entry.first);
      continue;
    }
    stillAnimating = stillAnimating || p.Animating();
  }
  for (auto const& id : settled) {
    auto it = points_.find(id);
    if (it == points_.end()) continue;
    RemoveDot(it->second);
    points_.erase(it);
  }
  animating_ = stillAnimating;
}

void ConnectCanvas::ClearPoints() {
  pointCanvas_.Children().Clear();
  points_.clear();
  animating_ = false;
}

// ---- state ----------------------------------------------------------------

void ConnectCanvas::SetState(State state) {
  if (state_ == state) return;
  const bool wasLive = state_ == State::Connecting || state_ == State::Connected;
  state_ = state;
  const bool live = state_ == State::Connecting || state_ == State::Connected;
  // iOS unmounts the connecting view whenever the connection is neither in
  // flight nor up, which drops its whole animated-point map — so the next
  // connect grows the grid in from nothing instead of resuming a stale one.
  if (wasLive && !live) ClearPoints();
  ApplyStateVisuals();
}

void ConnectCanvas::Fade(UIElement const& element, double to, int64_t ms) {
  const bool show = 0 < to;
  if (show) element.Visibility(Visibility::Visible);
  if (!AnimationsEnabled() || !presentationActive_) {
    element.Opacity(to);
    // Collapsed, not merely Opacity 0: a zero-opacity element is still walked
    // and still composited. Measured on this hero, that difference was worth
    // several points of a core.
    if (!show) element.Visibility(Visibility::Collapsed);
    return;
  }
  if (std::abs(element.Opacity() - to) < 0.01) {
    if (!show) element.Visibility(Visibility::Collapsed);
    return;
  }
  anim::Storyboard sb;
  Add(sb, MakeDouble(element.Opacity(), to, ms, 0, Ease(anim::EasingMode::EaseInOut)), element,
      L"Opacity");
  if (!show) {
    sb.Completed([element](auto const&, auto const&) {
      if (element.Opacity() <= 0.01) element.Visibility(Visibility::Collapsed);
    });
  }
  sb.Begin();
}

void ConnectCanvas::ShuffleBlobs() {
  // ConnectCanvasConnectedStateView: five colours and five (initial, final)
  // offset pairs, both shuffled, so the overlaps differ on every connect. The
  // offsets are in canvas widths, which is how the Swift writes them
  // (canvasWidth / 3.5 and so on).
  // the real brand colors on both themes (InShape)
  std::array<colors::ThemeColor, 5> palette = {
      InShape(colors::kUrCoral),
      InShape(colors::kUrGreen),
      // urLightBlue (#D6E6F4). This used to be a blend of two other tokens
      // (#D9E1F8) because the palette had no entry for it; the transport bar
      // needed the real token (H1's color), so the blob uses it too.
      InShape(colors::kUrLightBlue),
      InShape(colors::kAccent),  // urLightYellow
      InShape(colors::kUrPink),  // .accent (#ED8FFF)
  };
  std::array<std::pair<double, double>, 5> initials = {
      std::pair{-1.0, -1.0}, std::pair{1.0, -1.0}, std::pair{-1.0, 1.0}, std::pair{1.0, 1.0},
      std::pair{1.0, 0.0}};
  std::array<std::pair<double, double>, 5> finals = {
      std::pair{-1.0 / 3.5, -1.0 / 4}, std::pair{1.0 / 4, -1.0 / 3},
      std::pair{-1.0 / 3, 1.0 / 4},    std::pair{1.0 / 5, 1.0 / 2.5},
      std::pair{1.0 / 4, 0.0}};

  std::array<int, 5> order = {0, 1, 2, 3, 4};
  std::shuffle(palette.begin(), palette.end(), rng_);
  std::shuffle(order.begin(), order.end(), rng_);
  for (size_t i = 0; i < blobs_.size() && i < order.size(); ++i) {
    blobs_[i].color = palette[i];
    blobs_[i].fill.Color(palette[i]);
    blobs_[i].ix = initials[order[i]].first;
    blobs_[i].iy = initials[order[i]].second;
    blobs_[i].fx = finals[order[i]].first;
    blobs_[i].fy = finals[order[i]].second;
  }
}

void ConnectCanvas::RunBlobs(bool in) {
  const bool wasIn = blobsIn_;
  blobsIn_ = in;
  Stop(blobSb_);
  if (side_ <= 0) return;
  // A fresh pairing on every connect, as iOS reshuffles in onChange(of:isActive)
  if (in && !wasIn) ShuffleBlobs();

  auto settle = [&] {
    for (auto& blob : blobs_) {
      blob.shift.X((in ? blob.fx : blob.ix) * side_);
      blob.shift.Y((in ? blob.fy : blob.iy) * side_);
      // The circles are opaque and never fade on iOS — off-canvas is how they
      // hide. Collapsing them there as well is ours: five sprites parked outside
      // the clip still cost a walk on every frame the window presents.
      blob.shape.Visibility(in ? Visibility::Visible : Visibility::Collapsed);
    }
  };
  if (wasIn == in || !AnimationsEnabled() || !presentationActive_) {
    settle();
    return;
  }
  for (auto& blob : blobs_) blob.shape.Visibility(Visibility::Visible);

  anim::Storyboard sb;
  const auto ease = Ease(anim::EasingMode::EaseInOut);
  for (auto& blob : blobs_) {
    const double fromX = (in ? blob.ix : blob.fx) * side_;
    const double toX = (in ? blob.fx : blob.ix) * side_;
    const double fromY = (in ? blob.iy : blob.fy) * side_;
    const double toY = (in ? blob.fy : blob.iy) * side_;
    Add(sb, MakeDouble(fromX, toX, kBlobMs, 0, ease), blob.shift, L"X");
    Add(sb, MakeDouble(fromY, toY, kBlobMs, 0, ease), blob.shift, L"Y");
  }
  if (!in) {
    sb.Completed([this](auto const&, auto const&) {
      if (blobsIn_) return;
      for (auto& blob : blobs_) blob.shape.Visibility(Visibility::Collapsed);
    });
  }
  blobSb_ = sb;
  sb.Begin();
}

void ConnectCanvas::ApplyStateVisuals() {
  const bool connecting = state_ == State::Connecting;
  const bool connected = state_ == State::Connected;
  const bool disconnected = state_ == State::Disconnected;
  const bool blocked = state_ == State::Error || state_ == State::Processing;

  // ConnectButtonView's branches, in its order. Error and Processing are not an
  // overlay on the canvas: they REPLACE it, so nothing else is drawn under them.
  Fade(idleLayer_, disconnected ? 1.0 : 0.0, kStateFadeMs);
  Fade(gridLayer_, (connecting || connected) ? 1.0 : 0.0, kStateFadeMs);

  RunBlobs(connected);

  if (blocked) {
    glyph_.Glyph(state_ == State::Error ? L"\uE7BA"     // Warning
                                        : L"\uE823");   // Recent (the waiting dial)
    glyph_.Visibility(Visibility::Visible);
    glyph_.Opacity(0);
    // iOS delays both glyphs 500ms and then fades them in, so a transient
    // balance blip never flashes a warning at anyone
    if (AnimationsEnabled() && presentationActive_) {
      anim::Storyboard sb;
      Add(sb, MakeDouble(0, 1, kGlyphFadeMs, kGlyphDelayMs, Ease(anim::EasingMode::EaseInOut)),
          glyph_, L"Opacity");
      sb.Begin();
    } else {
      glyph_.Opacity(1);
    }
  } else {
    glyph_.Opacity(0);
    glyph_.Visibility(Visibility::Collapsed);
  }

  StopAll();
  StartIdle();
}

void ConnectCanvas::StopAll() {
  Stop(pulseSb_);
  if (pulse_) pulse_.Opacity(0);
}

void ConnectCanvas::StartIdle() {
  // A hidden window animates nothing: this is a tray app and the common case is
  // that nobody is looking at it.
  if (!presentationActive_ || !AnimationsEnabled()) {
    if (pulse_) pulse_.Opacity(0);
    return;
  }
  if (state_ != State::Disconnected) return;

  // ConnectCanvasDisconnectedStateView: a 56pt disc that scales to 1.5 while its
  // opacity runs 1.5 - scale, easeOut over 1.5s, `.repeatForever`.
  //
  // NOT repeatForever here. A running storyboard keeps the XAML island
  // presenting every frame whatever it animates, and that cost is flat. Measured
  // by interleaving both conditions inside ONE process (absolute percentages on
  // this box swing several points between runs, so only a paired A/B is worth
  // anything): pointer parked off the hero against the pointer re-entering it
  // every 3s, which restarts this burst and keeps it running for the sample —
  //     settled ....... 0.42% / 0.62% of one core
  //     animating ..... +0.8 to +3.3 points on top
  // A phone screen sleeps; a tray app's window does not, so the invitation is
  // bounded: three cycles when the page is shown, and three more whenever the
  // pointer arrives over the hero — which is exactly when a desktop user is
  // deciding whether this thing is clickable. In between, the hero is still, and
  // still is fine: it is a lit globe, not an empty screen.
  const auto easeOut = Ease(anim::EasingMode::EaseOut);
  anim::Storyboard sb;
  auto repeating = [&](double from, double to) {
    auto a = MakeDouble(from, to, kPulseMs, 0, easeOut);
    a.RepeatBehavior(Times(kIdlePulseBursts));
    return a;
  };
  Add(sb, repeating(1.0, kPulseScaleTo), pulseScale_, L"ScaleX");
  Add(sb, repeating(1.0, kPulseScaleTo), pulseScale_, L"ScaleY");
  Add(sb, repeating(kPulseOpacityFrom, 0.0), pulse_, L"Opacity");
  pulseSb_ = sb;
  sb.Begin();
}

void ConnectCanvas::SetPresentationActive(bool active) {
  if (presentationActive_ == active) return;
  presentationActive_ = active;
  if (!active) {
    StopAll();
    Stop(blobSb_);
    return;
  }
  if (blobsIn_) {
    // re-shown while connected: settle the circles where they belong rather than
    // replaying the entrance every time the window comes back from the tray
    for (auto& blob : blobs_) {
      blob.shift.X(blob.fx * side_);
      blob.shift.Y(blob.fy * side_);
      blob.shape.Visibility(Visibility::Visible);
    }
  }
  StartIdle();
}

void ConnectCanvas::SetHovered(bool hovered) {
  if (hovered_ == hovered) return;
  hovered_ = hovered;
  // Neither phone client has a pointer, so this affordance is ours. It stays
  // inside the shape language: the globe warms one card step and lifts, rather
  // than growing chrome iOS does not have.
  globeFill_.Fill(colors::MakeBrush(GlobeBase(ground_, hovered)));
  // and its edge: the hairline at rest, the 24% edge under the pointer
  globeOutline_.Stroke(colors::MakeBrush(hovered ? kGlobeEdgeHover : colors::kBorder));
  // Replay the bounded idle burst on ARRIVAL only. Leaving is not a reason to
  // start one more round nobody asked for.
  StopAll();
  if (hovered) StartIdle();
  const double target = hovered ? 1.03 : 1.0;
  if (!AnimationsEnabled()) {
    globeScale_.ScaleX(target);
    globeScale_.ScaleY(target);
    return;
  }
  anim::Storyboard sb;
  const auto ease = Ease(anim::EasingMode::EaseOut);
  Add(sb, MakeDouble(globeScale_.ScaleX(), target, 180, 0, ease), globeScale_, L"ScaleX");
  Add(sb, MakeDouble(globeScale_.ScaleY(), target, 180, 0, ease), globeScale_, L"ScaleY");
  sb.Begin();
}

void ConnectCanvas::SetFocusRingVisible(bool visible) {
  focusRing_.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

}  // namespace urnw
