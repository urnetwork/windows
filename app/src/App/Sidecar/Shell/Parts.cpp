// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Parts.h"

#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace peers = xaml::Automation::Peers;

namespace {

constexpr double kEdge = 16;
// as wide as the kit's lists and pages
constexpr double kReadableWidth = 640;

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

void SheetSlot::Show(const kit::FrameworkElement& over, const ScreenContext& context, const kit::hstring& title,
                     std::vector<kit::Item> items, kit::Action action, std::function<void()> left,
                     std::string asked) {
  if (sheet_) {
    column_->Show(std::move(items));
    SetAction(std::move(action), asked);
    return;
  }
  const xaml::XamlRoot root = over.XamlRoot();
  if (closing_ || !root) {
    next_ = [this, over, context, title, items = std::move(items), action = std::move(action),
             left = std::move(left), asked = std::move(asked)] {
      Show(over, context, title, items, action, left, asked);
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
  column_ = kit::Column::Make(kit::Surface::Sheet);
  column_->Show(std::move(items));
  read_ = std::make_unique<ReadThrough>(column_->root().as<controls::ScrollViewer>(), [this] { DrawAction(); },
                                        ReadThrough::On::Sheet);
  const int64_t number = *number_;
  sheet_ = kit::Sheet::Make(root, title, column_, {},
                            [this, alive = std::weak_ptr<int64_t>(number_), number] {
                              if (alive.lock()) Closed(number);
                            },
                            read_->root());
  SetAction(std::move(action), asked);
  if (!context.show(sheet_->dialog())) Left(number);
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
