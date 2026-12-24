// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/SectionIcon.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Sidecar/Core/SectionDrawing.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Kit/SectionPaths.h"

namespace urnw::sidecar::kit {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace composition = winrt::Microsoft::UI::Composition;
using xaml::Hosting::ElementCompositionPreview;
using winrt::Windows::Foundation::IInspectable;

// the faces that wait: every one still passes 3:1 in both themes
constexpr double kWaiting = 0.8;
// how far a drawing reaches past its box on each side while it moves
constexpr double kReach = 4;
constexpr double kCenter = kSectionDrawingBox / 2;
// a start has the steady speed by then, to a twentieth of a degree
constexpr double kStartSeconds = 1.5;
// between two places that the compositor is given of a way that isn't steady
constexpr double kStepSeconds = 0.03;

struct Shape {
  const wchar_t* path;
  double opacity = 1;
};

std::vector<Shape> ShapesOf(Section section, bool tiny) {
  if (section == Section::Bot) return {{tiny ? kBotTinyPath : kBotPath}};
  if (tiny) return {{kBurnerTinyFadedPath, kWaiting}, {kBurnerTinyActivePath}};
  return {{kBurnerFadedPath, kWaiting}, {kBurnerActivePath}};
}

// One path in the icon's tint. It gets no size: what passes the box would be cut.
controls::PathIcon MakeShape(const Shape& shape) {
  // F0 is even-odd
  const std::wstring markup =
      L"<PathIcon xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='F0 " +
      std::wstring(shape.path) + L"'/>";
  const auto icon = xaml::Markup::XamlReader::Load(hstring{markup}).as<controls::PathIcon>();
  icon.Opacity(shape.opacity);
  return icon;
}

winrt::Windows::Foundation::TimeSpan Span(double seconds) {
  return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(seconds));
}

controls::Canvas MakeLayer(const controls::Canvas& under) {
  controls::Canvas layer;
  under.Children().Append(layer);
  return layer;
}

composition::Visual VisualOf(const controls::Canvas& layer) {
  const auto visual = ElementCompositionPreview::GetElementVisual(layer);
  visual.CenterPoint({static_cast<float>(kCenter), static_cast<float>(kCenter), 0});
  return visual;
}

composition::ScalarKeyFrameAnimation MakeWay(const composition::Compositor& compositor, double seconds) {
  const auto way = compositor.CreateScalarKeyFrameAnimation();
  way.Duration(Span(seconds));
  return way;
}

constexpr wchar_t kAngle[] = L"RotationAngleInDegrees";

void StopAt0(const composition::Visual& visual) {
  visual.StopAnimation(kAngle);
  visual.RotationAngleInDegrees(0);
}

}  // namespace

std::shared_ptr<SectionIcon> SectionIcon::Make(Section section, double size) {
  const std::shared_ptr<SectionIcon> icon(new SectionIcon(section, size));
  icon->Build();
  return icon;
}

SectionIcon::~SectionIcon() { Leave(); }

void SectionIcon::Build() {
  if (const wchar_t glyph = InfoFor(section_).glyph) {
    controls::FontIcon icon;
    icon.Style(StyleOf(L"KitSectionIconStyle"));
    icon.Glyph(hstring(std::wstring(1, glyph)));
    root_ = icon;
  } else {
    canvas_ = controls::Canvas();
    // the same drawing where the page reads from the right
    canvas_.FlowDirection(xaml::FlowDirection::LeftToRight);
    const auto spinning = MakeLayer(canvas_);
    turning_ = MakeLayer(spinning);
    still_ = MakeLayer(turning_);
    spinningVisual_ = VisualOf(spinning);
    turningVisual_ = VisualOf(turning_);
    stillVisual_ = VisualOf(still_);
    root_ = controls::PathIcon();
    root_.Loaded([weak = weak_from_this()](const IInspectable&, const xaml::RoutedEventArgs&) {
      if (const auto self = weak.lock()) self->Enter();
    });
    root_.Unloaded([weak = weak_from_this()](const IInspectable&, const xaml::RoutedEventArgs&) {
      // moved elsewhere it is loaded there before it is unloaded here
      const auto self = weak.lock();
      if (self && !self->root_.IsLoaded()) self->Leave();
    });
  }
  root_.IsHitTestVisible(false);
  // it says nothing its tab or its words haven't
  xaml::Automation::AutomationProperties::SetAccessibilityView(root_, xaml::Automation::Peers::AccessibilityView::Raw);
  SetSize(size_);
}

void SectionIcon::SetSize(double size) {
  size_ = size;
  if (const auto glyph = root_.try_as<controls::FontIcon>()) {
    glyph.FontSize(size);
    return;
  }
  root_.Width(size);
  root_.Height(size);
  xaml::Media::ScaleTransform scale;
  scale.ScaleX(size / kSectionDrawingBox);
  scale.ScaleY(size / kSectionDrawingBox);
  canvas_.RenderTransform(scale);
  Draw();
}

void SectionIcon::Enter() {
  // A tab takes nothing but an IconElement, and a path icon is a panel with its path in
  // it: the drawing stands there, and its shapes inherit the icon's tint.
  if (0 < xaml::Media::VisualTreeHelper::GetChildrenCount(root_)) {
    const auto panel = xaml::Media::VisualTreeHelper::GetChild(root_, 0).try_as<controls::Panel>();
    uint32_t index = 0;
    if (panel && !panel.Children().IndexOf(canvas_, index)) panel.Children().Append(canvas_);
    if (panel && !tinted_) tinted_ = panel.Children().GetAt(0).try_as<xaml::Shapes::Path>();
  }
  Leave();
  screen_ = root_.XamlRoot();
  if (!screen_) return;
  screenChanged_ = screen_.Changed([weak = weak_from_this()](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->Draw();
  });
  system_ = winrt::Windows::UI::ViewManagement::UISettings();
  animationsChanged_ = system_.AnimationsEnabledChanged(
      [weak = weak_from_this(), queue = root_.DispatcherQueue()](const auto&, const auto&) {
        queue.TryEnqueue([weak] {
          const auto self = weak.lock();
          if (self && self->screen_) self->Move();
        });
      });
  if (tinted_) {
    tintChanged_ = tinted_.RegisterPropertyChangedCallback(
        xaml::Shapes::Shape::FillProperty(),
        [weak = weak_from_this()](const xaml::DependencyObject&, const xaml::DependencyProperty&) {
          if (const auto self = weak.lock()) self->Tint();
        });
  }
  Draw();
  // the work may have come or gone meanwhile
  Move();
}

void SectionIcon::Leave() {
  if (!screen_) return;
  screen_.Changed(screenChanged_);
  screen_ = nullptr;
  system_.AnimationsEnabledChanged(animationsChanged_);
  if (tinted_) tinted_.UnregisterPropertyChangedCallback(xaml::Shapes::Shape::FillProperty(), tintChanged_);
  if (timer_) timer_.Stop();
  StopRolling();
  // it starts anew where it is seen again
  spiral_ = {};
  StopAt0(spinningVisual_);
  StopAt0(turningVisual_);
}

void SectionIcon::Draw() {
  if (!screen_) return;
  const bool tiny = DrawsTiny(size_, screen_.RasterizationScale());
  if (tiny_ != tiny) {
    tiny_ = tiny;
    if (hasWheel_) {
      MakeWheel();
    } else {
      still_.Children().Clear();
      for (const Shape& shape : ShapesOf(section_, tiny)) still_.Children().Append(MakeShape(shape));
    }
  }
  // its picture is for the pixels it gets
  if (busy_) MakeBusy();
}

void SectionIcon::SetWorking(bool working) {
  if (!canvas_ || working_ == working) return;
  working_ = working;
  if (screen_) Move();
}

void SectionIcon::Move() {
  const bool moves = MotionAllowed();
  if (section_ == Section::Bot) {
    if (moves) {
      const double now = Now();
      spiral_.SetWorking(working_, now);
      Turn(now);
    } else {
      spiral_ = {};
      Turn(Now());
    }
    ShowBusy(working_, moves);
    return;
  }
  if (!moves) {
    // the face on top stays there
    wheel_.SetWorking(false);
    while (wheel_.moves()) wheel_.Advance(kStepSeconds);
    StopRolling();
    if (hasWheel_) PlaceFaces();
    return;
  }
  if (working_ && !hasWheel_) MakeWheel();
  wheel_.SetWorking(working_);
  WaitForFace();
}

// ---- Bot's spiral ------------------------------------------------------------------

void SectionIcon::Turn(double now) {
  const auto compositor = turningVisual_.Compositor();
  const auto linear = compositor.CreateLinearEasingFunction();
  const double end = spiral_.working() ? now + kStartSeconds : spiral_.RestsAt();
  if (timer_) timer_.Stop();
  if (end <= now) {
    StopAt0(spinningVisual_);
    StopAt0(turningVisual_);
    return;
  }
  // the steady turn, from now on, while there is work
  const double steady = spiral_.working() ? kSectionMotion.spinSpeed : 0;
  if (spiral_.working()) {
    const auto spin = MakeWay(compositor, 360 / kSectionMotion.spinSpeed);
    spin.InsertKeyFrame(0, 0);
    spin.InsertKeyFrame(1, 360, linear);
    spin.IterationBehavior(composition::AnimationIterationBehavior::Forever);
    spinningVisual_.StartAnimation(kAngle, spin);
  } else {
    StopAt0(spinningVisual_);
  }
  // and what the way differs from it, which stays as it is at the end
  const auto way = MakeWay(compositor, end - now);
  const int steps = std::max(1, static_cast<int>(std::ceil((end - now) / kStepSeconds)));
  for (int i = 0; i <= steps; ++i) {
    const double t = (end - now) * i / steps;
    way.InsertKeyFrame(static_cast<float>(i) / static_cast<float>(steps),
                       static_cast<float>(spiral_.AngleAt(now + t) - steady * t), linear);
  }
  turningVisual_.StartAnimation(kAngle, way);
  if (spiral_.working()) return;
  if (!timer_) {
    timer_ = root_.DispatcherQueue().CreateTimer();
    timer_.IsRepeating(false);
    timer_.Tick([weak = weak_from_this()](const auto&, const auto&) {
      const auto self = weak.lock();
      if (self && !self->spiral_.working()) StopAt0(self->turningVisual_);
    });
  }
  timer_.Interval(Span(end - now));
  timer_.Start();
}

// The two drawings are the same but at their ends. One is there in full before the other
// goes, or the icon would grow pale between them.
void SectionIcon::ShowBusy(bool busy, bool fades) {
  if (!busy_) {
    if (!busy) return;
    MakeBusy();
    if (!busy_) return;
    busy_.Opacity(0);
  }
  const auto compositor = busy_.Compositor();
  const auto to = [&](bool comes) {
    const auto way = MakeWay(compositor, fades ? kSectionMotion.fadeSeconds : 0.001);
    way.InsertExpressionKeyFrame(0, L"this.StartingValue");
    if (!comes) way.InsertExpressionKeyFrame(0.5f, L"this.StartingValue");
    way.InsertKeyFrame(comes ? 0.5f : 1.0f, comes ? 1.0f : 0.0f);
    return way;
  };
  busy_.StartAnimation(L"Opacity", to(busy));
  stillVisual_.StartAnimation(L"Opacity", to(!busy));
}

// The faded spiral as one finished picture, scaled once to the pixels it gets and tinted.
void SectionIcon::MakeBusy() {
  const double side = kSectionDrawingBox + 2 * kReach;
  if (!busy_) {
    const auto compositor = turningVisual_.Compositor();
    tint_ = compositor.CreateColorBrush();
    const auto mask = compositor.CreateMaskBrush();
    mask.Source(tint_);
    busy_ = compositor.CreateSpriteVisual();
    busy_.Brush(mask);
    busy_.Size({static_cast<float>(side), static_cast<float>(side)});
    busy_.Offset({static_cast<float>(-kReach), static_cast<float>(-kReach), 0});
    ElementCompositionPreview::SetElementChildVisual(turning_, busy_);
    Tint();
  }
  const float pixels = static_cast<float>(std::ceil(side * size_ / kSectionDrawingBox * screen_.RasterizationScale()));
  const winrt::Windows::Foundation::Uri picture{*tiny_ ? L"ms-appx:///Assets/SectionIcons/bot-tiny-busy.png"
                                                       : L"ms-appx:///Assets/SectionIcons/bot-busy.png"};
  const auto surface = busy_.Compositor().CreateSurfaceBrush(
      xaml::Media::LoadedImageSurface::StartLoadFromUri(picture, {pixels, pixels}));
  surface.Stretch(composition::CompositionStretch::Fill);
  busy_.Brush().as<composition::CompositionMaskBrush>().Mask(surface);
}

void SectionIcon::Tint() {
  if (!tint_ || !tinted_) return;
  if (const auto brush = tinted_.Fill().try_as<xaml::Media::SolidColorBrush>()) tint_.Color(brush.Color());
}

// ---- Burner's wheel ----------------------------------------------------------------

void SectionIcon::MakeWheel() {
  hasWheel_ = true;
  still_.Children().Clear();
  for (size_t i = 0; i < kFaceCount; ++i) {
    controls::Canvas face;
    faces_[i].place = xaml::Media::CompositeTransform();
    face.RenderTransform(faces_[i].place);
    const auto waiting = MakeShape({tiny_.value_or(false) ? kFaceDotPath : kFaceRingPath});
    const auto lit = MakeShape({kFacePaths[i]});
    face.Children().Append(waiting);
    face.Children().Append(lit);
    faces_[i].waiting = waiting;
    faces_[i].lit = lit;
    still_.Children().Append(face);
  }
  PlaceFaces();
}

void SectionIcon::PlaceFaces() {
  const auto now = WheelAt(wheel_.turn(), tiny_.value_or(false));
  for (size_t i = 0; i < kFaceCount; ++i) {
    faces_[i].place.TranslateX(kCenter + now[i].x);
    faces_[i].place.TranslateY(kCenter + now[i].y);
    faces_[i].place.ScaleX(now[i].radius);
    faces_[i].place.ScaleY(now[i].radius);
    faces_[i].waiting.Opacity(now[i].waiting);
    faces_[i].lit.Opacity(now[i].lit);
  }
}

void SectionIcon::Roll() {
  const Clock::time_point now = Clock::now();
  // a picture that came late moves no further than one step of a slow screen
  const double seconds = std::min(0.1, std::chrono::duration<double>(now - rolledAt_.value_or(now)).count());
  rolledAt_ = now;
  wheel_.Advance(seconds);
  PlaceFaces();
  if (!wheel_.moves()) WaitForFace();
}

void SectionIcon::WaitForFace() {
  if (timer_) timer_.Stop();
  if (wheel_.moves()) {
    if (rendering_) return;
    rolledAt_.reset();
    rendering_ = xaml::Media::CompositionTarget::Rendering([weak = weak_from_this()](const auto&, const auto&) {
      if (const auto self = weak.lock()) self->Roll();
    });
    return;
  }
  StopRolling();
  if (!wheel_.working()) return;
  // the face on top holds, and nothing runs until the next one starts
  if (!timer_) {
    timer_ = root_.DispatcherQueue().CreateTimer();
    timer_.IsRepeating(false);
    timer_.Tick([weak = weak_from_this()](const auto&, const auto&) {
      const auto self = weak.lock();
      if (!self || !self->wheel_.working()) return;
      self->wheel_.EndHold();
      self->WaitForFace();
    });
  }
  timer_.Interval(Span(wheel_.holdSeconds()));
  timer_.Start();
}

void SectionIcon::StopRolling() {
  if (!rendering_) return;
  xaml::Media::CompositionTarget::Rendering(rendering_);
  rendering_ = {};
}

}  // namespace urnw::sidecar::kit
