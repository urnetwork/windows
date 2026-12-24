// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/SectionIcon.h"

#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Sidecar/Core/SectionDrawing.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Kit/SectionPaths.h"

namespace urnw::sidecar::kit {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

// the faces that wait: every one still passes 3:1 in both themes
constexpr double kWaiting = 0.8;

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
  }
  Leave();
  screen_ = root_.XamlRoot();
  if (screen_) {
    screenChanged_ = screen_.Changed([weak = weak_from_this()](const auto&, const auto&) {
      if (const auto self = weak.lock()) self->Draw();
    });
  }
  Draw();
}

void SectionIcon::Leave() {
  if (screen_) screen_.Changed(screenChanged_);
  screen_ = nullptr;
}

void SectionIcon::Draw() {
  if (!screen_) return;
  const bool tiny = DrawsTiny(size_, screen_.RasterizationScale());
  if (tiny_ == tiny) return;
  tiny_ = tiny;
  canvas_.Children().Clear();
  for (const Shape& shape : ShapesOf(section_, tiny)) canvas_.Children().Append(MakeShape(shape));
}

}  // namespace urnw::sidecar::kit
