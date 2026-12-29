// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ExtenderPanel.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "ExtenderRingGeometry.h"
#include "PageContext.h"     // pages::Loc
#include "SettingsSheets.h"  // rows::Lookup
#include "UrColors.h"
#include "UrComponents.h"  // kit::kPaneInset

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;

namespace urnw {
namespace {

// wingdi.h declares ::Ellipse; alias the XAML shape so unqualified lookup under
// the using-directives stays unambiguous (ConnectCanvas.cpp does the same)
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
namespace automation = winrt::Microsoft::UI::Xaml::Automation;
namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;

// The panel's rings are NOT the hero's dots: there is no grid cell here to
// inherit a size from, and a ring at the hero's ~18px cell would be a smudge in
// a text row. 12px with K2's own 2px stroke is one text line tall, which is what
// lets a row of them sit beside the count without changing the row's height.
constexpr double kRingDiameter = 12.0;
constexpr double kRingGap = 4.0;
// the gossip status dot, the same 8px as the connect status line's
constexpr double kStatusDot = 8.0;

// The connect status line's own triple (ConnectPage::ApplyStatus), so a green
// dot means the same thing everywhere in this window. Tokens, so the dot's
// brush follows the theme.
colors::ThemeColor ColorForTone(GossipTone tone) {
  switch (tone) {
    case GossipTone::Green: return colors::kUrGreen;
    case GossipTone::Yellow: return colors::kStatusConnecting;
    case GossipTone::Red: break;
  }
  return colors::kUrCoral;
}

TextBlock MakeLabel(double fontSize, Brush const& brush) {
  TextBlock tb;
  tb.FontSize(fontSize);
  tb.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  if (brush) tb.Foreground(brush);
  tb.VerticalAlignment(VerticalAlignment::Center);
  return tb;
}

}  // namespace

ExtenderPanel::ExtenderPanel(Grid const& host) { BuildVisuals(host); }

void ExtenderPanel::BuildVisuals(Grid const& host) {
  mutedBrush_ = colors::MutedBrush();
  faintBrush_ = colors::FaintBrush();

  // A plain pane row on the same inset as the transport bar and the histogram,
  // and NOT a Button: K4 says tapping does nothing and there is no details
  // panel, so there must be nothing here that looks pressable.
  root_ = StackPanel();
  root_.Spacing(4);
  root_.Padding(Thickness{urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8});
  root_.HorizontalAlignment(HorizontalAlignment::Stretch);

  title_ = MakeLabel(11, mutedBrush_);
  title_.HorizontalAlignment(HorizontalAlignment::Left);
  title_.Margin(Thickness{0, 0, 0, 4});
  root_.Children().Append(title_);

  // K4's order is left to right: the rings, then "N of M", then the gossip dot
  // with its word and rate. The gossip group is pushed to the right edge, which
  // is this pane's own key/value rhythm (every row above it puts its figure
  // there) and keeps the reading order K4 asks for.
  Grid line;
  ColumnDefinition c0, c1, c2;
  c0.Width(GridLength{0, GridUnitType::Auto});
  c1.Width(GridLength{0, GridUnitType::Auto});
  c2.Width(GridLength{1, GridUnitType::Star});
  line.ColumnDefinitions().Append(c0);
  line.ColumnDefinitions().Append(c1);
  line.ColumnDefinitions().Append(c2);
  line.ColumnSpacing(8);

  ringRow_ = StackPanel();
  ringRow_.Orientation(Orientation::Horizontal);
  ringRow_.Spacing(kRingGap);
  ringRow_.VerticalAlignment(VerticalAlignment::Center);
  ringRow_.IsHitTestVisible(false);
  Grid::SetColumn(ringRow_, 0);
  line.Children().Append(ringRow_);

  countText_ = MakeLabel(12, mutedBrush_);
  Grid::SetColumn(countText_, 1);
  line.Children().Append(countText_);

  gossipRow_ = StackPanel();
  gossipRow_.Orientation(Orientation::Horizontal);
  gossipRow_.Spacing(8);
  gossipRow_.HorizontalAlignment(HorizontalAlignment::Right);
  gossipRow_.VerticalAlignment(VerticalAlignment::Center);
  gossipDot_ = ShapeEllipse();
  gossipDot_.Width(kStatusDot);
  gossipDot_.Height(kStatusDot);
  gossipDot_.VerticalAlignment(VerticalAlignment::Center);
  gossipDot_.IsHitTestVisible(false);
  gossipDot_.Fill(colors::MakeBrush(ColorForTone(GossipTone::Red)));
  gossipRow_.Children().Append(gossipDot_);
  gossipText_ = MakeLabel(12, mutedBrush_);
  gossipRow_.Children().Append(gossipText_);
  eventsText_ = MakeLabel(11, faintBrush_);
  gossipRow_.Children().Append(eventsText_);
  Grid::SetColumn(gossipRow_, 2);
  line.Children().Append(gossipRow_);

  root_.Children().Append(line);

  // The always use extenders switch (sdk EXTENDER-ALWAYS.md) under the rows:
  // the label over its help line on the left and the switch on the right, as
  // the connect options' switch rows are laid out. Unlike the rows above, the
  // switch is pressable; nothing else here is.
  Grid alwaysRow;
  alwaysRow.Margin(Thickness{0, 8, 0, 0});
  alwaysRow.ColumnSpacing(8);
  ColumnDefinition a0, a1;
  a0.Width(GridLength{1, GridUnitType::Star});
  a1.Width(GridLength{0, GridUnitType::Auto});
  alwaysRow.ColumnDefinitions().Append(a0);
  alwaysRow.ColumnDefinitions().Append(a1);
  StackPanel alwaysText;
  alwaysText.Spacing(1);
  alwaysText.VerticalAlignment(VerticalAlignment::Center);
  alwaysLabel_ = TextBlock();
  alwaysLabel_.Style(rows::Lookup(L"UrRowTitleStyle"));
  alwaysText.Children().Append(alwaysLabel_);
  alwaysHelp_ = TextBlock();
  alwaysHelp_.Style(rows::Lookup(L"UrRowNoteStyle"));
  // the help line wraps rather than trims, as Fixed IP's note does
  alwaysHelp_.TextWrapping(TextWrapping::Wrap);
  alwaysHelp_.TextTrimming(TextTrimming::None);
  alwaysText.Children().Append(alwaysHelp_);
  Grid::SetColumn(alwaysText, 0);
  alwaysRow.Children().Append(alwaysText);
  alwaysToggle_ = ToggleSwitch();
  alwaysToggle_.Style(rows::Lookup(L"UrSwitchToggleStyle"));
  alwaysToggle_.Width(44);
  alwaysToggle_.Toggled([this](IInspectable const&, RoutedEventArgs const&) {
    OnAlwaysUseExtendersToggled();
  });
  Grid::SetColumn(alwaysToggle_, 1);
  alwaysRow.Children().Append(alwaysToggle_);
  root_.Children().Append(alwaysRow);

  // While the switch is on and no extender answers, nothing connects: the line
  // says why, in the colour of a disconnected gossip network (its coral as
  // text, which the light theme darkens to read), and a screen reader hears it
  // when it appears.
  unreachableText_ = MakeLabel(12, colors::MakeBrush(colors::kErrorText));
  unreachableText_.TextWrapping(TextWrapping::Wrap);
  unreachableText_.Visibility(Visibility::Collapsed);
  automation::AutomationProperties::SetLiveSetting(unreachableText_,
                                                   peers::AutomationLiveSetting::Polite);
  root_.Children().Append(unreachableText_);

  host.Children().Append(root_);
  built_ = true;
  ApplyStrings();  // which also runs the first Rebuild
}

void ExtenderPanel::ApplyStrings() {
  if (!built_) return;
  const hstring title = pages::Loc("extenders");
  title_.Text(title);
  automation::AutomationProperties::SetName(root_, title);
  // the rings and the dot say nothing on their own; these are what a screen
  // reader reads in their place
  automation::AutomationProperties::SetName(ringRow_, pages::Loc("active_extenders"));
  automation::AutomationProperties::SetName(gossipRow_, pages::Loc("gossip_network"));
  alwaysLabel_.Text(pages::Loc("always_use_extenders"));
  alwaysHelp_.Text(pages::Loc("always_use_extenders_help"));
  // a UrSwitchToggleStyle switch has empty On/Off content, so it is named here
  automation::AutomationProperties::SetName(alwaysToggle_, pages::Loc("always_use_extenders"));
  automation::AutomationProperties::SetHelpText(alwaysToggle_,
                                                pages::Loc("always_use_extenders_help"));
  unreachableText_.Text(pages::Loc("no_extender_reachable"));
  Rebuild();
}

void ExtenderPanel::SetStatus(ExtenderStatusView const& status) {
  // every status, even one the rows would not redraw for, can agree with what
  // the switch holds
  const AlwaysUseExtendersToggle toggle =
      alwaysUseExtenders_.WithStatus(status.alwaysUseExtenders);
  const bool toggleChanged = toggle != alwaysUseExtenders_;
  alwaysUseExtenders_ = toggle;
  ExtenderPanelModel model = ExtenderPanelModelFor(status);
  if (model == model_) {
    if (toggleChanged) ApplyAlwaysUseExtenders();
    return;
  }
  model_ = std::move(model);
  Rebuild();
}

void ExtenderPanel::SeedAlwaysUseExtenders(bool value) {
  alwaysUseExtenders_ = alwaysUseExtenders_.Seeded(value);
  ApplyAlwaysUseExtenders();
}

void ExtenderPanel::OnAlwaysUseExtendersToggled() {
  if (applyingAlwaysUseExtenders_) return;
  const bool on = alwaysToggle_.IsOn();
  alwaysUseExtenders_ = alwaysUseExtenders_.Tapped(on);
  ApplyAlwaysUseExtenders();
  if (onAlwaysUseExtenders_) onAlwaysUseExtenders_(on);
}

void ExtenderPanel::ApplyAlwaysUseExtenders() {
  if (!built_) return;
  if (alwaysToggle_.IsOn() != alwaysUseExtenders_.on) {
    applyingAlwaysUseExtenders_ = true;
    alwaysToggle_.IsOn(alwaysUseExtenders_.on);
    applyingAlwaysUseExtenders_ = false;
  }
  unreachableText_.Visibility(
      alwaysUseExtenders_.NoExtenderReachableShown(model_.noExtenderReachable)
          ? Visibility::Visible
          : Visibility::Collapsed);
}

void ExtenderPanel::Rebuild() {
  if (!built_) return;
  RebuildRings();

  // "{0} of {1}": N is the addresses carrying a live connection right now, M is
  // every usable directory entry (K4, K5). It is faint rather than muted when
  // there is nothing at all, so "0 of 0" does not read as a figure to act on.
  countText_.Text(hstring{urnw::Format("extenders_active_of_reserve", model_.activeCount,
                                       model_.reserveCount)});
  countText_.Foreground(0 < model_.reserveCount ? mutedBrush_ : faintBrush_);

  gossipDot_.Fill(colors::MakeBrush(ColorForTone(model_.tone)));
  gossipText_.Text(pages::Loc(model_.stateKey));
  eventsText_.Text(
      hstring{urnw::Plural("gossip_events_per_minute", model_.eventCountLastMinute)});
  ApplyAlwaysUseExtenders();
}

void ExtenderPanel::RebuildRings() {
  ringRow_.Children().Clear();
  for (ExtenderMark const& mark : model_.activeMarks) {
    // one ring, K2's stroke, K3's colour drawn as the SDK gave it; an address
    // the SDK sent no colour for is muted rather than painted a hue this app
    // invented
    ShapeEllipse ring;
    ring.Width(kRingDiameter - kExtenderRingStroke);
    ring.Height(kRingDiameter - kExtenderRingStroke);
    ring.StrokeThickness(kExtenderRingStroke);
    ExtenderRgb rgb{};
    Brush stroke = mutedBrush_;
    if (ParseExtenderColorHex(mark.colorHex, rgb)) {
      stroke = SolidColorBrush(winrt::Windows::UI::Color{255, rgb.r, rgb.g, rgb.b});
    }
    ring.Stroke(stroke);
    ring.VerticalAlignment(VerticalAlignment::Center);
    ring.IsHitTestVisible(false);
    // the address itself, for the one reader who wants to know WHICH extender
    automation::AutomationProperties::SetName(ring, pages::H(mark.ip));
    ringRow_.Children().Append(ring);
  }
  // an empty ring row still occupies its column's spacing; collapse it so the
  // count sits where it would with no extenders at all
  ringRow_.Visibility(model_.activeMarks.empty() ? Visibility::Collapsed
                                                 : Visibility::Visible);
}

}  // namespace urnw
