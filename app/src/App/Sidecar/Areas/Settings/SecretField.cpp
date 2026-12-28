// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/SecretField.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>

#include "PageContext.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace automation = winrt::Microsoft::UI::Xaml::Automation;

namespace {

// the kit's Field has the same
constexpr double kFieldGap = kit::kSpaceXs;
constexpr double kShowGap = kit::kSpaceS;
constexpr wchar_t kGlyphShow[] = L"\uE7B3";

}  // namespace

SecretBytes::SecretBytes(std::wstring_view text) {
  if (text.empty()) return;
  const int count = static_cast<int>(text.size());
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), count, nullptr, 0, nullptr, nullptr);
  if (size <= 0) return;
  // its whole size at once: a buffer that grows leaves its last one behind
  bytes_.resize(static_cast<size_t>(size));
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), count, reinterpret_cast<char*>(bytes_.data()), size, nullptr, nullptr);
}

SecretBytes::~SecretBytes() {
  if (!bytes_.empty()) ::SecureZeroMemory(bytes_.data(), bytes_.size());
}

SecretField::SecretField(Settings settings) : settings_(std::move(settings)) {
  root_.Spacing(kFieldGap);
  label_.Style(kit::StyleOf(L"KitDetailTextStyle"));
  label_.TextWrapping(xaml::TextWrapping::Wrap);
  // the box says it
  automation::AutomationProperties::SetAccessibilityView(label_, automation::Peers::AccessibilityView::Raw);
  box_.Style(kit::StyleOf(L"KitFieldSecretStyle"));
  box_.PasswordRevealMode(controls::PasswordRevealMode::Hidden);
  box_.PasswordChanged(Living([this](const auto&, const auto&) {
    const bool empty = box_.Password().empty();
    if (std::exchange(empty_, empty) != empty && settings_.changed) settings_.changed();
  }));
  box_.KeyDown(Living([this](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
    if (args.Key() != winrt::Windows::System::VirtualKey::Enter || !settings_.entered) return;
    args.Handled(true);
    settings_.entered();
  }));
  box_.GotFocus(Living([this](const auto&, const auto&) { Edge(true); }));
  box_.LostFocus(Living([this](const auto&, const auto&) { Edge(false); }));
  if (settings_.canShow) {
    show_ = controls::Primitives::ToggleButton();
    show_.Style(kit::StyleOf(L"KitFieldShowStyle"));
    show_.Content(winrt::box_value(kGlyphShow));
    automation::AutomationProperties::SetName(show_, pages::Loc("show"));
    controls::ToolTipService::SetToolTip(show_, winrt::box_value(pages::Loc("show")));
    show_.Click(Living([this](const auto&, const auto&) {
      const auto on = show_.IsChecked();
      SetShown(on && on.Value());
    }));
    controls::Grid line;
    line.ColumnSpacing(kShowGap);
    controls::ColumnDefinition beside;
    beside.Width(xaml::GridLengthHelper::Auto());
    line.ColumnDefinitions().Append(controls::ColumnDefinition());
    line.ColumnDefinitions().Append(beside);
    controls::Grid::SetColumn(show_, 1);
    line.Children().Append(box_);
    line.Children().Append(show_);
    frame_.Child(line);
  } else {
    frame_.Child(box_);
  }
  Edge(false);
  root_.Children().Append(label_);
  root_.Children().Append(frame_);
  root_.Children().Append(line_);
}

void SecretField::Edge(bool focused) const {
  frame_.Style(kit::StyleOf(focused ? L"KitFieldFrameFocusedStyle" : L"KitFieldFrameStyle"));
}

void SecretField::SetShown(bool shown) {
  if (std::exchange(shown_, shown) == shown) return;
  box_.PasswordRevealMode(shown ? controls::PasswordRevealMode::Visible : controls::PasswordRevealMode::Hidden);
  if (settings_.changed) settings_.changed();
}

void SecretField::Hide() {
  if (show_) show_.IsChecked(false);
  SetShown(false);
}

kit::Item SecretField::Of(const std::string& key, const kit::hstring& label, const kit::hstring& line, kit::Tone tone,
                          bool enabled) const {
  return {.key = key,
          .part = kit::Custom{
              .make = [root = root_]() -> kit::FrameworkElement { return root; },
              .update =
                  [key, label, line, tone, enabled, name = label_, box = box_, under = line_](const kit::FrameworkElement&) {
                    kit::SetText(name, label);
                    automation::AutomationProperties::SetName(box, label);
                    automation::AutomationProperties::SetAutomationId(box, L"sidecar." + winrt::to_hstring(key));
                    automation::AutomationProperties::SetHelpText(box, line);
                    box.IsEnabled(enabled);
                    const bool isNew = under.Text() != line;
                    under.Style(kit::StyleOf(ToneStyleKey(tone)));
                    under.TextWrapping(xaml::TextWrapping::Wrap);
                    kit::SetText(under, line);
                    under.Visibility(line.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                    if (isNew && !line.empty() && tone == kit::Tone::Danger) Announce(under);
                  }}};
}

SecretPtr SecretField::Read() const {
  return std::make_shared<const SecretBytes>(std::wstring_view{box_.Password()});
}

SecretPtr SecretField::Take() {
  SecretPtr taken = Read();
  Clear();
  return taken;
}

void SecretField::Clear() {
  // the event that says so comes a turn later, and may find nobody
  empty_ = true;
  if (!box_.Password().empty()) box_.Password(L"");
}

}  // namespace urnw::sidecar::settings
