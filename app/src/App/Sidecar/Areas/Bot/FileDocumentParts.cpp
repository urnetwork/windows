// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileDocumentParts.h"

#include <algorithm>
#include <cmath>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.h>

#include "Log.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace imaging = winrt::Windows::Graphics::Imaging;
namespace streams = winrt::Windows::Storage::Streams;
using winrt::Windows::Foundation::IInspectable;
using xaml::Automation::AutomationProperties;

namespace {

// no larger on the screen's own side: a texture has its most
constexpr double kPictureEdge = 4'096;
// of the longer side of what stands for a blurred part
constexpr double kBlurredEdge = 40;

winrt::Windows::Foundation::IAsyncOperation<imaging::SoftwareBitmap> ReadScaled(imaging::BitmapDecoder decoder,
                                                                                double edge) {
  const double width = decoder.PixelWidth();
  const double height = decoder.PixelHeight();
  const double scale = std::min(1.0, edge / std::max({1.0, width, height}));
  // the size before the picture is turned upright
  imaging::BitmapTransform transform;
  transform.ScaledWidth(static_cast<uint32_t>(std::max(1.0, std::round(width * scale))));
  transform.ScaledHeight(static_cast<uint32_t>(std::max(1.0, std::round(height * scale))));
  transform.InterpolationMode(imaging::BitmapInterpolationMode::Fant);
  co_return co_await decoder.GetSoftwareBitmapAsync(
      imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Premultiplied, transform,
      imaging::ExifOrientationMode::RespectExifOrientation, imaging::ColorManagementMode::ColorManageToSRgb);
}

}  // namespace

// ---- asking --------------------------------------------------------------------

void FileQueue::Act(std::function<void(const FileCaller&)> action) {
  ++*acts_;
  post_([action = std::move(action)](const FileCaller& file) -> Then {
    try {
      action(file);
    } catch (const std::exception&) {
      LogFailure();
    }
    return [] {};
  });
}

// Nothing of the file goes into the log.
void FileQueue::LogFailure() { LogWarn("sidecar: an open file did not answer"); }

// ---- tools ---------------------------------------------------------------------

FileTools::FileTools(const kit::hstring& name) {
  LoadLook();
  line_.Orientation(controls::Orientation::Horizontal);
  line_.Spacing(kit::kSpaceXs);
  line_.VerticalAlignment(xaml::VerticalAlignment::Center);
  line_.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
  line_.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Once);
  AutomationProperties::SetName(line_, name);
  root_.Content(line_);
  root_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  root_.HorizontalScrollMode(controls::ScrollMode::Auto);
  root_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  root_.VerticalScrollMode(controls::ScrollMode::Disabled);
  root_.IsTabStop(false);
}

void FileTools::Show(std::vector<FileTool> tools) {
  const auto alike = [](const FileTool& a, const FileTool& b) {
    return a.key == b.key && a.name == b.name && a.on.has_value() == b.on.has_value() && a.menu.empty() == b.menu.empty() &&
           a.more.empty() == b.more.empty();
  };
  const bool same = std::equal(tools.begin(), tools.end(), tools_->begin(), tools_->end(), alike);
  *tools_ = std::move(tools);
  if (!same) line_.Children().Clear();
  for (size_t at = 0; at < tools_->size(); ++at) {
    if (!same) line_.Children().Append(Make((*tools_)[at], at));
    Draw(line_.Children().GetAt(static_cast<uint32_t>(at)).as<Button>(), (*tools_)[at]);
  }
}

FileTools::Button FileTools::Make(const FileTool& tool, size_t at) {
  Button button = tool.on ? Button(controls::Primitives::ToggleButton()) : Button(controls::Button());
  const bool pictured = !tool.glyph.empty() || tool.color;
  button.Style(kit::StyleOf(tool.on ? L"KitFilterStyle" : pictured ? L"KitIconButtonStyle" : L"KitTextButtonStyle"));
  if (tool.color) {
    xaml::Shapes::Ellipse swatch;
    swatch.Style(kit::StyleOf(L"BotFileSwatchStyle"));
    swatch.Fill(BrushOf(*tool.color));
    button.Content(swatch);
  } else if (!tool.glyph.empty()) {
    button.Content(kit::MakeGlyph(tool.glyph));
  } else {
    button.Content(winrt::box_value(tool.name));
  }
  AutomationProperties::SetName(button, tool.name);
  if (!tool.shortcut.empty()) AutomationProperties::SetAcceleratorKey(button, tool.shortcut);
  if (pictured || !tool.shortcut.empty()) {
    const std::wstring tip =
        std::wstring(tool.name) + (tool.shortcut.empty() ? std::wstring() : L" (" + std::wstring(tool.shortcut) + L")");
    controls::ToolTipService::SetToolTip(button, winrt::box_value(kit::hstring{tip}));
  }
  button.AllowFocusOnInteraction(false);
  // as the tool is when its menu opens
  const auto opens = [&](std::vector<kit::Action> FileTool::*which) {
    controls::MenuFlyout menu;
    menu.Opening([tools = std::weak_ptr(tools_), at, which](const IInspectable& sender, const IInspectable&) {
      const auto held = tools.lock();
      if (held && at < held->size()) FillFileMenu(sender.as<controls::MenuFlyout>(), (*held)[at].*which);
    });
    // a menu without an item doesn't open
    menu.Items().Append(controls::MenuFlyoutItem());
    return menu;
  };
  if (!tool.more.empty()) button.ContextFlyout(opens(&FileTool::more));
  if (!tool.menu.empty()) {
    button.as<controls::Button>().Flyout(opens(&FileTool::menu));
    return button;
  }
  button.Click([tools = std::weak_ptr(tools_), at](const IInspectable& sender, const xaml::RoutedEventArgs&) {
    const auto held = tools.lock();
    if (!held || held->size() <= at) return;
    const FileTool& tool = (*held)[at];
    // it shows what the file says, and changes with that
    if (tool.on) sender.as<controls::Primitives::ToggleButton>().IsChecked(*tool.on);
    if (const auto run = tool.run) run();
  });
  return button;
}

void FileTools::Draw(const Button& button, const FileTool& tool) const {
  if (button.IsEnabled() != tool.enabled) button.IsEnabled(tool.enabled);
  if (tool.on) button.as<controls::Primitives::ToggleButton>().IsChecked(*tool.on);
}

void FillFileMenu(const controls::MenuFlyout& menu, const std::vector<kit::Action>& actions) {
  menu.Items().Clear();
  for (const kit::Action& action : actions) {
    controls::MenuFlyoutItem item;
    if (action.checked) {
      controls::ToggleMenuFlyoutItem setting;
      setting.IsChecked(*action.checked);
      item = setting;
    }
    item.Text(action.label);
    item.IsEnabled(action.enabled);
    if (action.danger) item.Style(kit::StyleOf(L"KitMenuDangerItemStyle"));
    item.Click([run = action.run](const IInspectable&, const xaml::RoutedEventArgs&) {
      if (run) run();
    });
    menu.Items().Append(item);
  }
}

void AddLineTools(std::vector<FileTool>& tools, const std::vector<std::string>& colors, const std::string& color,
                  std::function<void(const std::string&)> colored, const std::vector<int64_t>& widths, int64_t width,
                  std::function<void(int64_t)> widened) {
  for (size_t at = 0; at < colors.size(); ++at) {
    const char* key = FileColorKey(at);
    tools.push_back({.key = "color-" + colors[at],
                     // one that has no name here is said as it is written
                     .name = key ? Loc(key) : winrt::to_hstring(colors[at]),
                     .color = FileColorOf(colors[at]).value_or(FileColor{}),
                     .on = colors[at] == color,
                     .run = [colored, chosen = colors[at]] { colored(chosen); }});
  }
  for (size_t at = 0; at < widths.size(); ++at) {
    const char* key = FileWidthKey(at);
    tools.push_back({.key = "width-" + std::to_string(widths[at]),
                     .name = key ? Loc(key) : kit::CountText(widths[at]),
                     .on = widths[at] == width,
                     .run = [widened, chosen = widths[at]] { widened(chosen); }});
  }
}

kit::hstring FileKeptLine(const std::vector<std::string>& ids) {
  if (ids.empty()) return {};
  std::vector<kit::hstring> names;
  for (const std::string& id : ids) names.push_back(Loc(FileKeptKey(id)));
  return Say("file_doc_kept", InSentence(ListedText(names)));
}

xaml::Media::SolidColorBrush BrushOf(const FileColor& color, double opacity) {
  xaml::Media::SolidColorBrush brush(winrt::Windows::UI::Color{255, color.red, color.green, color.blue});
  brush.Opacity(opacity);
  return brush;
}

bool IsKeyDown(winrt::Windows::System::VirtualKey key) {
  using winrt::Windows::UI::Core::CoreVirtualKeyStates;
  const auto state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
  return (state & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
}

winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> CopiedText() {
  namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
  try {
    const auto content = transfer::Clipboard::GetContent();
    if (content.Contains(transfer::StandardDataFormats::Text())) co_return co_await content.GetTextAsync();
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: the clipboard was not read: {:#x}", static_cast<uint32_t>(error.code()));
  }
  co_return winrt::hstring{};
}

// ---- a picture -----------------------------------------------------------------

winrt::Windows::Foundation::IAsyncOperation<streams::IRandomAccessStream> FileStreamOf(
    std::shared_ptr<const FileBytes> bytes) {
  streams::InMemoryRandomAccessStream stream;
  const streams::DataWriter writer(stream.GetOutputStreamAt(0));
  writer.WriteBytes(*bytes);
  co_await writer.StoreAsync();
  writer.DetachStream();
  stream.Seek(0);
  co_return stream;
}

winrt::fire_and_forget ReadFileImage(std::shared_ptr<const FileBytes> bytes, bool blurs,
                                     std::function<void(const FileImage&)> then) {
  const winrt::apartment_context ui;
  FileImage image;
  try {
    co_await winrt::resume_background();
    const auto stream = co_await FileStreamOf(bytes);
    const auto decoder = co_await imaging::BitmapDecoder::CreateAsync(stream);
    const imaging::SoftwareBitmap whole = co_await ReadScaled(decoder, kPictureEdge);
    imaging::SoftwareBitmap blurred{nullptr};
    if (blurs) blurred = co_await ReadScaled(decoder, kBlurredEdge);
    co_await ui;
    const xaml::Media::Imaging::SoftwareBitmapSource source;
    co_await source.SetBitmapAsync(whole);
    if (blurred) {
      const xaml::Media::Imaging::SoftwareBitmapSource shrunk;
      co_await shrunk.SetBitmapAsync(blurred);
      image.blurred = shrunk;
    }
    image.whole = source;
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: a picture of a file was not shown: {:#x}", static_cast<uint32_t>(error.code()));
  }
  co_await ui;
  then(image);
}

winrt::fire_and_forget OpenFileImage(std::shared_ptr<const FileBytes> bytes, std::function<void(FileBytes)> then) {
  const winrt::apartment_context ui;
  FileBytes png;
  try {
    co_await winrt::resume_background();
    const auto stream = co_await FileStreamOf(bytes);
    const auto decoder = co_await imaging::BitmapDecoder::CreateAsync(stream);
    const auto picture = co_await decoder.GetSoftwareBitmapAsync(
        imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Premultiplied, imaging::BitmapTransform(),
        imaging::ExifOrientationMode::RespectExifOrientation, imaging::ColorManagementMode::ColorManageToSRgb);
    const streams::InMemoryRandomAccessStream made;
    const auto encoder = co_await imaging::BitmapEncoder::CreateAsync(imaging::BitmapEncoder::PngEncoderId(), made);
    encoder.SetSoftwareBitmap(picture);
    co_await encoder.FlushAsync();
    const streams::DataReader reader(made.GetInputStreamAt(0));
    const auto size = static_cast<uint32_t>(made.Size());
    co_await reader.LoadAsync(size);
    FileBytes read(size);
    reader.ReadBytes(read);
    png = std::move(read);
  } catch (const winrt::hresult_error& error) {
    // the reader of this kind isn't on this computer, or the file is damaged
    LogWarn("sidecar: a picture of a file was not opened: {:#x}", static_cast<uint32_t>(error.code()));
  }
  co_await ui;
  then(std::move(png));
}

}  // namespace urnw::sidecar::bot
