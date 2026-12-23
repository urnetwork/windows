// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/Conversation.h"

#include <utility>

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

controls::RowDefinition RowOf(xaml::GridUnitType unit) {
  controls::RowDefinition row;
  row.Height(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return row;
}

}  // namespace

Conversation::Conversation(const kit::FrameworkElement& page, const kit::FrameworkElement& thread,
                           const kit::FrameworkElement& composer, std::function<void()> resized)
    : page_(page), resized_(std::move(resized)), composer_(composer) {
  for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
    root_.RowDefinitions().Append(RowOf(unit));
  }
  controls::StackPanel top;
  top.Children().Append(over_);
  top.Children().Append(leadOver_);
  leadOver_.Padding(xaml::ThicknessHelper::FromLengths(0, kTight, 0, 0));

  controls::StackPanel waits;
  waits.Spacing(12);
  waits.Children().Append(leadWaiting_);
  waits.Children().Append(cards_.root());
  waiting_.Content(waits);
  footView_.Content(foot_->root());
  for (const auto& view : {waiting_, footView_}) {
    view.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    view.HorizontalScrollMode(controls::ScrollMode::Disabled);
  }

  controls::StackPanel bottom;
  bottom.Spacing(kTight);
  bottom.Children().Append(waiting_);
  bottom.Children().Append(footView_);
  bottom.Children().Append(composer_);

  // at the width the thread's rows have
  const auto place = [this](const kit::FrameworkElement& element, int row, double below) {
    element.MaxWidth(kReadableWidth);
    controls::Border side;
    side.Padding(xaml::ThicknessHelper::FromLengths(kEdge, 0, kEdge, below));
    side.Child(element);
    controls::Grid::SetRow(side, row);
    root_.Children().Append(side);
  };
  controls::Grid::SetRow(thread, 1);
  root_.Children().Append(thread);
  // the rows end short of what stands over them
  place(top, 0, kTight);
  place(bottom, 2, kEdge);
  leadOver_.Child(lead_->root());
  ShowLead({});
  ShowWaiting({});
  ShowFoot({});
  page_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { Resize(); }));
}

void Conversation::ShowLead(std::vector<kit::Item> items) {
  hasLead_ = !items.empty();
  lead_->Show(std::move(items));
  SetShown(leadOver_, hasLead_ && !low_);
  SetShown(leadWaiting_, hasLead_ && low_);
  SetShown(waiting_, hasCards_ || (hasLead_ && low_));
}

void Conversation::ShowWaiting(const std::vector<WaitingCard>& cards) {
  hasCards_ = !cards.empty();
  cards_.Show(cards);
  SetShown(waiting_, hasCards_ || (hasLead_ && low_));
  Fit();
}

void Conversation::ShowFoot(std::vector<kit::Item> items) {
  hasFoot_ = !items.empty();
  // it stands before its lines do, or a screen reader isn't told of a new one
  SetShown(footView_, hasFoot_);
  foot_->Show(std::move(items));
  Fit();
}

void Conversation::ShowComposer(bool shows) { SetShown(composer_, shows); }

void Conversation::Resize() {
  width_ = page_.ActualWidth();
  const bool low = page_.ActualHeight() < kLowHeight;
  if (std::exchange(low_, low) != low) {
    leadOver_.Child(nullptr);
    leadWaiting_.Child(nullptr);
    (low ? leadWaiting_ : leadOver_).Child(lead_->root());
    SetShown(leadOver_, hasLead_ && !low);
    SetShown(leadWaiting_, hasLead_ && low);
    SetShown(waiting_, hasCards_ || (hasLead_ && low));
  }
  Fit();
  if (resized_) resized_();
}

// What waits on the person has the larger share, and neither has more than it needs.
void Conversation::Fit() {
  const bool waits = hasCards_ || (hasLead_ && low_);
  const double height = page_.ActualHeight();
  // it has no size before it stands in the window
  if (height <= 0) return;
  waiting_.MaxHeight(height * (hasFoot_ ? 0.35 : 0.5));
  footView_.MaxHeight(height * (waits ? 0.2 : 0.4));
}

void OneSheet::Show(const kit::FrameworkElement& over, const ScreenContext& context, const std::string& wanted) {
  if (wanted != closed_) closed_.clear();
  if (!open_.empty() && open_ != wanted) {
    slot_.Close();
    open_.clear();
  }
  if (wanted.empty() || wanted == closed_) return;
  open_ = wanted;
  slot_.Show(over, context, make_(wanted), [this, wanted] {
    open_.clear();
    closed_ = wanted;
    left_(wanted);
  });
}

kit::Item NoticeItem(std::string key, const hstring& text, kit::Tone tone, std::function<void()> dismiss) {
  const auto make = [dismiss = std::move(dismiss)] {
    controls::Grid line;
    line.ColumnSpacing(kTight);
    controls::ColumnDefinition words;
    controls::ColumnDefinition button;
    button.Width(xaml::GridLengthHelper::Auto());
    line.ColumnDefinitions().Append(words);
    line.ColumnDefinitions().Append(button);
    const controls::TextBlock said = kit::MakeText(L"KitDetailTextStyle");
    said.VerticalAlignment(xaml::VerticalAlignment::Center);
    line.Children().Append(said);
    const controls::Button away = kit::MakeButton({.label = Loc("dismiss"), .run = dismiss}, kit::Weight::Text);
    controls::Grid::SetColumn(away, 1);
    line.Children().Append(away);
    // the first words are said once the line stands in the window
    said.Loaded([](const IInspectable& sender, const xaml::RoutedEventArgs&) {
      Announce(sender.as<kit::FrameworkElement>());
    });
    return line.as<kit::FrameworkElement>();
  };
  const auto update = [text, tone](const kit::FrameworkElement& element) {
    const auto said = element.as<controls::Grid>().Children().GetAt(0).as<controls::TextBlock>();
    if (said.Text() == text) return;
    said.Style(kit::StyleOf(ToneStyleKey(tone)));
    said.TextWrapping(xaml::TextWrapping::Wrap);
    said.Text(text);
    if (said.IsLoaded()) Announce(said);
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

kit::Item LineItem(std::string key, const hstring& text) {
  return {.key = std::move(key),
          .part = kit::Custom{.make =
                                  [] {
                                    const controls::TextBlock line = kit::MakeText(L"KitDetailTextStyle");
                                    line.TextWrapping(xaml::TextWrapping::NoWrap);
                                    line.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                                    return line.as<kit::FrameworkElement>();
                                  },
                              .update =
                                  [text](const kit::FrameworkElement& element) {
                                    SetWords(element.as<controls::TextBlock>(), text);
                                    controls::ToolTipService::SetToolTip(element, winrt::box_value(text));
                                  }}};
}

}  // namespace urnw::sidecar::bot
