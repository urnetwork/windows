// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PayCode.h"

#include <exception>
#include <vector>

#include <qrcodegen.hpp>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "CryptoPayPresentation.h"  // QrLayoutFor
#include "ExtenderPresentation.h"   // ExtenderQrRunsFor: one rectangle for each run of dark modules
#include "Log.h"
#include "UrColors.h"

namespace urnw::sidecar::compute {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

constexpr double kLargestSide = 232;
constexpr winrt::Windows::UI::Color kDark{255, 0x10, 0x10, 0x10};
constexpr winrt::Windows::UI::Color kLight{255, 0xFF, 0xFF, 0xFF};

}  // namespace

kit::FrameworkElement MakePayCode() {
  controls::Border frame;
  frame.Background(colors::MakeBrush(kLight));
  frame.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(kit::kSpaceS));
  frame.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  // a code read from the right is another code
  frame.FlowDirection(xaml::FlowDirection::LeftToRight);
  frame.Child(controls::Canvas());
  xaml::Automation::AutomationProperties::SetAccessibilityView(frame,
                                                               xaml::Automation::Peers::AccessibilityView::Raw);
  return frame;
}

void DrawPayCode(const kit::FrameworkElement& code, const std::string& text) {
  const auto frame = code.as<controls::Border>();
  const winrt::hstring wanted = winrt::to_hstring(text);
  if (winrt::unbox_value_or<winrt::hstring>(frame.Tag(), {}) == wanted) return;
  frame.Tag(winrt::box_value(wanted));
  const auto canvas = frame.Child().as<controls::Canvas>();
  canvas.Children().Clear();
  frame.Visibility(xaml::Visibility::Collapsed);
  if (text.empty()) return;
  int side = 0;
  std::vector<bool> dark;
  try {
    const qrcodegen::QrCode drawn = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
    side = drawn.getSize();
    dark.reserve(static_cast<size_t>(side) * static_cast<size_t>(side));
    for (int y = 0; y < side; ++y) {
      for (int x = 0; x < side; ++x) dark.push_back(drawn.getModule(x, y));
    }
  } catch (const std::exception& e) {
    LogWarn("sidecar: no code for a payment: {}", e.what());
    return;
  }
  const cryptopay::QrLayout layout = cryptopay::QrLayoutFor(side, kLargestSide);
  canvas.Width(layout.codeSide);
  canvas.Height(layout.codeSide);
  frame.Padding(xaml::ThicknessHelper::FromUniformLength(layout.quietZone));
  const auto ink = colors::MakeBrush(kDark);
  for (const ExtenderQrRun& run : ExtenderQrRunsFor(side, dark, 0, 0)) {
    // wingdi.h has a ::Rectangle
    xaml::Shapes::Rectangle cell;
    cell.Width(run.length * layout.moduleSize);
    cell.Height(layout.moduleSize);
    cell.Fill(ink);
    controls::Canvas::SetLeft(cell, run.x * layout.moduleSize);
    controls::Canvas::SetTop(cell, run.y * layout.moduleSize);
    canvas.Children().Append(cell);
  }
  frame.Visibility(xaml::Visibility::Visible);
}

}  // namespace urnw::sidecar::compute
