// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "SheetParts.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Globalization.DateTimeFormatting.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>

#include <chrono>

#include "Log.h"
#include "PageContext.h"
#include "UrColors.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace urnw::pages;

namespace urnw::sheetparts {
namespace {

constexpr wchar_t kWarningGlyph[] = L"\uE7BA";  // Warning

FontIcon Glyph(wchar_t const* glyph, double size, Brush const& brush) {
  FontIcon icon;
  icon.FontFamily(FontFamily(kit::kIconFontFamily));
  icon.Glyph(glyph);
  icon.FontSize(size);
  if (brush) icon.Foreground(brush);
  return icon;
}

// Words and a mark in one line whose words wrap in what is left of it, which a
// horizontal StackPanel's never do. `markFirst` puts the mark before them.
Grid MarkedWords(TextBlock const& words, FrameworkElement const& mark, bool markFirst) {
  Grid grid;
  grid.ColumnSpacing(8);
  ColumnDefinition fit;
  fit.Width(GridLengthHelper::Auto());
  if (markFirst) grid.ColumnDefinitions().Append(fit);
  grid.ColumnDefinitions().Append(ColumnDefinition());
  if (!markFirst) grid.ColumnDefinitions().Append(fit);
  Grid::SetColumn(mark, markFirst ? 0 : 1);
  Grid::SetColumn(words, markFirst ? 1 : 0);
  grid.Children().Append(words);
  grid.Children().Append(mark);
  return grid;
}

// The filled destructive button (BittensorKeySheets.cpp MakeCoral): the
// template's own states read these first, so hover and press stay in it.
void FillDanger(Button const& button) {
  auto resources = button.Resources();
  auto put = [&resources](wchar_t const* key, colors::ThemeColor const& color) {
    resources.Insert(winrt::box_value(hstring{key}), colors::MakeBrush(color));
  };
  put(L"ButtonBackground", colors::kDangerFill);
  put(L"ButtonBackgroundPointerOver", colors::WithAlpha(colors::kDangerFill, 0xE0));
  put(L"ButtonBackgroundPressed", colors::WithAlpha(colors::kDangerFill, 0xC0));
  put(L"ButtonBackgroundDisabled", colors::WithAlpha(colors::kDangerFill, 0x66));
  put(L"ButtonForeground", colors::kOnStatusFill);
  put(L"ButtonForegroundPointerOver", colors::kOnStatusFill);
  put(L"ButtonForegroundPressed", colors::kOnStatusFill);
  put(L"ButtonForegroundDisabled", colors::WithAlpha(colors::kOnStatusFill, 0x99));
}

}  // namespace

TextBlock MakeText(double fontSize, Brush const& brush, bool title) {
  TextBlock block;
  block.FontSize(fontSize);
  block.Foreground(brush);
  block.TextWrapping(TextWrapping::Wrap);
  // a sheet's own title: the Bold face (DESIGNSTYLE Title)
  auto app = Application::Current();
  if (title && app) {
    auto key = winrt::box_value(hstring{L"UrBodyBoldFontFamily"});
    if (auto family = app.Resources().TryLookup(key).try_as<winrt::Microsoft::UI::Xaml::Media::FontFamily>()) {
      block.FontFamily(family);
      block.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
    }
  }
  return block;
}

BusyButton MakeBusyButton(ButtonKind kind, std::function<void()> action) {
  BusyButton out;
  out.button = Button();
  if (kind == ButtonKind::Danger) {
    FillDanger(out.button);
  } else if (auto app = Application::Current()) {
    if (auto style = app.Resources().TryLookup(winrt::box_value(L"AccentButtonStyle")).try_as<Style>()) {
      out.button.Style(style);
    }
  }
  out.button.HorizontalAlignment(HorizontalAlignment::Stretch);
  out.button.MinHeight(40);
  out.words = TextBlock();
  out.words.TextWrapping(TextWrapping::Wrap);
  out.words.TextAlignment(TextAlignment::Center);
  out.words.VerticalAlignment(VerticalAlignment::Center);
  out.ring = ProgressRing();
  out.ring.Width(14);
  out.ring.Height(14);
  out.ring.IsActive(false);
  out.ring.Visibility(Visibility::Collapsed);
  auto content = MarkedWords(out.words, out.ring, /*markFirst=*/false);
  content.HorizontalAlignment(HorizontalAlignment::Center);
  out.button.Content(content);
  out.button.Click([action = std::move(action)](auto const&, auto const&) {
    if (action) action();
  });
  return out;
}

void SetBusyButton(BusyButton const& button, hstring const& text, bool enabled, bool busy) {
  button.button.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
  button.words.Text(text);
  button.ring.IsActive(busy);
  button.ring.Visibility(busy ? Visibility::Visible : Visibility::Collapsed);
  button.button.IsEnabled(enabled && !busy);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(button.button, text);
}

HyperlinkButton MakeGlyphLink(wchar_t const* glyph, hstring const& text, std::function<void()> action) {
  HyperlinkButton link;
  link.Padding(Thickness{0, 0, 0, 0});
  link.HorizontalAlignment(HorizontalAlignment::Left);
  auto icon = Glyph(glyph, 13, nullptr);
  icon.VerticalAlignment(VerticalAlignment::Center);
  TextBlock words;
  words.Text(text);
  words.TextWrapping(TextWrapping::Wrap);
  words.VerticalAlignment(VerticalAlignment::Center);
  link.Content(MarkedWords(words, icon, /*markFirst=*/true));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(link, text);
  link.Click([action = std::move(action)](auto const&, auto const&) {
    if (action) action();
  });
  return link;
}

Border MakeWarning(TextBlock const& words) {
  auto icon = Glyph(kWarningGlyph, 16, colors::MakeBrush(colors::kUrAmber));
  icon.VerticalAlignment(VerticalAlignment::Top);
  Border box;
  box.Background(colors::MakeBrush(colors::WithAlpha(colors::kUrAmber, 0x1F)));
  box.CornerRadius(CornerRadiusHelper::FromUniformRadius(8));
  box.Padding(Thickness{urnw::kit::kPaneInset, 12, urnw::kit::kPaneInset, 12});
  box.Child(MarkedWords(words, icon, /*markFirst=*/true));
  return box;
}

Grid MakeWaiting(TextBlock const& words) {
  ProgressRing ring;
  ring.Width(16);
  ring.Height(16);
  ring.IsActive(true);
  ring.VerticalAlignment(VerticalAlignment::Top);
  return MarkedWords(words, ring, /*markFirst=*/true);
}

bool CopyPlain(std::string const& text) {
  namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
  try {
    dt::DataPackage package;
    package.SetText(H(text));
    dt::Clipboard::SetContent(package);
    return true;
  } catch (winrt::hresult_error const&) {
    LogWarn("sheet: the clipboard refused a copy");
  }
  return false;
}

void OpenHttps(std::string const& url) {
  if (url.rfind("https://", 0) != 0) return;
  try {
    winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(H(url)));
  } catch (winrt::hresult_error const&) {
    LogWarn("sheet: a page could not be opened");
  }
}

std::wstring DateTimeText(int64_t unixMillis) {
  if (unixMillis <= 0) return std::wstring();
  try {
    winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(
        L"month.abbreviated day year hour minute");
    const std::chrono::sys_seconds moment{std::chrono::seconds{unixMillis / 1000}};
    return std::wstring{formatter.Format(winrt::clock::from_sys(moment))};
  } catch (winrt::hresult_error const&) {
    LogWarn("sheet: a date could not be written");
  }
  return std::wstring();
}

}  // namespace urnw::sheetparts
