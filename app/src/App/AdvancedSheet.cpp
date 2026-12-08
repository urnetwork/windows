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
#include "ProviderLocations.h"  // PlaceLabel: a provider named as the provider list names it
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
  FontIcon icon = Glyph(kChevronGlyph, 12, colors::DecorationBrush());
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

// A speed check row's provider, named as the provider list names it: "City,
// Region, Country" of what is known (ProviderLocations.h PlaceLabel), or the
// list's unknown-location words.
hstring ResultPlace(urnet::ProviderSpeedResult const& result) {
  ProviderLocationRow row;
  row.city = result.City;
  row.region = result.Region;
  row.country = result.Country;
  const std::string place = PlaceLabel(row);
  return place.empty() ? Loc("provider_location_unknown") : H(place);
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

// The speed check's button in the secondary style while it reads Stop testing:
// the app's secondary, as Disconnect is to Connect, the same control in the
// same place at the same size with no fill and the control's outline; the
// standard button again while it reads Test.
void ApplySpeedTestStyle(Button const& button, bool secondary) {
  if (secondary) {
    button.Background(colors::MakeBrush(kTransparent));
    button.BorderBrush(colors::MakeBrush(colors::kControlOutline));
  } else {
    button.ClearValue(Control::BackgroundProperty());
    button.ClearValue(Control::BorderBrushProperty());
  }
}

// The ring as its SpeedIndicator says: filling with the measured metric's
// progress, spinning, or empty in its kept box; named with the ring's words.
void ApplySpeedRing(ProgressRing const& ring, advanced::SpeedIndicator indicator, int percent,
                    std::wstring const& words) {
  const bool shown = indicator != advanced::SpeedIndicator::None;
  ring.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
  ring.IsActive(shown);
  if (!shown) return;
  ring.IsIndeterminate(indicator == advanced::SpeedIndicator::Indeterminate);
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

void AdvancedSheet::Build(XamlRoot const& root) {
  dialog_ = rows::MakeSheet(root, Loc("advanced"));
  dialog_.CloseButtonText(Loc("done"));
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

  // the newest the sdk published; its next read comes as a push
  settings_ = sdk_.StoredAdvancedSettings();
  exitFilterStatus_ = sdk_.ExitFilterStatus();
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

  HyperlinkButton reset;
  reset.Content(box_value(Loc("advanced_reset_defaults")));
  reset.Padding(Thickness{0, 0, 0, 0});
  reset.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->sdk_.ResetAdvancedToDefaults();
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
    auto step = [weak = weak_from_this(), isMin](int64_t by) {
      auto self = weak.lock();
      if (!self || !self->settings_.read) return;
      // shown at once; the sdk moves it inside its bounds and its read follows
      if (isMin) {
        self->settings_.minProviders = std::clamp(self->settings_.minProviders + by,
                                                  self->settings_.minProvidersLowerBound,
                                                  self->settings_.minProvidersUpperBound);
        if (self->settings_.maxProviders < self->settings_.minProviders) {
          self->settings_.maxProviders = self->settings_.minProviders;
        }
        self->sdk_.SetMinProviders(self->settings_.minProviders);
      } else {
        self->settings_.maxProviders = std::clamp(self->settings_.maxProviders + by,
                                                  self->settings_.maxProvidersLowerBound,
                                                  self->settings_.maxProvidersUpperBound);
        if (self->settings_.maxProviders < self->settings_.minProviders) {
          self->settings_.minProviders = self->settings_.maxProviders;
        }
        self->sdk_.SetMaxProviders(self->settings_.maxProviders);
      }
      self->Render();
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
    // Stop testing while a test runs, else Test
    if (self->speedCheck_.running) {
      self->sdk_.StopTest();
    } else {
      self->sdk_.TestConnectedProviders();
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
  removeSlow_.Content(box_value(Loc("advanced_remove_slow_providers")));
  removeSlow_.Padding(Thickness{0, 0, 0, 0});
  removeSlow_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->sdk_.RemoveSlowProviders(nullptr);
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
  // while Unique IP sets the carrier aside
  carrierUnused_ = Note(Loc("advanced_unused_with_unique_ip"));
  section.Children().Append(carrierUnused_);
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
  // while Unique IP sets the backup aside
  backupUnused_ = Note(Loc("advanced_unused_with_unique_ip"));
  section.Children().Append(backupUnused_);
  section.Children().Append(Note(Loc("advanced_fixed_ip_backup_note")));
  return section;
}

void AdvancedSheet::ApplySettings(SdkHost::AdvancedSettings const& settings) {
  settings_ = settings;
  Render();
  if (carrierRows_) RenderCarriers();
  if (backupRows_) RenderBackups();
}

void AdvancedSheet::ApplyExitFilterStatus(std::string const& status) {
  exitFilterStatus_ = status;
  Render();
}

void AdvancedSheet::ApplySpeedCheck(SdkHost::SpeedCheck const& check) {
  speedCheck_ = check;
  RenderSpeedCheck();
}

void AdvancedSheet::Render() {
  if (!minValue_) return;
  applying_ = true;
  const bool read = settings_.read;
  minValue_.Text(read ? hstring{std::to_wstring(settings_.minProviders)} : hstring{});
  maxValue_.Text(read ? hstring{std::to_wstring(settings_.maxProviders)} : hstring{});
  minFewer_.IsEnabled(read && settings_.minProvidersLowerBound < settings_.minProviders);
  minMore_.IsEnabled(read && settings_.minProviders < settings_.minProvidersUpperBound);
  maxFewer_.IsEnabled(read && settings_.maxProvidersLowerBound < settings_.maxProviders);
  maxMore_.IsEnabled(read && settings_.maxProviders < settings_.maxProvidersUpperBound);
  residential_.IsEnabled(read);
  uniqueIp_.IsEnabled(read);
  residential_.IsOn(settings_.residentialOnly);
  uniqueIp_.IsOn(settings_.uniqueIp);
  applying_ = false;

  // the exit filter status where it is about: the exit type's under the
  // switches; the carrier's is the carrier's note, which says it in amber
  const bool carrierStatus = exitFilterStatus_ == advanced::kStatusCarrierUnsupported;
  const auto line = carrierStatus ? std::nullopt : advanced::StatusLineFor(exitFilterStatus_);
  const bool pro = actions_.isPro && actions_.isPro();
  statusText_.Text(line ? Loc(line->key) : hstring{});
  statusText_.Visibility(line ? Visibility::Visible : Visibility::Collapsed);
  statusGetPro_.Visibility(line && line->getPro && !pro ? Visibility::Visible : Visibility::Collapsed);
  carrierNote_.Foreground(carrierStatus ? Media::Brush(colors::MakeBrush(colors::kUrAmber))
                                        : Media::Brush(colors::MutedBrush()));

  // the sdk sets the carrier and Fixed IP's backup aside while Unique IP is
  // on: their rows grey out (the row style's disabled state); the backup's
  // also while Fixed IP is off, still showing the backup or None, its note
  // saying it works with Fixed IP on
  const bool fixedIp = actions_.isFixedIp && actions_.isFixedIp();
  carrierRow_.IsEnabled(read && !settings_.uniqueIp);
  backupRow_.IsEnabled(advanced::BackupRowEnabled(read, fixedIp, settings_.uniqueIp));
  // and say why, under each
  const Visibility unused = read && settings_.uniqueIp ? Visibility::Visible : Visibility::Collapsed;
  carrierUnused_.Visibility(unused);
  backupUnused_.Visibility(unused);
  carrierValue_.Text(settings_.carrierId.empty() ? Loc("advanced_carrier_any") : H(settings_.carrierName));
  // the published read of the list (SdkHost::ExcludedExitLocations): no wait
  excludedValue_.Text(hstring{std::to_wstring(sdk_.ExcludedExitLocations().size())});
  backupValue_.Text(settings_.fixedIpBackup ? PlaceName(*settings_.fixedIpBackup) : Loc("none"));
  RenderSpeedCheck();
}

void AdvancedSheet::RenderSpeedCheck() {
  if (!testButton_) return;
  // the list from the start; in its place, with Test off, the line that says
  // why there is none: not connected, or connected with no providers yet
  const bool connected = speedCheck_.open && speedCheck_.connected;
  const bool listed = connected && !speedCheck_.results.empty();
  // Test, off with nothing to test; while a test runs Stop testing (owner,
  // 2026-12-08: "There needs to be a way to stop testing"), on, in the
  // secondary style, in the same place at the same size
  const advanced::SpeedTestButton button = advanced::SpeedTestButtonFor(speedCheck_.running, listed);
  testLabel_.Opacity(button.stops ? 0 : 1);
  stopLabel_.Opacity(button.stops ? 1 : 0);
  AutomationProperties::SetName(testButton_, Loc(button.key));
  ApplySpeedTestStyle(testButton_, button.stops);
  testButton_.IsEnabled(button.enabled);
  removeSlow_.IsEnabled(listed && !speedCheck_.running && speedCheck_.hasSlowProviders);
  speedRows_.Visibility(listed ? Visibility::Visible : Visibility::Collapsed);
  speedEmpty_.Visibility(listed ? Visibility::Collapsed : Visibility::Visible);
  speedEmpty_.Text(Loc(connected ? "conn_finding_providers" : "advanced_speed_connect_first"));

  // the rows in the sdk's order, each kept by its provider: a row updates in
  // place and never moves; a provider gone leaves, a new one takes its place
  std::vector<SpeedRow> rows;
  if (listed) {
    for (urnet::ProviderSpeedResult const& result : speedCheck_.results) {
      const std::string clientId = result.ClientId.value_or(std::string());
      auto kept = std::find_if(speedRowList_.begin(), speedRowList_.end(), [&clientId](SpeedRow const& row) {
        return !clientId.empty() && row.clientId == clientId;
      });
      SpeedRow row = kept != speedRowList_.end() ? *kept : MakeSpeedRow(clientId);
      UpdateSpeedRow(row, result, speedCheck_.running);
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
  row.remove.IsEnabled(!clientId.empty());
  // weakly: the button is the row's own child
  row.remove.Click([weak = weak_from_this(), clientId, root = winrt::make_weak(row.root)](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || clientId.empty()) return;
    // gone at once; the sdk drops the row and its next read agrees
    if (auto shown = root.get()) shown.Visibility(Visibility::Collapsed);
    self->sdk_.RemoveProvider(clientId);
  });
  Grid::SetColumn(row.remove, 2);
  row.root.Children().Append(row.remove);
  return row;
}

void AdvancedSheet::UpdateSpeedRow(SpeedRow const& row, urnet::ProviderSpeedResult const& result, bool running) {
  const hstring place = ResultPlace(result);
  row.place.Text(place);
  // the metrics line: each value with its unit, "—" for one not measured yet;
  // the faint text for a row never tested while no test runs; Slow after a
  // slow one's values once its test is done, and No answer in their place, in
  // the warning text
  const advanced::SpeedRowLine line =
      advanced::SpeedRowLineFor(result.State, result.HasLatency, result.HasSpeed, result.Slow, running);
  const std::wstring dash{advanced::kNotMeasured};
  const std::wstring latency =
      line.latencyPending ? urnw::Format("dns_lookup_latency", dash)
                          : urnw::Format("dns_lookup_latency", advanced::LatencyMillis(result.LatencyMillis));
  const std::wstring speed =
      line.speedPending ? urnw::Format("provide_share_speed_mbps", dash)
                        : urnw::Format("provide_share_speed_mbps", advanced::SpeedMbps(result.SpeedBytesPerSecond));
  const std::wstring word = line.wordKey ? std::wstring{Loc(*line.wordKey)} : std::wstring{};
  row.metrics.Text(hstring{advanced::SpeedLineText(line, latency, speed, word)});
  row.metrics.Foreground(SpeedToneBrush(line.tone));
  // the ring: the measured metric's progress, a spinner while a value is
  // still to come and nothing is measured, else empty
  const advanced::SpeedIndicator indicator =
      advanced::SpeedIndicatorFor(result.State, result.HasLatency, result.HasSpeed, running);
  const auto ringKey = advanced::SpeedIndicatorKey(indicator);
  const std::wstring ringWords = ringKey ? std::wstring{Loc(*ringKey)} : std::wstring{};
  ApplySpeedRing(row.ring, indicator,
                 advanced::SpeedIndicatorPercent(indicator, result.LatencyProgress, result.SpeedProgress), ringWords);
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
    settings_.residentialOnly = on;
    sdk_.SetResidentialOnly(on);
  } else {
    settings_.uniqueIp = on;
    sdk_.SetUniqueIp(on);
  }
  // shown at once (the carrier's and the backup's rows with Unique IP); the
  // sdk's read follows
  Render();
}

void AdvancedSheet::CloseFor(Next next, std::string feature) {
  next_ = next;
  nextFeature_ = std::move(feature);
  dialog_.Hide();
}

void AdvancedSheet::ShowEditor() {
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

  // the carriers the providers of the place in use report
  carriersLoading_ = true;
  carriers_.clear();
  RenderCarriers();
  const uint64_t sequence = ++carriersSequence_;
  auto queue = dialog_.DispatcherQueue();
  std::weak_ptr<AdvancedSheet> weak = weak_from_this();
  sdk_.FindProviderCarriers(sdk_.SelectedLocation(),
                            [queue, weak, sequence](std::vector<urnet::ProviderCarrier> carriers, bool) {
                              // a failed call leaves Any, the one choice that needs no data
                              queue.TryEnqueue([weak, sequence, carriers = std::move(carriers)]() mutable {
                                auto self = weak.lock();
                                if (!self || self->carriersSequence_ != sequence) return;
                                self->carriersLoading_ = false;
                                self->carriers_ = std::move(carriers);
                                self->RenderCarriers();
                              });
                            });
}

void AdvancedSheet::RenderCarriers() {
  if (!carrierRows_) return;
  carrierRows_.Children().Clear();
  auto choose = [this](std::string id, std::string name) {
    settings_.carrierId = id;
    settings_.carrierName = name;
    sdk_.SetCarrier(std::move(id), std::move(name));
    ShowEditor();
  };
  // Any first, always there
  Button any = ChoiceRow(Loc("advanced_carrier_any"), hstring{}, settings_.carrierId.empty());
  any.Click([weak = weak_from_this(), choose](auto const&, auto const&) {
    if (auto self = weak.lock()) choose(std::string(), std::string());
  });
  carrierRows_.Children().Append(any);
  for (urnet::ProviderCarrier const& carrier : carriers_) {
    Button row = ChoiceRow(H(carrier.name), hstring{urnw::Plural("widget_provider_count", carrier.provider_count)},
                           carrier.carrier_id == settings_.carrierId);
    row.Click([weak = weak_from_this(), choose, id = carrier.carrier_id, name = carrier.name](auto const&, auto const&) {
      if (auto self = weak.lock()) choose(id, name);
    });
    carrierRows_.Children().Append(row);
  }
  if (carriersLoading_) {
    ProgressRing ring;
    ring.IsActive(true);
    ring.Width(20);
    ring.Height(20);
    ring.HorizontalAlignment(HorizontalAlignment::Left);
    ring.Margin(Thickness{12, 8, 0, 0});
    carrierRows_.Children().Append(ring);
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
    settings_.fixedIpBackup = place;
    sdk_.SetFixedIpBackup(std::move(place));
    ShowEditor();
  };
  // None first, always there
  Button none = ChoiceRow(Loc("none"), hstring{}, !settings_.fixedIpBackup.has_value());
  none.Click([weak = weak_from_this(), choose](auto const&, auto const&) {
    if (auto self = weak.lock()) choose(std::nullopt);
  });
  backupRows_.Children().Append(none);
  // the backup kept, then the search's places
  std::vector<urnet::ConnectLocation> places;
  if (settings_.fixedIpBackup) places.push_back(*settings_.fixedIpBackup);
  for (urnet::ConnectLocation const& place : backups_) {
    if (!settings_.fixedIpBackup || !SamePlace(*settings_.fixedIpBackup, place)) places.push_back(place);
  }
  for (urnet::ConnectLocation const& place : places) {
    const bool chosen = settings_.fixedIpBackup && SamePlace(*settings_.fixedIpBackup, place);
    Button row = ChoiceRow(PlaceName(place), hstring{}, chosen);
    row.Click([weak = weak_from_this(), choose, place](auto const&, auto const&) {
      if (auto self = weak.lock()) choose(place);
    });
    backupRows_.Children().Append(row);
  }
}

}  // namespace urnw
