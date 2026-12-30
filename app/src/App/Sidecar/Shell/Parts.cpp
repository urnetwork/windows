// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Parts.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "PageContext.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace peers = xaml::Automation::Peers;

namespace {

constexpr double kEdge = kit::kSpaceL;
// as wide as the kit's lists and pages
constexpr double kReadableWidth = kit::kReadableWidth;
constexpr double kGap = kit::kSpaceM;
// how much of the window what stays in view over a sheet's buttons may take
constexpr double kFootShare = 0.35;
constexpr double kLeastFoot = 72;
constexpr double kStepGap = kit::kSpaceS;

}  // namespace

const wchar_t* ToneStyleKey(kit::Tone tone) {
  switch (tone) {
    case kit::Tone::Info:
      return L"KitChipInfoTextStyle";
    case kit::Tone::Good:
      return L"KitChipGoodTextStyle";
    case kit::Tone::Caution:
      return L"KitChipCautionTextStyle";
    case kit::Tone::Danger:
      return L"KitChipDangerTextStyle";
    case kit::Tone::Neutral:
      break;
  }
  return L"KitDetailTextStyle";
}

void Announce(const kit::FrameworkElement& element) {
  xaml::Automation::AutomationProperties::SetLiveSetting(element, peers::AutomationLiveSetting::Polite);
  // one that no reader looked at yet has no peer
  if (!peers::AutomationPeer::ListenerExists(peers::AutomationEvents::LiveRegionChanged)) return;
  if (const auto peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(element)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

void AddSaid(std::vector<kit::Item>& items, const std::string& key, const kit::hstring& text, kit::Tone tone) {
  if (text.empty()) return;
  items.push_back({.key = key,
                   .part = kit::Custom{.make = [] { return kit::MakeText(L"KitDetailTextStyle"); },
                                       .update = [text, tone](const kit::FrameworkElement& element) {
                                         const auto line = element.as<controls::TextBlock>();
                                         line.Style(kit::StyleOf(ToneStyleKey(tone)));
                                         line.TextWrapping(xaml::TextWrapping::Wrap);
                                         if (line.Text() == text) return;
                                         line.Text(text);
                                         Announce(line);
                                       }}});
}

kit::Item StepperItem(std::string key, Stepper stepper) {
  const auto make = [step = std::move(stepper.step)]() -> kit::FrameworkElement {
    const controls::Button fewer =
        kit::MakeButton({.label = L"\x2212", .run = [step] { step(-1); }}, kit::Weight::Secondary);
    const controls::Button more = kit::MakeButton({.label = L"+", .run = [step] { step(1); }}, kit::Weight::Secondary);
    xaml::Automation::AutomationProperties::SetName(fewer, pages::Loc("advanced_fewer"));
    xaml::Automation::AutomationProperties::SetName(more, pages::Loc("advanced_more"));
    controls::StackPanel words;
    words.Children().Append(kit::MakeText(L"KitFigureTextStyle"));
    words.Children().Append(kit::MakeText(L"KitDetailTextStyle"));
    controls::StackPanel buttons;
    buttons.Orientation(controls::Orientation::Horizontal);
    buttons.Spacing(kStepGap);
    buttons.VerticalAlignment(xaml::VerticalAlignment::Center);
    buttons.Children().Append(fewer);
    buttons.Children().Append(more);
    controls::Grid line;
    controls::ColumnDefinition end;
    end.Width(xaml::GridLengthHelper::Auto());
    line.ColumnDefinitions().Append(controls::ColumnDefinition());
    line.ColumnDefinitions().Append(end);
    line.Children().Append(words);
    controls::Grid::SetColumn(buttons, 1);
    line.Children().Append(buttons);
    return line;
  };
  // each drawing updates the element that an earlier one made
  const auto update = [canLess = stepper.canLess, canMore = stepper.canMore, figure = std::move(stepper.figure),
                       words = std::move(stepper.words)](const kit::FrameworkElement& root) {
    const auto line = root.as<controls::Grid>();
    const auto texts = line.Children().GetAt(0).as<controls::StackPanel>();
    const auto shown = texts.Children().GetAt(0).as<controls::TextBlock>();
    if (shown.Text() != figure) {
      kit::SetText(shown, figure);
      Announce(shown);
    }
    kit::SetText(texts.Children().GetAt(1).as<controls::TextBlock>(), words);
    const auto buttons = line.Children().GetAt(1).as<controls::StackPanel>();
    buttons.Children().GetAt(0).as<controls::Button>().IsEnabled(canLess);
    buttons.Children().GetAt(1).as<controls::Button>().IsEnabled(canMore);
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

kit::Row FoldRow(std::string key, const kit::hstring& title, bool open, std::function<void()> toggle) {
  return {.key = std::move(key),
          .title = title,
          .whole = true,
          .end = kit::End::Act({.label = pages::Loc(open ? "bot_run_show_less" : "bot_run_show_more"),
                                .run = std::move(toggle)})};
}

FootedBody::FootedBody(const kit::FrameworkElement& scrolls) {
  controls::RowDefinition foot;
  foot.Height(xaml::GridLengthHelper::Auto());
  root_.RowDefinitions().Append(controls::RowDefinition());
  root_.RowDefinitions().Append(foot);
  root_.Children().Append(scrolls);
  foot_.MaxWidth(kReadableWidth + 2 * kEdge);
  foot_.Visibility(xaml::Visibility::Collapsed);
  controls::Grid::SetRow(foot_, 1);
  root_.Children().Append(foot_);
}

void FootedBody::SetFoot(const kit::FrameworkElement& foot, bool overButtons) {
  if (foot_.Child() != foot) foot_.Child(foot);
  foot_.Padding(xaml::ThicknessHelper::FromLengths(kEdge, kEdge, kEdge, overButtons ? 0 : kEdge));
  foot_.Visibility(foot ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
}

void SheetSlot::Show(const kit::FrameworkElement& over, const ScreenContext& context, SheetParts parts,
                     std::function<void()> left) {
  if (sheet_) {
    Draw(std::move(parts));
    return;
  }
  const xaml::XamlRoot root = over.XamlRoot();
  if (closing_ || !root) {
    next_ = [this, over, context, parts = std::move(parts), left = std::move(left)] {
      Show(over, context, parts, left);
    };
    if (!root) {
      // the screen is not in the window yet
      loaded_ = over.Loaded(winrt::auto_revoke, [this, alive = std::weak_ptr<int64_t>(number_)](const auto&,
                                                                                                const auto&) {
        if (alive.lock() && !closing_) Gone();
      });
    }
    return;
  }
  left_ = std::move(left);
  taken_ = false;
  column_ = kit::Column::Make(kit::Surface::Sheet);
  read_ = std::make_unique<ReadThrough>(column_->root().as<controls::ScrollViewer>(), [this] { DrawAction(); },
                                        ReadThrough::On::Sheet);
  foot_ = kit::Column::MakeHead();
  footPlace_ = controls::ScrollViewer();
  footPlace_.HorizontalScrollMode(controls::ScrollMode::Disabled);
  footPlace_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  footPlace_.Margin(xaml::ThicknessHelper::FromLengths(0, kGap, 0, 0));
  // what the sheet is about keeps the larger part of a low window
  footPlace_.MaxHeight(std::max(kLeastFoot, root.Size().Height * kFootShare));
  footPlace_.Content(foot_->root());
  controls::Grid body;
  controls::RowDefinition under;
  under.Height(xaml::GridLengthHelper::Auto());
  body.RowDefinitions().Append(controls::RowDefinition());
  body.RowDefinitions().Append(under);
  body.Children().Append(read_->root());
  controls::Grid::SetRow(footPlace_, 1);
  body.Children().Append(footPlace_);
  const int64_t number = *number_;
  sheet_ = kit::Sheet::Make(root, parts.title, column_, {},
                            [this, alive = std::weak_ptr<int64_t>(number_), number] {
                              if (alive.lock()) Closed(number);
                            },
                            body);
  Draw(std::move(parts));
  if (!context.show(sheet_->dialog())) Left(number);
}

void SheetSlot::Draw(SheetParts parts) {
  column_->Show(std::move(parts.items));
  footPlace_.Visibility(parts.foot.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
  foot_->Show(std::move(parts.foot));
  sheet_->SetTitle(parts.title);
  sheet_->SetLeave(parts.leave, parts.canLeave);
  sheet_->SetGivesOnce(parts.givesOnce && !taken_);
  SetAction(std::move(parts.action), parts.asked);
}

void SheetSlot::SetAction(kit::Action action, const std::string& asked) {
  action_ = std::move(action);
  if (action_.agrees) {
    read_->Ask(asked);
  } else {
    read_->Rest();
  }
  DrawAction();
}

void SheetSlot::DrawAction() {
  if (!sheet_) return;
  std::vector<kit::Action> actions{action_};
  read_->Hold(actions);
  sheet_->SetAction(std::move(actions[0]));
}

void SheetSlot::Taken() {
  taken_ = true;
  if (sheet_) sheet_->SetGivesOnce(false);
}

void SheetSlot::Close(std::function<void()> then) {
  next_ = nullptr;
  if (then) then_ = std::move(then);
  if (sheet_) {
    ++*number_;
    left_ = nullptr;
    column_ = nullptr;
    closing_ = true;
    std::exchange(sheet_, nullptr)->Close();
  }
  if (!closing_) Gone();
}

void SheetSlot::Closed(int64_t number) {
  closing_ = true;
  Left(number);
  // the window counts the dialog as open until this turn is over
  winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().TryEnqueue(
      winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
      [this, alive = std::weak_ptr<int64_t>(number_)] {
        if (alive.lock()) Gone();
      });
}

void SheetSlot::Left(int64_t number) {
  if (!sheet_ || number != *number_) return;
  ++*number_;
  sheet_ = nullptr;
  column_ = nullptr;
  const std::function<void()> left = std::exchange(left_, nullptr);
  if (left) left();
}

void SheetSlot::Gone() {
  closing_ = false;
  const std::function<void()> then = std::exchange(then_, nullptr);
  const std::function<void()> next = std::exchange(next_, nullptr);
  if (then) {
    then();
  } else if (next) {
    next();
  }
}

}  // namespace urnw::sidecar
