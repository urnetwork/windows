// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "UrComponents.h"
#include "Localization.h"  // Localized

#include <chrono>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.UI.Text.h>

#include "Log.h"
#include "Strings.h"  // Narrow, for the hresult message in the snackbar guard
#include "UrColors.h"

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

namespace urnw::kit {
namespace {

// The one icon font (kIconFontFamily, UrComponents.h): Segoe Fluent Icons,
// falling back to Segoe MDL2 Assets where Windows 10 lacks it. App.xaml
// carries the same list under UrIconFontFamily.
Media::FontFamily IconFont() { return Media::FontFamily(kIconFontFamily); }

}  // namespace

void SetTextOrCollapse(TextBlock const& line, winrt::hstring const& text) {
  if (!line) return;
  line.Text(text);
  line.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
}

void ClipToBounds(Grid const& host) {
  if (!host) return;
  auto apply = [](FrameworkElement const& element, winrt::Windows::Foundation::Size const& size) {
    Media::RectangleGeometry clip;
    clip.Rect({0, 0, static_cast<float>(size.Width), static_cast<float>(size.Height)});
    element.Clip(clip);
  };
  host.SizeChanged([apply](winrt::Windows::Foundation::IInspectable const& sender,
                           SizeChangedEventArgs const& args) {
    if (auto element = sender.try_as<FrameworkElement>()) {
      apply(element, args.NewSize());
    }
  });
}

std::string SanitizeExternalDisplayText(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  bool haveBase = false;  // a kept character the next mark may attach to
  bool markKept = false;  // the current base already carries its one mark
  size_t i = 0;
  while (i < text.size()) {
    // One UTF-8 codepoint. Ill-formed bytes pass through untouched: this is a
    // display filter, not a validator, and mangling bytes it cannot read is
    // worse than showing them.
    const auto lead = static_cast<unsigned char>(text[i]);
    char32_t cp = lead;
    size_t len = 1;
    if (0xC0 <= lead && lead < 0xE0) {
      cp = lead & 0x1F;
      len = 2;
    } else if (0xE0 <= lead && lead < 0xF0) {
      cp = lead & 0x0F;
      len = 3;
    } else if (0xF0 <= lead && lead < 0xF8) {
      cp = lead & 0x07;
      len = 4;
    }
    bool valid = i + len <= text.size();
    for (size_t k = 1; valid && k < len; ++k) {
      const auto cont = static_cast<unsigned char>(text[i + k]);
      valid = (cont & 0xC0) == 0x80;
      cp = (cp << 6) | (cont & 0x3F);
    }
    if (!valid) {
      out.push_back(text[i]);
      ++i;
      continue;
    }
    // Unicode Mn/Me approximated by range, to stay dependency-free: the
    // combining diacriticals block plus its three extended blocks. At most one
    // kept mark per base character - the second mark of a stack is where the
    // overlap starts.
    const bool isMark = (0x0300 <= cp && cp <= 0x036F) || (0x1AB0 <= cp && cp <= 0x1AFF) ||
                        (0x1DC0 <= cp && cp <= 0x1DFF) || (0x20D0 <= cp && cp <= 0x20FF);
    // Zero-width and bidi/format characters: invisible ink, and the bidi
    // controls reorder the text around them.
    const bool isFormat = (0x200B <= cp && cp <= 0x200F) || (0x202A <= cp && cp <= 0x202E) ||
                          (0x2060 <= cp && cp <= 0x206F) || cp == 0xFEFF;
    if (isMark) {
      if (haveBase && !markKept) {
        markKept = true;
        out.append(text, i, len);
      }
    } else if (!isFormat) {
      out.append(text, i, len);
      haveBase = true;
      markKept = false;
    }
    i += len;
  }
  return out;
}

Controls::Border MakeDivider() {
  Controls::Border rule;
  rule.Height(1);
  rule.HorizontalAlignment(HorizontalAlignment::Stretch);
  rule.Background(urnw::colors::BorderBrush());
  return rule;
}

Button MakeHelpButton(winrt::hstring const& title, winrt::hstring const& body) {
  Button button;
  button.Width(28);
  button.Height(28);
  button.Padding(ThicknessHelper::FromUniformLength(0));
  button.Background(nullptr);
  button.BorderThickness(ThicknessHelper::FromUniformLength(0));
  button.VerticalAlignment(VerticalAlignment::Center);
  FontIcon glyph;
  glyph.FontFamily(IconFont());
  glyph.Glyph(L"");  // Unknown: a question mark in a circle
  glyph.FontSize(14);
  glyph.Foreground(urnw::colors::MutedBrush());
  button.Content(glyph);
  Automation::AutomationProperties::SetName(button, title);
  ToolTipService::SetToolTip(button, winrt::box_value(title));

  StackPanel content;
  content.Spacing(8);
  content.MaxWidth(320);
  TextBlock heading;
  heading.Text(title);
  heading.TextWrapping(TextWrapping::Wrap);
  content.Children().Append(heading);
  TextBlock text;
  text.Text(body);
  text.TextWrapping(TextWrapping::Wrap);
  content.Children().Append(text);
  Flyout flyout;
  flyout.Content(content);
  button.Flyout(flyout);
  return button;
}

FrameworkElement MakeSectionHeader(winrt::hstring const& glyph, winrt::hstring const& text) {
  StackPanel row;
  row.Orientation(Controls::Orientation::Horizontal);
  row.Spacing(8);

  FontIcon icon;
  icon.FontFamily(IconFont());
  icon.Glyph(glyph);
  icon.FontSize(16);
  icon.Foreground(urnw::colors::MutedBrush());
  icon.VerticalAlignment(VerticalAlignment::Center);
  // decoration beside a label that already carries the word
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  row.Children().Append(icon);

  TextBlock label;
  label.Text(text);
  label.FontSize(14);
  label.Foreground(urnw::colors::TextBrush());
  label.VerticalAlignment(VerticalAlignment::Center);
  row.Children().Append(label);
  return row;
}

namespace {

// A style out of the app dictionary, by key, or null if it is missing. Applying
// styles by key rather than by hand is what keeps the strip in step with
// App.xaml; a missing key must not throw a layout away.
Style StyleByKey(wchar_t const* key) {
  auto app = Application::Current();
  if (!app) return nullptr;
  auto boxed = winrt::box_value(winrt::hstring{key});
  if (!app.Resources().HasKey(boxed)) return nullptr;
  return app.Resources().Lookup(boxed).try_as<Style>();
}

}  // namespace

StatusField MakeStatusField(winrt::hstring const& label, bool withDot,
                            winrt::hstring const& accessibleName) {
  StackPanel row;
  row.Orientation(Controls::Orientation::Horizontal);
  row.Spacing(8);
  row.VerticalAlignment(VerticalAlignment::Center);

  StatusField field;
  if (withDot) {
    field.dot = winrt::Microsoft::UI::Xaml::Shapes::Ellipse();
    field.dot.Width(8);
    field.dot.Height(8);
    field.dot.VerticalAlignment(VerticalAlignment::Center);
    // the colour IS the information, and the text beside it says the same
    // thing in words, so the shape itself is decoration to a screen reader
    Automation::AutomationProperties::SetAccessibilityView(
        field.dot, Automation::Peers::AccessibilityView::Raw);
    row.Children().Append(field.dot);
  }

  if (!label.empty()) {
    field.caption = TextBlock();
    field.caption.Text(label);
    if (auto style = StyleByKey(L"UrStatusFieldLabelStyle")) field.caption.Style(style);
    // The caption is the field's NAME and the value is its content: announcing
    // "Selected provider" as a separate static-text item beside "Berlin" makes
    // the strip six unrelated fragments instead of three facts. This is also
    // why hiding the caption at narrow widths costs a screen reader nothing.
    Automation::AutomationProperties::SetAccessibilityView(
        field.caption, Automation::Peers::AccessibilityView::Raw);
    row.Children().Append(field.caption);
  }

  field.value = TextBlock();
  if (auto style = StyleByKey(L"UrStatusFieldValueStyle")) field.value.Style(style);
  field.name = accessibleName.empty() ? label : accessibleName;
  // Seeded here and rewritten by SetStatusFieldValue on every update; a field
  // with no value yet announces at least what it is.
  Automation::AutomationProperties::SetName(field.value, field.name);
  row.Children().Append(field.value);

  field.root = row;
  return field;
}

void SetStatusFieldValue(StatusField const& field, winrt::hstring const& value) {
  if (!field.value) return;
  field.value.Text(value);
  Automation::AutomationProperties::SetName(
      field.value,
      field.name.empty() ? value : field.name + winrt::hstring{L", "} + value);
}

Controls::Border MakeStatusSeparator() {
  Controls::Border rule;
  rule.Width(1);
  rule.Height(14);
  rule.Margin(ThicknessHelper::FromLengths(12, 0, 12, 0));
  rule.VerticalAlignment(VerticalAlignment::Center);
  rule.Background(urnw::colors::BorderBrush());
  return rule;
}

// ---- the pane shell's dynamic rows (R3) ------------------------------------

Controls::Border MakePaneRow(double height) {
  Controls::Border row;
  // Height, not MinHeight. A minimum is what lets one row of a list grow when
  // its content happens to be longer, and a list whose rows are mostly-but-not-
  // always the same height is precisely the defect this layout answers.
  row.Height(height);
  row.HorizontalAlignment(HorizontalAlignment::Stretch);
  row.Padding(ThicknessHelper::FromLengths(kPaneInset, 0, kPaneInset, 0));
  row.BorderBrush(urnw::colors::BorderBrush());
  row.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  return row;
}

PaneKeyValueRow MakePaneKeyValueRow(winrt::hstring const& key, winrt::hstring const& value,
                                    double height) {
  PaneKeyValueRow out;
  out.root = MakePaneRow(height);

  Controls::Grid grid;
  grid.ColumnSpacing(8);
  Controls::ColumnDefinition keyColumn, valueColumn;
  keyColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  valueColumn.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(keyColumn);
  grid.ColumnDefinitions().Append(valueColumn);

  out.key = TextBlock();
  out.key.Text(key);
  if (auto style = StyleByKey(L"UrKeyTextStyle")) out.key.Style(style);
  grid.Children().Append(out.key);

  out.value = TextBlock();
  out.value.Text(value);
  if (auto style = StyleByKey(L"UrValueTextStyle")) out.value.Style(style);
  Controls::Grid::SetColumn(out.value, 1);
  grid.Children().Append(out.value);

  // The key names the value; announcing it as its own static-text item beside
  // the value makes one fact into two fragments. Same treatment, same reason, as
  // MakeStatusField's caption.
  Automation::AutomationProperties::SetAccessibilityView(
      out.key, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetName(
      out.value, winrt::hstring{std::wstring{key} + L", " + std::wstring{value}});

  out.root.Child(grid);
  return out;
}

namespace {
// The three elements and the grid that carries them. Shared by the static row
// and the selectable one so the two CANNOT drift: they are the same row species
// with two different roots, which is the whole claim.
//
// `marker` is the selection's 2px leading bar. It is built for both forms (it is
// zero-width and transparent until SetPaneListRowSelected paints it) so the two
// forms measure identically and a list does not shift by 2px the moment it
// becomes selectable.
struct PaneListRowParts {
  Controls::Grid grid{nullptr};
  winrt::Microsoft::UI::Xaml::Shapes::Ellipse dot{nullptr};
  TextBlock title{nullptr};
  TextBlock meta{nullptr};
  Controls::Border marker{nullptr};
};

PaneListRowParts BuildPaneListRowParts() {
  PaneListRowParts out;
  out.grid = Controls::Grid();
  out.grid.ColumnSpacing(8);
  Controls::ColumnDefinition markerColumn, dotColumn, titleColumn, metaColumn;
  markerColumn.Width(GridLengthHelper::Auto());
  dotColumn.Width(GridLengthHelper::Auto());
  titleColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  metaColumn.Width(GridLengthHelper::Auto());
  out.grid.ColumnDefinitions().Append(markerColumn);
  out.grid.ColumnDefinitions().Append(dotColumn);
  out.grid.ColumnDefinitions().Append(titleColumn);
  out.grid.ColumnDefinitions().Append(metaColumn);

  out.marker = Controls::Border();
  out.marker.Width(2);
  out.marker.VerticalAlignment(VerticalAlignment::Stretch);
  out.marker.Margin(ThicknessHelper::FromLengths(-12, 0, 0, 0));  // undo ColumnSpacing
  out.marker.Opacity(0);
  Automation::AutomationProperties::SetAccessibilityView(
      out.marker, Automation::Peers::AccessibilityView::Raw);
  out.grid.Children().Append(out.marker);

  out.dot = winrt::Microsoft::UI::Xaml::Shapes::Ellipse();
  out.dot.Width(7);
  out.dot.Height(7);
  out.dot.VerticalAlignment(VerticalAlignment::Center);
  // the colour is a restatement of what the row's text already says
  Automation::AutomationProperties::SetAccessibilityView(
      out.dot, Automation::Peers::AccessibilityView::Raw);
  Controls::Grid::SetColumn(out.dot, 1);
  out.grid.Children().Append(out.dot);

  out.title = TextBlock();
  if (auto style = StyleByKey(L"UrRowTitleStyle")) out.title.Style(style);
  Controls::Grid::SetColumn(out.title, 2);
  out.grid.Children().Append(out.title);

  out.meta = TextBlock();
  if (auto style = StyleByKey(L"UrValueTextStyle")) out.meta.Style(style);
  out.meta.Foreground(urnw::colors::MutedBrush());
  Controls::Grid::SetColumn(out.meta, 3);
  out.grid.Children().Append(out.meta);
  return out;
}
}  // namespace

PaneListRow MakePaneListRow(double height) {
  PaneListRow out;
  out.root = MakePaneRow(height);
  auto parts = BuildPaneListRowParts();
  out.dot = parts.dot;
  out.title = parts.title;
  out.meta = parts.meta;
  out.root.Child(parts.grid);
  return out;
}

PaneListRowButton MakePaneListRowButton(double height) {
  PaneListRowButton out;
  out.root = Controls::Button();
  if (auto style = StyleByKey(L"UrPaneRowButtonStyle")) out.root.Style(style);
  // Height, not MinHeight, for the reason MakePaneRow states: a minimum is what
  // lets one row of a list grow and the list stop being uniform. The style sets
  // a MinHeight; this pins the actual one.
  out.root.Height(height);
  out.root.MinHeight(height);

  auto parts = BuildPaneListRowParts();
  out.dot = parts.dot;
  out.title = parts.title;
  out.meta = parts.meta;
  out.marker = parts.marker;
  out.root.Content(parts.grid);
  // The row's own name is the whole announcement (the caller sets it); the three
  // children would otherwise each be announced again straight after it.
  Automation::AutomationProperties::SetAccessibilityView(
      parts.title, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetAccessibilityView(
      parts.meta, Automation::Peers::AccessibilityView::Raw);
  return out;
}

Controls::Button MakeRowButton(UIElement const& content, winrt::hstring const& name) {
  Controls::Button button;
  if (auto style = StyleByKey(L"UrPaneRowButtonStyle")) button.Style(style);
  button.Content(content);
  button.HorizontalAlignment(HorizontalAlignment::Stretch);
  button.HorizontalContentAlignment(HorizontalAlignment::Stretch);
  Automation::AutomationProperties::SetName(button, name);
  return button;
}

Controls::Button MakeRowLineButton(UIElement const& content, winrt::hstring const& name) {
  Controls::Button button = MakeRowButton(content, name);
  button.MinHeight(0);
  button.Padding(Thickness{0, 0, 0, 0});
  button.BorderThickness(Thickness{0, 0, 0, 0});
  button.HorizontalAlignment(HorizontalAlignment::Left);
  return button;
}

void SetPaneListRowSelected(PaneListRowButton const& row, bool selected) {
  if (!row.root) return;
  // the row fill: the card's color in the dark theme, the step up from the
  // page in the light one (kRowFill)
  row.root.Background(selected ? urnw::colors::MakeBrush(urnw::colors::kRowFill)
                               : urnw::colors::MakeBrush({0, 0, 0, 0}));
  if (row.marker) {
    row.marker.Background(urnw::colors::AccentBrush());
    row.marker.Opacity(selected ? 1.0 : 0.0);
  }
}

// ---- the pane shell's dynamic GROUPS and rows (R4) -------------------------
//
// Additive to the R3 block above. Each of these is the App.xaml style of the
// same name applied in code, so a group built here is byte-for-byte the group
// Home declares in markup - which is the whole reason they are here rather than
// hand-built at each of the four Wave-2 call sites.

namespace {

// A double out of the app dictionary (the pane metrics live there so every pane
// is one construction), with a fallback for a renamed key.
double MetricByKey(wchar_t const* key, double fallback) {
  auto app = Application::Current();
  if (!app) return fallback;
  auto boxed = winrt::box_value(winrt::hstring{key});
  if (!app.Resources().HasKey(boxed)) return fallback;
  return winrt::unbox_value_or<double>(app.Resources().Lookup(boxed), fallback);
}

// The title/note column shared by the two-line row and its Button twin. Trimmed,
// never wrapped: a wrapping note would grow the row and break the one thing the
// fixed height is for.
StackPanel MakeTwoLineText(TextBlock& title, TextBlock& note, winrt::hstring const& titleText,
                           winrt::hstring const& noteText) {
  StackPanel text;
  text.Spacing(1);
  text.VerticalAlignment(VerticalAlignment::Center);

  title = TextBlock();
  title.Text(titleText);
  if (auto style = StyleByKey(L"UrRowTitleStyle")) title.Style(style);
  text.Children().Append(title);

  note = TextBlock();
  if (auto style = StyleByKey(L"UrRowNoteStyle")) note.Style(style);
  // SetTextOrCollapse, not Text: a StackPanel spends its Spacing on a child that
  // drew nothing, so an empty note would push the title off centre by a pixel on
  // every row that has none - across a list, a visibly ragged left column.
  SetTextOrCollapse(note, noteText);
  text.Children().Append(note);
  return text;
}

}  // namespace

PaneGroupHeader MakePaneGroupHeader(winrt::hstring const& title, winrt::hstring const& meta) {
  PaneGroupHeader out;
  out.root = Controls::Border();
  if (auto style = StyleByKey(L"UrGroupHeaderStyle")) {
    out.root.Style(style);
  } else {
    out.root.Height(28);
    out.root.Background(urnw::colors::SheetBrush());
    out.root.Padding(ThicknessHelper::FromLengths(kPaneInset, 0, kPaneInset, 0));
  }

  Controls::Grid grid;
  grid.ColumnSpacing(8);
  Controls::ColumnDefinition titleColumn, metaColumn, actionColumn;
  titleColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  metaColumn.Width(GridLengthHelper::Auto());
  actionColumn.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(titleColumn);
  grid.ColumnDefinitions().Append(metaColumn);
  grid.ColumnDefinitions().Append(actionColumn);

  out.title = TextBlock();
  out.title.Text(title);
  if (auto style = StyleByKey(L"UrGroupHeaderTextStyle")) out.title.Style(style);
  grid.Children().Append(out.title);

  out.meta = TextBlock();
  if (auto style = StyleByKey(L"UrPaneMetaStyle")) out.meta.Style(style);
  SetTextOrCollapse(out.meta, meta);
  Controls::Grid::SetColumn(out.meta, 1);
  grid.Children().Append(out.meta);

  out.trailing = Controls::Grid();
  out.trailing.VerticalAlignment(VerticalAlignment::Center);
  Controls::Grid::SetColumn(out.trailing, 2);
  grid.Children().Append(out.trailing);

  // A group header is a heading, not a list item: without this a screen reader
  // reads twelve section names as twelve unrelated strings between the rows.
  Automation::AutomationProperties::SetHeadingLevel(out.title,
                                                    Automation::Peers::AutomationHeadingLevel::Level3);

  out.root.Child(grid);
  return out;
}

IconElement MakeRowGlyph(winrt::hstring const& glyph) {
  FontIcon icon;
  if (auto style = StyleByKey(L"UrRowIconStyle")) {
    icon.Style(style);
  } else {
    icon.FontFamily(IconFont());
    icon.FontSize(kRowIconSize);
    icon.Foreground(urnw::colors::MutedBrush());
    icon.VerticalAlignment(VerticalAlignment::Center);
  }
  icon.Glyph(glyph);
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  return icon;
}

PathIcon MakeRowPathIcon(std::wstring_view pathData, double viewBox, double size,
                         Media::Brush const& brush) {
  // Path.Data's mini-language has no runtime parser a C++ caller can reach, so
  // a one-element document goes through XamlReader, as ConnectorPath does. F1:
  // nonzero, the SVG fill; XAML's default is even-odd.
  const std::wstring markup =
      L"<PathIcon xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Data='F1 " +
      std::wstring(pathData) + L"'/>";
  auto icon = Markup::XamlReader::Load(winrt::hstring{markup}).as<PathIcon>();
  Media::ScaleTransform scale;
  scale.ScaleX(size / viewBox);
  scale.ScaleY(size / viewBox);
  icon.Data().Transform(scale);
  icon.Width(size);
  icon.Height(size);
  icon.Foreground(brush ? brush : Media::Brush(urnw::colors::MutedBrush()));
  icon.VerticalAlignment(VerticalAlignment::Center);
  icon.IsHitTestVisible(false);
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  return icon;
}

namespace {
// The leading mark's column, ahead of everything else in a row's grid; returns
// the column the row's own first element goes in. No mark, no column, so a row
// without one lays out exactly as it always has.
int32_t AddLeadingColumn(Controls::Grid const& grid, IconElement const& leading) {
  if (!leading) return 0;
  Controls::ColumnDefinition leadingColumn;
  leadingColumn.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(leadingColumn);
  leading.VerticalAlignment(VerticalAlignment::Center);
  grid.Children().Append(leading);
  return 1;
}
}  // namespace

PaneTwoLineRow MakePaneTwoLineRow(winrt::hstring const& title, winrt::hstring const& note,
                                  double height) {
  return MakePaneTwoLineRow(IconElement{nullptr}, title, note, height);
}

PaneTwoLineRow MakePaneTwoLineRow(IconElement const& leading, winrt::hstring const& title,
                                  winrt::hstring const& note, double height) {
  PaneTwoLineRow out;
  out.root = MakePaneRow(height);

  Controls::Grid grid;
  grid.ColumnSpacing(8);
  const int32_t first = AddLeadingColumn(grid, leading);
  Controls::ColumnDefinition textColumn, trailingColumn;
  textColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  trailingColumn.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(textColumn);
  grid.ColumnDefinitions().Append(trailingColumn);

  auto text = MakeTwoLineText(out.title, out.note, title, note);
  Controls::Grid::SetColumn(text, first);
  grid.Children().Append(text);

  out.trailing = Controls::Grid();
  out.trailing.VerticalAlignment(VerticalAlignment::Center);
  out.trailing.HorizontalAlignment(HorizontalAlignment::Right);
  Controls::Grid::SetColumn(out.trailing, first + 1);
  grid.Children().Append(out.trailing);

  out.root.Child(grid);
  return out;
}

PaneTwoLineRowButton MakePaneTwoLineRowButton(winrt::hstring const& title,
                                              winrt::hstring const& note, double height) {
  return MakePaneTwoLineRowButton(IconElement{nullptr}, title, note, height);
}

PaneTwoLineRowButton MakePaneTwoLineRowButton(IconElement const& leading,
                                              winrt::hstring const& title,
                                              winrt::hstring const& note, double height) {
  PaneTwoLineRowButton out;
  out.root = Controls::Button();
  if (auto style = StyleByKey(L"UrPaneRowButtonStyle")) out.root.Style(style);
  out.root.Height(height);
  out.root.MinHeight(height);

  Controls::Grid grid;
  grid.ColumnSpacing(8);
  const int32_t first = AddLeadingColumn(grid, leading);
  Controls::ColumnDefinition textColumn, valueColumn, chevronColumn;
  textColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  valueColumn.Width(GridLengthHelper::Auto());
  chevronColumn.Width(GridLengthHelper::Auto());
  grid.ColumnDefinitions().Append(textColumn);
  grid.ColumnDefinitions().Append(valueColumn);
  grid.ColumnDefinitions().Append(chevronColumn);

  auto text = MakeTwoLineText(out.title, out.note, title, note);
  Controls::Grid::SetColumn(text, first);
  grid.Children().Append(text);

  out.value = TextBlock();
  if (auto style = StyleByKey(L"UrValueTextStyle")) out.value.Style(style);
  out.value.Foreground(urnw::colors::MutedBrush());
  out.value.MaxWidth(240);
  Controls::Grid::SetColumn(out.value, first + 1);
  grid.Children().Append(out.value);

  FontIcon chevron;
  chevron.FontFamily(IconFont());
  chevron.Glyph(L"");
  chevron.FontSize(11);
  // a row's arrow: the readable faint text (UrChevronIconStyle)
  chevron.Foreground(urnw::colors::FaintBrush());
  chevron.VerticalAlignment(VerticalAlignment::Center);
  Automation::AutomationProperties::SetAccessibilityView(
      chevron, Automation::Peers::AccessibilityView::Raw);
  Controls::Grid::SetColumn(chevron, first + 2);
  grid.Children().Append(chevron);

  // A Button whose Content is a Panel gets NO automatic automation name. The
  // title is the row's name, and the note and the value are announced as its
  // description rather than as two more list items beside it.
  Automation::AutomationProperties::SetAccessibilityView(
      out.title, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetAccessibilityView(
      out.note, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetAccessibilityView(
      out.value, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetName(out.root, title);
  if (!note.empty()) Automation::AutomationProperties::SetFullDescription(out.root, note);

  out.root.Content(grid);
  return out;
}

PaneTableRow MakePaneTableRow(std::vector<double> const& weights, double height,
                              size_t textColumns) {
  PaneTableRow out;
  out.root = MakePaneRow(height);

  Controls::Grid grid;
  grid.ColumnSpacing(12);
  for (double weight : weights) {
    Controls::ColumnDefinition column;
    column.Width(GridLengthHelper::FromValueAndType(weight, GridUnitType::Star));
    // A star column with nothing else said will happily go to zero and clip the
    // cell to nothing at narrow widths. A minimum makes the table NARROW instead
    // of vanishing, which is the responsive behaviour a data table wants.
    column.MinWidth(56);
    grid.ColumnDefinitions().Append(column);
  }

  for (size_t index = 0; index < weights.size(); ++index) {
    TextBlock cell;
    if (auto style = StyleByKey(L"UrRowTitleStyle")) cell.Style(style);
    // The leading cells are the row's subject and read as text; every cell after
    // them is a figure and reads right, which is what makes a column of numbers
    // scannable.
    if (textColumns <= index) {
      if (auto style = StyleByKey(L"UrValueTextStyle")) cell.Style(style);
      cell.Foreground(urnw::colors::MutedBrush());
    }
    Controls::Grid::SetColumn(cell, static_cast<int32_t>(index));
    grid.Children().Append(cell);
    out.cells.push_back(cell);
  }

  out.root.Child(grid);
  return out;
}

PaneTableStack MakePaneTableStack(PaneTableRow& row, size_t index) {
  PaneTableStack out;
  if (!row.root || index >= row.cells.size()) return out;
  auto grid = row.root.Child().try_as<Controls::Grid>();
  if (!grid) return out;
  TextBlock cell = row.cells[index];
  uint32_t at = 0;
  if (grid.Children().IndexOf(cell, at)) grid.Children().RemoveAt(at);

  Controls::StackPanel stack;
  stack.Orientation(Controls::Orientation::Vertical);
  stack.Spacing(4);
  stack.VerticalAlignment(VerticalAlignment::Center);
  auto line = [] {
    TextBlock text;
    if (auto style = StyleByKey(L"UrRowTitleStyle")) text.Style(style);
    return text;
  };
  out.top = line();
  out.bottom = line();
  out.bottom.Visibility(Visibility::Collapsed);
  stack.Children().Append(out.top);
  stack.Children().Append(out.bottom);
  Controls::Grid::SetColumn(stack, static_cast<int32_t>(index));
  grid.Children().Append(stack);
  row.cells[index] = out.top;
  out.root = stack;
  return out;
}

Controls::Border MakePaneTableHeader(std::vector<double> const& weights,
                                     std::vector<winrt::hstring> const& titles,
                                     size_t textColumns) {
  Controls::Border header;
  if (auto style = StyleByKey(L"UrGroupHeaderStyle")) {
    header.Style(style);
  } else {
    header.Height(28);
    header.Background(urnw::colors::SheetBrush());
    header.Padding(ThicknessHelper::FromLengths(kPaneInset, 0, kPaneInset, 0));
  }

  Controls::Grid grid;
  grid.ColumnSpacing(12);
  for (double weight : weights) {
    Controls::ColumnDefinition column;
    column.Width(GridLengthHelper::FromValueAndType(weight, GridUnitType::Star));
    column.MinWidth(56);
    grid.ColumnDefinitions().Append(column);
  }
  for (size_t index = 0; index < weights.size() && index < titles.size(); ++index) {
    TextBlock cell;
    if (auto style = StyleByKey(L"UrPaneColumnTextStyle")) cell.Style(style);
    cell.Text(titles[index]);
    if (textColumns <= index) {
      cell.HorizontalAlignment(HorizontalAlignment::Right);
      cell.TextAlignment(TextAlignment::Right);
    }
    Controls::Grid::SetColumn(cell, static_cast<int32_t>(index));
    grid.Children().Append(cell);
  }
  header.Child(grid);
  return header;
}

// ---- DESIGNSTYLE "Placeholders, not pop-in" -----------------------------------

namespace {

bool SkeletonAnimationsEnabled() {
  // "Show animations in Windows" off means the user wants motion gone, not
  // reduced (ConnectCanvas::AnimationsEnabled's rule)
  try {
    return winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
  } catch (...) {
    return true;
  }
}

Controls::Border MakeSkeletonFill() {
  Controls::Border fill;
  if (auto style = StyleByKey(L"UrSkeletonStyle")) fill.Style(style);
  fill.IsHitTestVisible(false);
  return fill;
}

}  // namespace

FrameworkElement MakeSkeletonText(winrt::hstring const& sizer, double fontSize) {
  // the sizer is the text the value will show, transparent: the grid takes its
  // metrics and the fill stretches over them, so the bar can never be a
  // different height from the label it becomes
  Controls::Grid box;
  TextBlock measure;
  measure.Text(sizer);
  measure.FontSize(fontSize);
  measure.Foreground(Media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));
  Automation::AutomationProperties::SetAccessibilityView(
      measure, Automation::Peers::AccessibilityView::Raw);
  box.Children().Append(measure);
  box.Children().Append(MakeSkeletonFill());
  StartSkeletonShimmer(box);
  return box;
}

FrameworkElement MakeSkeletonDot(double size) {
  Controls::Border dot = MakeSkeletonFill();
  dot.Width(size);
  dot.Height(size);
  dot.CornerRadius(CornerRadiusHelper::FromUniformRadius(size / 2));
  dot.VerticalAlignment(VerticalAlignment::Center);
  StartSkeletonShimmer(dot);
  return dot;
}

void StartSkeletonShimmer(FrameworkElement const& element) {
  if (!element || !SkeletonAnimationsEnabled()) return;
  namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;
  // a storyboard can only run once its target is in the tree: begin on Loaded,
  // stop on Unloaded (the lambda holds the storyboard for the element's life)
  anim::DoubleAnimation breath;
  breath.From(1.0);
  breath.To(0.45);
  breath.Duration(Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                               std::chrono::milliseconds(900)),
                           DurationType::TimeSpan});
  breath.AutoReverse(true);
  breath.RepeatBehavior(anim::RepeatBehavior{.Count = 0, .Duration = {},
                                             .Type = anim::RepeatBehaviorType::Forever});
  anim::Storyboard::SetTarget(breath, element);
  anim::Storyboard::SetTargetProperty(breath, L"Opacity");
  anim::Storyboard storyboard;
  storyboard.Children().Append(breath);
  element.Loaded([storyboard](winrt::Windows::Foundation::IInspectable const&,
                              RoutedEventArgs const&) { storyboard.Begin(); });
  element.Unloaded([storyboard](winrt::Windows::Foundation::IInspectable const&,
                                RoutedEventArgs const&) { storyboard.Stop(); });
}

FrameworkElement MakePaneEmptyLine(winrt::hstring const& text) {
  TextBlock line;
  line.Text(text);
  if (auto style = StyleByKey(L"UrSupportingTextStyle")) line.Style(style);
  line.Foreground(urnw::colors::FaintBrush());
  line.TextAlignment(TextAlignment::Center);
  line.TextWrapping(TextWrapping::Wrap);
  line.MaxWidth(320);
  line.HorizontalAlignment(HorizontalAlignment::Center);
  line.VerticalAlignment(VerticalAlignment::Center);
  line.Margin(ThicknessHelper::FromLengths(16, 16, 16, 16));
  // No glyph and no card. In a pane layout "nothing here" is ONE line in the
  // middle of a full-height column - MakeEmptyStateCard's surface would put a
  // rounded island back inside a pane, which is the thing the model deleted.
  return line;
}

void TurnByWords(Controls::Border const& words, Controls::ToggleSwitch const& toggle) {
  words.Tapped([toggle](auto const&, auto const&) {
    if (toggle.IsEnabled()) toggle.IsOn(!toggle.IsOn());
  });
}

void MakeSegmented(Controls::SelectorBar const& bar) {
  // a contrast theme keeps the system's colours
  if (!winrt::Windows::UI::ViewManagement::AccessibilitySettings().HighContrast()) {
    bar.Resources().Insert(winrt::box_value(L"SelectorBarItemBackgroundSelected"),
                           urnw::colors::MakeBrush(urnw::colors::kChosenSegment));
    bar.Resources().Insert(winrt::box_value(L"SelectorBarItemPillFill"),
                           urnw::colors::MakeBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  }
  bar.SelectionChanged([](Controls::SelectorBar const& sender, auto const&) {
    const auto chosen = sender.SelectedItem();
    for (auto const& item : sender.Items()) {
      if (item != chosen) {
        item.Icon(nullptr);
        continue;
      }
      Controls::FontIcon check;
      check.FontFamily(IconFont());
      check.Glyph(L"\xE73E");
      check.FontSize(12);
      item.Icon(check);
    }
  });
}

void SwitchWait::Set(Controls::ToggleSwitch const& toggle, bool working) {
  if (working && toggle_ == toggle && timer_) return;
  Stop();
  if (!toggle || !working) return;
  toggle_ = toggle;
  Automation::AutomationProperties::SetHelpText(toggle_, winrt::hstring{urnw::Localized("loading")});
  timer_ = winrt::Microsoft::UI::Xaml::DispatcherTimer();
  timer_.Interval(std::chrono::seconds(1));
  timer_.Tick([this](auto const&, auto const&) {
    timer_.Stop();
    const auto cell = toggle_.Parent().try_as<Controls::Grid>();
    if (!cell) return;
    ring_ = Controls::ProgressRing();
    ring_.Width(16);
    ring_.Height(16);
    ring_.IsActive(true);
    ring_.HorizontalAlignment(toggle_.HorizontalAlignment());
    ring_.VerticalAlignment(VerticalAlignment::Center);
    Controls::Grid::SetColumn(ring_, Controls::Grid::GetColumn(toggle_));
    Controls::Grid::SetRow(ring_, Controls::Grid::GetRow(toggle_));
    Automation::AutomationProperties::SetAccessibilityView(ring_, Automation::Peers::AccessibilityView::Raw);
    toggle_.Opacity(0);
    cell.Children().Append(ring_);
  });
  timer_.Start();
}

void SwitchWait::Stop() {
  if (timer_) timer_.Stop();
  timer_ = nullptr;
  if (ring_ && toggle_) {
    if (const auto cell = toggle_.Parent().try_as<Controls::Grid>()) {
      uint32_t at = 0;
      if (cell.Children().IndexOf(ring_, at)) cell.Children().RemoveAt(at);
    }
  }
  ring_ = nullptr;
  if (toggle_) {
    toggle_.Opacity(1);
    Automation::AutomationProperties::SetHelpText(toggle_, {});
  }
  toggle_ = nullptr;
}

PaneSearchRow MakePaneSearchRow(winrt::hstring const& placeholder) {
  PaneSearchRow out;
  out.root = MakePaneRow(MetricByKey(L"UrPaneHeaderHeight", 40));
  out.root.Background(urnw::colors::BackgroundBrush());

  Controls::Grid grid;
  grid.ColumnSpacing(8);
  Controls::ColumnDefinition iconColumn, boxColumn;
  iconColumn.Width(GridLengthHelper::Auto());
  boxColumn.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
  grid.ColumnDefinitions().Append(iconColumn);
  grid.ColumnDefinitions().Append(boxColumn);

  FontIcon glyph;
  glyph.FontFamily(IconFont());
  glyph.Glyph(L"");  // Search
  glyph.FontSize(13);
  glyph.Foreground(urnw::colors::MutedBrush());
  glyph.VerticalAlignment(VerticalAlignment::Center);
  Automation::AutomationProperties::SetAccessibilityView(
      glyph, Automation::Peers::AccessibilityView::Raw);
  grid.Children().Append(glyph);

  out.box = Controls::TextBox();
  if (auto style = StyleByKey(L"UrPaneSearchStyle")) out.box.Style(style);
  // the template keeps 32 for the text and starts it at the top (TakeEdge in Kit.cpp)
  out.box.Padding(ThicknessHelper::FromLengths(0, 6, 0, 6));
  out.box.PlaceholderText(placeholder);
  // A TextBox's placeholder is NOT its accessible name; without this the field
  // reaches a screen reader as an unnamed edit box.
  Automation::AutomationProperties::SetName(out.box, placeholder);
  Controls::Grid::SetColumn(out.box, 1);
  grid.Children().Append(out.box);

  // the one search field: full radius, a control's outline, blue while typed in
  Controls::Border field;
  field.BorderThickness(ThicknessHelper::FromUniformLength(1));
  field.CornerRadius(CornerRadiusHelper::FromUniformRadius(16));
  field.Padding(ThicknessHelper::FromLengths(8, 0, 8, 0));
  field.Height(32);
  field.VerticalAlignment(VerticalAlignment::Center);
  field.BorderBrush(urnw::colors::MakeBrush(urnw::colors::kControlOutline));
  out.box.GotFocus([field](auto const&, auto const&) {
    field.BorderBrush(urnw::colors::MakeBrush(urnw::colors::kToggleAccent));
  });
  out.box.LostFocus([field](auto const&, auto const&) {
    field.BorderBrush(urnw::colors::MakeBrush(urnw::colors::kControlOutline));
  });
  field.Child(grid);
  out.root.Child(field);
  return out;
}

FrameworkElement MakeEmptyState(winrt::hstring const& glyph, winrt::hstring const& text) {
  StackPanel column;
  column.Spacing(8);
  column.HorizontalAlignment(HorizontalAlignment::Center);
  column.Padding(ThicknessHelper::FromLengths(16, 24, 16, 24));

  FontIcon icon;
  icon.FontFamily(IconFont());
  icon.Glyph(glyph);
  icon.FontSize(28);
  // decoration over the sentence, as UrEmptyGlyphStyle
  icon.Foreground(urnw::colors::DecorationBrush());
  icon.HorizontalAlignment(HorizontalAlignment::Center);
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  column.Children().Append(icon);

  TextBlock line;
  line.Text(text);
  line.FontSize(12);
  line.TextWrapping(TextWrapping::Wrap);
  line.TextAlignment(TextAlignment::Center);
  line.Foreground(urnw::colors::MutedBrush());
  line.HorizontalAlignment(HorizontalAlignment::Center);
  column.Children().Append(line);
  return column;
}

FrameworkElement MakeEmptyStateCard(winrt::hstring const& glyph, winrt::hstring const& text) {
  Controls::Border card;
  // by key rather than by hand, so the empty state inherits whatever UrCardStyle
  // says a card is - including the hairline it grew in this pass
  if (auto style = StyleByKey(L"UrCardStyle")) card.Style(style);
  card.Child(MakeEmptyState(glyph, text));
  return card;
}

// ---- the Wave-2 component kit (spec §12) -----------------------------------

FrameworkElement MakePageHeader(winrt::hstring const& title,
                                winrt::hstring const& description) {
  StackPanel column;
  column.Spacing(4);
  column.VerticalAlignment(VerticalAlignment::Top);

  TextBlock titleBlock;
  titleBlock.Text(title);
  if (auto style = StyleByKey(L"UrTitleTextStyle")) titleBlock.Style(style);
  column.Children().Append(titleBlock);

  if (!description.empty()) {
    TextBlock desc;
    desc.Text(description);
    if (auto style = StyleByKey(L"UrBodyTextStyle")) desc.Style(style);
    desc.Foreground(urnw::colors::MutedBrush());
    desc.TextWrapping(TextWrapping::Wrap);
    // ~60ch reading measure, per the spec's page-description rule
    desc.MaxWidth(560);
    desc.HorizontalAlignment(HorizontalAlignment::Left);
    column.Children().Append(desc);
  }
  return column;
}

MetricCard MakeMetricCard(winrt::hstring const& label, winrt::hstring const& value) {
  MetricCard card;
  card.root = Controls::Border();
  if (auto style = StyleByKey(L"UrStatTileStyle")) card.root.Style(style);

  StackPanel column;
  card.label = TextBlock();
  card.label.Text(label);
  if (auto style = StyleByKey(L"UrStatLabelStyle")) card.label.Style(style);
  column.Children().Append(card.label);

  card.value = TextBlock();
  card.value.Text(value);
  if (auto style = StyleByKey(L"UrStatValueStyle")) card.value.Style(style);
  column.Children().Append(card.value);

  card.root.Child(column);
  return card;
}

SettingsCard MakeSettingsCard(winrt::hstring const& glyph, winrt::hstring const& title,
                              winrt::hstring const& description) {
  SettingsCard card;
  card.root = Controls::Border();
  if (auto style = StyleByKey(L"UrCardStyle")) card.root.Style(style);

  Grid row;
  row.ColumnSpacing(12);
  { Controls::ColumnDefinition c; c.Width(GridLengthHelper::Auto()); row.ColumnDefinitions().Append(c); }
  { Controls::ColumnDefinition c; c.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star)); row.ColumnDefinitions().Append(c); }
  { Controls::ColumnDefinition c; c.Width(GridLengthHelper::Auto()); row.ColumnDefinitions().Append(c); }

  FontIcon icon;
  icon.FontFamily(IconFont());
  icon.Glyph(glyph);
  icon.FontSize(20);
  icon.Foreground(urnw::colors::MutedBrush());
  icon.VerticalAlignment(VerticalAlignment::Center);
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  Grid::SetColumn(icon, 0);
  row.Children().Append(icon);

  StackPanel text;
  text.Spacing(4);
  text.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(text, 1);
  card.title = TextBlock();
  card.title.Text(title);
  if (auto style = StyleByKey(L"UrBodyTextStyle")) card.title.Style(style);
  card.title.TextWrapping(TextWrapping::Wrap);
  text.Children().Append(card.title);
  card.description = TextBlock();
  card.description.Text(description);
  if (auto style = StyleByKey(L"UrCaptionTextStyle")) card.description.Style(style);
  card.description.TextWrapping(TextWrapping::Wrap);
  // an empty description must not spend the panel's spacing on nothing
  card.description.Visibility(description.empty() ? Visibility::Collapsed
                                                  : Visibility::Visible);
  text.Children().Append(card.description);
  row.Children().Append(text);

  card.trailing = Grid();
  card.trailing.HorizontalAlignment(HorizontalAlignment::Right);
  card.trailing.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(card.trailing, 2);
  row.Children().Append(card.trailing);

  card.root.Child(row);
  return card;
}

CopyField MakeCopyField(winrt::hstring const& label, winrt::hstring const& value,
                        bool masked) {
  CopyField field;
  StackPanel column;
  column.Spacing(4);

  TextBlock caption;
  caption.Text(label);
  if (auto style = StyleByKey(L"UrLabelStyle")) caption.Style(style);
  column.Children().Append(caption);

  Grid row;
  row.ColumnSpacing(8);
  { Controls::ColumnDefinition c; c.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star)); row.ColumnDefinitions().Append(c); }
  { Controls::ColumnDefinition c; c.Width(GridLengthHelper::Auto()); row.ColumnDefinitions().Append(c); }

  field.value = TextBlock();
  // masked DISPLAY only; the real value is captured by the copy button below
  field.value.Text(masked ? winrt::hstring{L"••••••••"} : value);
  if (auto style = StyleByKey(L"UrBodyTextStyle")) field.value.Style(style);
  field.value.TextTrimming(TextTrimming::CharacterEllipsis);
  field.value.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(field.value, 0);
  row.Children().Append(field.value);

  field.copy = Button();
  field.copy.Background(nullptr);
  field.copy.BorderThickness(ThicknessHelper::FromUniformLength(0));
  field.copy.Padding(ThicknessHelper::FromLengths(8, 4, 8, 4));
  field.copy.VerticalAlignment(VerticalAlignment::Center);
  FontIcon copyGlyph;
  copyGlyph.FontFamily(IconFont());
  copyGlyph.Glyph(L"");  // Copy
  copyGlyph.FontSize(16);
  copyGlyph.Foreground(urnw::colors::MutedBrush());
  field.copy.Content(copyGlyph);
  // the button carries the action name a screen reader announces
  Automation::AutomationProperties::SetName(field.copy, winrt::hstring{L"Copy "} + label);
  // the full value is copied, never the mask
  field.copy.Click([value](auto const&, auto const&) {
    winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
    package.SetText(value);
    winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
  });
  Grid::SetColumn(field.copy, 1);
  row.Children().Append(field.copy);

  column.Children().Append(row);
  field.value.VerticalAlignment(VerticalAlignment::Center);
  field.root = column;
  return field;
}

PlanUsageCard MakePlanUsageCard(winrt::hstring const& planLabel,
                                winrt::hstring const& planValue) {
  PlanUsageCard card;
  card.root = Controls::Border();
  if (auto style = StyleByKey(L"UrCardStyle")) card.root.Style(style);

  StackPanel column;
  column.Spacing(8);

  TextBlock caption;
  caption.Text(planLabel);
  if (auto style = StyleByKey(L"UrLabelStyle")) caption.Style(style);
  column.Children().Append(caption);

  card.planValue = TextBlock();
  card.planValue.Text(planValue);
  if (auto style = StyleByKey(L"UrStatValueStyle")) card.planValue.Style(style);
  card.planValue.FontSize(20);
  column.Children().Append(card.planValue);

  // the caller constructs a urnw::UsageBar into this host (the bar is not a XAML
  // control), and its legend into the panel below - the same wiring the connect
  // drawer and Account already do around their own hosts.
  card.usageBarHost = Grid();
  card.usageBarHost.Height(32);
  column.Children().Append(card.usageBarHost);

  card.legend = StackPanel();
  card.legend.Orientation(Controls::Orientation::Horizontal);
  card.legend.Spacing(16);
  column.Children().Append(card.legend);

  card.root.Child(column);
  return card;
}

void ApplySupportingText(TextBlock const& line, winrt::hstring const& text,
                         ValidationState state) {
  if (!line) return;
  line.Text(text);
  switch (state) {
    case ValidationState::Invalid:
      line.Foreground(urnw::colors::DangerBrush());
      break;
    case ValidationState::Valid:
      line.Foreground(urnw::colors::MakeBrush(urnw::colors::kUrGreen));
      break;
    case ValidationState::NotChecked:
    case ValidationState::Validating:
      line.Foreground(urnw::colors::MutedBrush());
      break;
  }
}

namespace {

// The snackbar is one floating surface (the light theme review): on the light
// theme it is dark with light words, #101010 under #E9EBEF (15.9:1), its icons
// the dark theme's bright ones under the dark ink; the dark theme's is the
// InfoBar's own. A Light theme dictionary on the bar itself, so no other
// InfoBar changes; once per bar, though two pages share one.
void ApplySnackbarSurface(InfoBar const& bar) {
  auto resources = bar.Resources();
  const auto marker = winrt::box_value(L"UrSnackbarSurface");
  if (resources.HasKey(marker)) return;
  resources.Insert(marker, winrt::box_value(true));
  ResourceDictionary light;
  auto put = [&light](wchar_t const* key, winrt::Windows::UI::Color color) {
    light.Insert(winrt::box_value(key), Media::SolidColorBrush(color));
  };
  const winrt::Windows::UI::Color fill = urnw::colors::kSnackbarFill.light;
  const winrt::Windows::UI::Color words = urnw::colors::kSnackbarText.light;
  for (wchar_t const* key : {L"InfoBarInformationalSeverityBackgroundBrush", L"InfoBarSuccessSeverityBackgroundBrush",
                             L"InfoBarWarningSeverityBackgroundBrush", L"InfoBarErrorSeverityBackgroundBrush"}) {
    put(key, fill);
  }
  for (wchar_t const* key : {L"InfoBarTitleForeground", L"InfoBarMessageForeground", L"InfoBarCloseButtonForeground",
                             L"InfoBarCloseButtonSymbolForeground"}) {
    put(key, words);
  }
  put(L"InfoBarSuccessSeverityIconBackground", urnw::colors::kUrGreen.dark);
  put(L"InfoBarErrorSeverityIconBackground", urnw::colors::kUrCoral.dark);
  put(L"InfoBarWarningSeverityIconBackground", urnw::colors::kUrAmber.dark);
  put(L"InfoBarInformationalSeverityIconBackground", urnw::colors::kToggleAccent.dark);
  for (wchar_t const* key : {L"InfoBarSuccessSeverityIconForeground", L"InfoBarErrorSeverityIconForeground",
                             L"InfoBarWarningSeverityIconForeground", L"InfoBarInformationalSeverityIconForeground"}) {
    put(key, fill);
  }
  // the floating surfaces' edge, the hairline on the dark fill
  put(L"InfoBarBorderBrush", urnw::colors::kBorder.dark);
  ResourceDictionary themed;
  themed.ThemeDictionaries().Insert(winrt::box_value(L"Light"), light);
  resources.MergedDictionaries().Append(themed);
}

}  // namespace

Snackbar::Snackbar(InfoBar bar,
                   winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
                   int durationMs)
    : bar_(std::move(bar)),
      defaultDurationMs_(durationMs),
      self_(std::make_shared<Snackbar*>(this)) {
  if (!bar_ || !queue) {
    // A snackbar with no bar is a message that goes nowhere. Say so once here
    // rather than let every later Show() silently do nothing.
    urnw::LogError("kit: snackbar constructed without {}",
                   bar_ ? "a dispatcher queue" : "an InfoBar");
    return;
  }
  ApplySnackbarSurface(bar_);
  timer_ = queue.CreateTimer();
  timer_.IsRepeating(false);
  // `self_` rather than a raw `this`: the destructor nulls it, so a tick that
  // outlives its Snackbar does nothing instead of writing through a dangling
  // pointer. The interval is set per Show(), since it depends on severity.
  timer_.Tick([self = self_](auto const&, auto const&) {
    if (auto* snackbar = *self) snackbar->Hide();
  });
}

Snackbar::~Snackbar() {
  // The Stop can itself throw once the DispatcherQueue has shut down, and a
  // throw out of a destructor is std::terminate. Nothing here needs to
  // succeed — the timer dies with the queue either way.
  try {
    if (timer_) timer_.Stop();
  } catch (winrt::hresult_error const&) {
  }
  if (self_) *self_ = nullptr;
}

void Snackbar::Show(winrt::hstring const& message, InfoBarSeverity severity,
                    std::optional<int> durationMs) {
  if (!bar_) return;
  // D3: shutdown-safe by construction. A Show can land from a lambda that was
  // queued before quit and dispatched during the queue's drain, and
  // DispatcherQueueTimer.Start() on a queue that has begun shutting down
  // throws ERROR_INVALID_OPERATION (0x800710dd) — thrown from inside a
  // CoreMessaging dispatch, where nothing of ours is above it on the stack to
  // observe it, which is the shape of the tray-quit 0xc000027b. A message
  // nobody can see any more is safe to drop; say so in the log and no-op.
  try {
    bar_.Severity(severity);
    bar_.Message(message);
    bar_.IsOpen(true);
    if (!timer_) return;
    timer_.Stop();  // a second message restarts the window rather than inheriting it

    // An error is usually the only diagnostic the user gets; it waits for them.
    const bool safeToMiss = (severity == InfoBarSeverity::Informational ||
                             severity == InfoBarSeverity::Success);
    const int duration =
        durationMs.value_or(safeToMiss ? defaultDurationMs_ : kPersistent);
    if (duration <= kPersistent) return;
    timer_.Interval(std::chrono::milliseconds(duration));
    timer_.Start();
  } catch (winrt::hresult_error const& e) {
    urnw::LogWarn("kit: snackbar show dropped (teardown in progress): {}",
                  urnw::Narrow(std::wstring{e.message()}));
  }
}

void Snackbar::Hide() {
  // Same rule as Show: the auto-hide Tick fires on the queue, and during
  // teardown the XAML writes below can throw with nothing above them to
  // catch it. Hiding a bar that is being destroyed needs no error handling —
  // it just must not turn into a stowed exception.
  try {
    if (timer_) timer_.Stop();
    if (bar_) bar_.IsOpen(false);
  } catch (winrt::hresult_error const&) {
  }
}

}  // namespace urnw::kit
