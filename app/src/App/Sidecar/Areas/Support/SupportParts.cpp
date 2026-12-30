// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportParts.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.h>

#include "PageContext.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::support {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using controls::TextBlock;
using pages::Loc;
using winrt::Windows::Foundation::IInspectable;
using xaml::Visibility;

namespace {

constexpr double kReadableWidth = 720;
constexpr double kTight = kit::kSpaceS;
// left free beside a message, so its side shows
constexpr double kFarSide = 48;
constexpr double kWorkingMark = kit::kRingSize;

void SetShown(const xaml::UIElement& element, bool shown) {
  element.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void SetText(const TextBlock& block, const hstring& text) {
  kit::SetText(block, text);
  SetShown(block, !text.empty());
}

}  // namespace

void LoadLook() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  // its styles stand on the kit's
  kit::Load();
  xaml::ResourceDictionary look;
  look.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Sidecar/Areas/Support/Support.xaml"));
  xaml::Application::Current().Resources().MergedDictionaries().Append(look);
}

controls::Button MakeIconButton(const hstring& glyph, const hstring& name, std::function<void()> run) {
  controls::Button button;
  button.Style(kit::StyleOf(L"KitIconButtonStyle"));
  button.Content(kit::MakeGlyph(glyph));
  xaml::Automation::AutomationProperties::SetName(button, name);
  controls::ToolTipService::SetToolTip(button, winrt::box_value(name));
  button.Click([run = std::move(run)](const IInspectable&, const xaml::RoutedEventArgs&) {
    // its own copy: it may take this button away
    const std::function<void()> now = run;
    if (now) now();
  });
  return button;
}

Line::Line(const kit::Action& help, const wchar_t* styleKey) {
  root_.ColumnSpacing(kTight);
  controls::ColumnDefinition act;
  act.Width(xaml::GridLengthHelper::Auto());
  root_.ColumnDefinitions().Append(controls::ColumnDefinition());
  root_.ColumnDefinitions().Append(act);
  text_ = kit::MakeText(styleKey);
  text_.TextWrapping(xaml::TextWrapping::Wrap);
  text_.VerticalAlignment(xaml::VerticalAlignment::Center);
  root_.Children().Append(text_);
  if (!help.label.empty()) {
    help_ = kit::MakeButton(help, kit::Weight::Text);
    help_.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(help_, 1);
    root_.Children().Append(help_);
  }
  SetShown(root_, false);
}

void Line::Show(const hstring& text, bool helps, bool says) {
  SetShown(root_, !text.empty());
  if (help_) SetShown(help_, helps);
  if (text_.Text() == text) return;
  text_.Text(text);
  if (says && !text.empty()) Announce(text_);
}

SendButton::SendButton(std::function<void()> run) {
  send_ = kit::MakeButton({.label = Loc("send"), .run = std::move(run)}, kit::Weight::Primary);
  sending_.Width(kWorkingMark);
  sending_.Height(kWorkingMark);
  xaml::Automation::AutomationProperties::SetName(sending_, Loc("support_status_sending"));
  root_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  root_.Children().Append(send_);
  root_.Children().Append(sending_);
  Show(false, false);
}

void SendButton::Show(bool canSend, bool sending) {
  canSend_ = canSend && !sending;
  send_.IsEnabled(canSend_);
  // the words stay, unseen, so the button keeps its size
  send_.Opacity(sending ? 0 : 1);
  sending_.IsActive(sending);
  SetShown(sending_, sending);
}

MessageRow::MessageRow(Draw draw) : draw_(std::move(draw)) {
  root_.Spacing(kit::kSpaceXs);
  root_.MaxWidth(kReadableWidth);
  root_.Padding(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceXs, 0, kit::kSpaceXs));
  day_ = kit::MakeText(L"KitSectionTextStyle");
  day_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  day_.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceM, 0, kit::kSpaceS));
  sender_ = kit::MakeText(L"KitDetailTextStyle");
  text_ = kit::MakeText(L"KitBodyTextStyle");
  text_.IsTextSelectionEnabled(true);
  sent_ = kit::MakeText(L"KitDetailTextStyle");
  for (const TextBlock& block : {sender_, text_, sent_}) block.TextWrapping(xaml::TextWrapping::Wrap);
  controls::StackPanel words;
  words.Spacing(kit::kSpaceXs);
  words.Children().Append(text_);
  words.Children().Append(sent_);
  bubble_.Child(words);
  foot_.Orientation(controls::Orientation::Horizontal);
  foot_.Spacing(kTight);
  for (const xaml::UIElement& element : {xaml::UIElement{day_}, xaml::UIElement{sender_}, xaml::UIElement{bubble_},
                                         xaml::UIElement{foot_}}) {
    root_.Children().Append(element);
  }
}

bool MessageRow::Focus() { return menu_ && menu_.Focus(xaml::FocusState::Programmatic); }

void MessageRow::Set(const urnet::SidecarSupportRow& message, const hstring& day, const std::vector<hstring>& sent,
                     const Foot& foot) {
  const bool fromSupport = message.sender_id == urnet::SidecarSupportSenderSupport;
  const bool mine = message.sender_id == urnet::SidecarSupportSenderYou;
  const auto side = fromSupport ? xaml::HorizontalAlignment::Left : xaml::HorizontalAlignment::Right;
  sender_.HorizontalAlignment(side);
  bubble_.HorizontalAlignment(side);
  foot_.HorizontalAlignment(side);
  bubble_.Style(kit::StyleOf(mine          ? L"SupportBubbleMineStyle"
                             : fromSupport ? L"SupportBubbleStyle"
                                           : L"SupportBubbleAgentStyle"));
  bubble_.Margin(xaml::ThicknessHelper::FromLengths(fromSupport ? 0 : kFarSide, 0, fromSupport ? kFarSide : 0, 0));

  SetText(day_, day);
  SetText(sender_, message.shows_sender ? FactsLine({NameText(message.agent_name), SenderWords(message.sender_id)})
                                        : hstring{});
  SetText(text_, NameText(message.text));
  std::wstring lines;
  for (const hstring& line : sent) {
    if (!lines.empty()) lines += L"\n";
    lines += line;
  }
  SetText(sent_, hstring{lines});
  SetShown(bubble_, !text_.Text().empty() || !lines.empty());
  controls::ToolTipService::SetToolTip(
      bubble_, message.at_millis == 0 ? nullptr : winrt::box_value(InSentence(DateTimeText(message.at_millis))));
  SetFoot(foot);
  name_ = FactsLine({sender_.Text(), text_.Text(), sent_.Text(), foot.number, foot.status});
}

void MessageRow::SetFoot(const Foot& foot) {
  // a menu that is open closes with its button: it is made again only with the row
  foot_.Children().Clear();
  menu_ = nullptr;
  if (!foot.number.empty()) {
    const TextBlock number = kit::MakeText(L"KitDetailTextStyle", foot.number);
    number.VerticalAlignment(xaml::VerticalAlignment::Center);
    foot_.Children().Append(number);
  }
  if (!foot.status.empty()) foot_.Children().Append(kit::MakeChip(foot.status, foot.tone));
  if (foot.busy) {
    controls::ProgressRing working;
    working.Width(kWorkingMark);
    working.Height(kWorkingMark);
    xaml::Automation::AutomationProperties::SetName(working, Loc("support_status_sending"));
    foot_.Children().Append(working);
  } else if (!foot.menu.empty()) {
    menu_ = kit::MakeMenuButton(foot.menu);
    xaml::Automation::AutomationProperties::SetName(menu_, foot.menuName);
    controls::ToolTipService::SetToolTip(menu_, winrt::box_value(foot.menuName));
    foot_.Children().Append(menu_);
  }
  SetShown(foot_, 0 < foot_.Children().Size());
}

}  // namespace urnw::sidecar::support
