// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "AdvancedSheet.h"

#include <algorithm>
#include <chrono>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include <urnetwork_sdk.h>  // URNET_PAYWALL_FEATURE_*

#include "AdvancedPresentation.h"
#include "Localization.h"
#include "LocationFeed.h"  // TrimLocationQuery
#include "Log.h"
#include "PageContext.h"
#include "SettingsSheets.h"  // the row kit: MakeSheet, Lookup
#include "SheetFit.h"
#include "Strings.h"
#include "UrColors.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Windows::Foundation;

// Captures, as the other sheets have them: control handlers hold the sheet
// weakly, and the sdk's answers capture the dialog's DispatcherQueue and a
// weak_from_this and marshal before they touch anything.

namespace urnw {

namespace {

using winrt::Microsoft::UI::Xaml::Automation::AutomationProperties;
using urnw::pages::H;
using urnw::pages::Loc;

// Segoe Fluent Icons
constexpr wchar_t kFewerGlyph[] = L"\uE738";    // Remove
constexpr wchar_t kMoreGlyph[] = L"\uE710";     // Add
constexpr wchar_t kChevronGlyph[] = L"\uE76C";  // ChevronRight
constexpr wchar_t kBackGlyph[] = L"\uE72B";     // Back
constexpr wchar_t kCheckGlyph[] = L"\uE73E";    // CheckMark
constexpr wchar_t kRemoveGlyph[] = L"\uE711";   // Cancel

TextBlock Text(hstring const& text, double size, Media::Brush const& brush, bool wrap = false) {
  TextBlock block;
  block.Text(text);
  block.FontSize(size);
  block.Foreground(brush);
  block.TextWrapping(wrap ? TextWrapping::Wrap : TextWrapping::NoWrap);
  if (!wrap) block.TextTrimming(TextTrimming::CharacterEllipsis);
  block.VerticalAlignment(VerticalAlignment::Center);
  return block;
}

// a section's title
TextBlock SectionTitle(hstring const& text) {
  TextBlock title = Text(text, 15, colors::TextBrush());
  title.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
  return title;
}

// the line under a section that says what it does
TextBlock Note(hstring const& text) { return Text(text, 12, colors::MutedBrush(), true); }

FontIcon Glyph(wchar_t const* glyph, double size, Media::Brush const& brush) {
  FontIcon icon;
  icon.FontFamily(Media::FontFamily(kit::kIconFontFamily));
  icon.Glyph(glyph);
  icon.FontSize(size);
  icon.Foreground(brush);
  icon.VerticalAlignment(VerticalAlignment::Center);
  // the button it sits in carries the name
  AutomationProperties::SetAccessibilityView(icon, Automation::Peers::AccessibilityView::Raw);
  return icon;
}

// a stepper's − or +, named for a screen reader
Button StepButton(wchar_t const* glyph, hstring const& name) {
  Button button;
  button.Width(32);
  button.Height(32);
  button.Padding(Thickness{0, 0, 0, 0});
  button.Content(Glyph(glyph, 12, colors::TextBrush()));
  AutomationProperties::SetName(button, name);
  return button;
}

// a label on the left, a value and a chevron on the right, the whole row one
// button
Button ValueRow(hstring const& label, TextBlock& outValue) {
  Button row;
  if (auto style = rows::Lookup(L"UrPaneRowButtonStyle")) row.Style(style);
  row.MinHeight(40);
  Grid grid;
  grid.ColumnSpacing(10);
  ColumnDefinition text;
  text.Width(GridLength{1, GridUnitType::Star});
  ColumnDefinition value;
  value.Width(GridLengthHelper::Auto());
  ColumnDefinition chevron;
  chevron.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(text);
  grid.ColumnDefinitions().Append(value);
  grid.ColumnDefinitions().Append(chevron);
  TextBlock title = Text(label, 14, colors::TextBrush());
  grid.Children().Append(title);
  outValue = Text(hstring{}, 13, colors::MutedBrush());
  Grid::SetColumn(outValue, 1);
  grid.Children().Append(outValue);
  FontIcon icon = Glyph(kChevronGlyph, 12, colors::FaintBrush());
  Grid::SetColumn(icon, 2);
  grid.Children().Append(icon);
  row.Content(grid);
  AutomationProperties::SetName(row, label);
  return row;
}

// the Pro badge beside the exit type's title
Border ProBadge() {
  Border badge;
  badge.CornerRadius(CornerRadius{8, 8, 8, 8});
  badge.Padding(Thickness{7, 2, 7, 2});
  badge.VerticalAlignment(VerticalAlignment::Center);
  badge.BorderThickness(Thickness{1, 1, 1, 1});
  badge.BorderBrush(colors::ProGoldBrush());
  TextBlock words = Text(Loc("supporter"), 11, colors::ProGoldBrush());
  badge.Child(words);
  return badge;
}

// a label and a switch, with the line under the label
ToggleSwitch SwitchRow(Panel const& host, hstring const& label, hstring const& note) {
  Grid row;
  row.ColumnSpacing(12);
  ColumnDefinition text;
  text.Width(GridLength{1, GridUnitType::Star});
  ColumnDefinition control;
  control.Width(GridLengthHelper::Auto());
  row.ColumnDefinitions().Append(text);
  row.ColumnDefinitions().Append(control);
  StackPanel words;
  words.Spacing(2);
  words.VerticalAlignment(VerticalAlignment::Center);
  TextBlock title = Text(label, 14, colors::TextBrush(), true);
  words.Children().Append(title);
  if (!note.empty()) words.Children().Append(Note(note));
  row.Children().Append(words);
  ToggleSwitch toggle;
  if (auto style = rows::Lookup(L"UrSwitchToggleStyle")) toggle.Style(style);
  AutomationProperties::SetName(toggle, label);
  Grid::SetColumn(toggle, 1);
  row.Children().Append(toggle);
  host.Children().Append(row);
  return toggle;
}

// A place's name as a list shows it: a region or a city with its country.
hstring PlaceName(urnet::ConnectLocation const& location) {
  const std::string name = location.name.value_or(std::string());
  const std::string countryName = location.country.value_or(std::string());
  const bool country = location.location_type && *location.location_type == urnet::LocationTypeCountry;
  if (country || countryName.empty() || countryName == name) return H(name);
  return H(name + ", " + countryName);
}

// whether two places are one: the same id (SdkHost.cpp SamePlaces' test)
bool SamePlace(urnet::ConnectLocation const& a, urnet::ConnectLocation const& b) {
  if (!a.connect_location_id || !b.connect_location_id) return false;
  auto const& p = *a.connect_location_id;
  auto const& q = *b.connect_location_id;
  return p.client_id == q.client_id && p.location_id == q.location_id &&
         p.location_group_id == q.location_group_id && p.best_available == q.best_available;
}

// A speed check row's ring box (owner, 2026-12-08: "a single progress
// spinner ... aligned to the right side of the row"): kept when the ring is
// empty, so the row never moves.
constexpr double kSpeedRingBox = 20;

// The row's one ring: the box's size, vertically centred in it, the action
// blue on a faint track (the hairline); hidden until there is something to
// show. Filling, its value is the percentage, which a screen reader reads with
// the ring's name.
ProgressRing MakeSpeedRing() {
  ProgressRing ring;
  ring.Width(kSpeedRingBox);
  ring.Height(kSpeedRingBox);
  ring.MinWidth(kSpeedRingBox);
  ring.MinHeight(kSpeedRingBox);
  ring.HorizontalAlignment(HorizontalAlignment::Center);
  ring.VerticalAlignment(VerticalAlignment::Center);
  ring.Foreground(colors::MakeBrush(colors::kToggleAccent));
  ring.Background(colors::MakeBrush(colors::kBorder));
  ring.Minimum(0);
  ring.Maximum(100);
  ring.IsActive(false);
  ring.Visibility(Visibility::Collapsed);
  return ring;
}

// clear: the secondary button's fill
constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};

// the room of two of New address's 12 px lines
constexpr double kNewAddressNoteHeight = 32;

// The speed check's button in the secondary style while it reads Stop testing:
// the app's secondary, as Disconnect is to Connect, the same control in the
// same place at the same size with no fill and the control's outline; the
// standard button again while it reads Test. New address wears it always.
void ApplySpeedTestStyle(Button const& button, bool secondary) {
  if (secondary) {
    button.Background(colors::MakeBrush(kTransparent));
    button.BorderBrush(colors::MakeBrush(colors::kControlOutline));
  } else {
    button.ClearValue(Control::BackgroundProperty());
    button.ClearValue(Control::BorderBrushProperty());
  }
}

// The indicator as the sdk's says: the ring filling with the measured
// metric's progress, or spinning; the dash; or its kept box empty. The ring is
// named with its words.
void ApplySpeedIndicator(ProgressRing const& ring, TextBlock const& dash, advanced::SpeedIndicator indicator,
                         int percent, std::wstring const& words) {
  const bool ringed = indicator == advanced::SpeedIndicator::Ring || indicator == advanced::SpeedIndicator::Spinner;
  dash.Visibility(indicator == advanced::SpeedIndicator::Dash ? Visibility::Visible : Visibility::Collapsed);
  ring.Visibility(ringed ? Visibility::Visible : Visibility::Collapsed);
  ring.IsActive(ringed);
  if (!ringed) return;
  ring.IsIndeterminate(indicator == advanced::SpeedIndicator::Spinner);
  ring.Value(percent);
  AutomationProperties::SetName(ring, hstring{words});
}

// the metrics line's text role (advanced::SpeedTone)
Media::Brush SpeedToneBrush(advanced::SpeedTone tone) {
  switch (tone) {
    case advanced::SpeedTone::Faint:
      return colors::FaintBrush();
    case advanced::SpeedTone::Warning:
      return colors::MakeBrush(colors::kUrAmber);
    case advanced::SpeedTone::Secondary:
      break;
  }
  return colors::MutedBrush();
}

// a page's back button and title, for the lists inside the dialog
Grid PageHeader(hstring const& title, std::function<void()> back) {
  Grid header;
  header.ColumnSpacing(8);
  ColumnDefinition button;
  button.Width(GridLengthHelper::Auto());
  header.ColumnDefinitions().Append(button);
  header.ColumnDefinitions().Append(ColumnDefinition());
  Button backButton;
  backButton.Width(32);
  backButton.Height(32);
  backButton.Padding(Thickness{0, 0, 0, 0});
  backButton.Content(Glyph(kBackGlyph, 12, colors::TextBrush()));
  AutomationProperties::SetName(backButton, Loc("advanced"));
  backButton.Click([back = std::move(back)](auto const&, auto const&) { back(); });
  header.Children().Append(backButton);
  TextBlock name = SectionTitle(title);
  Grid::SetColumn(name, 1);
  header.Children().Append(name);
  return header;
}

// a list row a tap chooses: its words, the note under them, a check when chosen
Button ChoiceRow(hstring const& title, hstring const& note, bool chosen) {
  Button row;
  if (auto style = rows::Lookup(L"UrPaneRowButtonStyle")) row.Style(style);
  row.MinHeight(40);
  Grid grid;
  grid.ColumnSpacing(10);
  grid.ColumnDefinitions().Append(ColumnDefinition());
  ColumnDefinition mark;
  mark.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(mark);
  StackPanel words;
  words.Spacing(1);
  words.VerticalAlignment(VerticalAlignment::Center);
  words.Children().Append(Text(title, 14, colors::TextBrush()));
  if (!note.empty()) words.Children().Append(Text(note, 11, colors::MutedBrush()));
  grid.Children().Append(words);
  if (chosen) {
    FontIcon check = Glyph(kCheckGlyph, 14, colors::MakeBrush(colors::kToggleAccent));
    Grid::SetColumn(check, 1);
    grid.Children().Append(check);
  }
  row.Content(grid);
  AutomationProperties::SetName(row, title);
  return row;
}

}  // namespace

std::shared_ptr<AdvancedSheet> AdvancedSheet::Create(XamlRoot const& root, SdkHost& sdk, Actions actions) {
  auto sheet = std::shared_ptr<AdvancedSheet>(new AdvancedSheet(sdk, std::move(actions)));
  sheet->Build(root);
  return sheet;
}

AdvancedSheet::~AdvancedSheet() { sdk_.SetAdvancedCarriersWanted(false); }

void AdvancedSheet::Build(XamlRoot const& root) {
  dialog_ = rows::MakeSheet(root, Loc("advanced"));
  dialog_.CloseButtonText(Loc("done"));
  // closed on the carrier picker, the controller stops wanting carriers
  dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->sdk_.SetAdvancedCarriersWanted(false);
  });
  host_ = Grid();
  host_.MinWidth(sheetfit::Width(root, 460));
  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 560));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll.Content(BuildEditor());
  editor_ = scroll;
  host_.Children().Append(editor_);
  dialog_.Content(host_);

  backupTimer_ = dialog_.DispatcherQueue().CreateTimer();
  backupTimer_.Interval(std::chrono::milliseconds(300));
  backupTimer_.IsRepeating(false);
  backupTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->SearchBackups();
  });

  // nothing to change until the controller's first snapshot, which the page
  // hands on as soon as the controller opens (SdkHost::OpenAdvancedSettings)
  Render();
}

FrameworkElement AdvancedSheet::BuildEditor() {
  StackPanel content;
  content.Spacing(20);
  content.Padding(Thickness{0, 0, 12, 0});
  content.Children().Append(BuildProviders());
  content.Children().Append(BuildExitType());
  content.Children().Append(BuildSpeedCheck());
  content.Children().Append(BuildCarrier());
  content.Children().Append(BuildExcluded());
  content.Children().Append(BuildBackup());
  content.Children().Append(BuildNearbyLocations());
  content.Children().Append(BuildPostQuantum());

  HyperlinkButton reset;
  reset.Content(box_value(Loc("advanced_reset_defaults")));
  reset.Padding(Thickness{0, 0, 0, 0});
  reset.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->sdk_.PostAdvancedAction("reset the advanced settings",
                                    [](urnet::AdvancedSettingsViewController const& vc) { vc.resetToDefaults(); });
    }
  });
  content.Children().Append(reset);
  return content;
}

FrameworkElement AdvancedSheet::BuildProviders() {
  StackPanel section;
  section.Spacing(8);
  section.Children().Append(SectionTitle(Loc("site_app_providers")));

  auto stepper = [&](hstring const& label, TextBlock& value, Button& fewer, Button& more, bool isMin) {
    Grid row;
    row.ColumnSpacing(8);
    row.ColumnDefinitions().Append(ColumnDefinition());
    for (int i = 0; i < 3; ++i) {
      ColumnDefinition column;
      column.Width(GridLengthHelper::Auto());
      row.ColumnDefinitions().Append(column);
    }
    TextBlock title = Text(label, 14, colors::TextBrush());
    row.Children().Append(title);
    fewer = StepButton(kFewerGlyph, Loc("advanced_fewer"));
    Grid::SetColumn(fewer, 1);
    row.Children().Append(fewer);
    value = Text(hstring{}, 14, colors::TextBrush());
    value.MinWidth(24);
    value.TextAlignment(TextAlignment::Center);
    AutomationProperties::SetName(value, label);
    Grid::SetColumn(value, 2);
    row.Children().Append(value);
    more = StepButton(kMoreGlyph, Loc("advanced_more"));
    Grid::SetColumn(more, 3);
    row.Children().Append(more);
    // the controller steps the count inside its bounds, and keeps the fewest
    // at most the most; its snapshot shows what it did
    auto step = [weak = weak_from_this(), isMin](int64_t by) {
      auto self = weak.lock();
      if (!self || !self->snapshot_.Loaded) return;
      if (isMin) {
        self->sdk_.PostAdvancedAction("step the fewest providers",
                                      [by](urnet::AdvancedSettingsViewController const& vc) { vc.stepMinProviders(by); });
      } else {
        self->sdk_.PostAdvancedAction("step the most providers",
                                      [by](urnet::AdvancedSettingsViewController const& vc) { vc.stepMaxProviders(by); });
      }
    };
    fewer.Click([step](auto const&, auto const&) { step(-1); });
    more.Click([step](auto const&, auto const&) { step(1); });
    section.Children().Append(row);
  };
  stepper(Loc("advanced_min_providers"), minValue_, minFewer_, minMore_, true);
  stepper(Loc("advanced_max_providers"), maxValue_, maxFewer_, maxMore_, false);
  section.Children().Append(Note(Loc("advanced_providers_note")));
  return section;
}

FrameworkElement AdvancedSheet::BuildExitType() {
  StackPanel section;
  section.Spacing(8);
  StackPanel title;
  title.Orientation(Orientation::Horizontal);
  title.Spacing(8);
  title.Children().Append(SectionTitle(Loc("advanced_exit_type")));
  title.Children().Append(ProBadge());
  section.Children().Append(title);

  residential_ = SwitchRow(section, Loc("advanced_residential_only"), Loc("advanced_residential_only_note"));
  residential_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->applying_) return;
    self->OnProSetting(self->residential_.IsOn(), /*residential=*/true);
  });
  uniqueIp_ = SwitchRow(section, Loc("advanced_unique_ip"), Loc("advanced_unique_ip_note"));
  uniqueIp_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->applying_) return;
    self->OnProSetting(self->uniqueIp_.IsOn(), /*residential=*/false);
  });

  // New address, under Unique IP while it is on: another exit for this device,
  // as the exit of a hosted proxy is changed on ur.io. The controller says when
  // it can be pressed and what the last press came to. The line keeps the room
  // of its longest words, two lines, so no answer moves the rows below.
  newAddressBox_ = StackPanel();
  newAddressBox_.Spacing(6);
  newAddress_ = Button();
  newAddress_.Content(box_value(Loc("advanced_new_address")));
  newAddress_.MinHeight(40);
  ApplySpeedTestStyle(newAddress_, /*secondary=*/true);
  newAddress_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->sdk_.PostAdvancedAction("ask for a new address",
                                    [](urnet::AdvancedSettingsViewController const& vc) { vc.requestNewAddress(); });
    }
  });
  newAddressBox_.Children().Append(newAddress_);
  newAddressNote_ = Note(hstring{});
  newAddressNote_.MinHeight(kNewAddressNoteHeight);
  newAddressNote_.VerticalAlignment(VerticalAlignment::Top);
  AutomationProperties::SetLiveSetting(newAddressNote_, Automation::Peers::AutomationLiveSetting::Polite);
  newAddressBox_.Children().Append(newAddressNote_);
  newAddressBox_.Visibility(Visibility::Collapsed);
  section.Children().Append(newAddressBox_);

  // the exit filter status: what the sdk says of the exits these allow
  StackPanel status;
  status.Spacing(4);
  statusText_ = Text(hstring{}, 12, colors::MakeBrush(colors::kUrAmber), true);
  AutomationProperties::SetLiveSetting(statusText_, Automation::Peers::AutomationLiveSetting::Polite);
  status.Children().Append(statusText_);
  statusGetPro_ = HyperlinkButton();
  // the same label as every Get Pro in the app
  statusGetPro_.Content(box_value(Loc("get_pro")));
  statusGetPro_.Padding(Thickness{0, 0, 0, 0});
  statusGetPro_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->CloseFor(Next::GetPro);
  });
  status.Children().Append(statusGetPro_);
  section.Children().Append(status);
  return section;
}

FrameworkElement AdvancedSheet::BuildSpeedCheck() {
  StackPanel section;
  section.Spacing(8);
  section.Children().Append(SectionTitle(Loc("advanced_speed_check")));
  section.Children().Append(Note(Loc("advanced_speed_check_note")));

  // Test, or while a test runs Stop testing (RenderSpeedCheck): both labels in
  // one cell, the one not shown clear, so the button keeps its size and place
  // whichever it reads; it carries the shown one as its name
  testButton_ = Button();
  Grid labels;
  testLabel_ = TextBlock();
  testLabel_.Text(Loc("advanced_test_providers"));
  stopLabel_ = TextBlock();
  stopLabel_.Text(Loc("advanced_speed_stop"));
  stopLabel_.Opacity(0);
  for (TextBlock const& label : {testLabel_, stopLabel_}) {
    label.HorizontalAlignment(HorizontalAlignment::Center);
    AutomationProperties::SetAccessibilityView(label, Automation::Peers::AccessibilityView::Raw);
    labels.Children().Append(label);
  }
  testButton_.Content(labels);
  AutomationProperties::SetName(testButton_, Loc("advanced_test_providers"));
  testButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self) return;
    // Stop testing while the sdk's button says stop, else Test
    if (advanced::SpeedTestButtonFor(self->snapshot_.SpeedButton).stops) {
      self->sdk_.PostAdvancedAction("stop the speed test",
                                    [](urnet::AdvancedSettingsViewController const& vc) { vc.stopTest(); });
    } else {
      self->sdk_.PostAdvancedAction("test the connected providers",
                                    [](urnet::AdvancedSettingsViewController const& vc) {
                                      vc.testConnectedProviders();
                                    });
    }
  });
  section.Children().Append(testButton_);

  // the list, a row for each provider: its place over its metrics line, no
  // column headings (each value carries its unit)
  speedRows_ = StackPanel();
  speedRows_.Spacing(8);
  section.Children().Append(speedRows_);
  // the line in the list's place (RenderSpeedCheck says which)
  speedEmpty_ = Text(hstring{}, 12, colors::MutedBrush(), true);
  section.Children().Append(speedEmpty_);

  removeSlow_ = HyperlinkButton();
  // the slow and the legacy providers (owner, 2026-12-09: "Call it remove
  // slow and legacy providers"), as the sdk decides
  removeSlow_.Content(box_value(Loc("advanced_remove_slow_legacy_providers")));
  removeSlow_.Padding(Thickness{0, 0, 0, 0});
  removeSlow_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->sdk_.PostAdvancedAction("remove the slow providers",
                                    [](urnet::AdvancedSettingsViewController const& vc) { vc.removeSlowProviders(); });
    }
  });
  section.Children().Append(removeSlow_);
  return section;
}

FrameworkElement AdvancedSheet::BuildCarrier() {
  StackPanel section;
  section.Spacing(8);
  section.Children().Append(SectionTitle(Loc("advanced_mobile_carrier")));
  carrierRow_ = ValueRow(Loc("advanced_carrier"), carrierValue_);
  carrierRow_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowCarriers();
  });
  section.Children().Append(carrierRow_);
  // why the row is greyed, as the sdk's reason says (Render)
  carrierReason_ = Note(hstring{});
  section.Children().Append(carrierReason_);
  carrierNote_ = Note(Loc("advanced_carrier_note"));
  section.Children().Append(carrierNote_);
  return section;
}

FrameworkElement AdvancedSheet::BuildExcluded() {
  StackPanel section;
  section.Spacing(8);
  section.Children().Append(SectionTitle(Loc("advanced_excluded_locations")));
  Button row = ValueRow(Loc("excluded_exit_locations"), excludedValue_);
  row.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->CloseFor(Next::ExcludedLocations);
  });
  section.Children().Append(row);
  section.Children().Append(Note(Loc("advanced_excluded_locations_note")));
  return section;
}

FrameworkElement AdvancedSheet::BuildBackup() {
  StackPanel section;
  section.Spacing(8);
  section.Children().Append(SectionTitle(Loc("advanced_fixed_ip_backup")));
  backupRow_ = ValueRow(Loc("advanced_backup_exit"), backupValue_);
  backupRow_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowBackups();
  });
  section.Children().Append(backupRow_);
  // the reason the row is greyed, or the section's note (Render)
  backupNote_ = Note(Loc(advanced::BackupNoteKey(advanced::kReasonNone)));
  section.Children().Append(backupNote_);
  return section;
}

FrameworkElement AdvancedSheet::BuildNearbyLocations() {
  StackPanel section;
  nearbyLocations_ = SwitchRow(section, Loc("use_nearby_locations"), Loc("use_nearby_locations_note"));
  nearbyLocations_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->applying_) return;
    const bool on = self->nearbyLocations_.IsOn();
    self->sdk_.PostAdvancedAction("set nearby locations",
                                  [on](urnet::AdvancedSettingsViewController const& vc) {
                                    vc.setUseNearbyLocations(on);
                                  });
  });
  nearbyStatus_ = Text(hstring{}, 12, colors::MakeBrush(colors::kUrAmber), true);
  AutomationProperties::SetLiveSetting(nearbyStatus_, Automation::Peers::AutomationLiveSetting::Polite);
  section.Children().Append(nearbyStatus_);
  return section;
}

FrameworkElement AdvancedSheet::BuildPostQuantum() {
  postQuantumSection_ = StackPanel();
  postQuantum_ = SwitchRow(postQuantumSection_, Loc("post_quantum_encryption"), hstring{});
  postQuantum_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->applying_) return;
    const bool on = self->postQuantum_.IsOn();
    self->sdk_.PostAdvancedAction("set post-quantum encryption",
                                  [on](urnet::AdvancedSettingsViewController const& vc) {
                                    vc.setPostQuantumEncryption(on);
                                  });
  });
  return postQuantumSection_;
}

void AdvancedSheet::ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot) {
  snapshot_ = std::move(snapshot);
  Render();
  if (carrierRows_) RenderCarriers();
  if (backupRows_) RenderBackups();
}

void AdvancedSheet::Render() {
  if (!minValue_) return;
  applying_ = true;
  const urnet::AdvancedSettingsSnapshot& snapshot = snapshot_;
  const bool read = snapshot.Loaded;
  // the counts in the controller's bounds: a stepper is off at its bound
  minValue_.Text(read ? hstring{std::to_wstring(snapshot.MinProviders)} : hstring{});
  maxValue_.Text(read ? hstring{std::to_wstring(snapshot.MaxProviders)} : hstring{});
  minFewer_.IsEnabled(read && snapshot.MinProvidersLowerBound < snapshot.MinProviders);
  minMore_.IsEnabled(read && snapshot.MinProviders < snapshot.MinProvidersUpperBound);
  maxFewer_.IsEnabled(read && snapshot.MaxProvidersLowerBound < snapshot.MaxProviders);
  maxMore_.IsEnabled(read && snapshot.MaxProviders < snapshot.MaxProvidersUpperBound);
  residential_.IsEnabled(read);
  uniqueIp_.IsEnabled(read);
  residential_.IsOn(snapshot.ResidentialOnly);
  uniqueIp_.IsOn(snapshot.UniqueIp);
  nearbyLocations_.IsEnabled(read);
  nearbyLocations_.IsOn(snapshot.UseNearbyLocations);
  // the row is there wherever the sdk says it is
  postQuantumSection_.Visibility(snapshot.PostQuantumEncryptionAvailable ? Visibility::Visible
                                                                        : Visibility::Collapsed);
  postQuantum_.IsEnabled(read);
  postQuantum_.IsOn(snapshot.PostQuantumEncryption);
  applying_ = false;

  // New address belongs to the switch above it: there while the switch is on
  const auto newAddressLine = advanced::NewAddressLineFor(snapshot.NewAddressNote);
  newAddressBox_.Visibility(read && uniqueIp_.IsOn() ? Visibility::Visible : Visibility::Collapsed);
  newAddress_.IsEnabled(read && snapshot.NewAddressEnabled);
  newAddressNote_.Text(newAddressLine ? Loc(newAddressLine->key) : hstring{});
  newAddressNote_.Foreground(newAddressLine && newAddressLine->warning
                                 ? Media::Brush(colors::MakeBrush(colors::kUrAmber))
                                 : Media::Brush(colors::MutedBrush()));

  // the exit filter status where it is about: the exit type's under the
  // switches; the chosen place's under the nearby locations switch; the
  // carrier's is the carrier's note, which says it in amber
  const bool carrierStatus = snapshot.ExitFilterStatus == advanced::kStatusCarrierUnsupported;
  const bool placeStatus = snapshot.ExitFilterStatus == advanced::kStatusNoLocationSupply;
  const auto line =
      carrierStatus || placeStatus ? std::nullopt : advanced::StatusLineFor(snapshot.ExitFilterStatus);
  const auto placeLine = placeStatus ? advanced::StatusLineFor(snapshot.ExitFilterStatus) : std::nullopt;
  nearbyStatus_.Text(placeLine ? Loc(placeLine->key) : hstring{});
  nearbyStatus_.Visibility(placeLine ? Visibility::Visible : Visibility::Collapsed);
  const bool pro = actions_.isPro && actions_.isPro();
  statusText_.Text(line ? Loc(line->key) : hstring{});
  statusText_.Visibility(line ? Visibility::Visible : Visibility::Collapsed);
  statusGetPro_.Visibility(line && line->getPro && !pro ? Visibility::Visible : Visibility::Collapsed);
  carrierNote_.Foreground(carrierStatus ? Media::Brush(colors::MakeBrush(colors::kUrAmber))
                                        : Media::Brush(colors::MutedBrush()));

  // the rows pick as the sdk says (greyed in the row style's disabled state,
  // still showing their choice), and the note under each says why one is
  // greyed, by the sdk's reason
  carrierRow_.IsEnabled(read && snapshot.CarrierEnabled);
  backupRow_.IsEnabled(read && snapshot.FixedIpBackupEnabled);
  const auto carrierReason = advanced::RowReasonKey(snapshot.CarrierReason);
  carrierReason_.Text(carrierReason ? Loc(*carrierReason) : hstring{});
  carrierReason_.Visibility(carrierReason ? Visibility::Visible : Visibility::Collapsed);
  backupNote_.Text(Loc(advanced::BackupNoteKey(snapshot.FixedIpBackupReason)));
  carrierValue_.Text(snapshot.CarrierId.empty() ? Loc("advanced_carrier_any") : H(snapshot.CarrierName));
  // the published read of the list (SdkHost::ExcludedExitLocations): no wait
  excludedValue_.Text(hstring{std::to_wstring(sdk_.ExcludedExitLocations().size())});
  backupValue_.Text(snapshot.FixedIpBackup ? PlaceName(*snapshot.FixedIpBackup) : Loc("none"));
  RenderSpeedCheck();
}

void AdvancedSheet::RenderSpeedCheck() {
  if (!testButton_) return;
  // the list from the start; in its place, the line that says why there is
  // none: not connected, or connected with no providers yet
  static const urnet::AdvancedSpeedRowList kNoRows;
  const urnet::AdvancedSpeedRowList& results = snapshot_.SpeedRows ? *snapshot_.SpeedRows : kNoRows;
  const bool connected = snapshot_.Loaded && snapshot_.SpeedConnected;
  const bool listed = connected && !results.empty();
  // the sdk's button: Test, off with nothing to test; while a test runs Stop
  // testing (owner, 2026-12-08: "There needs to be a way to stop testing"),
  // in the secondary style, in the same place at the same size
  const advanced::SpeedTestButton button = advanced::SpeedTestButtonFor(snapshot_.SpeedButton);
  testLabel_.Opacity(button.stops ? 0 : 1);
  stopLabel_.Opacity(button.stops ? 1 : 0);
  AutomationProperties::SetName(testButton_, Loc(button.key));
  ApplySpeedTestStyle(testButton_, button.stops);
  testButton_.IsEnabled(button.enabled);
  removeSlow_.IsEnabled(listed && snapshot_.SpeedHasSlowProviders);
  speedRows_.Visibility(listed ? Visibility::Visible : Visibility::Collapsed);
  speedEmpty_.Visibility(listed ? Visibility::Collapsed : Visibility::Visible);
  speedEmpty_.Text(Loc(connected ? "conn_finding_providers" : "advanced_speed_connect_first"));

  // the rows in the sdk's order, each kept by its provider: a row updates in
  // place and never moves; a provider gone leaves, a new one takes its place
  std::vector<SpeedRow> rows;
  if (listed) {
    for (urnet::AdvancedSpeedRow const& result : results) {
      const std::string clientId = result.ClientId.value_or(std::string());
      auto kept = std::find_if(speedRowList_.begin(), speedRowList_.end(), [&clientId](SpeedRow const& row) {
        return !clientId.empty() && row.clientId == clientId;
      });
      SpeedRow row = kept != speedRowList_.end() ? *kept : MakeSpeedRow(clientId);
      UpdateSpeedRow(row, result);
      rows.push_back(row);
    }
  }
  const bool sameRows = std::equal(rows.begin(), rows.end(), speedRowList_.begin(), speedRowList_.end(),
                                   [](SpeedRow const& a, SpeedRow const& b) { return a.root == b.root; });
  if (!sameRows) {
    speedRows_.Children().Clear();
    for (SpeedRow const& row : rows) speedRows_.Children().Append(row.root);
  }
  speedRowList_ = std::move(rows);
}

AdvancedSheet::SpeedRow AdvancedSheet::MakeSpeedRow(std::string const& clientId) {
  SpeedRow row;
  row.clientId = clientId;
  // the words, the ring's box and the remove button, trailing-most
  row.root = Grid();
  row.root.ColumnSpacing(8);
  row.root.ColumnDefinitions().Append(ColumnDefinition());
  ColumnDefinition box;
  box.Width(GridLength{kSpeedRingBox, GridUnitType::Pixel});
  row.root.ColumnDefinitions().Append(box);
  ColumnDefinition button;
  button.Width(GridLength{28, GridUnitType::Pixel});
  row.root.ColumnDefinitions().Append(button);

  // the place, one line in the primary text, trimmed with an ellipsis; under
  // it the metrics line in the secondary text, its figures tabular so a value
  // keeps its width as it changes
  StackPanel words;
  words.Spacing(2);
  words.VerticalAlignment(VerticalAlignment::Center);
  row.place = Text(hstring{}, 14, colors::TextBrush());
  row.metrics = Text(hstring{}, 12, colors::MutedBrush());
  winrt::Microsoft::UI::Xaml::Documents::Typography::SetNumeralAlignment(
      row.metrics, winrt::Microsoft::UI::Xaml::FontNumeralAlignment::Tabular);
  words.Children().Append(row.place);
  words.Children().Append(row.metrics);
  row.root.Children().Append(words);

  row.ring = MakeSpeedRing();
  Grid::SetColumn(row.ring, 1);
  row.root.Children().Append(row.ring);
  // a row not in the running test: a dash in the ring's box
  row.dash = Text(hstring{std::wstring{advanced::kNotMeasured}}, 12, colors::FaintBrush());
  row.dash.HorizontalAlignment(HorizontalAlignment::Center);
  row.dash.Visibility(Visibility::Collapsed);
  AutomationProperties::SetAccessibilityView(row.dash, Automation::Peers::AccessibilityView::Raw);
  Grid::SetColumn(row.dash, 1);
  row.root.Children().Append(row.dash);

  // the row's remove button: a tab stop, named for a screen reader, its
  // tooltip the same words (owner: "a remove icon next to each result")
  row.remove = Button();
  row.remove.Width(28);
  row.remove.Height(28);
  row.remove.Padding(Thickness{0, 0, 0, 0});
  row.remove.Background(nullptr);
  row.remove.BorderThickness(Thickness{0, 0, 0, 0});
  row.remove.VerticalAlignment(VerticalAlignment::Center);
  row.remove.Content(Glyph(kRemoveGlyph, 12, colors::MutedBrush()));
  AutomationProperties::SetName(row.remove, Loc("advanced_remove_provider"));
  ToolTipService::SetToolTip(row.remove, box_value(Loc("advanced_remove_provider")));
  row.remove.IsEnabled(false);
  // weakly: the button is the row's own child
  row.remove.Click([weak = weak_from_this(), clientId, root = winrt::make_weak(row.root)](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || clientId.empty()) return;
    // gone at once; the controller drops the row and its next snapshot agrees
    if (auto shown = root.get()) shown.Visibility(Visibility::Collapsed);
    self->sdk_.PostAdvancedAction("remove a provider", [clientId](urnet::AdvancedSettingsViewController const& vc) {
      vc.removeProvider(clientId);
    });
  });
  Grid::SetColumn(row.remove, 2);
  row.root.Children().Append(row.remove);
  return row;
}

void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result) {
  // named as the provider list names it, by the sdk; its unknown-location
  // words for none
  const hstring place = result.Place.empty() ? Loc("provider_location_unknown") : H(result.Place);
  row.place.Text(place);
  // the metrics line: each value the sdk measured, with its unit, "—" for one
  // not measured yet; "10 Mbps or more" when the test could measure no more;
  // Speed test not supported in place of a legacy
  // provider's speed; Slow after a slow one's values once its test is done,
  // and No answer in their place; in the text role of the sdk's tone
  const advanced::SpeedRowLine line = advanced::SpeedRowLineFor(result.State, result.HasLatency, result.HasSpeed,
                                                                result.Slow, result.Legacy, result.Tone);
  const std::wstring dash{advanced::kNotMeasured};
  const std::wstring latency = line.latencyPending ? urnw::Format("dns_lookup_latency", dash)
                                                   : urnw::Format("dns_lookup_latency", result.LatencyMillis);
  const std::wstring speed = line.speedKey ? std::wstring{Loc(*line.speedKey)}
                             : line.speedPending ? urnw::Format("provide_share_speed_mbps", dash)
                             : result.SpeedAtLeast ? urnw::Format("advanced_speed_at_least", result.SpeedMbps)
                                                   : urnw::Format("provide_share_speed_mbps", result.SpeedMbps);
  const std::wstring word = line.wordKey ? std::wstring{Loc(*line.wordKey)} : std::wstring{};
  row.metrics.Text(hstring{advanced::SpeedLineText(line, latency, speed, word)});
  row.metrics.Foreground(SpeedToneBrush(line.tone));
  // the indicator as the sdk's says, its progress a whole percentage
  const advanced::SpeedIndicator indicator = advanced::SpeedIndicatorFor(result.Indicator);
  const auto ringKey = advanced::SpeedIndicatorKey(indicator, result.State);
  const std::wstring ringWords = ringKey ? std::wstring{Loc(*ringKey)} : std::wstring{};
  ApplySpeedIndicator(row.ring, row.dash, indicator, advanced::ProgressPercent(result.IndicatorProgress), ringWords);
  // the remove button where the sdk says it applies: a provider of the
  // connection
  row.remove.IsEnabled(result.Removable && !row.clientId.empty());
  // read as one: the place, then the values or the state; the remove button,
  // the row's tab stop, says which row it removes
  const hstring name{advanced::SpeedRowName(place, line, latency, speed, word, ringWords)};
  AutomationProperties::SetName(row.root, name);
  AutomationProperties::SetHelpText(row.remove, name);
}

void AdvancedSheet::OnProSetting(bool on, bool residential) {
  const bool pro = actions_.isPro && actions_.isPro();
  if (on && !pro) {
    // not Pro: the switch goes back, and the upgrade flow opens
    applying_ = true;
    (residential ? residential_ : uniqueIp_).IsOn(false);
    applying_ = false;
    CloseFor(Next::GetPro, residential ? std::string() : std::string(URNET_PAYWALL_FEATURE_UNIQUE_EXIT));
    return;
  }
  if (residential) {
    sdk_.PostAdvancedAction("set residential exits only",
                            [on](urnet::AdvancedSettingsViewController const& vc) { vc.setResidentialOnly(on); });
  } else {
    sdk_.PostAdvancedAction("set unique ip",
                            [on](urnet::AdvancedSettingsViewController const& vc) { vc.setUniqueIp(on); });
  }
  // the switch shows the user's choice until the controller's snapshot says
  // what it applied
}

void AdvancedSheet::CloseFor(Next next, std::string feature) {
  next_ = next;
  nextFeature_ = std::move(feature);
  dialog_.Hide();
}

void AdvancedSheet::ShowEditor() {
  // back from the carrier picker: carriers are not wanted
  sdk_.SetAdvancedCarriersWanted(false);
  host_.Children().Clear();
  carrierRows_ = nullptr;
  backupRows_ = nullptr;
  backupSearch_ = nullptr;
  if (backupTimer_) backupTimer_.Stop();
  host_.Children().Append(editor_);
  Render();
}

void AdvancedSheet::ShowCarriers() {
  host_.Children().Clear();
  StackPanel page;
  page.Spacing(10);
  page.Children().Append(PageHeader(Loc("advanced_carrier"), [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->ShowEditor();
  }));
  page.Children().Append(Note(Loc("advanced_carrier_note")));
  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(dialog_.XamlRoot(), 440));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  carrierRows_ = StackPanel();
  scroll.Content(carrierRows_);
  page.Children().Append(scroll);
  host_.Children().Append(page);

  // wanted while the picker shows: the controller asks for them where the
  // connection would draw, and again as the connect location changes
  sdk_.SetAdvancedCarriersWanted(true);
  RenderCarriers();
}

void AdvancedSheet::RenderCarriers() {
  if (!carrierRows_) return;
  carrierRows_.Children().Clear();
  auto choose = [this](std::string id, std::string name) {
    sdk_.PostAdvancedAction("set the carrier", [id, name](urnet::AdvancedSettingsViewController const& vc) {
      vc.setCarrier(id, name);
    });
    ShowEditor();
  };
  // Any first, always there
  Button any = ChoiceRow(Loc("advanced_carrier_any"), hstring{}, snapshot_.CarrierId.empty());
  any.Click([weak = weak_from_this(), choose](auto const&, auto const&) {
    if (auto self = weak.lock()) choose(std::string(), std::string());
  });
  carrierRows_.Children().Append(any);
  if (snapshot_.Carriers) {
    for (urnet::AdvancedCarrier const& carrier : *snapshot_.Carriers) {
      Button row = ChoiceRow(H(carrier.Name), hstring{urnw::Plural("widget_provider_count", carrier.ProviderCount)},
                             carrier.Selected);
      row.Click([weak = weak_from_this(), choose, id = carrier.CarrierId, name = carrier.Name](auto const&,
                                                                                              auto const&) {
        if (auto self = weak.lock()) choose(id, name);
      });
      carrierRows_.Children().Append(row);
    }
  }
  if (snapshot_.CarriersLoading) {
    ProgressRing ring;
    ring.IsActive(true);
    ring.Width(20);
    ring.Height(20);
    ring.HorizontalAlignment(HorizontalAlignment::Left);
    ring.Margin(Thickness{12, 8, 0, 0});
    carrierRows_.Children().Append(ring);
  } else if (snapshot_.CarriersFailed) {
    // the ask failed: Any still applies, and Try again asks again
    StackPanel failed;
    failed.Spacing(6);
    failed.Margin(Thickness{12, 8, 0, 0});
    failed.Children().Append(Note(Loc("load_failed")));
    Button retry;
    retry.Content(box_value(Loc("try_again")));
    retry.Click([weak = weak_from_this()](auto const&, auto const&) {
      if (auto self = weak.lock()) {
        self->sdk_.PostAdvancedAction("ask the carriers again",
                                      [](urnet::AdvancedSettingsViewController const& vc) { vc.reloadCarriers(); });
      }
    });
    failed.Children().Append(retry);
    carrierRows_.Children().Append(failed);
  }
}

void AdvancedSheet::ShowBackups() {
  host_.Children().Clear();
  StackPanel page;
  page.Spacing(10);
  page.Children().Append(PageHeader(Loc("advanced_backup_exit"), [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->ShowEditor();
  }));
  page.Children().Append(Note(Loc("advanced_fixed_ip_backup_note")));
  backupSearch_ = TextBox();
  if (auto style = rows::Lookup(L"UrTextInputStyle")) backupSearch_.Style(style);
  backupSearch_.PlaceholderText(Loc("search_exit_locations_placeholder"));
  // a placeholder is not an accessible name
  AutomationProperties::SetName(backupSearch_, Loc("search_exit_locations_placeholder"));
  backupSearch_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->backupTimer_.Stop();
      self->backupTimer_.Start();
    }
  });
  page.Children().Append(backupSearch_);
  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(dialog_.XamlRoot(), 360));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  backupRows_ = StackPanel();
  scroll.Content(backupRows_);
  page.Children().Append(scroll);
  host_.Children().Append(page);
  backups_.clear();
  RenderBackups();
}

void AdvancedSheet::SearchBackups() {
  if (!backupSearch_) return;
  const std::string query = TrimLocationQuery(Narrow(backupSearch_.Text().c_str()));
  const uint64_t sequence = ++backupSequence_;
  if (query.empty()) {
    backups_.clear();
    RenderBackups();
    return;
  }
  urnet::FindLocationsArgs args;
  args.query = query;
  auto queue = dialog_.DispatcherQueue();
  std::weak_ptr<AdvancedSheet> weak = weak_from_this();
  sdk_.api().findProviderLocations(
      args, [queue, weak, sequence, query](std::optional<urnet::FindLocationsResult> result,
                                           std::optional<std::string> err) {
        std::vector<urnet::ConnectLocation> places;
        if (result && !err) {
          if (auto filtered = urnet::getFilteredLocationsFromResult(result, query)) {
            for (auto const* list : {&filtered->BestMatches, &filtered->Countries, &filtered->Regions,
                                     &filtered->Cities}) {
              if (!*list) continue;
              for (urnet::ConnectLocation const& place : **list) {
                // the places Fixed IP can fall back to are the sdk's to say
                if (urnet::canBeFixedIpBackup(place)) places.push_back(place);
              }
            }
          }
        } else {
          LogWarn("advanced: findProviderLocations failed: {}", err ? *err : std::string("no result"));
        }
        queue.TryEnqueue([weak, sequence, places = std::move(places)]() mutable {
          auto self = weak.lock();
          if (!self || self->backupSequence_ != sequence) return;
          self->backups_ = std::move(places);
          self->RenderBackups();
        });
      });
}

void AdvancedSheet::RenderBackups() {
  if (!backupRows_) return;
  backupRows_.Children().Clear();
  auto choose = [this](std::optional<urnet::ConnectLocation> place) {
    sdk_.PostAdvancedAction("set the fixed ip backup", [place](urnet::AdvancedSettingsViewController const& vc) {
      vc.setFixedIpBackup(place);
    });
    ShowEditor();
  };
  const std::optional<urnet::ConnectLocation>& backup = snapshot_.FixedIpBackup;
  // None first, always there
  Button none = ChoiceRow(Loc("none"), hstring{}, !backup.has_value());
  none.Click([weak = weak_from_this(), choose](auto const&, auto const&) {
    if (auto self = weak.lock()) choose(std::nullopt);
  });
  backupRows_.Children().Append(none);
  // the backup kept, then the search's places
  std::vector<urnet::ConnectLocation> places;
  if (backup) places.push_back(*backup);
  for (urnet::ConnectLocation const& place : backups_) {
    if (!backup || !SamePlace(*backup, place)) places.push_back(place);
  }
  for (urnet::ConnectLocation const& place : places) {
    const bool chosen = backup && SamePlace(*backup, place);
    Button row = ChoiceRow(PlaceName(place), hstring{}, chosen);
    row.Click([weak = weak_from_this(), choose, place](auto const&, auto const&) {
      if (auto self = weak.lock()) choose(place);
    });
    backupRows_.Children().Append(row);
  }
}

}  // namespace urnw
