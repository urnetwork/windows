// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportLogText.h"

#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace urnw::sidecar::support {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

// about a part's height, so that the scroll bar is right before one was drawn
constexpr double kPartHeight = 2'400;

// One text for each part in view, used again for the next.
struct LogParts : winrt::implements<LogParts, xaml::IElementFactory> {
  explicit LogParts(LogPartReader read) : read_(std::move(read)) {}

  xaml::UIElement GetElement(const xaml::ElementFactoryGetArgs& args) {
    const int64_t index = winrt::unbox_value<int64_t>(args.Data());
    controls::TextBlock text{nullptr};
    if (free_.empty()) {
      text = kit::MakeText(L"KitCodeTextStyle", {});
    } else {
      text = std::move(free_.back());
      free_.pop_back();
    }
    text.Tag(winrt::box_value(index));
    text.MinHeight(kPartHeight);
    read_(index, [weak = winrt::make_weak(text), index](const std::string& part) {
      const controls::TextBlock text = weak.get();
      // it may draw another part by now
      if (!text || winrt::unbox_value_or<int64_t>(text.Tag(), -1) != index) return;
      // the end of its last line is where the next part begins
      const bool ended = !part.empty() && part.back() == '\n';
      text.Text(winrt::to_hstring(std::string_view(part).substr(0, part.size() - (ended ? 1 : 0))));
      text.MinHeight(0);
    });
    return text;
  }

  void RecycleElement(const xaml::ElementFactoryRecycleArgs& args) {
    const auto text = args.Element().as<controls::TextBlock>();
    text.Tag(nullptr);
    text.Text(kit::hstring{});
    free_.push_back(text);
  }

 private:
  const LogPartReader read_;
  std::vector<controls::TextBlock> free_;
};

}  // namespace

kit::FrameworkElement MakeLogText(int64_t partCount, LogPartReader read) {
  std::vector<IInspectable> parts;
  for (int64_t index = 0; index < partCount; ++index) parts.push_back(winrt::box_value(index));
  controls::ItemsRepeater repeater;
  repeater.ItemTemplate(winrt::make<LogParts>(std::move(read)));
  repeater.ItemsSource(winrt::single_threaded_vector<IInspectable>(std::move(parts)));
  return repeater;
}

}  // namespace urnw::sidecar::support
