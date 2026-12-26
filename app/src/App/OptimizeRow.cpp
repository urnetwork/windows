// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "OptimizeRow.h"

#include <memory>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "AdvancedPresentation.h"  // ProgressPercent, kNameSeparator
#include "Localization.h"
#include "PageContext.h"
#include "SettingsSheets.h"  // rows::Lookup
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::Microsoft::UI::Xaml::Automation::AutomationProperties;
using urnw::pages::Loc;

namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;
namespace shapes = winrt::Microsoft::UI::Xaml::Shapes;

namespace urnw {
namespace {

// the mark's side, the ring's too: the path data's own box, so it draws 1:1
constexpr double kMarkBox = 16;
constexpr double kMarkStroke = 1.5;
constexpr double kCheckStroke = 1.8;

// A mark as a stroked path. Path.Data's mini-language has no runtime parser a
// C++ caller can reach, so the element is loaded (ConnectorGlyph.h).
shapes::Path MakeMark(optimize::Mark mark) {
  const std::wstring markup =
      L"<Path xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='" +
      std::wstring{optimize::MarkPath(mark)} + L"'/>";
  auto path = Markup::XamlReader::Load(hstring{markup}).as<shapes::Path>();
  path.Stretch(Media::Stretch::None);
  path.StrokeStartLineCap(Media::PenLineCap::Round);
  path.StrokeEndLineCap(Media::PenLineCap::Round);
  path.StrokeLineJoin(Media::PenLineJoin::Round);
  const bool check = mark == optimize::Mark::Check;
  path.StrokeThickness(check ? kCheckStroke : kMarkStroke);
  path.Stroke(check ? colors::MakeBrush(colors::kUrGreen) : colors::MutedBrush());
  path.IsHitTestVisible(false);
  return path;
}

}  // namespace

OptimizeRow::OptimizeRow(std::function<void()> onTap) {
  line_ = Button();
  if (auto style = rows::Lookup(L"UrQuietLineButtonStyle")) line_.Style(style);
  Grid content;
  ColumnDefinition markColumn, textColumn;
  markColumn.Width(GridLength{0, GridUnitType::Auto});
  textColumn.Width(GridLength{1, GridUnitType::Star});
  content.ColumnDefinitions().Append(markColumn);
  content.ColumnDefinitions().Append(textColumn);
  content.ColumnSpacing(8);

  markBox_ = Grid();
  markBox_.Width(kMarkBox);
  markBox_.Height(kMarkBox);
  markBox_.VerticalAlignment(VerticalAlignment::Center);
  // the speed check's ring, at the mark's size; the line is named with its
  // percent
  ring_ = ProgressRing();
  ring_.Width(kMarkBox);
  ring_.Height(kMarkBox);
  ring_.MinWidth(kMarkBox);
  ring_.MinHeight(kMarkBox);
  ring_.Foreground(colors::MakeBrush(colors::kToggleAccent));
  ring_.Background(colors::MakeBrush(colors::kBorder));
  ring_.IsIndeterminate(false);
  ring_.Minimum(0);
  ring_.Maximum(100);
  ring_.IsActive(false);
  ring_.Visibility(Visibility::Collapsed);
  markBox_.Children().Append(ring_);
  AutomationProperties::SetAccessibilityView(ring_, peers::AccessibilityView::Raw);
  content.Children().Append(markBox_);

  text_ = TextBlock();
  text_.LineHeight(16);
  text_.VerticalAlignment(VerticalAlignment::Center);
  // a translation longer than the rail ends in an ellipsis; it never widens
  // the rail or takes a second line
  text_.TextWrapping(TextWrapping::NoWrap);
  text_.TextTrimming(TextTrimming::CharacterEllipsis);
  AutomationProperties::SetAccessibilityView(text_, peers::AccessibilityView::Raw);
  Grid::SetColumn(text_, 1);
  content.Children().Append(text_);
  line_.Content(content);

  AutomationProperties::SetLiveSetting(line_, peers::AutomationLiveSetting::Polite);
  // the keyboard reaches the line in every state it draws, and Enter acts only
  // where the sdk takes a tap
  line_.Click([this, onTap = std::move(onTap)](auto const&, auto const&) {
    if (!optimize::RowFor(snapshot_).tap || !onTap) return;
    tapped_ = true;
    onTap();
  });
  SetLineShows(line_, false);
}

void OptimizeRow::SetLineShows(Button const& line, bool shows) {
  line.Opacity(shows ? 1 : 0);
  line.IsHitTestVisible(shows);
  line.IsTabStop(shows);
  AutomationProperties::SetAccessibilityView(
      line, shows ? peers::AccessibilityView::Content : peers::AccessibilityView::Raw);
}

void OptimizeRow::Apply(optimize::Snapshot const& snapshot) {
  if (snapshot == snapshot_) return;
  const bool announces = optimize::Announces(snapshot_, snapshot, tapped_);
  // the tap is answered by the next state, whatever it is
  if (snapshot.state != optimize::kStateReady) tapped_ = false;
  snapshot_ = snapshot;
  Draw();
  if (!announces) return;
  // a live region speaks only when its peer raises the change
  if (auto peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(line_)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

void OptimizeRow::ApplyStrings() { Draw(); }

void OptimizeRow::Draw() {
  const optimize::Row row = optimize::RowFor(snapshot_);
  SetLineShows(line_, row.shows);
  const bool ring = row.mark == optimize::Mark::Ring;
  ring_.IsActive(ring);
  ring_.Visibility(ring ? Visibility::Visible : Visibility::Collapsed);
  if (!row.shows) return;
  const std::wstring words = row.key == optimize::kKeyRemoved
                                 ? urnw::Plural(row.key, snapshot_.removedCount)
                                 : std::wstring{Loc(row.key)};
  text_.Text(hstring{words});
  if (ring) ring_.Value(advanced::ProgressPercent(snapshot_.progress));
  if (row.mark != mark_) {
    mark_ = row.mark;
    if (icon_) {
      uint32_t at = 0;
      if (markBox_.Children().IndexOf(icon_, at)) markBox_.Children().RemoveAt(at);
      icon_ = nullptr;
    }
    if (!optimize::MarkPath(mark_).empty()) {
      icon_ = MakeMark(mark_);
      AutomationProperties::SetAccessibilityView(icon_, peers::AccessibilityView::Raw);
      markBox_.Children().Append(icon_);
    }
  }
  // the pointer's hover, tooltip and hand only where a tap acts; the line
  // keeps its place in the tab order, so a tap that turns it into the running
  // ring does not lose the keyboard's focus
  line_.IsHitTestVisible(row.tap);
  const hstring hint = row.tap ? Loc(optimize::kKeyHint) : hstring{};
  if (row.tap) {
    ToolTipService::SetToolTip(line_, box_value(hint));
  } else {
    ToolTipService::SetToolTip(line_, nullptr);
  }
  AutomationProperties::SetHelpText(line_, hint);
  // its words, with the percent while a run goes
  AutomationProperties::SetName(
      line_, ring ? hstring{words + std::wstring{advanced::kNameSeparator} +
                            std::to_wstring(optimize::SpokenPercent(snapshot_.progress)) + L"%"}
                  : hstring{words});
}

}  // namespace urnw
