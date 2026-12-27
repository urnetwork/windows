// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SsoButton.h"

#include <exception>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>

#include "Localization.h"
#include "Log.h"
#include "SessionGlyphs.h"  // the apple mark
#include "Strings.h"        // Narrow, for a path that did not load
#include "UrColors.h"

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

namespace urnw::kit {
namespace {

// a path of a logo and its brand colour, on the logo's box
struct LogoPath {
  const wchar_t* data;
  winrt::Windows::UI::Color fill;
};

// a square of Microsoft's mark, on its 21x21 box
struct LogoSquare {
  double left;
  double top;
  winrt::Windows::UI::Color fill;
};

constexpr winrt::Windows::UI::Color kBlack{255, 0x00, 0x00, 0x00};

// Google's G in its four brand colours, on its 24x24 box (the mark may not be
// recoloured): the one the sign-in screen has always drawn.
constexpr double kGoogleBox = 24;
constexpr LogoPath kGooglePaths[] = {
    {L"M23.49,12.27C23.49,11.48 23.42,10.73 23.3,10H12V14.51H18.47C18.18,15.99 17.33,17.24 "
     L"16.07,18.09V21.09H19.93C22.19,19 23.49,15.92 23.49,12.27Z",
     {255, 0x42, 0x85, 0xF4}},
    {L"M12,24C15.24,24 17.95,22.92 19.93,21.09L16.07,18.09C14.99,18.81 13.62,19.25 12,19.25C8.87,19.25 "
     L"6.22,17.14 5.27,14.29H1.29V17.38C3.26,21.3 7.31,24 12,24Z",
     {255, 0x34, 0xA8, 0x53}},
    {L"M5.27,14.29C5.02,13.57 4.89,12.8 4.89,12C4.89,11.2 5.03,10.43 5.27,9.71V6.62H1.29C0.47,8.24 "
     L"0,10.06 0,12C0,13.94 0.47,15.76 1.29,17.38L5.27,14.29Z",
     {255, 0xFB, 0xBC, 0x05}},
    {L"M12,4.75C13.77,4.75 15.35,5.36 16.6,6.55L20.02,3.13C17.95,1.19 15.24,0 12,0C7.31,0 3.26,2.7 "
     L"1.29,6.62L5.27,9.71C6.22,6.86 8.87,4.75 12,4.75Z",
     {255, 0xEA, 0x43, 0x35}},
};

// Microsoft's four squares: each 10x10 on a 21x21 box, 1 apart.
constexpr double kMicrosoftBox = 21;
constexpr double kMicrosoftSquare = 10;
constexpr LogoSquare kMicrosoftSquares[] = {
    {0, 0, {255, 0xF2, 0x50, 0x22}},
    {11, 0, {255, 0x7F, 0xBA, 0x00}},
    {0, 11, {255, 0x00, 0xA4, 0xEF}},
    {11, 11, {255, 0xFF, 0xB9, 0x00}},
};

// X's mark, simple-icons "x" (CC0), on its 24x24 box. The source path,
//   M18.901 1.153h3.68l-8.04 9.19L24 22.846h-7.406l-5.8-7.584-6.638 7.584H.474
//   l8.6-9.83L0 1.154h7.594l5.243 6.932ZM17.61 20.644h2.039L6.486 3.24H4.298Z
// written with absolute coordinates and every number separated, the form of
// the other paths this app parses at run time (SessionGlyphs.h); it is the
// same shape. The second figure winds against the first: under the nonzero
// fill it is the hole in the mark's wide stroke.
constexpr double kXBox = 24;
constexpr const wchar_t* kXPath =
    L"M18.901,1.153 L22.581,1.153 L14.541,10.343 L24,22.846 L16.594,22.846 L10.794,15.262 "
    L"L4.156,22.846 L0.474,22.846 L9.074,13.016 L0,1.154 L7.594,1.154 L12.837,8.086 Z "
    L"M17.61,20.644 L19.649,20.644 L6.486,3.24 L4.298,3.24 Z";

// UrSsoButtonStyle from App.xaml, or nullptr (the default look) when it is
// missing: nullptr is a legal Style() value, so a renamed key degrades instead
// of throwing out of a constructor.
Style SsoButtonStyle() {
  auto app = Application::Current();
  if (!app) return nullptr;
  auto key = winrt::box_value(winrt::hstring{L"UrSsoButtonStyle"});
  if (!app.Resources().HasKey(key)) return nullptr;
  return app.Resources().Lookup(key).try_as<Style>();
}

// One path of a logo, on the logo's box. Path.Data's mini-language has no
// runtime parser a C++ caller can reach, so a one-element document goes
// through XamlReader, as kit::MakeRowPathIcon does; F1 is the nonzero fill,
// the SVG's. A path that does not load is logged and left out (nullptr): the
// logo loses it, never the screen the button is on.
Shapes::Path MakeLogoPath(std::wstring_view data, winrt::Windows::UI::Color fill) {
  try {
    const std::wstring markup =
        L"<Path xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='F1 " +
        std::wstring(data) + L"'/>";
    auto path = Markup::XamlReader::Load(winrt::hstring{markup}).as<Shapes::Path>();
    path.Fill(Media::SolidColorBrush(fill));
    return path;
  } catch (winrt::hresult_error const& e) {
    LogError("sso button: a logo path did not load: {}", Narrow(std::wstring{e.message()}));
  } catch (std::exception const& e) {
    LogError("sso button: a logo path did not load: {}", e.what());
  }
  return nullptr;
}

// The provider's logo, drawn on its own box and scaled into the button's fixed
// logo box.
Viewbox MakeLogo(sso::Provider provider) {
  Canvas canvas;
  auto append = [&canvas](Shapes::Path const& path) {
    if (path) canvas.Children().Append(path);
  };
  switch (provider) {
    case sso::Provider::Google:
      canvas.Width(kGoogleBox);
      canvas.Height(kGoogleBox);
      for (auto const& path : kGooglePaths) append(MakeLogoPath(path.data, path.fill));
      break;
    case sso::Provider::Apple:
      canvas.Width(glyph::kSessionGlyphViewBox);
      canvas.Height(glyph::kSessionGlyphViewBox);
      append(MakeLogoPath(glyph::kDeviceApplePath, kBlack));
      break;
    case sso::Provider::Microsoft:
      canvas.Width(kMicrosoftBox);
      canvas.Height(kMicrosoftBox);
      for (auto const& square : kMicrosoftSquares) {
        Shapes::Rectangle rectangle;
        rectangle.Width(kMicrosoftSquare);
        rectangle.Height(kMicrosoftSquare);
        rectangle.Fill(Media::SolidColorBrush(square.fill));
        Canvas::SetLeft(rectangle, square.left);
        Canvas::SetTop(rectangle, square.top);
        canvas.Children().Append(rectangle);
      }
      break;
    case sso::Provider::X:
      canvas.Width(kXBox);
      canvas.Height(kXBox);
      append(MakeLogoPath(kXPath, kBlack));
      break;
  }
  Viewbox box;
  box.Width(SsoButton::kLogoSize);
  box.Height(SsoButton::kLogoSize);
  box.Child(canvas);
  box.IsHitTestVisible(false);
  // the label names the button; the mark says nothing more
  Automation::AutomationProperties::SetAccessibilityView(
      box, Automation::Peers::AccessibilityView::Raw);
  return box;
}

// A disabled button dims itself (its template), so one that is off as well is
// dimmed once, not twice.
void ApplyOffOpacity(Button const& root, bool off) {
  root.Opacity(off && root.IsEnabled() ? SsoButton::kOffOpacity : 1.0);
}

}  // namespace

winrt::hstring SsoOffLine(sso::Provider provider) {
  return winrt::hstring{
      Format("sign_in_method_off", Localized(sso::ServiceNameKey(provider)))};
}

SsoButton::SsoButton(sso::Provider provider) : provider_(provider) {
  root_ = Button();
  root_.Style(SsoButtonStyle());

  logo_ = MakeLogo(provider);
  // the in-flight spinner, in the logo's box and the label's colour
  ring_ = ProgressRing();
  ring_.Width(kLogoSize);
  ring_.Height(kLogoSize);
  ring_.IsActive(false);
  ring_.Visibility(Visibility::Collapsed);
  ring_.Foreground(colors::MakeBrush(colors::kInverseText));
  ring_.IsHitTestVisible(false);
  Automation::AutomationProperties::SetAccessibilityView(
      ring_, Automation::Peers::AccessibilityView::Raw);
  Grid slot;
  slot.Width(kLogoSize);
  slot.Height(kLogoSize);
  slot.VerticalAlignment(VerticalAlignment::Center);
  slot.Children().Append(logo_);
  slot.Children().Append(ring_);

  // the label takes the button's font from the style, as the pill's always has
  label_ = TextBlock();
  label_.VerticalAlignment(VerticalAlignment::Center);

  // the logo and the label, centred together as one group
  StackPanel group;
  group.Orientation(Orientation::Horizontal);
  group.Spacing(kLogoGap);
  group.HorizontalAlignment(HorizontalAlignment::Center);
  group.VerticalAlignment(VerticalAlignment::Center);
  group.Children().Append(slot);
  group.Children().Append(label_);
  root_.Content(group);
  root_.IsEnabledChanged([off = off_](winrt::Windows::Foundation::IInspectable const& sender,
                                      DependencyPropertyChangedEventArgs const&) {
    if (auto root = sender.try_as<Button>()) ApplyOffOpacity(root, *off);
  });

  ApplyStrings();
}

void SsoButton::ApplyStrings() {
  const winrt::hstring label{Localized(sso::ButtonKey(provider_))};
  label_.Text(label);
  Automation::AutomationProperties::SetName(root_, label);
  Automation::AutomationProperties::SetHelpText(
      root_, *off_ ? SsoOffLine(provider_) : winrt::hstring{});
}

void SsoButton::SetInFlight(bool inFlight) {
  logo_.Visibility(inFlight ? Visibility::Collapsed : Visibility::Visible);
  ring_.Visibility(inFlight ? Visibility::Visible : Visibility::Collapsed);
  ring_.IsActive(inFlight);
}

void SsoButton::SetOff(bool off) {
  if (*off_ == off) return;
  *off_ = off;
  ApplyOffOpacity(root_, off);
  Automation::AutomationProperties::SetHelpText(
      root_, off ? SsoOffLine(provider_) : winrt::hstring{});
}

}  // namespace urnw::kit
