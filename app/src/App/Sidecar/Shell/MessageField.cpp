// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/MessageField.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// lines of text before it scrolls, each 20 high with 14 round them
constexpr int kLines = 6;

// The part of a field's template that shows its placeholder, null for none.
controls::TextBlock PlaceholderIn(const xaml::DependencyObject& from) {
  const int count = xaml::Media::VisualTreeHelper::GetChildrenCount(from);
  for (int i = 0; i < count; ++i) {
    const xaml::DependencyObject child = xaml::Media::VisualTreeHelper::GetChild(from, i);
    const auto block = child.try_as<controls::TextBlock>();
    if (block && block.Name() == L"PlaceholderTextContentPresenter") return block;
    if (const auto found = PlaceholderIn(child)) return found;
  }
  return nullptr;
}

}  // namespace

MessageField::MessageField(const kit::hstring& name, const kit::hstring& automationId, Acts acts)
    : acts_(std::move(acts)) {
  text_.Style(kit::StyleOf(L"KitFieldTextStyle"));
  text_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  // the frame shows the focus, and the text stands in the middle of one line
  text_.Resources().Insert(winrt::box_value(L"TextControlBorderThemeThicknessFocused"),
                           winrt::box_value(xaml::ThicknessHelper::FromUniformLength(0)));
  // The frame leaves little at its end, where another field has a button. Text against the
  // app's direction begins there: English in an Arabic app.
  text_.Padding(xaml::ThicknessHelper::FromLengths(0, kit::kFieldInset, kit::kSpaceS, kit::kFieldInset));
  text_.AcceptsReturn(true);
  text_.TextWrapping(xaml::TextWrapping::Wrap);
  text_.MaxHeight(kLines * kit::kBodyLine * std::max(1.0, kit::TextScale()) + 2 * kit::kFieldInset);
  controls::ScrollViewer::SetVerticalScrollBarVisibility(text_, controls::ScrollBarVisibility::Auto);
  SetName(name);
  xaml::Automation::AutomationProperties::SetAutomationId(text_, L"sidecar." + automationId);
  text_.TextChanged(Living([this](const auto&, const auto&) { OnText(); }));
  text_.TextCompositionStarted(Living([this](const auto&, const auto&) { composing_ = true; }));
  text_.TextCompositionEnded(Living([this](const auto&, const auto&) { composing_ = false; }));
  // before the field makes a new line of it
  text_.PreviewKeyDown(
      Living([this](const auto&, const xaml::Input::KeyRoutedEventArgs& args) { OnKey(args); }));
  // an empty field is one line high: with large text its placeholder wrapped to three
  text_.Loaded([](const auto& field, const auto&) {
    if (const controls::TextBlock placeholder = PlaceholderIn(field.template as<xaml::DependencyObject>())) {
      placeholder.TextWrapping(xaml::TextWrapping::NoWrap);
      placeholder.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    }
  });
  text_.GotFocus(Living([this](const auto&, const auto&) { ShowEdge(true); }));
  text_.LostFocus(Living([this](const auto&, const auto&) { ShowEdge(false); }));
  frame_.Child(text_);
  ShowEdge(false);
}

void MessageField::SetName(const kit::hstring& name, const kit::hstring& hint) {
  using xaml::Automation::AutomationProperties;
  const kit::hstring& shown = hint.empty() ? name : hint;
  if (text_.PlaceholderText() != shown) text_.PlaceholderText(shown);
  if (AutomationProperties::GetName(text_) != name) AutomationProperties::SetName(text_, name);
}

void MessageField::SetMuted(bool muted) {
  if (std::exchange(muted_, muted) == muted) return;
  text_.Style(kit::StyleOf(muted ? L"KitFieldMutedTextStyle" : L"KitFieldTextStyle"));
}

std::string MessageField::Text() const { return kit::WithLineFeeds(winrt::to_string(text_.Text())); }

void MessageField::SetText(const std::string& text) {
  if (Text() == text) return;
  told_ = text;
  text_.Text(winrt::to_hstring(text));
  text_.Select(static_cast<int32_t>(text_.Text().size()), 0);
}

void MessageField::SetText(const std::string& text, int32_t cursor) {
  SetText(text);
  text_.Select(cursor, 0);
}

void MessageField::OnText() {
  // the event comes a turn after the text: what this wrote itself is no edit
  const std::string text = Text();
  if (text == told_) return;
  told_ = text;
  if (acts_.edited) acts_.edited(text);
}

void MessageField::OnKey(const xaml::Input::KeyRoutedEventArgs& args) {
  using winrt::Windows::System::VirtualKey;
  // an input method's own Enter is its own
  if (args.Key() != VirtualKey::Enter || composing_) return;
  const auto shift = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift);
  if ((shift & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) ==
      winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) {
    return;
  }
  args.Handled(true);
  // the sdk decides whether there is a message to send: its last answer may be of the
  // letter before
  if (!text_.IsReadOnly() && !Text().empty() && acts_.entered) acts_.entered();
}

void MessageField::ShowEdge(bool focused) {
  frame_.Style(kit::StyleOf(focused ? L"KitFieldFrameFocusedStyle" : L"KitFieldFrameStyle"));
}

}  // namespace urnw::sidecar
