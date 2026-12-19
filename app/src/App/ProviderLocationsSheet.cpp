// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ProviderLocationsSheet.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include <algorithm>
#include <chrono>

#include "IpFamilyStatusRow.h"  // IpFamilyLabelText: the shared row label
#include "Localization.h"
#include "PageContext.h"  // pages::Adv
#include "Sdk.h"
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "Strings.h"  // Widen: the utf-8 sdk ids into the wide localized text
#include "Theme.h"    // the sheet's dialog takes the app's theme
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Shapes;

// NOTE on captures: row handlers capture the owning sheet weakly. The window
// holds the sheet's shared_ptr while the dialog is showing, so lock() always
// succeeds during interaction; a strong capture would cycle and leak the tree.

namespace urnw {
namespace {

// wingdi.h declares ::Ellipse; alias the XAML shape so unqualified lookup under
// the using-directives stays unambiguous
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
namespace automation = winrt::Microsoft::UI::Xaml::Automation;
namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;

constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};

// The globe box. Fit-center scales the globe to the smaller dimension and
// centers it in both, so this height is what the globe actually occupies and
// nothing spills into the rows below. Sized with the list cap so the whole
// dialog stays inside the app's established ~520 content-height budget
// (MakeSheetScroll in StatsSheets.cpp) -- a ContentDialog does not scroll its
// own content, so overshooting it clips instead of scrolling.
constexpr double kGlobeHeight = 220;
constexpr double kListMaxHeight = 260;

// Row dot geometry, mirroring the globe's: the ring is an outline
// kDotRingGap outside the solid dot's edge, and the box is sized for the ring
// so the column width never changes with selection. The dot diameter matches
// the location-chooser rows (MakeDot(..., 12)) so a country reads the same size
// everywhere; it lives in ProviderLocations.h, where ProviderRowDotRings lays
// the dot's extender rings out inside it.
constexpr double kDotDiameter = kProviderRowDotDiameter;
constexpr double kDotRingGap = 4;
constexpr double kDotRingStroke = 1.5;
constexpr double kDotBox = kDotDiameter + (kDotRingGap + kDotRingStroke) * 2;

// The ring that leads an extender line: the connect drawer extender panel's
// ring on apple, at K2's stroke.
constexpr double kExtenderLineRingDiameter = 10;

hstring H(std::string const& s) { return winrt::to_hstring(s); }

// A UI string from the shared localization store, by key id (Localization.h).
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

TextBlock MakeText(hstring const& text, double fontSize, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock tb;
  tb.Text(text);
  tb.FontSize(fontSize);
  if (brush) tb.Foreground(brush);
  if (wrap) tb.TextWrapping(TextWrapping::Wrap);
  return tb;
}

Button MakeSubtleButton(hstring const& text) {
  Button button;
  button.Content(winrt::box_value(text));
  button.Background(SolidColorBrush(kTransparent));
  button.BorderThickness(Thickness{0, 0, 0, 0});
  return button;
}

ContentDialog MakeDialog(XamlRoot const& root, hstring const& title) {
  ContentDialog dialog;
  dialog.XamlRoot(root);
  dialog.Title(winrt::box_value(title));
  dialog.CloseButtonText(Loc("close"));
  // brand sheet surface (macOS sheet background)
  dialog.Background(colors::BackgroundBrush());
  // a dialog is hosted outside the window's tree: it takes the theme itself
  theme::Track(dialog);
  return dialog;
}

// "AABBCC" / "#AABBCC" / "AARRGGBB" -> Color (fallback muted gray). A token, so
// the fallback follows the theme; a country's own color is the sdk's, darkened
// on the light theme (colors::DataColor).
colors::ThemeColor ColorFromHex(std::string hex) {
  if (!hex.empty() && hex[0] == '#') hex = hex.substr(1);
  auto parse = [&](size_t offset) {
    return static_cast<uint8_t>(std::stoul(hex.substr(offset, 2), nullptr, 16));
  };
  try {
    // the sdk's color on the dark theme, darkened to 3:1 on the light one
    if (hex.size() == 6) return colors::DataColor(winrt::Windows::UI::Color{255, parse(0), parse(2), parse(4)});
    if (hex.size() == 8) return colors::DataColor(winrt::Windows::UI::Color{parse(0), parse(2), parse(4), parse(6)});
  } catch (...) {
  }
  return colors::kTextMuted;
}

// The row dot color: the provider's country color (the same palette the
// location chooser uses), falling back to the web globe's neutral blue when the
// country is unknown -- so an unlocated provider still reads as a provider.
colors::ThemeColor RowColor(const ProviderLocationRow& row) {
  if (row.countryCode.empty()) return colors::DataColor(winrt::Windows::UI::Color{255, 0x00, 0x99, 0xFF});
  return ColorFromHex(urnet::getColorHex(row.countryCode));
}

// An extender's color (EXTENDER.md K3) as the SDK gave it. One it gave no color
// is muted, as on the connect hero, rather than painted a hue this app invented.
colors::ThemeColor ExtenderColor(std::string const& colorHex) {
  ExtenderRgb rgb{};
  if (!ParseExtenderColorHex(colorHex, rgb)) return colors::kTextMuted;
  return winrt::Windows::UI::Color{255, rgb.r, rgb.g, rgb.b};
}

// One extender ring of a row's dot, centred in the dot's box, as
// ProviderRowDotRings laid it out (K2).
ShapeEllipse MakeDotRing(const ExtenderRing& spec) {
  ShapeEllipse ring;
  ring.Width(spec.diameter);
  ring.Height(spec.diameter);
  ring.Stroke(colors::MakeBrush(ExtenderColor(spec.colorHex)));
  ring.StrokeThickness(spec.stroke);
  if (spec.dashed) {
    DoubleCollection dashes;
    dashes.Append(kExtenderRingDashOn);
    dashes.Append(kExtenderRingDashOff);
    ring.StrokeDashArray(dashes);
    ring.StrokeDashCap(PenLineCap::Round);
  }
  ring.HorizontalAlignment(HorizontalAlignment::Center);
  ring.VerticalAlignment(VerticalAlignment::Center);
  return ring;
}

void SetClipboardText(std::string const& value) {
  winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
  package.SetText(H(value));
  winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
}

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// An extender address set inside a sentence: isolated, so an IPv6 address keeps
// its order in a right-to-left translation.
std::wstring IsolatedAddress(const std::string& address) {
  return L"\u2068" + Widen(address) + L"\u2069";
}

// "2h 5m" / "3m" / "45s", or empty when the SDK has no connected-since stamp.
hstring DurationText(int64_t connectedSinceMillis, int64_t nowMillis) {
  const ConnectedDuration duration = SplitConnectedDuration(connectedSinceMillis, nowMillis);
  if (!duration.valid) return hstring{L""};
  if (0 < duration.hours) {
    return hstring{Format("provider_connected_duration_hours", duration.hours, duration.minutes)};
  }
  if (0 < duration.minutes) {
    return hstring{Format("provider_connected_duration_minutes", duration.minutes)};
  }
  return hstring{Format("provider_connected_duration_seconds", duration.seconds)};
}

}  // namespace

std::shared_ptr<ProviderLocationsSheet> ProviderLocationsSheet::Create(XamlRoot const& root,
                                                                       SdkHost& sdk) {
  auto sheet = std::shared_ptr<ProviderLocationsSheet>(new ProviderLocationsSheet(sdk));
  sheet->Build(root);
  return sheet;
}

void ProviderLocationsSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc("provider_locations_title"));
  std::weak_ptr<ProviderLocationsSheet> weak = weak_from_this();

  StackPanel content;
  content.Spacing(12);
  content.MinWidth(sheetfit::Width(root, 440));

  // fixed globe above the scrolling list (android parity: only the list
  // scrolls). The pair shares one window-height budget (sheetfit): the globe
  // takes its fixed share first and the list's cap takes what is left, so a
  // short window shrinks the list and never the globe.
  const double globeHeight = sheetfit::Height(root, kGlobeHeight);
  Grid globeHost;
  globeHost.Height(globeHeight);
  globeHost.HorizontalAlignment(HorizontalAlignment::Stretch);
  content.Children().Append(globeHost);
  globe_ = std::make_unique<ProviderGlobe>(globeHost);
  globe_->SetOnSelect([weak](std::string clientId) {
    if (auto self = weak.lock()) self->Select(std::move(clientId));
  });
  globe_->SetOnStep([weak](int steps) {
    if (auto self = weak.lock()) self->sdk_.StepProviderSelection(steps);
  });

  status_ = MakeText(L"", 12, colors::MutedBrush(), true);
  status_.Visibility(Visibility::Collapsed);
  content.Children().Append(status_);

  list_ = StackPanel();
  list_.Spacing(4);
  ScrollViewer scroll;
  scroll.Content(list_);
  // the budget minus the globe and the one content spacing between them (12)
  scroll.MaxHeight((std::max)(
      0.0, sheetfit::Height(root, kGlobeHeight + 12 + kListMaxHeight) - globeHeight - 12));
  content.Children().Append(scroll);

  copiedNote_ = MakeText(L"", 11, colors::MutedBrush());
  copiedNote_.Visibility(Visibility::Collapsed);
  content.Children().Append(copiedNote_);

  dialog_.Content(content);
  Render();
}

void ProviderLocationsSheet::Update(std::vector<ProviderLocationRow> rows, bool remoteConnected) {
  rows_ = std::move(rows);
  remoteConnected_ = remoteConnected;

  // The optimistic trim lasts exactly until the next push (android parity): by
  // then the SDK has re-derived the window, so a removed provider is genuinely
  // gone and a removal that did not take (rpc down) puts its row back rather
  // than leaving a provider hidden that is still carrying traffic.
  removing_.clear();
  // the SDK view controller owns the selection and drops one whose provider
  // left the window, so this mirrors it rather than deciding it
  selectedClientId_ = sdk_.SelectedProviderClientId();
  Render();
}

void ProviderLocationsSheet::RefreshSelection() {
  const std::string selected = sdk_.SelectedProviderClientId();
  if (selected == selectedClientId_) return;
  selectedClientId_ = selected;
  Render();
}

void ProviderLocationsSheet::UpdateIdentities(std::vector<ProviderIdentityRow> identities) {
  // value-compare: the identity feed is signal-only and re-fires on churn
  if (SameProviderIdentityRows(identities, identities_)) return;
  identities_ = std::move(identities);
  identityByClientId_.clear();
  for (const ProviderIdentityRow& identity : identities_) {
    identityByClientId_[identity.clientId] = &identity;
  }
  Render();
}

void ProviderLocationsSheet::Render() {
  list_.Children().Clear();
  durationLabels_.clear();

  // the optimistic trim: a row being removed leaves the list immediately
  std::vector<ProviderLocationRow> visible;
  visible.reserve(rows_.size());
  for (const auto& row : rows_) {
    if (removing_.count(row.clientId) == 0) visible.push_back(row);
  }

  FrameworkElement selectedRow{nullptr};
  for (const auto& row : visible) {
    Button rowGrid = MakeProviderRow(row);
    if (row.clientId == selectedClientId_) selectedRow = rowGrid;
    list_.Children().Append(rowGrid);
  }

  // Keep the selection on screen. It moves without the list being touched -- a
  // wheel step on the globe, the default landing on the longest connected
  // provider, a removal handing it to an older one -- and a selection the user
  // cannot see is not a selection. StartBringIntoView scrolls the minimum
  // needed and does nothing for a row that is already visible.
  //
  // Deferred: the rows were appended this tick and have no layout yet, so a
  // bring-into-view now would have nothing to measure.
  if (selectedRow && selectedClientId_ != scrolledToClientId_) {
    scrolledToClientId_ = selectedClientId_;
    if (auto queue = list_.DispatcherQueue()) {
      queue.TryEnqueue([selectedRow] { selectedRow.StartBringIntoView(); });
    }
  }

  // The window state lives in the service's device: while the rpc is down an
  // empty list is unavailable, not "none" -- say so rather than rendering a
  // stale zero as fact (drawer peers-line parity).
  if (!remoteConnected_) {
    status_.Text(Loc("provider_locations_unavailable"));
    status_.Visibility(Visibility::Visible);
  } else if (visible.empty()) {
    // a stay pinned to an extender waits for the exit through it (K10)
    const std::string waitingExtenderIp = sdk_.StayingExtenderIp();
    status_.Text(waitingExtenderIp.empty()
                     ? Loc("provider_locations_empty")
                     : hstring{Format("waiting_for_this_exit_through_extender",
                                      IsolatedAddress(waitingExtenderIp))});
    status_.Visibility(Visibility::Visible);
  } else {
    status_.Visibility(Visibility::Collapsed);
  }

  if (globe_) globe_->SetProviders(visible, selectedClientId_);
}

Button ProviderLocationsSheet::MakeProviderRow(const ProviderLocationRow& row) {
  std::weak_ptr<ProviderLocationsSheet> weak = weak_from_this();
  const bool selected = row.clientId == selectedClientId_;
  const colors::ThemeColor color = RowColor(row);

  Grid grid;
  ColumnDefinition dotColumn, textColumn, actionColumn;
  dotColumn.Width(GridLength{0, GridUnitType::Auto});
  textColumn.Width(GridLength{1, GridUnitType::Star});
  actionColumn.Width(GridLength{0, GridUnitType::Auto});
  grid.ColumnDefinitions().Append(dotColumn);
  grid.ColumnDefinitions().Append(textColumn);
  grid.ColumnDefinitions().Append(actionColumn);
  grid.ColumnSpacing(12);
  grid.Padding(Thickness{0, 6, 0, 6});
  grid.Background(SolidColorBrush(kTransparent));  // hit-testable for Tapped

  // the dot column: a fixed-size box so the row never shifts when the selection
  // ring appears, top aligned beside the four stacked labels
  Grid dotBox;
  dotBox.Width(kDotBox);
  dotBox.Height(kDotBox);
  dotBox.VerticalAlignment(VerticalAlignment::Top);
  // A provider reached through extenders wears their rings (EXTENDER.md K9),
  // the connect hero's geometry at this dot's size: the filled dot shrinks
  // inward and the outermost ring's outer edge is the dot's edge, so the
  // selection ring below stays where it is.
  const ExtenderRingLayout glyph = ProviderRowDotRings(row);
  ShapeEllipse dot;
  dot.Width(glyph.dotDiameter);
  dot.Height(glyph.dotDiameter);
  dot.Fill(colors::MakeBrush(color));
  dot.HorizontalAlignment(HorizontalAlignment::Center);
  dot.VerticalAlignment(VerticalAlignment::Center);
  dotBox.Children().Append(dot);
  for (const ExtenderRing& spec : glyph.rings) dotBox.Children().Append(MakeDotRing(spec));
  if (selected) {
    ShapeEllipse ring;
    // radii are stroke centerlines, so the outline sits kDotRingGap outside the
    // dot's edge
    const double ringDiameter = kDotDiameter + (kDotRingGap + kDotRingStroke / 2) * 2;
    ring.Width(ringDiameter);
    ring.Height(ringDiameter);
    ring.Stroke(colors::MakeBrush(color));
    ring.StrokeThickness(kDotRingStroke);
    ring.HorizontalAlignment(HorizontalAlignment::Center);
    ring.VerticalAlignment(VerticalAlignment::Center);
    dotBox.Children().Append(ring);
  }
  Grid::SetColumn(dotBox, 0);
  grid.Children().Append(dotBox);

  // four labels, left aligned flush to the dot column
  StackPanel text;
  text.Spacing(2);
  text.HorizontalAlignment(HorizontalAlignment::Stretch);

  // the client id, click to copy (ClientContractsSheet precedent)
  TextBlock idText = MakeText(H(row.clientId), 11,
                              selected ? colors::TextBrush() : colors::FaintBrush());
  idText.FontFamily(FontFamily(L"Consolas"));
  idText.TextWrapping(TextWrapping::NoWrap);
  idText.TextTrimming(TextTrimming::CharacterEllipsis);
  idText.HorizontalAlignment(HorizontalAlignment::Left);
  {
    const std::string copyId = row.clientId;
    idText.Tapped([weak, copyId](IInspectable const&, Input::TappedRoutedEventArgs const& args) {
      // the id owns the tap; the row's select handler must not also fire
      args.Handled(true);
      if (auto self = weak.lock()) self->CopyClientId(copyId);
    });
  }
  // the id, plus the provider's identity identicon as a trailing badge when a
  // verified e2e session exists. A 2-column grid (id Star, badge Auto) so a
  // long id ellipsizes instead of pushing the badge off; the badge is created
  // only on a join hit, so absence is the "not e2e" state (no placeholder).
  if (auto it = identityByClientId_.find(row.clientId); it != identityByClientId_.end()) {
    Grid idRow;
    ColumnDefinition idCol, badgeCol;
    idCol.Width(GridLength{1, GridUnitType::Star});
    badgeCol.Width(GridLength{0, GridUnitType::Auto});
    idRow.ColumnDefinitions().Append(idCol);
    idRow.ColumnDefinitions().Append(badgeCol);
    idRow.ColumnSpacing(6);
    Grid::SetColumn(idText, 0);
    idRow.Children().Append(idText);
    FrameworkElement badge = MakeIdenticonBadge(identiconCache_, *it->second);
    ToolTipService::SetToolTip(badge, box_value(Loc("post_quantum_encryption")));
    Grid::SetColumn(badge, 1);
    idRow.Children().Append(badge);
    text.Children().Append(idRow);
  } else {
    text.Children().Append(idText);
  }

  const std::string place = PlaceLabel(row);
  TextBlock placeText = MakeText(
      row.hasLocation && !place.empty() ? H(place) : Loc("provider_location_unknown"), 13,
      colors::TextBrush(), true);
  placeText.HorizontalAlignment(HorizontalAlignment::Left);
  // The place, with the provider's address-family tag beside it (IPV6.md D2):
  // "both" / "v4" / "v6", the same label the drawer's histogram rows carry. A
  // 2-column grid (place Star, tag Auto) so a long place name wraps under the
  // tag instead of pushing it off; the tag is a hairline chip in the muted
  // text color, like the location chooser's chips, top aligned to the first
  // line of the place.
  {
    Grid placeRow;
    ColumnDefinition placeCol, tagCol;
    placeCol.Width(GridLength{1, GridUnitType::Star});
    tagCol.Width(GridLength{0, GridUnitType::Auto});
    placeRow.ColumnDefinitions().Append(placeCol);
    placeRow.ColumnDefinitions().Append(tagCol);
    placeRow.ColumnSpacing(8);
    Grid::SetColumn(placeText, 0);
    placeRow.Children().Append(placeText);

    // an SDK that predates the field sends no label; such a provider carries
    // v4, which is what IpFamilyLabelText renders for an unknown token
    Border tag;
    tag.BorderBrush(colors::MutedBrush());
    tag.BorderThickness(Thickness{1, 1, 1, 1});
    tag.CornerRadius(CornerRadius{4, 4, 4, 4});
    tag.Padding(Thickness{5, 1, 5, 1});
    tag.VerticalAlignment(VerticalAlignment::Top);
    TextBlock tagText = MakeText(IpFamilyLabelText(row.ipFamilyLabel), 10, colors::MutedBrush());
    tag.Child(tagText);
    ToolTipService::SetToolTip(tag, box_value(pages::Adv("ip_families", L"IP versions")));
    Grid::SetColumn(tag, 1);
    placeRow.Children().Append(tag);
    text.Children().Append(placeRow);
  }

  TextBlock coordinatesText = MakeText(H(CoordinatesLabel(row)), 12, colors::MutedBrush());
  coordinatesText.FontFamily(FontFamily(L"Consolas"));
  coordinatesText.HorizontalAlignment(HorizontalAlignment::Left);
  text.Children().Append(coordinatesText);

  TextBlock durationText = MakeText(DurationText(row.connectedSinceMillis, NowMillis()), 12,
                                    colors::MutedBrush());
  durationText.HorizontalAlignment(HorizontalAlignment::Left);
  text.Children().Append(durationText);
  durationLabels_.emplace_back(row.connectedSinceMillis, durationText);

  // the extenders carrying the connection to this provider, one line each with
  // its ring color: usually none, one through an extender, briefly two across a
  // transport migration
  for (const ExtenderMark& extender : row.extenders) {
    text.Children().Append(MakeExtenderLine(extender, selected));
  }

  // "Stay on this exit", the SDK's: the selected row offers it, through the
  // row's extender when the device keeps a pin, and the provider the
  // connection already stays on says so instead
  const SdkHost::StayOnExitView stay = sdk_.StayOnExitOf(row.clientId);
  if (stay.state == urnet::StayOnExitOffer) {
    {
      TextBlock note = MakeText(stay.extenderIp.empty() ? Loc("stay_on_this_exit_note")
                                                        : Loc("stay_on_this_exit_extender_note"),
                                12, colors::MutedBrush(), true);
      note.HorizontalAlignment(HorizontalAlignment::Left);
      note.Margin(Thickness{0, 4, 0, 0});
      text.Children().Append(note);
      HyperlinkButton stayButton;
      stayButton.Content(winrt::box_value(Loc("stay_on_this_exit")));
      stayButton.FontSize(12);
      stayButton.Padding(Thickness{0, 2, 0, 2});
      stayButton.HorizontalAlignment(HorizontalAlignment::Left);
      const std::string stayClientId = row.clientId;
      stayButton.Click([weak, stayClientId](IInspectable const&, RoutedEventArgs const&) {
        if (auto self = weak.lock()) self->StayOnExit(stayClientId);
      });
      text.Children().Append(stayButton);
    }
  } else if (stay.state == urnet::StayOnExitStaying) {
    TextBlock staying = MakeText(
        stay.extenderIp.empty()
            ? Loc("staying_on_this_exit")
            : hstring{Format("staying_on_this_exit_through_extender", IsolatedAddress(stay.extenderIp))},
        12, colors::MutedBrush(), true);
    staying.HorizontalAlignment(HorizontalAlignment::Left);
    staying.Margin(Thickness{0, 4, 0, 0});
    text.Children().Append(staying);
  }

  Grid::SetColumn(text, 1);
  grid.Children().Append(text);

  // Remove: WinUI desktop has no swipe idiom, so this is the app's inline
  // destructive row action, matching the split-rule and DNS-server rows exactly
  // (subtle button, no danger tint -- the app reserves DangerBrush for the
  // page-level destructive action). Top aligned rather than centered because
  // this row is four lines tall.
  Button remove = MakeSubtleButton(L"✕");
  automation::AutomationProperties::SetName(remove, Loc("advanced_remove_provider"));
  remove.FontSize(11);
  remove.Padding(Thickness{6, 2, 6, 2});
  remove.VerticalAlignment(VerticalAlignment::Top);
  {
    const std::string removeId = row.clientId;
    remove.Click([weak, removeId](IInspectable const& sender, RoutedEventArgs const&) {
      if (auto button = sender.try_as<Button>()) button.IsEnabled(false);
      if (auto self = weak.lock()) self->Remove(removeId);
    });
  }
  Grid::SetColumn(remove, 2);
  grid.Children().Append(remove);

  // The row is a Button, not a Grid with Tapped: a Panel has no automation peer
  // and no keyboard activation, so a screen reader could list the providers and
  // never select one. The text column is Raw so the Button's name is the row's
  // one accessible node; the remove button inside stays its own.
  automation::AutomationProperties::SetAccessibilityView(
      text, peers::AccessibilityView::Raw);
  std::wstring announced{row.hasLocation && !place.empty() ? std::wstring{H(place)}
                                                          : std::wstring{Loc("provider_location_unknown")}};
  if (!row.ipFamilyLabel.empty()) {
    announced += L", " + std::wstring{IpFamilyLabelText(row.ipFamilyLabel)};
  }
  if (selected) announced += L", " + std::wstring{Loc("selected_provider")};
  Button rowButton;
  if (auto app = Application::Current()) {
    auto key = winrt::box_value(hstring{L"UrPaneRowButtonStyle"});
    if (app.Resources().HasKey(key)) {
      rowButton.Style(app.Resources().Lookup(key).try_as<Style>());
    }
  }
  rowButton.Content(grid);
  rowButton.HorizontalAlignment(HorizontalAlignment::Stretch);
  rowButton.HorizontalContentAlignment(HorizontalAlignment::Stretch);
  automation::AutomationProperties::SetName(rowButton, hstring{announced});
  {
    const std::string selectId = row.clientId;
    rowButton.Click([weak, selectId](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) self->Select(selectId);
    });
  }
  return rowButton;
}

// One extender on a provider row (EXTENDER.md K9): a small ring in the
// extender's color, then its address, which is the extender's id on the rows,
// in the client id's monospaced face and colors. Clicking it copies the
// address, as the client id copies itself.
Grid ProviderLocationsSheet::MakeExtenderLine(const ExtenderMark& extender, bool selected) {
  std::weak_ptr<ProviderLocationsSheet> weak = weak_from_this();

  // ring Auto, address Star, so a long v6 address ellipsizes rather than
  // widening the row; left aligned, so only the line itself takes the click
  Grid line;
  ColumnDefinition ringColumn, addressColumn;
  ringColumn.Width(GridLength{0, GridUnitType::Auto});
  addressColumn.Width(GridLength{1, GridUnitType::Star});
  line.ColumnDefinitions().Append(ringColumn);
  line.ColumnDefinitions().Append(addressColumn);
  line.ColumnSpacing(6);
  line.Margin(Thickness{0, 2, 0, 0});
  line.HorizontalAlignment(HorizontalAlignment::Left);
  line.Background(SolidColorBrush(kTransparent));  // hit-testable across the gap

  // sized as the extender panel sizes its rings: the stroke straddles the
  // geometry, so the ring is kExtenderLineRingDiameter across at K2's stroke
  ShapeEllipse ring;
  ring.Width(kExtenderLineRingDiameter - kExtenderRingStroke);
  ring.Height(kExtenderLineRingDiameter - kExtenderRingStroke);
  ring.StrokeThickness(kExtenderRingStroke);
  ring.Stroke(colors::MakeBrush(ExtenderColor(extender.colorHex)));
  ring.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(ring, 0);
  line.Children().Append(ring);

  TextBlock address = MakeText(H(extender.ip), 11,
                               selected ? colors::TextBrush() : colors::FaintBrush());
  address.FontFamily(FontFamily(L"Consolas"));
  address.TextWrapping(TextWrapping::NoWrap);
  address.TextTrimming(TextTrimming::CharacterEllipsis);
  address.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(address, 1);
  line.Children().Append(address);

  // read as one element, "Extender 203.0.113.7", not as a ring and a string of
  // digits
  const std::wstring spokenAddress = Widen(extender.ip);
  automation::AutomationProperties::SetName(
      line, hstring{Format("extender_address_label", spokenAddress)});
  automation::AutomationProperties::SetAccessibilityView(ring, peers::AccessibilityView::Raw);
  automation::AutomationProperties::SetAccessibilityView(address, peers::AccessibilityView::Raw);
  // the row has no context menu, so the copy action's name is the line's
  // tooltip, as on linux and the web
  ToolTipService::SetToolTip(line, box_value(Loc("copy_extender_address")));

  const std::string copyIp = extender.ip;
  line.Tapped([weak, copyIp](IInspectable const&, Input::TappedRoutedEventArgs const& args) {
    // the line owns the tap; the row's select handler must not also fire
    args.Handled(true);
    if (auto self = weak.lock()) self->CopyExtenderAddress(copyIp);
  });
  return line;
}

void ProviderLocationsSheet::Select(std::string clientId) {
  if (clientId == selectedClientId_) return;
  // the SDK view controller is the source of truth; it reports back through the
  // selection handler, which lands in RefreshSelection
  sdk_.SetSelectedProviderClientId(clientId);
  selectedClientId_ = std::move(clientId);
  Render();
}

void ProviderLocationsSheet::Remove(const std::string& clientId) {
  // trim locally first so the row does not linger through the SDK round trip;
  // the SDK reports the window change a moment later and confirms it
  removing_.insert(clientId);
  // returns at once: the removal is an rpc to the service, made on SdkHost's
  // write worker. The view controller moves the selection to the nearest other
  // provider there when the removed one is selected, and its selection handler
  // lands that in RefreshSelection, as a wheel step's does, so this neither
  // clears the selection nor reads it back
  sdk_.RemoveConnectedProvider(clientId);
  Render();
}

void ProviderLocationsSheet::StayOnExit(const std::string& clientId) {
  // the SDK's location: the one provider, by its client id, as a public exit,
  // through the extender the stay pins (EXTENDER.md K10)
  const std::optional<urnet::ConnectLocation> location = sdk_.StayOnExitLocation(clientId);
  if (!location) return;
  // the same gated connect as a location pick, then back to the connect page
  sdk_.Connect(*location);
  dialog_.Hide();
}

void ProviderLocationsSheet::CopyClientId(const std::string& clientId) {
  SetClipboardText(clientId);
  // label, then the id that was copied (data, not prose)
  copiedNote_.Text(hstring{Localized("client_id_copied") + L": " + Widen(clientId)});
  copiedNote_.Visibility(Visibility::Visible);
}

void ProviderLocationsSheet::CopyExtenderAddress(const std::string& ip) {
  SetClipboardText(ip);
  // the client id's note: label, then the address that was copied
  copiedNote_.Text(hstring{Localized("extender_address_copied") + L": " + Widen(ip)});
  copiedNote_.Visibility(Visibility::Visible);
}

void ProviderLocationsSheet::RefreshDurations() {
  const int64_t now = NowMillis();
  for (auto& [connectedSinceMillis, label] : durationLabels_) {
    label.Text(DurationText(connectedSinceMillis, now));
  }
}

void ProviderLocationsSheet::Tick() {
  if (globe_) globe_->Tick();
  // the durations tick locally against the absolute connected-since stamps, so
  // a running clock costs one text update a second instead of an SDK event per
  // provider
  if (++tickCount_ % 10 == 0) RefreshDurations();  // ~1s cadence on the 100ms clock
}

}  // namespace urnw
