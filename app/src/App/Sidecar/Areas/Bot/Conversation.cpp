// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/Conversation.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

// the fade where a part goes on under its edge
constexpr double kCutHeight = 24;
// of the next card, with the space between them
constexpr double kMoreInView = 20;
// under the thread's last line
constexpr double kThreadEnd = kit::kSpaceL;

controls::RowDefinition RowOf(xaml::GridUnitType unit) {
  controls::RowDefinition row;
  row.Height(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return row;
}

// Another child for `place`, which lets go of the one it has first: an element has one
// parent.
void Put(const controls::Border& place, const xaml::UIElement& child) {
  if (place.Child() != child) place.Child(child);
}

// How far under the top of `page` a part of it begins.
double TopIn(const kit::FrameworkElement& page, const kit::FrameworkElement& part) {
  double top = 0;
  for (xaml::DependencyObject at = part; at && at != page; at = xaml::Media::VisualTreeHelper::GetParent(at)) {
    if (const auto element = at.try_as<xaml::UIElement>()) top += element.ActualOffset().y;
  }
  return top;
}

}  // namespace

Conversation::Conversation(const kit::FrameworkElement& page, const kit::FrameworkElement& thread,
                           const kit::FrameworkElement& composer, std::function<void()> resized)
    : page_(page), resized_(std::move(resized)), cards_([this] { Fit(); }), composer_(composer) {
  for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
    root_.RowDefinitions().Append(RowOf(unit));
  }
  controls::StackPanel top;
  top.Children().Append(overTop_);
  top.Children().Append(leadOver_);
  leadOver_.Padding(xaml::ThicknessHelper::FromLengths(0, kTight, 0, 0));

  controls::StackPanel waits;
  waits.Spacing(kit::kSpaceM);
  waits.Children().Append(cards_.root());
  waits.Children().Append(leadWaiting_);
  waits.Children().Append(overWaiting_);
  waiting_.Content(waits);
  footView_.Content(foot_->root());
  for (const auto& view : {waiting_, footView_}) {
    view.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    view.HorizontalScrollMode(controls::ScrollMode::Disabled);
    view.ViewChanged(Living([this](const auto&, const auto&) { ShowCuts(); }));
    view.RegisterPropertyChangedCallback(controls::ScrollViewer::ScrollableHeightProperty(),
                                         Living([this](const auto&, const auto&) { ShowCuts(); }));
  }
  const auto cuts = [](const controls::Grid& side, const controls::ScrollViewer& view, const controls::Border& cut) {
    cut.Style(kit::StyleOf(L"KitCutStyle"));
    cut.Height(kCutHeight);
    cut.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    SetShown(cut, false);
    side.Children().Append(view);
    side.Children().Append(cut);
  };
  cuts(waitingSide_, waiting_, waitingCut_);
  cuts(footSide_, footView_, footCut_);

  controls::StackPanel bottom;
  bottom.Spacing(kTight);
  bottom.Children().Append(waitingSide_);
  bottom.Children().Append(footSide_);
  bottom.Children().Append(composer_);

  // at the width the thread's rows have
  const auto place = [this](const controls::Border& side, const kit::FrameworkElement& element, int row, double below) {
    element.MaxWidth(kReadableWidth);
    side.Padding(xaml::ThicknessHelper::FromLengths(kEdge, 0, kEdge, below));
    side.Child(element);
    controls::Grid::SetRow(side, row);
    root_.Children().Append(side);
  };
  controls::Grid::SetRow(thread, 1);
  root_.Children().Append(thread);
  // the rows end short of what stands over them
  place(topSide_, top, 0, kTight);
  place(controls::Border(), bottom, 2, kEdge);
  ShowLead({});
  ShowWaiting({});
  ShowFoot({});
  const kit::FrameworkElement around[] = {topSide_, footSide_, composer_};
  for (const kit::FrameworkElement& part : around) {
    part.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { Fit(); }));
  }
  page_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { Resize(); }));
}

void Conversation::ShowLead(std::vector<kit::Item> items) {
  hasLead_ = !items.empty();
  lead_->Show(std::move(items));
  Place();
}

void Conversation::ShowWaiting(const std::vector<WaitingCard>& cards) {
  hasCards_ = !cards.empty();
  hasMoreCards_ = 1 < cards.size();
  cards_.Show(cards);
  Place();
}

void Conversation::ShowFoot(std::vector<kit::Item> items) {
  const bool has = !items.empty();
  // it stands before its lines do, or a screen reader isn't told of a new one
  SetShown(footSide_, has);
  foot_->Show(std::move(items));
  Fit();
}

void Conversation::ShowComposer(bool shows) { SetShown(composer_, shows); }

void Conversation::Resize() {
  width_ = page_.ActualWidth();
  const double room = RoomFor(page_.ActualHeight());
  short_ = room < kShortHeight;
  low_ = room < kLowHeight;
  cards_.SetLow(low_);
  Place();
  if (resized_) resized_();
}

// In a low window the lead stands over the field. Where a decision waits there, it has
// the room: what is over the thread goes under it too, a turn of the wheel or a press of
// Tab away.
void Conversation::Place() {
  const bool under = low_ && hasCards_;
  const kit::FrameworkElement lead = lead_->root();
  Put(low_ ? leadOver_ : leadWaiting_, nullptr);
  Put(low_ ? leadWaiting_ : leadOver_, lead);
  Put(under ? overTop_ : overWaiting_, nullptr);
  Put(under ? overWaiting_ : overTop_, over_);
  SetShown(leadOver_, hasLead_ && !low_);
  SetShown(leadWaiting_, hasLead_ && low_);
  SetShown(overWaiting_, under);
  SetShown(waitingSide_, hasCards_ || (hasLead_ && low_));
  Fit();
}

// What waits on the person has the larger share, and neither has more than it needs. Two
// whole lines of the thread stay in view. Where a card has no room beside them, the edge
// of the next card goes first, and then the second line of its text. Its warning and its
// buttons always stand. What is over the thread and stands under the card shows no edge:
// it would look like a drawing fault (coordinator, 2026-12-24).
void Conversation::Fit() {
  const double page = page_.ActualHeight();
  // it has no size before it stands in the window
  if (page <= 0) return;
  const bool waits = hasCards_ || (hasLead_ && low_);
  footView_.MaxHeight(page * (waits ? 0.2 : 0.4));

  const auto takes = [](const kit::FrameworkElement& part) {
    return part.Visibility() == xaml::Visibility::Visible ? part.ActualHeight() + kTight : 0;
  };
  // by the page's height: this one's own grows with a card that is too tall for it
  const double left = page - TopIn(page_, root_) - topSide_.ActualHeight() - takes(footSide_) - takes(composer_) -
                      kEdge - LinesHigh(2) - kThreadEnd;
  double more = hasMoreCards_ ? kMoreInView : 0;
  if (left < cards_.least(2) + more) more = 0;
  const double least = cards_.least(left < cards_.least(2) ? 1 : 2);
  // a foot of one line leaves the card its half
  const double share = low_ ? 1 : std::clamp(0.55 - takes(footSide_) / page, 0.35, 0.5);
  const double most = std::max(std::min(page * share, left), least + more);
  waiting_.MaxHeight(most);
  cards_.SetRoom(most - more);
  ShowCuts();
}

// A card says itself that it goes on, and what stands under it shows no edge.
void Conversation::ShowCuts() {
  const auto goesOn = [](const controls::ScrollViewer& view) {
    return view.VerticalOffset() + 1 < view.ScrollableHeight();
  };
  SetShown(waitingCut_, !hasCards_ && goesOn(waiting_));
  SetShown(footCut_, goesOn(footView_));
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
