// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "StatsSheets.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.UI.ViewManagement.h>  // UISettings: the system animation gate
#include <winrt/Microsoft.UI.Xaml.Automation.h>  // Narrator names for the constraint warnings
#include <winrt/Microsoft.UI.Xaml.Documents.h>  // RichTextBlock chip-flow inlines
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include <algorithm>
#include <any>
#include <atomic>
#include <chrono>
#include <cmath>
#include <unordered_set>

#include "AppRuleRows.h"  // the app split rules sheet's list: one row per app
#include "AppSplitPresentation.h"  // the app split rules sheet where the driver does not load
#include "ConnectionRegion.h"  // the DNS editor's region picker
#include "DialogDismiss.h"
#include "DnsPresetPresentation.h"  // the DNS editor's sdk keys
#include "FastDnsOnConnect.h"
#include "Localization.h"
#include "PageContext.h"   // pages::Adv: the sheets' not-yet-in-store strings
#include "Sdk.h"   // ReadSdkList: the list-getter null-unwrap guard
#include "SdkErrorId.h"  // kSdkErrorIdInternal: a personal id check that could not run
#include "SectionAtTop.h"  // whether the DNS editor's recent lookups are at their top
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "StatsFormat.h"
#include "Strings.h"  // Widen: the sdk's utf-8 data into the utf-16 ui
#include "Theme.h"  // every sheet here takes the app's theme (MakeDialog)
#include "TransportBar.h"  // TransportName / TransportDetail / TransportColor
#include "TransportStatusPresentation.h"
#include "UrColors.h"
#include "UrComponents.h"  // kit::MakePaneSearchRow / kit::MakePaneEmptyLine

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Shapes;

// NOTE on captures: control event handlers capture the owning sheet weakly.
// A strong capture would cycle (sheet -> dialog -> handler -> sheet) and leak
// the dialog tree on every open. The window holds the sheet's shared_ptr while
// the dialog is showing, so lock() always succeeds during interaction.

namespace urnw {
namespace {

// wingdi.h declares ::Ellipse and ::Rectangle functions; alias the XAML shapes
// so unqualified lookup under the using-directives stays unambiguous
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
using ShapeRectangle = winrt::Microsoft::UI::Xaml::Shapes::Rectangle;
namespace documents = winrt::Microsoft::UI::Xaml::Documents;  // chip-flow inlines

constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};
// contract stack transitions (macOS ContractStackView / ContractBlock parity)
constexpr double kRingSlot = 56.0;                 // fixed circle slot + block height
constexpr double kMinDiameter = 16.0;              // smallest outer ring
constexpr double kStreamRingGap = 4.0;             // stream contract: 2nd ring sits this far radially outside the main ring; applied to the diameter doubled (4px radial = 8px diameter delta) (Apple streamRingGap)
constexpr double kDiscEaseSeconds = 0.5;           // outer-ring + inner-disc size ease
constexpr double kSlideOffSeconds = 0.4;           // leaver slide-out + fade (Apple slideDuration)
constexpr double kFadeInSeconds = 0.35;            // arrival drop-in fade
constexpr double kOffscreen = kRingSlot * 4.0;     // slide distance to clear the row
constexpr double kEnterDropPx = 10.0;              // arrival slides down from this offset

hstring H(std::string const& s) { return winrt::to_hstring(s); }

// A UI string from the shared localization store, by key id (Localization.h).
// Every user-facing string in these sheets comes through Loc, Format or Plural.
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }
IInspectable LocBox(std::string_view key) { return winrt::box_value(Loc(key)); }

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

double NowSeconds() {
  return std::chrono::duration<double>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

double EaseOutCubic(double progress) {
  progress = std::clamp(progress, 0.0, 1.0);
  return 1 - std::pow(1 - progress, 3);
}

// cubic ease-in-out, matching SwiftUI's .easeInOut used for the ring eject slide
// and fade-in (ContractRing)
double EaseInOutCubic(double progress) {
  progress = std::clamp(progress, 0.0, 1.0);
  return progress < 0.5 ? 4 * progress * progress * progress
                        : 1 - std::pow(-2 * progress + 2, 3) / 2;
}

std::string ToLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string ToUpper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

std::string TrimWhitespace(std::string const& value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) return "";
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

// values of a then b, deduped, order preserved
std::vector<std::string> OrderedUnion(const std::vector<std::string>& a,
                                      const std::vector<std::string>& b) {
  std::set<std::string> seen;
  std::vector<std::string> values;
  for (const auto* list : {&a, &b}) {
    for (const auto& value : *list) {
      if (seen.insert(value).second) values.push_back(value);
    }
  }
  return values;
}

// brand theme brushes (UrColors.h)
Brush MutedBrush() { return colors::MutedBrush(); }
Brush FaintBrush() { return colors::FaintBrush(); }
Brush DangerBrush() { return colors::DangerBrush(); }

std::optional<Style> AccentButtonStyle() {
  auto resources = Application::Current().Resources();
  auto key = winrt::box_value(hstring(L"AccentButtonStyle"));
  if (resources.HasKey(key)) {
    if (auto style = resources.Lookup(key).try_as<Style>()) return style;
  }
  return std::nullopt;
}

TextBlock MakeText(hstring const& text, double fontSize, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock tb;
  tb.Text(text);
  tb.FontSize(fontSize);
  if (brush) tb.Foreground(brush);
  if (wrap) tb.TextWrapping(TextWrapping::Wrap);
  return tb;
}

TextBlock SectionHeader(hstring const& text) {
  auto tb = MakeText(text, 12, MutedBrush());
  tb.Margin(Thickness{0, 8, 0, 0});
  return tb;
}

// "AABBCC" / "#AABBCC" / "AARRGGBB" -> a country's color, the sdk's, darkened
// on the light theme (colors::DataColor; fallback the muted gray)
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

ShapeEllipse MakeDot(colors::ThemeColor color, double size) {
  ShapeEllipse dot;
  dot.Width(size);
  dot.Height(size);
  dot.Fill(colors::MakeBrush(color));
  dot.VerticalAlignment(VerticalAlignment::Center);
  return dot;
}

// A small capsule state chip; highlighted fills with the color, idle tints it.
// Idle, its words are the color on its own 14% tint, so the color must read
// as text (kErrorText, not kUrCoral); highlighted, they go on the full color
// in kOnStatusFill (white on the light theme's deep fills).
Border MakeChip(hstring const& text, colors::ThemeColor color, bool highlighted) {
  Border chip;
  chip.CornerRadius(CornerRadius{9, 9, 9, 9});
  chip.Padding(Thickness{8, 4, 8, 4});
  chip.VerticalAlignment(VerticalAlignment::Center);
  chip.Background(colors::MakeBrush(highlighted ? color : colors::WithAlpha(color, 36)));
  TextBlock label = MakeText(text, 10);
  label.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  label.Foreground(colors::MakeBrush(highlighted ? colors::kOnStatusFill : color));
  chip.Child(label);
  return chip;
}

// Core WinUI has no WrapPanel, so host/ip chips flow inline in a RichTextBlock,
// which wraps to the next line when the next chip would overflow the column --
// the "chip flow" the mobile apps get from SwiftUI ChipFlowLayout / Compose
// FlowRow. AppendChip adds a MakeChip() border; each chip carries a right +
// bottom margin for the inter-chip and wrap-line gaps.
RichTextBlock MakeChipFlow() {
  RichTextBlock flow;
  flow.TextWrapping(TextWrapping::Wrap);
  flow.IsTextSelectionEnabled(false);  // the row owns Tapped; no text caret/selection
  flow.Blocks().Append(documents::Paragraph());
  return flow;
}

void AppendChip(RichTextBlock const& flow, FrameworkElement const& chip) {
  chip.Margin(Thickness{0, 0, 8, 8});
  documents::InlineUIContainer container;
  container.Child(chip);
  flow.Blocks().GetAt(0).as<documents::Paragraph>().Inlines().Append(container);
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
  // brand sheet surface (android SheetBlack: a sheet sits ABOVE the page)
  dialog.Background(colors::SheetBrush());
  // hosted outside the window's tree: it takes the theme itself
  theme::Track(dialog);
  dismiss::CloseOnDismiss(dialog);
  return dialog;
}

// the one scrolling body every sheet here shares: clamped to the window at
// open (sheetfit) because a ContentDialog clips overflow instead of scrolling
// it -- a fixed 440x520 sails past the 400x480 window floor
ScrollViewer MakeSheetScroll(XamlRoot const& root, UIElement const& content) {
  ScrollViewer scroll;
  scroll.Content(content);
  scroll.MaxHeight(sheetfit::Height(root, 520));
  scroll.MinWidth(sheetfit::Width(root, 440));
  return scroll;
}

Grid MakeStarAutoRow() {
  Grid row;
  ColumnDefinition c0, c1;
  c0.Width(GridLength{1, GridUnitType::Star});
  c1.Width(GridLength{0, GridUnitType::Auto});
  row.ColumnDefinitions().Append(c0);
  row.ColumnDefinitions().Append(c1);
  return row;
}

ToggleSwitch MakeBareToggle() {
  ToggleSwitch toggle;
  toggle.OnContent(winrt::box_value(hstring(L"")));
  toggle.OffContent(winrt::box_value(hstring(L"")));
  toggle.MinWidth(0);
  toggle.Width(44);  // without it the template keeps the labels' room
  toggle.HorizontalAlignment(HorizontalAlignment::Right);
  toggle.VerticalAlignment(VerticalAlignment::Center);
  return toggle;
}

// The "N new" chip of a live list: it floats over the top of the scrolled area
// while the list is scrolled away from its top and newer rows wait there.
// `text` takes its label.
Button MakeNewItemsChip(TextBlock& text) {
  Button chip;
  chip.Visibility(Visibility::Collapsed);
  chip.HorizontalAlignment(HorizontalAlignment::Center);
  chip.VerticalAlignment(VerticalAlignment::Top);
  chip.Margin(Thickness{0, 8, 0, 0});
  chip.Padding(Thickness{12, 8, 12, 8});
  // the pale accent as a fill, under the dark ink in both themes
  chip.Background(colors::MakeBrush(colors::kAccentFill));
  chip.BorderThickness(Thickness{0, 0, 0, 0});
  chip.CornerRadius(CornerRadius{12, 12, 12, 12});
  StackPanel content;
  content.Orientation(Orientation::Horizontal);
  content.Spacing(4);
  auto up = MakeText(L"↑", 10, colors::MakeBrush(colors::kInverseText));
  up.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
  up.VerticalAlignment(VerticalAlignment::Center);
  content.Children().Append(up);
  text = MakeText(L"", 12, colors::MakeBrush(colors::kInverseText));
  text.FontFamily(FontFamily(L"Consolas"));
  text.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  content.Children().Append(text);
  chip.Content(content);
  return chip;
}

// Shows the chip with the count of newer rows, or hides it for none. Its name
// is the label: a button whose content is a panel gets none of its own.
void SetNewItemsChip(Button const& chip, TextBlock const& text, int64_t count) {
  if (count <= 0) {
    chip.Visibility(Visibility::Collapsed);
    return;
  }
  const hstring label{Plural("new_items_count", count)};
  text.Text(label);
  Automation::AutomationProperties::SetName(chip, label);
  chip.Visibility(Visibility::Visible);
}

}  // namespace

// ---- ClientContractsSheet --------------------------------------------------

namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;

// a transition collection that animates a panel's children gliding to new
// layout positions -- the stack "settling" when a circle leaves, and the rows
// re-ordering on an activity resort or a "N new" merge
anim::TransitionCollection RepositionTransitions() {
  anim::TransitionCollection trans;
  trans.Append(anim::RepositionThemeTransition());
  return trans;
}

std::shared_ptr<ClientContractsSheet> ClientContractsSheet::Create(XamlRoot const& root,
                                                                   SdkHost& sdk,
                                                                   ContractDetailsMode mode) {
  auto sheet = std::shared_ptr<ClientContractsSheet>(new ClientContractsSheet(sdk, mode));
  sheet->Build(root);
  return sheet;
}

void ClientContractsSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc(mode_ == ContractDetailsMode::Client ? "client_contracts"
                                                                      : "provider_contracts"));

  list_ = StackPanel();
  list_.ChildrenTransitions(RepositionTransitions());  // animate row resort / merge
  scroll_ = MakeSheetScroll(root, list_);
  {
    std::weak_ptr<ClientContractsSheet> weak = weak_from_this();
    scroll_.ViewChanged([weak](IInspectable const&, auto const&) {
      if (auto self = weak.lock()) self->OnScrollViewChanged();
    });
  }

  empty_ = StackPanel();
  empty_.Spacing(8);
  empty_.Padding(Thickness{0, 32, 0, 32});
  empty_.HorizontalAlignment(HorizontalAlignment::Center);
  auto emptyTitle = MakeText(Loc("no_open_contracts"), 14, MutedBrush());
  emptyTitle.HorizontalAlignment(HorizontalAlignment::Center);
  auto emptyBody = MakeText(Loc(mode_ == ContractDetailsMode::Client
                                    ? "contracts_appear_connected"
                                    : "contracts_appear_providing"),
                            12, FaintBrush());
  emptyBody.HorizontalAlignment(HorizontalAlignment::Center);
  emptyBody.TextAlignment(TextAlignment::Center);
  empty_.Children().Append(emptyTitle);
  empty_.Children().Append(emptyBody);

  copiedNote_ = MakeText(L"", 11, MutedBrush());
  copiedNote_.Visibility(Visibility::Collapsed);
  copiedNote_.Margin(Thickness{0, 8, 0, 0});

  // the "N new" chip: floats over the top of the list while scrolled away, and
  // collects newly prepended rows; tapping it merges + resorts + scrolls to top
  chip_ = MakeNewItemsChip(chipText_);
  {
    std::weak_ptr<ClientContractsSheet> weak = weak_from_this();
    chip_.Click([weak](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) self->ScrollToTop();
    });
  }

  StackPanel body;
  body.MinWidth(sheetfit::Width(root, 440));
  body.Children().Append(scroll_);
  body.Children().Append(empty_);
  body.Children().Append(copiedNote_);

  // overlay the chip on top of the list (single-cell grid)
  Grid overlay;
  overlay.Children().Append(body);
  overlay.Children().Append(chip_);
  dialog_.Content(overlay);

  // a fresh dialog opens scrolled to the top; report it so the VC merges +
  // re-sorts to the at-top order (macOS ContractDetailsView.onAppear setAtTop parity)
  sdk_.SetContractsAtTop(atTop_);
}

ClientContractsSheet::RowUi ClientContractsSheet::BuildRow(const std::string& clientId) {
  RowUi ui;
  ui.root = StackPanel();
  ui.root.Padding(Thickness{0, 16, 0, 16});
  ui.root.Spacing(16);

  // the full client id, tap to copy
  TextBlock idText = MakeText(H(clientId), 13, nullptr, true);
  idText.FontFamily(FontFamily(L"Consolas"));
  idText.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  {
    std::weak_ptr<ClientContractsSheet> weak = weak_from_this();
    std::string copyId = clientId;
    idText.Tapped([weak, copyId](IInspectable const&, auto const&) {
      if (auto self = weak.lock()) self->CopyClientId(copyId);
    });
  }
  ui.root.Children().Append(idText);

  // two top-anchored stacks laid out as four columns mirrored around the row
  // center: send stats | send circles | receive circles | receive stats
  Grid stacks;
  {
    ColumnDefinition c0, c1;
    c0.Width(GridLength{1, GridUnitType::Star});
    c1.Width(GridLength{1, GridUnitType::Star});
    stacks.ColumnDefinitions().Append(c0);
    stacks.ColumnDefinitions().Append(c1);
    stacks.ColumnSpacing(16);
  }
  ui.send = BuildStack(/*mirrored*/ true, Loc("send"), colors::kUrGreen);
  ui.send.removalLeading = true;  // send circles slide off toward the left edge
  Grid::SetColumn(ui.send.root, 0);
  stacks.Children().Append(ui.send.root);

  ui.receive = BuildStack(/*mirrored*/ false, Loc("receive"), colors::kUrPink);
  ui.receive.removalLeading = false;  // receive circles slide off toward the right edge
  Grid::SetColumn(ui.receive.root, 1);
  stacks.Children().Append(ui.receive.root);

  ui.root.Children().Append(stacks);

  // separator under the row
  Border separator;
  separator.Height(1);
  separator.Background(colors::BorderBrush());
  ui.root.Children().Append(separator);
  return ui;
}

ClientContractsSheet::StackUi ClientContractsSheet::BuildStack(bool mirrored, hstring const& title,
                                                               colors::ThemeColor color) {
  StackUi stack;
  stack.color = color;
  stack.mirrored = mirrored;
  const auto side = mirrored ? HorizontalAlignment::Right : HorizontalAlignment::Left;

  stack.root = StackPanel();
  stack.root.Spacing(12);
  stack.root.HorizontalAlignment(side);

  // direction header: title, arrow, and the summed bit rate, ordered so the rate
  // always lands against the row center (over its own circle column): send reads
  // "title arrow rate", receive reads "rate arrow title".
  StackPanel header;
  header.Orientation(Orientation::Horizontal);
  header.Spacing(4);
  header.HorizontalAlignment(side);
  auto titleText = MakeText(title, 11, MutedBrush());
  titleText.VerticalAlignment(VerticalAlignment::Center);
  auto arrow = MakeText(mirrored ? L"→" : L"←", 9, colors::MakeBrush(color));  // -> / <-
  arrow.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
  arrow.VerticalAlignment(VerticalAlignment::Center);
  stack.rate = MakeText(L" ", 9, colors::MakeBrush(color));
  stack.rate.FontFamily(FontFamily(L"Consolas"));
  stack.rate.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  stack.rate.VerticalAlignment(VerticalAlignment::Center);
  stack.rate.Opacity(0);
  if (mirrored) {
    header.Children().Append(titleText);
    header.Children().Append(arrow);
    header.Children().Append(stack.rate);
  } else {
    header.Children().Append(stack.rate);
    header.Children().Append(arrow);
    header.Children().Append(titleText);
  }
  stack.root.Children().Append(header);

  // the pile, newest first; children glide as the stack settles / grows down
  stack.pile = StackPanel();
  stack.pile.Spacing(4);
  stack.pile.HorizontalAlignment(side);
  stack.pile.ChildrenTransitions(RepositionTransitions());
  stack.root.Children().Append(stack.pile);

  // the scale anchor ("max N"): every circle is sized relative to this
  stack.maxLabel = MakeText(L"", 10, FaintBrush());
  stack.maxLabel.FontFamily(FontFamily(L"Consolas"));
  stack.maxLabel.HorizontalAlignment(side);
  stack.maxLabel.Opacity(0);
  stack.root.Children().Append(stack.maxLabel);
  return stack;
}

ClientContractsSheet::BlockUi ClientContractsSheet::BuildBlock(StackUi const& stack,
                                                               const ContractEntry& entry) {
  BlockUi block;
  block.contractId = entry.contractId;
  block.usedByteCount = entry.usedByteCount;
  block.totalByteCount = entry.totalByteCount;
  block.bitRate = entry.bitRate;
  block.diaFrom = kMinDiameter;
  block.diaTo = kMinDiameter;

  // a mirrored block lays out stats-then-circle so the circle column sits against
  // the row center; an unmirrored block is circle-then-stats. A fixed height keeps
  // the stack falling in uniform increments.
  block.root = StackPanel();
  block.root.Orientation(Orientation::Horizontal);
  block.root.Spacing(8);
  block.root.Height(kRingSlot);
  block.root.HorizontalAlignment(stack.mirrored ? HorizontalAlignment::Right
                                                : HorizontalAlignment::Left);
  block.shift = TranslateTransform();
  block.root.RenderTransform(block.shift);

  // the circle: outer total ring + inner used-fraction disc, centered in a slot
  Grid circle;
  circle.Width(kRingSlot);
  circle.Height(kRingSlot);
  // a stream contract (one carrying a stream id) reads as a double concentric
  // ring: a second ring ~2px outside the main outer ring (sized diameter +
  // kStreamRingGap), kept outside the inner disc so it stays visible when full.
  // Appended first so it sits behind the main ring/disc; AnimateStack keeps its
  // diameter and stroke in step with the main ring.
  if (entry.hasStream) {
    block.streamRing = ShapeEllipse();
    block.streamRing.Stroke(colors::MakeBrush(colors::WithAlpha(stack.color, 140)));
    block.streamRing.StrokeThickness(1);
    block.streamRing.Width(kMinDiameter + 2 * kStreamRingGap);
    block.streamRing.Height(kMinDiameter + 2 * kStreamRingGap);
    block.streamRing.HorizontalAlignment(HorizontalAlignment::Center);
    block.streamRing.VerticalAlignment(VerticalAlignment::Center);
    circle.Children().Append(block.streamRing);
  }
  block.ring = ShapeEllipse();
  block.ring.Stroke(colors::MakeBrush(colors::WithAlpha(stack.color, 140)));
  block.ring.StrokeThickness(1);
  block.ring.Width(kMinDiameter);
  block.ring.Height(kMinDiameter);
  block.ring.HorizontalAlignment(HorizontalAlignment::Center);
  block.ring.VerticalAlignment(VerticalAlignment::Center);
  circle.Children().Append(block.ring);
  block.inner = ShapeEllipse();
  block.inner.Fill(colors::MakeBrush(colors::WithAlpha(stack.color, 77)));     // 0.3
  block.inner.Stroke(colors::MakeBrush(colors::WithAlpha(stack.color, 153)));  // 0.6
  block.inner.StrokeThickness(0.5);
  block.inner.Width(0);
  block.inner.Height(0);
  block.inner.HorizontalAlignment(HorizontalAlignment::Center);
  block.inner.VerticalAlignment(VerticalAlignment::Center);
  circle.Children().Append(block.inner);

  // used / of-total counts, beside the circle (away from the row center)
  StackPanel stats;
  stats.Spacing(4);
  stats.VerticalAlignment(VerticalAlignment::Center);
  block.used = MakeText(H(FormatByteCountCompact(entry.usedByteCount)), 11);
  block.used.FontFamily(FontFamily(L"Consolas"));
  block.used.FontWeight(winrt::Windows::UI::Text::FontWeight{500});
  block.total =
      MakeText(hstring{Format("of_total", Widen(FormatByteCountCompact(entry.totalByteCount)))}, 10,
               MutedBrush());
  block.total.FontFamily(FontFamily(L"Consolas"));
  const auto textAlign = stack.mirrored ? TextAlignment::Right : TextAlignment::Left;
  block.used.TextAlignment(textAlign);
  block.total.TextAlignment(textAlign);
  stats.Children().Append(block.used);
  stats.Children().Append(block.total);

  if (stack.mirrored) {
    block.root.Children().Append(stats);
    block.root.Children().Append(circle);
  } else {
    block.root.Children().Append(circle);
    block.root.Children().Append(stats);
  }
  return block;
}

void ClientContractsSheet::SyncStack(StackUi& stack, const std::vector<ContractEntry>& truth,
                                     int64_t byteCount, double now) {
  // header run total: cumulative bytes moved on this stack since the peer last
  // went idle (sits over this stack's circle column)
  if (0 < byteCount) {
    stack.rate.Text(H(FormatByteCountCompact(byteCount)));
    stack.rate.Opacity(1);
  } else {
    stack.rate.Text(L" ");
    stack.rate.Opacity(0);
  }

  std::unordered_map<std::string, const ContractEntry*> truthById;
  for (const auto& e : truth) truthById.emplace(e.contractId, &e);

  // 1. surviving blocks track their values live; a departed block starts leaving;
  //    a leaving block that reappears before it is gone is re-admitted
  std::unordered_set<std::string> onScreen;
  for (auto& block : stack.blocks) {
    auto it = truthById.find(block.contractId);
    if (it != truthById.end()) {
      onScreen.insert(block.contractId);
      const ContractEntry& e = *it->second;
      block.usedByteCount = e.usedByteCount;
      block.totalByteCount = e.totalByteCount;
      block.bitRate = e.bitRate;
      block.used.Text(H(FormatByteCountCompact(e.usedByteCount)));
      block.total.Text(
          hstring{Format("of_total", Widen(FormatByteCountCompact(e.totalByteCount)))});
      if (block.leaving) {  // reappeared: cancel the slide-off
        block.leaving = false;
        block.animStart = 0;
        block.shift.X(0);
        block.root.Opacity(1);
      }
    } else if (!block.leaving) {
      block.leaving = true;
      block.animStart = now;
    }
  }

  // 2. arrivals: truth ids with no block yet, admitted newest-on-top. truth is
  //    newest first, so inserting each missing id at the top in reverse order
  //    lands the newest contract at the very top of the pile.
  for (auto it = truth.rbegin(); it != truth.rend(); ++it) {
    if (onScreen.count(it->contractId)) continue;
    BlockUi block = BuildBlock(stack, *it);
    block.entering = true;
    block.animStart = now;
    block.root.Opacity(0);
    stack.pile.Children().InsertAt(0, block.root);
    stack.blocks.insert(stack.blocks.begin(), std::move(block));
  }

  // 3. size everything against the new stack max and advance one frame
  AnimateStack(stack, now);
}

void ClientContractsSheet::AnimateStack(StackUi& stack, double now) {
  // scale reference: the largest total on screen (leavers included, so survivors
  // rescale as the pile settles rather than mid-slide)
  int64_t stackMax = 0;
  for (const auto& b : stack.blocks) stackMax = (std::max)(stackMax, b.totalByteCount);

  const double dir = stack.removalLeading ? -1.0 : 1.0;
  for (auto it = stack.blocks.begin(); it != stack.blocks.end();) {
    BlockUi& block = *it;

    // target outer diameter: area-proportional to the stack max
    double diaTarget = kMinDiameter;
    if (0 < stackMax && 0 < block.totalByteCount) {
      double d = kRingSlot * std::sqrt(static_cast<double>(block.totalByteCount) /
                                       static_cast<double>(stackMax));
      diaTarget = (std::max)(kMinDiameter, (std::min)(kRingSlot, d));
    }
    if (diaTarget != block.diaTo) {  // re-ease from wherever the diameter is now
      double p =
          block.diaStart <= 0 ? 1.0 : EaseOutCubic((now - block.diaStart) / kDiscEaseSeconds);
      block.diaFrom = block.diaFrom + (block.diaTo - block.diaFrom) * p;
      block.diaTo = diaTarget;
      block.diaStart = now;
    }
    double diaP =
        block.diaStart <= 0 ? 1.0 : EaseOutCubic((now - block.diaStart) / kDiscEaseSeconds);
    double dia = block.diaFrom + (block.diaTo - block.diaFrom) * diaP;
    block.ring.Width(dia);
    block.ring.Height(dia);

    // inner disc: area-proportional to the used fraction of this contract
    double fraction = 0 < block.totalByteCount
                          ? (std::min)(1.0, static_cast<double>(block.usedByteCount) /
                                                static_cast<double>(block.totalByteCount))
                          : 0;
    double innerTarget = 0 < fraction ? (std::max)(4.0, dia * std::sqrt(fraction)) : 0;
    if (innerTarget != block.innerTo) {
      double p =
          block.innerStart <= 0 ? 1.0 : EaseOutCubic((now - block.innerStart) / kDiscEaseSeconds);
      block.innerFrom = block.innerFrom + (block.innerTo - block.innerFrom) * p;
      block.innerTo = innerTarget;
      block.innerStart = now;
    }
    double innerP =
        block.innerStart <= 0 ? 1.0 : EaseOutCubic((now - block.innerStart) / kDiscEaseSeconds);
    double inner = block.innerFrom + (block.innerTo - block.innerFrom) * innerP;
    block.inner.Width((std::max)(0.0, inner));
    block.inner.Height((std::max)(0.0, inner));

    // a contract moving bytes brightens its ring
    const bool active = 0 < block.bitRate;
    block.ring.Stroke(colors::MakeBrush(colors::WithAlpha(stack.color, active ? 255 : 140)));
    block.ring.StrokeThickness(active ? 1.5 : 1);

    // a stream contract's second ring tracks the main ring: same color + width,
    // sized a 4px radial gap outside it (8px diameter delta; the double concentric ring)
    if (block.streamRing) {
      block.streamRing.Width(dia + 2 * kStreamRingGap);
      block.streamRing.Height(dia + 2 * kStreamRingGap);
      block.streamRing.Stroke(colors::MakeBrush(colors::WithAlpha(stack.color, active ? 255 : 140)));
      block.streamRing.StrokeThickness(active ? 1.5 : 1);
    }

    if (block.leaving) {
      double p = EaseInOutCubic((now - block.animStart) / kSlideOffSeconds);
      block.shift.X(dir * kOffscreen * p);
      block.root.Opacity(1.0 - p);
      if (1.0 <= p) {
        uint32_t index = 0;
        if (stack.pile.Children().IndexOf(block.root, index)) {
          // the survivors below fall into the space via the pile's reposition
          // transition
          stack.pile.Children().RemoveAt(index);
        }
        it = stack.blocks.erase(it);
        continue;
      }
    } else if (block.entering) {
      double p = EaseInOutCubic((now - block.animStart) / kFadeInSeconds);
      block.root.Opacity(p);
      block.shift.Y((1.0 - p) * -kEnterDropPx);  // drops down into place
      if (1.0 <= p) {
        block.entering = false;
        block.root.Opacity(1);
        block.shift.Y(0);
      }
    }
    ++it;
  }

  // the scale anchor
  if (stack.blocks.empty()) {
    stack.maxLabel.Opacity(0);
  } else {
    stack.maxLabel.Text(
        hstring{Format("contract_stack_max", Widen(FormatByteCountCompact(stackMax)))});
    stack.maxLabel.Opacity(1);
  }
}

void ClientContractsSheet::Update(const std::vector<ContractPeerRow>& rows) {
  // the SDK view controller hands back the FINAL, already-ordered rows (the
  // at-top activity sort and the scrolled-away freeze both happen inside it)
  rows_ = rows;
  const bool empty = rows.empty();
  empty_.Visibility(empty ? Visibility::Visible : Visibility::Collapsed);
  scroll_.Visibility(empty ? Visibility::Collapsed : Visibility::Visible);
  RenderList();
  UpdateChip();
}

void ClientContractsSheet::Tick() {
  const double now = NowSeconds();
  for (auto& [id, ui] : rowUis_) {
    AnimateStack(ui.send, now);
    AnimateStack(ui.receive, now);
  }
}

void ClientContractsSheet::OnScrollViewChanged() {
  const bool atTop = scroll_.VerticalOffset() <= 4.0;
  if (atTop != atTop_) {
    atTop_ = atTop;
    // report scroll to the SDK VC: at the top it re-sorts active-above-idle and
    // merges pending rows; scrolled away it freezes membership + order and
    // collects new rows into the pending count. A rows-changed push follows when
    // the ordering actually changed.
    sdk_.SetContractsAtTop(atTop);
  }
  UpdateChip();
}

void ClientContractsSheet::RenderList() {
  // render the SDK's rows in order as-is; the sheet holds no ordering state
  std::vector<std::string> ids;
  ids.reserve(rows_.size());
  for (const auto& row : rows_) ids.push_back(row.clientId);

  // build any newly shown peer
  for (const auto& id : ids)
    if (!rowUis_.count(id)) rowUis_.emplace(id, BuildRow(id));

  // drop rows no longer shown (their circles already slid off when the SDK
  // emptied the stacks; now the row itself leaves)
  for (auto it = rowUis_.begin(); it != rowUis_.end();) {
    if (std::find(ids.begin(), ids.end(), it->first) == ids.end()) {
      uint32_t index = 0;
      if (list_.Children().IndexOf(it->second.root, index)) list_.Children().RemoveAt(index);
      it = rowUis_.erase(it);
    } else {
      ++it;
    }
  }

  // reconcile the child order to `ids` by moving in place, so a resort / merge
  // glides the rows via the list's RepositionThemeTransition
  for (uint32_t i = 0; i < ids.size(); ++i) {
    auto root = rowUis_.at(ids[i]).root;
    uint32_t cur = 0;
    if (list_.Children().IndexOf(root, cur)) {
      if (cur != i) {
        list_.Children().RemoveAt(cur);
        list_.Children().InsertAt(i, root);
      }
    } else {
      list_.Children().InsertAt(i, root);
    }
  }
  renderedIds_ = ids;

  // update every shown row's stacks
  const double now = NowSeconds();
  for (const auto& row : rows_) {
    auto it = rowUis_.find(row.clientId);
    if (it == rowUis_.end()) continue;
    SyncStack(it->second.send, row.send, row.sendByteCount, now);
    SyncStack(it->second.receive, row.receive, row.receiveByteCount, now);
  }
}

void ClientContractsSheet::UpdateChip() {
  // the SDK owns the "N new" count (rows that arrived while scrolled away)
  const int64_t pending = sdk_.ContractsPendingCount();
  SetNewItemsChip(chip_, chipText_, atTop_ ? 0 : pending);
}

void ClientContractsSheet::ScrollToTop() {
  // chip tap: report we're back at the top (the VC merges + re-sorts and resets
  // the pending count), then scroll -- ViewChanged then refreshes the chip
  sdk_.SetContractsAtTop(true);
  scroll_.ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>{0.0}, nullptr);
}

void ClientContractsSheet::CopyClientId(const std::string& clientId) {
  winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
  package.SetText(H(clientId));
  winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
  // label, then the id that was copied (data, not prose)
  copiedNote_.Text(hstring{Localized("client_id_copied") + L": " + Widen(clientId)});
  copiedNote_.Visibility(Visibility::Visible);
}

// ---- SplitRulesSheet -------------------------------------------------------

std::shared_ptr<SplitRulesSheet> SplitRulesSheet::Create(XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<SplitRulesSheet>(new SplitRulesSheet(sdk));
  sheet->Build(root);
  return sheet;
}

void SplitRulesSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc("split_rules"));
  std::weak_ptr<SplitRulesSheet> weak = weak_from_this();

  // ---- list page ----
  StackPanel listBody;
  listBody.Spacing(8);

  // plain-language one-liner: what a split rule does, before the how-it-works
  // banner (store id pending: Adv renders the English until the key lands)
  listBody.Children().Append(MakeText(
      pages::Adv("adv_split_rules_note",
                 L"Split rules let the sites you choose connect directly, outside the VPN, "
                 L"and the activity below shows how each connection was routed."),
      12, MutedBrush(), true));

  // info banner: how exclusions work
  Border banner;
  banner.CornerRadius(CornerRadius{12, 12, 12, 12});
  banner.Padding(Thickness{urnw::kit::kPaneInset, 12, urnw::kit::kPaneInset, 12});
  // a card inside the sheet
  banner.Background(colors::SheetCardBrush());
  banner.Child(MakeText(Loc("split_rules_info_note_block_cluster"), 12, MutedBrush(), true));
  listBody.Children().Append(banner);

  listBody.Children().Append(SectionHeader(Loc("rules")));
  rulesList_ = StackPanel();
  rulesList_.Spacing(4);
  listBody.Children().Append(rulesList_);

  Grid activityHeader = MakeStarAutoRow();
  auto activityTitle = SectionHeader(Loc("activity"));
  Grid::SetColumn(activityTitle, 0);
  activityHeader.Children().Append(activityTitle);
  countsText_ = MakeText(L"", 11, FaintBrush());
  countsText_.FontFamily(FontFamily(L"Consolas"));
  countsText_.VerticalAlignment(VerticalAlignment::Bottom);
  Grid::SetColumn(countsText_, 1);
  activityHeader.Children().Append(countsText_);
  listBody.Children().Append(activityHeader);

  // search-as-you-type over the feed: the SDK window of routing decisions runs
  // long, so the rows filter by host/ip substring (kit search row = the pane's
  // 40px search field; store id pending, hence Adv)
  auto activitySearch = kit::MakePaneSearchRow(
      pages::Adv("adv_search_activity_placeholder", L"Search activity"));
  activitySearchBox_ = activitySearch.box;
  activitySearchBox_.TextChanged([weak](IInspectable const&, auto const&) {
    if (auto self = weak.lock()) self->RenderActivity();
  });
  listBody.Children().Append(activitySearch.root);

  activityList_ = StackPanel();
  activityList_.Spacing(4);
  listBody.Children().Append(activityList_);

  listPage_ = MakeSheetScroll(root, listBody);

  // ---- editor page ----
  editorPage_ = StackPanel();
  editorPage_.Spacing(12);
  editorPage_.MinWidth(sheetfit::Width(root, 400));
  editorPage_.Visibility(Visibility::Collapsed);
  editorPage_.Children().Append(MakeText(Loc("split_rule_description"), 12, MutedBrush(), true));

  checklist_ = StackPanel();
  checklist_.Spacing(4);
  ScrollViewer checklistScroll;
  checklistScroll.Content(checklist_);
  checklistScroll.MaxHeight(sheetfit::Height(root, 320));
  editorPage_.Children().Append(checklistScroll);

  applyButton_ = Button();
  applyButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = AccentButtonStyle()) applyButton_.Style(*style);
  applyButton_.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    if (auto self = weak.lock()) self->ApplyEditor();
  });
  editorPage_.Children().Append(applyButton_);

  removeButton_ = MakeSubtleButton(Loc("remove_rule"));
  removeButton_.Foreground(DangerBrush());
  removeButton_.HorizontalAlignment(HorizontalAlignment::Center);
  removeButton_.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    if (!self->editRuleId_.empty()) self->sdk_.RemoveSplitRule(self->editRuleId_);
    self->ShowList();
  });
  editorPage_.Children().Append(removeButton_);

  Button backButton = MakeSubtleButton(Loc("back"));
  backButton.HorizontalAlignment(HorizontalAlignment::Center);
  backButton.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    if (auto self = weak.lock()) self->ShowList();
  });
  editorPage_.Children().Append(backButton);

  // both pages live in one dialog (only one ContentDialog can be open at a
  // time, so the rule editor swaps in place instead of stacking a sheet)
  Grid pages;
  pages.Children().Append(listPage_);
  pages.Children().Append(editorPage_);
  dialog_.Content(pages);

  RenderRules();
  RenderActivity();
}

void SplitRulesSheet::Update(std::vector<SplitRule> rules, std::vector<BlockActionItem> actions,
                             int64_t allowed, int64_t blocked) {
  const bool rulesChanged = rules != rules_;
  const bool actionsChanged = actions != actions_;
  rules_ = std::move(rules);
  actions_ = std::move(actions);
  allowed_ = allowed;
  blocked_ = blocked;
  if (0 < allowed_ || 0 < blocked_) {
    countsText_.Text(hstring{Format("allowed_blocked_counts", allowed_, blocked_)});
  } else {
    countsText_.Text(L"");
  }
  if (rulesChanged) RenderRules();
  if (actionsChanged) RenderActivity();
}

void SplitRulesSheet::RenderRules() {
  rulesList_.Children().Clear();
  if (rules_.empty()) {
    rulesList_.Children().Append(MakeText(Loc("split_rules_hint"), 12, FaintBrush(), true));
    return;
  }
  std::weak_ptr<SplitRulesSheet> weak = weak_from_this();
  for (const auto& rule : rules_) {
    Grid row;
    ColumnDefinition c0, c1, c2;
    c0.Width(GridLength{1, GridUnitType::Star});
    c1.Width(GridLength{0, GridUnitType::Auto});
    c2.Width(GridLength{0, GridUnitType::Auto});
    row.ColumnDefinitions().Append(c0);
    row.ColumnDefinitions().Append(c1);
    row.ColumnDefinitions().Append(c2);
    row.ColumnSpacing(8);
    row.Padding(Thickness{0, 4, 0, 4});
    row.Background(SolidColorBrush(kTransparent));  // hit-testable for Tapped

    // split-rule hosts can mix host names and raw ips; the whole rule is active,
    // so show its values as green chips, each exactly as it matches: an exact
    // host as itself, "*." only for a wildcard the user typed (mirrors iOS
    // SplitRuleRowView / Android SplitRuleRow)
    std::vector<std::string> hostNames, ips;
    for (const auto& value : rule.hosts) {
      (IsIpAddressValue(value) ? ips : hostNames).push_back(value);
    }
    RichTextBlock flow = MakeChipFlow();
    for (const auto& name : urnet::collapseHostNames(hostNames)) {
      AppendChip(flow, MakeChip(H(name), colors::kUrGreen, true));
    }
    for (const auto& ip : ips) {
      AppendChip(flow, MakeChip(H(ip), colors::kUrGreen, true));
    }
    Grid::SetColumn(flow, 0);
    row.Children().Append(flow);

    // What the rule does (SplitRuleBadges.h): Local around the tunnel in
    // amber, matching the Activity feed's verdict dots (green there means
    // tunnelled/protected, never bypassed), the tunnel and Allowed in green,
    // Blocked in red. Before, every rule read "Local".
    StackPanel badges;
    badges.Orientation(Orientation::Horizontal);
    badges.Spacing(4);
    badges.VerticalAlignment(VerticalAlignment::Center);
    if (const auto badge = SplitRuleBadgeFor(rule.mode)) {
      const auto color = badge->tone == SplitRuleTone::Bypass ? colors::kUrAmber
                         : badge->tone == SplitRuleTone::Block ? colors::kUrCoral
                                                               : colors::kUrGreen;
      badges.Children().Append(MakeChip(Loc(badge->key), color, true));
    }
    Grid::SetColumn(badges, 1);
    row.Children().Append(badges);

    Button remove = MakeSubtleButton(L"✕");
    Automation::AutomationProperties::SetName(remove, Loc("remove"));
    remove.FontSize(11);
    remove.Padding(Thickness{8, 4, 8, 4});
    remove.VerticalAlignment(VerticalAlignment::Center);
    {
      std::string ruleId = rule.overrideId;
      remove.Click([weak, ruleId](IInspectable const&, RoutedEventArgs const&) {
        if (auto self = weak.lock()) self->sdk_.RemoveSplitRule(ruleId);
      });
    }
    Grid::SetColumn(remove, 2);
    row.Children().Append(remove);

    {
      SplitRule tapped = rule;
      row.Tapped([weak, tapped](IInspectable const&, auto const&) {
        if (auto self = weak.lock()) self->OpenEditorForRule(tapped);
      });
    }
    rulesList_.Children().Append(row);
  }
}

void SplitRulesSheet::RenderActivity() {
  activityList_.Children().Clear();
  actionTimeLabels_.clear();
  if (actions_.empty()) {
    activityList_.Children().Append(
        MakeText(Loc("split_rules_activity_hint"), 12, FaintBrush(), true));
    return;
  }
  // the search row's substring filter, matched against every host/ip value the
  // row can show (case-insensitive; empty query shows the whole feed)
  const std::string query = ToLower(TrimWhitespace(Narrow(activitySearchBox_.Text().c_str())));
  auto matches = [&](const BlockActionItem& action) {
    if (query.empty()) return true;
    for (const auto* values : {&action.matchedHosts, &action.hosts, &action.matchedIps,
                               &action.ips}) {
      for (const auto& value : *values) {
        if (ToLower(value).find(query) != std::string::npos) return true;
      }
    }
    return false;
  };
  const int64_t now = NowMillis();
  std::weak_ptr<SplitRulesSheet> weak = weak_from_this();
  int shown = 0;
  for (const auto& action : actions_) {
    if (!matches(action)) continue;
    ++shown;
    Grid row = MakeStarAutoRow();
    row.ColumnSpacing(8);
    row.Padding(Thickness{0, 4, 0, 4});
    row.Background(SolidColorBrush(kTransparent));

    StackPanel text;
    text.Spacing(4);

    // host/ip chips (wrap): the exact matched hosts + ips (green), then the
    // remaining hosts, each as itself (muted), then a single "X IPs" pill
    // for the remaining ips. Mirrors iOS BlockActionRowView / Android BlockActionRow.
    RichTextBlock flow = MakeChipFlow();
    for (const auto& name : action.matchedHosts) {
      AppendChip(flow, MakeChip(H(name), colors::kUrGreen, true));
    }
    for (const auto& ip : action.matchedIps) {
      AppendChip(flow, MakeChip(H(ip), colors::kUrGreen, true));
    }
    for (const auto& name : urnet::collapseHostNames(action.hosts)) {
      AppendChip(flow, MakeChip(H(name), colors::kTextMuted, false));
    }
    if (!action.ips.empty()) {
      AppendChip(flow,
                 MakeChip(hstring{Plural("ip_count", static_cast<int64_t>(action.ips.size()))},
                          colors::kTextMuted, false));
    }
    text.Children().Append(flow);

    StackPanel caption;
    caption.Orientation(Orientation::Horizontal);
    caption.Spacing(8);
    auto timeLabel = MakeText(H(RelativeTime(action.timeMillis, now)), 11, FaintBrush());
    timeLabel.FontFamily(FontFamily(L"Consolas"));
    caption.Children().Append(timeLabel);
    actionTimeLabels_.emplace_back(action.timeMillis, timeLabel);
    if (0 < action.byteCount) {
      auto bytesLabel = MakeText(H(FormatByteCountCompact(action.byteCount)), 11, FaintBrush());
      bytesLabel.FontFamily(FontFamily(L"Consolas"));
      caption.Children().Append(bytesLabel);
    }
    // the URnetwork safety rules decided this action (the sdk's row reading):
    // say so, with the why on hover and for Narrator (iOS/Android
    // BlockActionRow "Safety rule")
    if (action.safetyRule) {
      auto safety = MakeChip(Loc("safety_rule"), colors::kUrAmber, false);
      ToolTipService::SetToolTip(safety, winrt::box_value(Loc("safety_rule_detail")));
      Automation::AutomationProperties::SetHelpText(safety, Loc("safety_rule_detail"));
      caption.Children().Append(safety);
    }
    text.Children().Append(caption);
    Grid::SetColumn(text, 0);
    row.Children().Append(text);

    StackPanel chips;
    chips.Orientation(Orientation::Horizontal);
    chips.Spacing(4);
    chips.VerticalAlignment(VerticalAlignment::Center);
    // the coral as text: the chip's words are its color (MakeChip)
    chips.Children().Append(MakeChip(action.block ? Loc("blocked") : Loc("allowed"),
                                     action.block ? colors::kErrorText : colors::kTextMuted,
                                     action.hasBlockOverride));
    // Local chip amber for the same reason as the rule rows above: bypassed,
    // not protected; green is reserved for tunnelled/allowed readings.
    chips.Children().Append(MakeChip(action.local ? Loc("local") : Loc("remote"),
                                     action.local ? colors::kUrAmber : colors::kTextMuted,
                                     action.hasRouteOverride));
    // the sdk offers "Route locally" for a safety drop the kill switch blocked
    // that no rule decided (with the kill switch off the same traffic is
    // routed locally already): offer the rule outright. It is the same editor
    // the row tap opens, with the action's hosts pre-selected so Create is
    // one click away.
    if (action.offersRouteLocal) {
      Button routeLocal = MakeSubtleButton(Loc("add_local_split_rule"));
      routeLocal.FontSize(11);
      routeLocal.Padding(Thickness{8, 4, 8, 4});
      routeLocal.VerticalAlignment(VerticalAlignment::Center);
      routeLocal.Foreground(colors::MakeBrush(colors::kUrGreen));
      BlockActionItem target = action;
      routeLocal.Click([weak, target](IInspectable const&, RoutedEventArgs const&) {
        if (auto self = weak.lock()) self->OpenEditorForAction(target, true);
      });
      chips.Children().Append(routeLocal);
    }
    Grid::SetColumn(chips, 1);
    row.Children().Append(chips);

    {
      BlockActionItem tapped = action;
      row.Tapped([weak, tapped](IInspectable const&, auto const&) {
        if (auto self = weak.lock()) self->OpenEditorForAction(tapped);
      });
    }
    activityList_.Children().Append(row);
  }
  if (shown == 0) {
    // a search that matches nothing is one inline empty line (the pane empty
    // idiom), never a blank dialog (store id pending, hence Adv)
    activityList_.Children().Append(kit::MakePaneEmptyLine(
        pages::Adv("adv_no_activity_matches", L"No activity matches this search.")));
  }
}

void SplitRulesSheet::RefreshTimes() {
  const int64_t now = NowMillis();
  for (auto& [timeMillis, label] : actionTimeLabels_) {
    label.Text(H(RelativeTime(timeMillis, now)));
  }
}

void SplitRulesSheet::OpenEditorForRule(const SplitRule& rule) {
  editMode_ = rule.mode;
  OpenEditor(rule.overrideId, rule.hosts,
             std::set<std::string>(rule.hosts.begin(), rule.hosts.end()));
}

void SplitRulesSheet::OpenEditorForAction(const BlockActionItem& action, bool routeLocally) {
  // an action decided by a still-existing rule edits that rule
  const SplitRule* rule = nullptr;
  if (!action.overrideId.empty()) {
    for (const auto& r : rules_) {
      if (r.overrideId == action.overrideId) {
        rule = &r;
        break;
      }
    }
  }
  // the sdk's choices for the action (SplitRulesViewController.
  // EditorChoicesFor): every host value, the "*." choices beside them, and the
  // ones checked at the start; "Route locally" on a safety-ruled row checks
  // them all, as the user asked for exactly this traffic to go local
  const SplitEditorChoicesState choices = sdk_.EditorChoicesFor(action.id);
  if (rule) {
    editMode_ = rule->mode;
    OpenEditor(rule->overrideId, OrderedUnion(rule->hosts, choices.hosts),
               std::set<std::string>(rule->hosts.begin(), rule->hosts.end()));
  } else {
    // a new rule from the activity routes the hosts locally (bypass: routed
    // locally and allowed, the "Route locally" offer's shape too)
    editMode_ = urnet::SplitModeBypass;
    std::set<std::string> selected(choices.selected.begin(), choices.selected.end());
    if (routeLocally) selected.insert(choices.hosts.begin(), choices.hosts.end());
    OpenEditor("", choices.hosts, std::move(selected));
  }
}

void SplitRulesSheet::OpenEditor(std::string ruleId, std::vector<std::string> candidates,
                                 std::set<std::string> selected) {
  editing_ = !ruleId.empty();
  editRuleId_ = std::move(ruleId);
  candidates_ = std::move(candidates);
  selected_ = std::move(selected);

  dialog_.Title(editing_ ? LocBox("edit_split_rule") : LocBox("new_split_rule"));
  applyButton_.Content(editing_ ? LocBox("update") : LocBox("create"));
  removeButton_.Visibility(editing_ ? Visibility::Visible : Visibility::Collapsed);

  checklist_.Children().Clear();
  std::weak_ptr<SplitRulesSheet> weak = weak_from_this();
  auto updateApply = [](std::shared_ptr<SplitRulesSheet> const& self) {
    self->applyButton_.IsEnabled(self->editing_ || !self->selected_.empty());
  };
  for (const auto& candidate : candidates_) {
    CheckBox check;
    check.Content(winrt::box_value(H(candidate)));
    check.IsChecked(selected_.count(candidate) != 0);
    std::string value = candidate;
    check.Checked([weak, value, updateApply](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) {
        self->selected_.insert(value);
        updateApply(self);
      }
    });
    check.Unchecked([weak, value, updateApply](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) {
        self->selected_.erase(value);
        updateApply(self);
      }
    });
    checklist_.Children().Append(check);
  }
  applyButton_.IsEnabled(editing_ || !selected_.empty());

  listPage_.Visibility(Visibility::Collapsed);
  editorPage_.Visibility(Visibility::Visible);
}

void SplitRulesSheet::ShowList() {
  dialog_.Title(LocBox("split_rules"));
  editorPage_.Visibility(Visibility::Collapsed);
  listPage_.Visibility(Visibility::Visible);
}

void SplitRulesSheet::ApplyEditor() {
  // keep candidate order for the stored hosts
  std::vector<std::string> hosts;
  for (const auto& candidate : candidates_) {
    if (selected_.count(candidate)) hosts.push_back(candidate);
  }
  if (editing_) {
    // the rule keeps its mode; an empty selection removes it
    sdk_.UpdateHostRule(editRuleId_, hosts, editMode_);
  } else if (!hosts.empty()) {
    sdk_.CreateHostRule(hosts, editMode_);
  }
  ShowList();
}

// ---- DnsEditorSheet --------------------------------------------------------

namespace {

// The lists of the settings, for a comparison that reads an absent list as an
// empty one.
using DnsListMember = std::optional<urnet::StringList> urnet::DnsResolverSettings::*;
constexpr DnsListMember kDnsListMembers[] = {
    &urnet::DnsResolverSettings::RemoteDohUrlsIpv4, &urnet::DnsResolverSettings::RemoteDohUrlsIpv6,
    &urnet::DnsResolverSettings::LocalDohUrlsIpv4,  &urnet::DnsResolverSettings::LocalDohUrlsIpv6,
    &urnet::DnsResolverSettings::RemoteDnsIpv4,     &urnet::DnsResolverSettings::RemoteDnsIpv6,
    &urnet::DnsResolverSettings::LocalDnsIpv4,      &urnet::DnsResolverSettings::LocalDnsIpv6,
};

// Whether two drafts are the same edit: every field, the selection, the
// personal id and the mask included, with an absent list the same as an empty
// one (a Custom list emptied by hand is the list it started as).
bool DnsDraftSame(std::optional<urnet::DnsResolverSettings> const& a,
                  std::optional<urnet::DnsResolverSettings> const& b) {
  if (a.has_value() != b.has_value()) return false;
  if (!a) return true;
  auto json = [](urnet::DnsResolverSettings settings) {
    for (DnsListMember member : kDnsListMembers) {
      if (!(settings.*member)) settings.*member = urnet::StringList{};
    }
    return nlohmann::json(settings);
  };
  return json(*a) == json(*b);
}

// What a dismissed editor held (dismiss::KeepDraft), with the reading it was of.
struct DnsEdits {
  std::optional<urnet::DnsResolverSettings> opened;
  std::optional<urnet::DnsResolverSettings> draft;
};
constexpr const char* kDnsDraft = "custom-dns";

// Settings from one of the sdk's helpers, or none when the call failed
// (ReadSdkList's guard; each call site logs once).
template <typename Fn>
std::optional<urnet::DnsResolverSettings> DnsHelper(const char* what, Fn&& fn) {
  static std::atomic<bool> logged{false};
  return urnw::ReadSdkList(logged, what, std::forward<Fn>(fn));
}

// The saved id a personal preset's field starts on, as the sdk gives it for
// that field alone (decision 21): the id in force while `settings` select the
// preset, else empty, as when the call failed (ReadSdkList's guard, logged
// once).
std::string DnsPersonalIdForEdit(std::optional<urnet::DnsResolverSettings> const& settings,
                                 std::string const& presetId) {
  static std::atomic<bool> logged{false};
  return urnw::ReadSdkList(logged, "getDnsPresetPersonalIdForEdit",
                           [&]() -> std::optional<std::string> {
                             return urnet::getDnsPresetPersonalIdForEdit(settings, presetId);
                           })
      .value_or(std::string());
}

// A link to `url` in the default browser, labeled `label`; none for an empty
// label or url, or a url Uri cannot read.
HyperlinkButton MakeDnsLink(hstring const& label, hstring const& url) {
  if (label.empty() || url.empty()) return HyperlinkButton{nullptr};
  try {
    HyperlinkButton link;
    link.Content(winrt::box_value(label));
    link.NavigateUri(Uri(url));
    link.FontSize(12);
    link.Padding(Thickness{0, 0, 0, 0});
    return link;
  } catch (...) {
    return HyperlinkButton{nullptr};
  }
}

}  // namespace

winrt::hstring DnsResolverPostQuantumText(std::string const& dohUrl) {
  static std::atomic<bool> logged{false};
  const std::string key = urnw::ReadSdkList(logged, "getDnsResolverPostQuantumKey",
                                            [&]() -> std::optional<std::string> {
                                              return urnet::getDnsResolverPostQuantumKey(dohUrl);
                                            })
                              .value_or(std::string());
  return DnsKeyText(dnspresets::Known(key, dnspresets::kPostQuantumKeys));
}

std::shared_ptr<DnsEditorSheet> DnsEditorSheet::Create(
    XamlRoot const& root, SdkHost& sdk,
    std::optional<urnet::DnsResolverSettings> const& current,
    std::optional<urnet::DnsResolverStatus> const& status, std::string countryCode,
    std::string countryName) {
  auto sheet = std::shared_ptr<DnsEditorSheet>(new DnsEditorSheet(sdk));
  sheet->countryCode_ = ToLower(std::move(countryCode));
  sheet->countryName_ = std::move(countryName);
  sheet->opened_ = current;
  sheet->draft_ = current;
  sheet->original_ = current;
  sheet->status_ = status;
  // the edits a dismissed editor held, while the settings are still those they
  // were made to
  const std::any kept = dismiss::TakeDraft(kDnsDraft);
  const auto* edits = std::any_cast<DnsEdits>(&kept);
  if (edits != nullptr && DnsDraftSame(edits->opened, current)) sheet->draft_ = edits->draft;
  sheet->Build(root);
  dismiss::KeepDraft(sheet->dialog_, kDnsDraft, [weak = sheet->weak_from_this()]() -> std::any {
    auto self = weak.lock();
    if (!self || DnsDraftSame(self->draft_, self->original_)) return {};
    return DnsEdits{self->original_, self->draft_};
  });
  return sheet;
}

void DnsEditorSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc("custom_dns"));
  dialog_.PrimaryButtonText(Loc("update"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  dialog_.IsPrimaryButtonEnabled(false);
  {
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    dialog_.PrimaryButtonClick(
        [weak](ContentDialog const&, ContentDialogButtonClickEventArgs const&) {
          // apply the draft, an sdk-edited copy of the reading, over the
          // reading it opened on (compare and set, EditorApply.h); the dialog
          // closes after this handler
          auto self = weak.lock();
          if (self && self->opened_ && self->draft_ && !self->pickPending_) {
            self->sdk_.ApplyDnsSettings(self->opened_, *self->draft_);
          }
        });
  }

  StackPanel body;
  body.Spacing(12);

  // No reading: there is nothing to edit, and an Update would write over the
  // device's resolver (EditorApply.h). Said, and Update stays off.
  if (!editorapply::DnsReadingKnown(opened_)) {
    body.Children().Append(MakeText(Loc("dns_settings_unavailable"), 13, FaintBrush(), true));
  }

  // The connection region first (ConnectionRegionSheet.h): it only picks how
  // the app reaches URnetwork, saves on selection and is not part of this
  // draft. Everything under "Traffic DNS" is the tunnel's (egress) DNS, which
  // Update applies; neither ever changes the other.
  body.Children().Append(SectionHeader(Loc(connection_region::kTitleKey)));
  regionBlock_ = ConnectionRegionBlock::Create(sdk_);
  body.Children().Append(regionBlock_->Root());
  regionBlock_->Load();
  body.Children().Append(SectionHeader(Loc(connection_region::kTrafficDnsKey)));

  if (editorapply::DnsReadingKnown(opened_)) {
    BuildDroppedNotice(body);
    BuildPicker(body);
    BuildFastDnsSection(body);
    // a change reaches new lookups at once, while apps keep earlier answers
    // for about a minute (F1 item 8); then the help on DNS providers
    body.Children().Append(MakeText(Loc("dns_preset_apply_note"), 11, FaintBrush(), true));
    if (auto help = MakeDnsLink(Loc("learn_more"), hstring{dnspresets::kHelpUrl})) {
      body.Children().Append(help);
    }
  }
  // last, the device's recent lookups, which the page pushes while the sheet
  // shows (SetLookups)
  BuildLookupsSection(body);

  scroll_ = MakeSheetScroll(root, body);
  lookupsChip_ = MakeNewItemsChip(lookupsChipText_);
  {
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    scroll_.ViewChanged([weak](IInspectable const&, ScrollViewerViewChangedEventArgs const& args) {
      if (auto self = weak.lock()) self->OnScrollViewChanged(!args.IsIntermediate());
    });
    // what is above the lookups also moves their title as it grows and shrinks
    body.SizeChanged([weak](IInspectable const&, SizeChangedEventArgs const&) {
      if (auto self = weak.lock()) self->UpdateLookupsAtTop();
    });
    lookupsChip_.Click([weak](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) self->ScrollToLookups();
    });
  }
  // overlay the chip on top of the sheet (single-cell grid)
  Grid overlay;
  overlay.Children().Append(scroll_);
  overlay.Children().Append(lookupsChip_);
  dialog_.Content(overlay);
  SyncFromDraft();

  // a fresh dialog opens with the lookups at their top; report it, as the
  // editor before this one may have closed away from it
  sdk_.SetDnsLookupsAtTop(lookupsAtTop_);
}

std::wstring DnsPresetName(std::string const& nameKey, std::string const& nameProvider) {
  const std::wstring provider = Widen(nameProvider);
  const hstring name = DnsKeyText(dnspresets::Known(nameKey, dnspresets::kNameKeys), provider);
  return name.empty() ? provider : std::wstring{name};
}

void DnsEditorSheet::BuildDroppedNotice(StackPanel const& parent) {
  static std::atomic<bool> logged{false};
  const auto summary = urnw::ReadSdkList(logged, "describeDnsResolverSettings", [this] {
    return urnet::describeDnsResolverSettings(opened_, countryCode_);
  });
  if (!summary || !summary->Dropped) return;
  StackPanel notice;
  notice.Spacing(4);
  // An update removed the stored preset, and URnetwork's DNS, which does not
  // filter, is in force (A7, O8): the notice names the preset as it showed. A
  // preset this release never knew, as after a downgrade, reads as the
  // generic line.
  const hstring text =
      summary->DroppedNameKey.empty()
          ? Loc("dns_preset_error_unknown")
          : hstring{Format("dns_preset_dropped",
                           DnsPresetName(summary->DroppedNameKey, summary->DroppedNameProvider))};
  notice.Children().Append(MakeText(text, 13, colors::MakeBrush(colors::kUrAmber), true));
  std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
  HyperlinkButton choose;
  choose.Content(LocBox("dns_preset_dropped_choose"));
  choose.Padding(Thickness{0, 0, 0, 0});
  choose.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    // to the picker's first preset
    for (auto& ui : self->picks_) {
      if (ui.pick.Kind == urnet::DnsPickKindPreset) {
        ui.radio.Focus(FocusState::Programmatic);
        ui.radio.StartBringIntoView();
        return;
      }
    }
  });
  notice.Children().Append(choose);
  HyperlinkButton custom;
  custom.Content(LocBox("dns_preset_dropped_custom"));
  custom.Padding(Thickness{0, 0, 0, 0});
  custom.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    for (size_t i = 0; i < self->picks_.size(); ++i) {
      if (self->picks_[i].pick.Kind == urnet::DnsPickKindCustom) {
        self->CheckPick(i);
        return;
      }
    }
  });
  notice.Children().Append(custom);
  // dismissing the notice keeps URnetwork's DNS: it saves default
  HyperlinkButton dismiss;
  dismiss.Content(LocBox("got_it"));
  dismiss.Padding(Thickness{0, 0, 0, 0});
  dismiss.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    if (auto self = weak.lock()) self->SaveDefaultAndClose();
  });
  notice.Children().Append(dismiss);
  parent.Children().Append(notice);
}

void DnsEditorSheet::BuildPicker(StackPanel const& parent) {
  // the sdk's picks for the exit's country, in its order (O9), none of them
  // preselected or marked as recommended (H1)
  static std::atomic<bool> loggedPicks{false};
  std::vector<urnet::DnsPick> picks;
  if (auto offered = urnw::ReadSdkList(loggedPicks, "getDnsPicks",
                                       [this] { return urnet::getDnsPicks(countryCode_); })) {
    picks = std::move(*offered);
  }
  // the pick the reading selects, by the sdk's summary of it
  static std::atomic<bool> loggedSummary{false};
  const auto summary = urnw::ReadSdkList(loggedSummary, "describeDnsResolverSettings", [this] {
    return urnet::describeDnsResolverSettings(draft_, countryCode_);
  });
  // A regional selection made for another exit's country keeps its pick,
  // which the picks of this exit's country do not offer.
  if (summary && summary->Kind == urnet::DnsPickKindRegional &&
      std::none_of(picks.begin(), picks.end(), [&](urnet::DnsPick const& pick) {
        return pick.PresetId == summary->PresetId;
      })) {
    static std::atomic<bool> loggedRegional{false};
    if (auto regional = urnw::ReadSdkList(loggedRegional, "getDnsPicks", [&] {
          return urnet::getDnsPicks(summary->CountryCode);
        })) {
      for (auto const& pick : *regional) {
        if (pick.Kind == urnet::DnsPickKindRegional && pick.PresetId == summary->PresetId) {
          picks.push_back(pick);
        }
      }
    }
  }

  StackPanel list;
  list.Spacing(4);
  std::string group;
  for (auto const& pick : picks) {
    if (pick.GroupKey != group) {
      // each group's heading over its presets, then a rule over Custom and
      // Regional, which follow the groups
      if (!pick.GroupKey.empty()) {
        const hstring heading =
            DnsKeyText(dnspresets::Known(pick.GroupKey, dnspresets::kGroupKeys));
        if (!heading.empty()) list.Children().Append(SectionHeader(heading));
      } else {
        list.Children().Append(kit::MakeDivider());
      }
      group = pick.GroupKey;
    }
    BuildPick(list, pick);
  }
  parent.Children().Append(list);

  // the reading's pick, checked without selecting it again
  selected_ = kNoPick;
  if (summary) {
    for (size_t i = 0; i < picks_.size(); ++i) {
      const urnet::DnsPick& pick = picks_[i].pick;
      const bool match = summary->Kind == urnet::DnsPickKindCustom
                             ? pick.Kind == urnet::DnsPickKindCustom
                             : !pick.PresetId.empty() && pick.PresetId == summary->PresetId;
      if (match) {
        selected_ = i;
        break;
      }
    }
  }
  if (selected_ != kNoPick) {
    updating_ = true;
    picks_[selected_].radio.IsChecked(true);
    updating_ = false;
  }
  RenderDetails();
}

void DnsEditorSheet::BuildPick(StackPanel const& parent, urnet::DnsPick const& pick) {
  const size_t index = picks_.size();
  const bool preset = pick.Kind == urnet::DnsPickKindPreset && pick.Preset.has_value();
  // the adblock provider's name, which a personal preset's line names
  const std::wstring provider = preset ? Widen(pick.Preset->ProviderName) : std::wstring{};
  const std::wstring country = CountryDisplayName(pick.CountryCode);

  StackPanel block;
  block.Spacing(4);

  // the pick: a preset's name, with no logo (O10), or the pick's own label;
  // then its line
  StackPanel text;
  text.Spacing(1);
  text.Children().Append(MakeText(
      preset ? hstring{DnsPresetName(pick.Preset->NameKey, pick.Preset->NameProvider)}
             : DnsKeyText(dnspresets::Known(pick.LabelKey, dnspresets::kPickLabelKeys), country),
      13, nullptr, true));
  const hstring copy = DnsKeyText(dnspresets::Known(pick.CopyKey, dnspresets::kPickCopyKeys),
                                  pick.Kind == urnet::DnsPickKindRegional ? country : provider);
  if (!copy.empty()) text.Children().Append(MakeText(copy, 12, MutedBrush(), true));
  // a preset whose resolvers are not post-quantum says so
  const hstring postQuantum =
      DnsKeyText(dnspresets::Known(pick.PostQuantumKey, dnspresets::kPostQuantumKeys));
  if (!postQuantum.empty()) text.Children().Append(MakeText(postQuantum, 12, MutedBrush(), true));
  RadioButton radio;
  radio.GroupName(L"urnwDnsPick");
  radio.Content(text);
  {
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    radio.Checked([weak, index](IInspectable const&, RoutedEventArgs const&) {
      auto self = weak.lock();
      if (!self || self->updating_) return;
      self->SelectPick(index);
    });
  }
  block.Children().Append(radio);

  // a preset's jurisdiction and privacy policy (O10), beside the radio rather
  // than inside it, so the link is not a control within the pick
  if (preset) {
    StackPanel facts;
    facts.Orientation(Orientation::Horizontal);
    facts.Spacing(12);
    facts.Margin(Thickness{8, 0, 0, 0});
    if (!pick.Preset->Jurisdiction.empty()) {
      auto jurisdiction = MakeText(
          hstring{Format("dns_preset_jurisdiction", Widen(pick.Preset->Jurisdiction))}, 11,
          FaintBrush());
      jurisdiction.VerticalAlignment(VerticalAlignment::Center);
      facts.Children().Append(jurisdiction);
    }
    if (auto privacy = MakeDnsLink(Loc("dns_preset_privacy_link"), H(pick.Preset->PrivacyUrl))) {
      privacy.FontSize(11);
      facts.Children().Append(privacy);
    }
    block.Children().Append(facts);
  }

  // under the pick, what the selected pick shows (RenderDetails)
  StackPanel details;
  details.Spacing(8);
  details.Margin(Thickness{8, 4, 0, 4});
  details.Visibility(Visibility::Collapsed);
  block.Children().Append(details);
  // under Custom, today's editor of servers, always offered (O1), built once
  if (pick.Kind == urnet::DnsPickKindCustom && !customPanel_) {
    customPanel_ = StackPanel();
    customPanel_.Spacing(12);
    customPanel_.Margin(Thickness{8, 4, 0, 4});
    customPanel_.Visibility(Visibility::Collapsed);
    BuildCustomSection(customPanel_);
    block.Children().Append(customPanel_);
  }

  picks_.push_back(PickUi{.pick = pick, .radio = radio, .details = details});
  parent.Children().Append(block);
}

void DnsEditorSheet::BuildFastDnsSection(StackPanel const& parent) {
  // fast dns on connect (the opt-in host-network fallback, off by default) + footer
  parent.Children().Append(SectionHeader(Loc(urnw::fast_dns_on_connect::kLabelKey)));
  Grid row = MakeStarAutoRow();
  auto label = MakeText(Loc(urnw::fast_dns_on_connect::kLabelKey), 13);
  label.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(label, 0);
  row.Children().Append(label);
  fallbackToggle_ = MakeBareToggle();
  {
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    // the switch from the sender: a handler holding it would own its own
    // switch (tests/handler_self_capture_test.go)
    fallbackToggle_.Toggled([weak](IInspectable const& sender, RoutedEventArgs const&) {
      auto self = weak.lock();
      if (!self || self->updating_) return;
      // through the sdk, which keeps the selection and every other field (E2)
      const bool on = sender.as<ToggleSwitch>().IsOn();
      self->SetDraft(DnsHelper("dnsResolverSettingsWithFallback", [&] {
        return urnet::dnsResolverSettingsWithFallback(self->draft_, on);
      }));
    });
  }
  Grid::SetColumn(fallbackToggle_, 1);
  row.Children().Append(fallbackToggle_);
  parent.Children().Append(row);
  parent.Children().Append(
      MakeText(Loc(urnw::fast_dns_on_connect::kDescriptionKey), 11, FaintBrush(), true));
  // with a preset picked, the lookups while connecting are URnetwork's, which
  // the preset does not filter (C7)
  fastDnsNote_ = MakeText({}, 11, FaintBrush(), true);
  fastDnsNote_.Visibility(Visibility::Collapsed);
  parent.Children().Append(fastDnsNote_);
}

void DnsEditorSheet::BuildCustomSection(StackPanel const& parent) {
  // a filtering server beside URnetwork's servers does not filter, because
  // the fastest answer wins (O1, F1 item 7)
  parent.Children().Append(MakeText(Loc("dns_custom_mix_note"), 12, MutedBrush(), true));
  BuildResolverSection(parent);
  BuildSuggestionSection(parent);
  // "https://" is the required URL scheme, not prose: the store carries it as a
  // non-translatable literal so this file has none.
  const hstring dohUrl = Loc("doh_url_placeholder");
  const hstring ipAddress = Loc("ip_address");
  BuildListSection(parent, Loc("remote_doh_urls"), dohUrl, true,
                   &urnet::DnsResolverSettings::RemoteDohUrlsIpv4,
                   &urnet::DnsResolverSettings::RemoteDohUrlsIpv6);
  BuildListSection(parent, Loc("local_doh_urls"), dohUrl, true,
                   &urnet::DnsResolverSettings::LocalDohUrlsIpv4,
                   &urnet::DnsResolverSettings::LocalDohUrlsIpv6);
  BuildListSection(parent, Loc("remote_dns_servers"), ipAddress, false,
                   &urnet::DnsResolverSettings::RemoteDnsIpv4,
                   &urnet::DnsResolverSettings::RemoteDnsIpv6);
  BuildListSection(parent, Loc("local_dns_servers"), ipAddress, false,
                   &urnet::DnsResolverSettings::LocalDnsIpv4,
                   &urnet::DnsResolverSettings::LocalDnsIpv6);
}

void DnsEditorSheet::BuildResolverSection(StackPanel const& parent) {
  parent.Children().Append(SectionHeader(Loc("resolvers")));
  std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
  auto makeToggleRow = [&](hstring const& title, hstring const& detail, ToggleSwitch& toggle,
                           FlagMember flag) {
    Grid row = MakeStarAutoRow();
    StackPanel label;
    label.Orientation(Orientation::Horizontal);
    label.Spacing(8);
    label.VerticalAlignment(VerticalAlignment::Center);
    label.Children().Append(MakeText(title, 13));
    label.Children().Append(MakeText(detail, 12, MutedBrush()));
    Grid::SetColumn(label, 0);
    row.Children().Append(label);
    toggle = MakeBareToggle();
    // the switch from the sender: a handler holding it would own its own
    // switch (tests/handler_self_capture_test.go)
    toggle.Toggled([weak, flag](IInspectable const& sender, RoutedEventArgs const&) {
      auto self = weak.lock();
      if (!self || self->updating_ || !self->draft_) return;
      // the draft is custom settings here (dnsResolverSettingsAsCustom), so
      // the switches are the user's own
      (*self->draft_).*flag = sender.as<ToggleSwitch>().IsOn();
      self->OnDraftChanged();
    });
    Grid::SetColumn(toggle, 1);
    row.Children().Append(toggle);
    parent.Children().Append(row);
  };
  const hstring doh = Loc("dns_over_https");
  const hstring udns = Loc("unencrypted_dns");
  const hstring remote = Loc("remote_lowercase");
  const hstring local = Loc("local_lowercase");
  makeToggleRow(doh, remote, remoteDohToggle_, &urnet::DnsResolverSettings::EnableRemoteDoh);
  makeToggleRow(doh, local, localDohToggle_, &urnet::DnsResolverSettings::EnableLocalDoh);
  makeToggleRow(udns, remote, remoteDnsToggle_, &urnet::DnsResolverSettings::EnableRemoteDns);
  makeToggleRow(udns, local, localDnsToggle_, &urnet::DnsResolverSettings::EnableLocalDns);
}

void DnsEditorSheet::BuildSuggestionSection(StackPanel const& parent) {
  // RegionalDnsServerList is a `*List` alias, so it carries the same
  // null-unwrap hazard as every other list getter — and this one would throw
  // while BUILDING A SHEET, on the UI thread, out of a click handler. See
  // ReadSdkList (Common/Sdk.h). The risk is lower here than for the live feeds
  // because the source is an embedded static table rather than a slice that
  // starts nil, but "unlikely to be nil" is not a guarantee the C ABI makes,
  // and this site is exactly the one an audit of SdkHost.cpp alone missed.
  static std::atomic<bool> logged{false};
  auto servers = urnw::ReadSdkList(logged, "getRegionalDnsServers",
                                   [] { return urnet::getRegionalDnsServers(); });
  if (!servers || servers->empty()) return;

  // suggestions for the connected country first, then by code, then name
  std::vector<urnet::RegionalDnsServer> sorted = *servers;
  std::sort(sorted.begin(), sorted.end(),
            [this](const urnet::RegionalDnsServer& a, const urnet::RegionalDnsServer& b) {
              const bool aMatch = !countryCode_.empty() && ToLower(a.CountryCode) == countryCode_;
              const bool bMatch = !countryCode_.empty() && ToLower(b.CountryCode) == countryCode_;
              if (aMatch != bMatch) return aMatch;
              if (a.CountryCode != b.CountryCode) return a.CountryCode < b.CountryCode;
              return a.Name < b.Name;
            });

  parent.Children().Append(SectionHeader(Loc("suggested_remote_dns_servers")));
  std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
  for (const auto& server : sorted) {
    Grid row = MakeStarAutoRow();

    StackPanel label;
    label.Orientation(Orientation::Horizontal);
    label.Spacing(8);
    label.VerticalAlignment(VerticalAlignment::Center);
    if (!countryCode_.empty() && ToLower(server.CountryCode) == countryCode_) {
      // suggested for the connected country, marked with its color
      label.Children().Append(MakeDot(ColorFromHex(urnet::getColorHex(countryCode_)), 10));
    }
    StackPanel text;
    text.Spacing(4);
    StackPanel titleRow;
    titleRow.Orientation(Orientation::Horizontal);
    titleRow.Spacing(8);
    titleRow.Children().Append(MakeText(H(server.Name), 13));
    auto code = MakeText(H(ToUpper(server.CountryCode)), 10, FaintBrush());
    code.VerticalAlignment(VerticalAlignment::Center);
    titleRow.Children().Append(code);
    text.Children().Append(titleRow);
    auto ip = MakeText(H(server.Ipv4), 12, MutedBrush());
    ip.FontFamily(FontFamily(L"Consolas"));
    text.Children().Append(ip);
    label.Children().Append(text);
    Grid::SetColumn(label, 0);
    row.Children().Append(label);

    SuggestionUi suggestion;
    suggestion.server = server;
    suggestion.toggle = MakeBareToggle();
    {
      std::string ipv4 = server.Ipv4;
      // the switch from the sender, as above
      suggestion.toggle.Toggled([weak, ipv4](IInspectable const& sender, RoutedEventArgs const&) {
        auto self = weak.lock();
        if (!self || self->updating_ || !self->draft_) return;
        auto& values = self->DraftList(&urnet::DnsResolverSettings::RemoteDnsIpv4);
        if (sender.as<ToggleSwitch>().IsOn()) {
          // on adds the server to the remote dns list and enables remote dns
          if (std::find(values.begin(), values.end(), ipv4) == values.end()) {
            values.push_back(ipv4);
          }
          self->draft_->EnableRemoteDns = true;
        } else {
          values.erase(std::remove(values.begin(), values.end(), ipv4), values.end());
        }
        self->SyncFromDraft();
      });
    }
    Grid::SetColumn(suggestion.toggle, 1);
    row.Children().Append(suggestion.toggle);
    suggestions_.push_back(suggestion);
    parent.Children().Append(row);
  }
  parent.Children().Append(
      MakeText(Loc("suggested_remote_dns_servers_description"), 11, FaintBrush(), true));
}

void DnsEditorSheet::BuildListSection(StackPanel const& parent, hstring const& title,
                                      hstring const& placeholder, bool doh, ListMember ipv4,
                                      ListMember ipv6) {
  parent.Children().Append(SectionHeader(title));
  AddSublist(parent, Loc("ipv4"), placeholder, doh, ipv4);
  AddSublist(parent, Loc("ipv6"), placeholder, doh, ipv6);
}

size_t DnsEditorSheet::AddSublist(StackPanel const& parent, hstring const& label,
                                  hstring const& placeholder, bool doh, ListMember member) {
  auto list = std::make_unique<ListUi>();
  list->member = member;
  list->doh = doh;

  StackPanel host;
  host.Spacing(8);
  host.Children().Append(MakeText(label, 11, FaintBrush()));

  list->rows = StackPanel();
  list->rows.Spacing(4);
  host.Children().Append(list->rows);

  Grid addRow = MakeStarAutoRow();
  addRow.ColumnSpacing(8);
  list->input = TextBox();
  list->input.PlaceholderText(placeholder);
  list->input.FontSize(14);
  Grid::SetColumn(list->input, 0);
  addRow.Children().Append(list->input);
  list->add = Button();
  list->add.Content(LocBox("add"));
  list->add.IsEnabled(false);
  Grid::SetColumn(list->add, 1);
  addRow.Children().Append(list->add);
  host.Children().Append(addRow);

  lists_.push_back(std::move(list));
  // the ListUi lives behind a unique_ptr, so its address stays stable while
  // this sheet (which owns lists_) is alive; guard with the weak sheet ref
  ListUi* ui = lists_.back().get();
  std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
  ui->input.TextChanged([weak, ui](IInspectable const&, TextChangedEventArgs const&) {
    if (auto self = weak.lock()) self->UpdateAddEnabled(*ui);
  });
  ui->input.KeyDown([weak, ui](IInspectable const&,
                               winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& e) {
    if (e.Key() != winrt::Windows::System::VirtualKey::Enter) return;
    if (auto self = weak.lock()) self->AddValue(*ui);
  });
  ui->add.Click([weak, ui](IInspectable const&, RoutedEventArgs const&) {
    if (auto self = weak.lock()) self->AddValue(*ui);
  });

  parent.Children().Append(host);
  return lists_.size() - 1;
}

void DnsEditorSheet::BuildPersonalIdField(StackPanel const& parent,
                                          urnet::DnsPreset const& preset) {
  const std::wstring provider = Widen(preset.ProviderName);
  parent.Children().Append(MakeText(Loc("dns_personal_id_label"), 12, MutedBrush()));
  personalIdBox_ = TextBox();
  personalIdBox_.FontSize(14);
  // the provider's own example as the placeholder (D3)
  personalIdBox_.PlaceholderText(H(preset.PersonalIdExample));
  // the id the draft holds for this preset, to edit, as the sdk gives it for
  // this field; the screen shows it nowhere else (decision 21, D5)
  const std::string personalId = DnsPersonalIdForEdit(draft_, preset.PresetId);
  if (!personalId.empty()) personalIdBox_.Text(H(personalId));
  {
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    personalIdBox_.TextChanged([weak](IInspectable const&, TextChangedEventArgs const&) {
      if (auto self = weak.lock()) self->OnPersonalIdChanged();
    });
  }
  parent.Children().Append(personalIdBox_);
  personalIdError_ = MakeText({}, 12, DangerBrush(), true);
  personalIdError_.Visibility(Visibility::Collapsed);
  parent.Children().Append(personalIdError_);
  // where the provider shows the id, and its dashboard
  const hstring where = DnsKeyText(
      dnspresets::Known(preset.PersonalIdWhereKey, dnspresets::kPersonalIdWhereKeys), provider);
  if (!where.empty()) parent.Children().Append(MakeText(where, 11, FaintBrush(), true));
  if (auto dashboard = MakeDnsLink(hstring{Format("dns_personal_id_dashboard_link", provider)},
                                   H(preset.PersonalIdHelpUrl))) {
    parent.Children().Append(dashboard);
  }
  // the free plan's limit, the block response that still reads as a block, and
  // why no IP address is linked (D2, D3, C10)
  const hstring quota =
      DnsKeyText(dnspresets::Known(preset.QuotaNoteKey, dnspresets::kQuotaNoteKeys), provider);
  if (!quota.empty()) parent.Children().Append(MakeText(quota, 11, FaintBrush(), true));
  parent.Children().Append(MakeText(
      hstring{Format("dns_personal_id_block_response", provider)}, 11, FaintBrush(), true));
  parent.Children().Append(MakeText(Loc("dns_personal_id_linked_ip_note"), 11, FaintBrush(), true));
  // and the ur.io help on personal ids, as android and apple link it
  if (auto help = MakeDnsLink(Loc("learn_more"), hstring{dnspresets::kPersonalIdsHelpUrl})) {
    parent.Children().Append(help);
  }
}

void DnsEditorSheet::SelectPick(size_t index) {
  if (index >= picks_.size()) return;
  selected_ = index;
  const urnet::DnsPick& pick = picks_[index].pick;
  std::optional<urnet::DnsResolverSettings> next;
  if (pick.Kind == urnet::DnsPickKindCustom) {
    // Custom starts from the lists in force for the draft's selection, its
    // selection cleared and every other field kept
    next = DnsHelper("dnsResolverSettingsAsCustom",
                     [this] { return urnet::dnsResolverSettingsAsCustom(draft_); });
    pickPending_ = !next;
  } else if (pick.Preset && pick.Preset->PersonalIdRequired) {
    // The draft takes a Use my account pick once its id validates
    // (OnPersonalIdChanged). A draft already on this preset keeps its id, and
    // the id in force for it, as the sdk gives it for its field, is taken back.
    const bool held = draft_ && draft_->PresetId == pick.PresetId;
    const std::string saved = held ? std::string() : DnsPersonalIdForEdit(opened_, pick.PresetId);
    if (!saved.empty()) {
      next = DnsHelper("dnsResolverSettingsWithPreset", [&] {
        return urnet::dnsResolverSettingsWithPreset(draft_, pick.PresetId, saved);
      });
    }
    pickPending_ = !held && !next;
  } else {
    // URnetwork (default), a one-tap preset or the regional pick
    next = DnsHelper("dnsResolverSettingsWithPreset", [&] {
      return urnet::dnsResolverSettingsWithPreset(draft_, pick.PresetId, std::string());
    });
    pickPending_ = !next;
  }
  if (next) draft_ = std::move(next);
  RenderDetails();
  SyncFromDraft();
}

void DnsEditorSheet::CheckPick(size_t index) {
  if (index >= picks_.size()) return;
  // the radio's Checked selects the pick (BuildPick); a checked one already is
  picks_[index].radio.IsChecked(true);
}

void DnsEditorSheet::OnPersonalIdChanged() {
  if (!personalIdBox_ || selected_ >= picks_.size()) return;
  const urnet::DnsPick& pick = picks_[selected_].pick;
  if (!pick.Preset || !pick.Preset->PersonalIdRequired) return;
  const urnet::DnsPreset& preset = *pick.Preset;
  const std::string input = winrt::to_string(personalIdBox_.Text());
  // The sdk reads what was typed or pasted: the bare id, the dashboard's DoH
  // url or its Private DNS hostname, and stores the id alone (D3, D4).
  const std::string errorId = urnet::validateDnsPresetPersonalId(pick.PresetId, input);
  std::optional<urnet::DnsResolverSettings> next;
  if (errorId.empty()) {
    const std::string id = urnet::normalizeDnsPresetPersonalId(pick.PresetId, input);
    next = DnsHelper("dnsResolverSettingsWithPreset", [&] {
      return urnet::dnsResolverSettingsWithPreset(draft_, pick.PresetId, id);
    });
  }
  const bool taken = next.has_value();
  pickPending_ = !taken;
  if (taken) draft_ = std::move(next);
  // what is wrong with an id once there is one: the sdk's error, and the
  // provider's format for an id not in it (D4)
  std::wstring message;
  if (!taken && !TrimWhitespace(input).empty()) {
    message = std::wstring{
        DnsKeyText(dnspresets::PersonalIdErrorKey(errorId.empty() ? kSdkErrorIdInternal : errorId))};
    if (errorId == urnet::DnsPresetErrorPersonalIdInvalid) {
      const hstring format = DnsKeyText(
          dnspresets::Known(preset.PersonalIdFormatKey, dnspresets::kPersonalIdFormatKeys),
          Widen(preset.ProviderName), Widen(preset.PersonalIdExample));
      if (!format.empty()) message += L" " + std::wstring{format};
    }
  }
  kit::SetTextOrCollapse(personalIdError_, hstring{message});
  RenderStatus();
  OnDraftChanged();
}

void DnsEditorSheet::RenderDetails() {
  personalIdBox_ = nullptr;
  personalIdError_ = nullptr;
  statusPanel_ = nullptr;
  blockedCountText_ = nullptr;
  for (auto& ui : picks_) {
    ui.details.Children().Clear();
    ui.details.Visibility(Visibility::Collapsed);
  }
  const bool custom =
      selected_ < picks_.size() && picks_[selected_].pick.Kind == urnet::DnsPickKindCustom;
  if (customPanel_) customPanel_.Visibility(custom ? Visibility::Visible : Visibility::Collapsed);
  if (selected_ >= picks_.size()) return;
  PickUi& ui = picks_[selected_];
  if (ui.pick.Kind != urnet::DnsPickKindPreset || !ui.pick.Preset) return;
  const urnet::DnsPreset& preset = *ui.pick.Preset;
  const std::wstring provider = Widen(preset.ProviderName);
  // what the provider receives, on the screen where the pick is made (H2)
  ui.details.Children().Append(
      MakeText(hstring{Format("dns_preset_disclosure", provider)}, 12, MutedBrush(), true));
  StackPanel links;
  links.Orientation(Orientation::Horizontal);
  links.Spacing(16);
  if (auto privacy = MakeDnsLink(Loc("dns_preset_privacy_link"), H(preset.PrivacyUrl))) {
    links.Children().Append(privacy);
  }
  if (auto help = MakeDnsLink(Loc("dns_preset_help_link"), H(preset.HelpUrl))) {
    links.Children().Append(help);
  }
  if (links.Children().Size() > 0) ui.details.Children().Append(links);
  if (preset.PersonalIdRequired) BuildPersonalIdField(ui.details, preset);
  statusPanel_ = StackPanel();
  statusPanel_.Spacing(8);
  ui.details.Children().Append(statusPanel_);
  ui.details.Visibility(Visibility::Visible);
  RenderStatus();
}

void DnsEditorSheet::RenderStatus() {
  if (!statusPanel_) return;
  statusPanel_.Children().Clear();
  blockedCountText_ = nullptr;
  // the status is the selection in force's, so it shows under that pick only
  if (!DraftIsApplied()) return;
  static std::atomic<bool> logged{false};
  const auto summary = urnw::ReadSdkList(logged, "describeDnsResolverStatus", [this] {
    return urnet::describeDnsResolverStatus(opened_, status_);
  });
  if (!summary) return;
  // the status line and the blocked count name the preset; the verification
  // and its link name the adblock provider
  const std::wstring presetName = DnsPresetName(summary->NameKey, summary->NameProvider);
  const std::wstring provider = Widen(summary->ProviderName);
  const Brush amber = colors::MakeBrush(colors::kUrAmber);
  // the status line (C8), amber while the preset is not answering, and the
  // line under it
  const hstring status =
      DnsKeyText(dnspresets::Known(summary->StatusKey, dnspresets::kStatusKeys), presetName);
  if (!status.empty()) {
    statusPanel_.Children().Append(
        MakeText(status, 13, summary->ShowUseDefault ? amber : Brush{nullptr}, true));
  }
  const hstring detail =
      DnsKeyText(dnspresets::Known(summary->StatusDetailKey, dnspresets::kStatusDetailKeys));
  if (!detail.empty()) statusPanel_.Children().Append(MakeText(detail, 12, MutedBrush(), true));
  // its actions: URnetwork's DNS in one tap, or another location
  if (summary->ShowUseDefault || summary->ShowChangeLocation) {
    StackPanel actions;
    actions.Orientation(Orientation::Horizontal);
    actions.Spacing(8);
    std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
    if (summary->ShowUseDefault) {
      Button useDefault;
      useDefault.Content(LocBox("dns_status_use_default"));
      useDefault.Click([weak](IInspectable const&, RoutedEventArgs const&) {
        if (auto self = weak.lock()) self->SaveDefaultAndClose();
      });
      actions.Children().Append(useDefault);
    }
    if (summary->ShowChangeLocation) {
      Button changeLocation;
      changeLocation.Content(LocBox("dns_status_change_location"));
      changeLocation.Click([weak](IInspectable const&, RoutedEventArgs const&) {
        auto self = weak.lock();
        if (!self) return;
        // the page opens the location chooser once the editor has closed
        self->changeLocationChosen_ = true;
        self->dialog_.Hide();
      });
      actions.Children().Append(changeLocation);
    }
    statusPanel_.Children().Append(actions);
  }
  // the verification (C6), with the provider's dashboard for a profile it
  // cannot confirm
  const hstring verification = DnsKeyText(
      dnspresets::Known(summary->VerificationKey, dnspresets::kVerificationKeys), provider);
  if (!verification.empty()) {
    statusPanel_.Children().Append(MakeText(verification, 12, amber, true));
  }
  if (auto dashboard = MakeDnsLink(
          DnsKeyText(dnspresets::Known(summary->VerificationLinkKey,
                                       dnspresets::kVerificationLinkKeys),
                     provider),
          H(summary->VerificationUrl))) {
    statusPanel_.Children().Append(dashboard);
  }
  // this connection's lookups the preset blocked, a floor (I3, B9)
  if (summary->ShowBlockedCount) {
    blockedCountPresetName_ = presetName;
    const int64_t count = blockedCount_.value_or(summary->BlockedCount);
    blockedCountText_ = MakeText(
        hstring{PluralFormat("dns_blocked_count", count, count, blockedCountPresetName_)}, 13,
        nullptr, true);
    statusPanel_.Children().Append(blockedCountText_);
    statusPanel_.Children().Append(
        MakeText(Loc("dns_blocked_count_floor_note"), 11, FaintBrush(), true));
  }
}

void DnsEditorSheet::RenderFastDnsNote() {
  if (!fastDnsNote_) return;
  // with a preset picked, the lookups while connecting are URnetwork's (C7)
  hstring note;
  if (selected_ < picks_.size()) {
    const urnet::DnsPick& pick = picks_[selected_].pick;
    if (pick.Kind == urnet::DnsPickKindPreset && pick.Preset) {
      note = hstring{Format("dns_preset_fast_dns_note",
                            DnsPresetName(pick.Preset->NameKey, pick.Preset->NameProvider))};
    }
  }
  kit::SetTextOrCollapse(fastDnsNote_, note);
}

void DnsEditorSheet::SetStatus(std::optional<urnet::DnsResolverStatus> status) {
  status_ = std::move(status);
  // The status's count is as new as the status: a reconnect's zero replaces a
  // count read before it. With no status (no session) none is kept, and the
  // summary's own shows.
  blockedCount_ = status_ ? std::optional<int64_t>{status_->BlockedCount} : std::nullopt;
  RenderStatus();
}

void DnsEditorSheet::SetBlockedCount(int64_t count) {
  blockedCount_ = count;
  if (blockedCountText_) {
    blockedCountText_.Text(
        hstring{PluralFormat("dns_blocked_count", count, count, blockedCountPresetName_)});
  }
}

void DnsEditorSheet::BuildLookupsSection(StackPanel const& parent) {
  lookupsTitle_ = SectionHeader(Loc("dns_lookups_title"));
  parent.Children().Append(lookupsTitle_);
  // the lookups stay on this device, in memory, for the routing activity's
  // few minutes
  parent.Children().Append(MakeText(Loc("dns_lookups_note"), 12, MutedBrush(), true));
  lookupsEmpty_ = MakeText(Loc("dns_lookups_empty"), 12, FaintBrush(), true);
  parent.Children().Append(lookupsEmpty_);
  lookupsList_ = StackPanel();
  lookupsList_.Spacing(4);
  parent.Children().Append(lookupsList_);
}

void DnsEditorSheet::SetLookups(std::vector<DnsLookupItem> const& lookups,
                                int64_t pendingCount) {
  if (!lookupsList_) return;
  // each listed lookup's row, built when the lookup arrives and kept while it
  // is listed, and wanted once: a row wanted twice is one the reconcile below
  // cannot place
  std::unordered_map<std::string, StackPanel> rows;
  std::vector<UIElement> want;
  rows.reserve(lookups.size());
  want.reserve(lookups.size());
  for (auto const& lookup : lookups) {
    if (rows.count(lookup.id) != 0) continue;
    auto kept = lookupRows_.find(lookup.id);
    StackPanel row = kept != lookupRows_.end() ? kept->second : BuildLookupRow(lookup);
    rows.emplace(lookup.id, row);
    want.push_back(row);
  }
  // new lookups go in at the top and the rest keep their rows, so a push
  // rebuilds nothing on screen (AppRuleRows.h)
  apprules::Reconcile(lookupsList_.Children(), want, [](UIElement const& a, UIElement const& b) {
    return winrt::get_abi(a) == winrt::get_abi(b);
  });
  lookupRows_ = std::move(rows);
  lookupsEmpty_.Visibility(want.empty() ? Visibility::Visible : Visibility::Collapsed);
  lookupsPendingCount_ = pendingCount;
  UpdateLookupsChip();
}

std::optional<double> DnsEditorSheet::LookupsTop() const {
  try {
    const auto point =
        lookupsTitle_.TransformToVisual(scroll_.Content().as<UIElement>())
            .TransformPoint(winrt::Windows::Foundation::Point{0, 0});
    return static_cast<double>(point.Y);
  } catch (...) {
    return std::nullopt;  // not in the tree
  }
}

void DnsEditorSheet::OnScrollViewChanged(bool settled) {
  // the chip's scroll ends where the view comes to rest: at the title, or short
  // of it when the user took the scroll over
  if (settled) scrollingToLookups_ = false;
  UpdateLookupsAtTop();
}

void DnsEditorSheet::UpdateLookupsAtTop() {
  // the chip's tap reported the top its scroll has yet to reach
  if (scrollingToLookups_) return;
  const auto top = LookupsTop();
  if (!top) return;
  const bool atTop = SectionAtTop(*top, lookupsTitle_.ActualHeight(), scroll_.VerticalOffset());
  if (atTop == lookupsAtTop_) return;
  lookupsAtTop_ = atTop;
  // the SDK VC holds the list still away from its top, collecting the newer
  // lookups into the pending count, and shows them all at the top. A push
  // follows when either changed.
  sdk_.SetDnsLookupsAtTop(atTop);
  UpdateLookupsChip();
}

void DnsEditorSheet::UpdateLookupsChip() {
  SetNewItemsChip(lookupsChip_, lookupsChipText_, lookupsAtTop_ ? 0 : lookupsPendingCount_);
}

void DnsEditorSheet::ScrollToLookups() {
  const auto top = LookupsTop();
  if (!top) return;
  // chip tap: report we're back at the top (the VC shows every lookup and
  // resets the pending count), then scroll until the title is at the top of the
  // visible area
  lookupsAtTop_ = true;
  sdk_.SetDnsLookupsAtTop(true);
  UpdateLookupsChip();
  scrollingToLookups_ = true;
  if (!scroll_.ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>{*top}, nullptr)) {
    scrollingToLookups_ = false;  // nothing to scroll
  }
}

StackPanel DnsEditorSheet::BuildLookupRow(DnsLookupItem const& lookup) const {
  StackPanel row;
  row.Spacing(4);
  row.Padding(Thickness{0, 4, 0, 4});

  // the name on one line, its type as the routing activity's pill, and the
  // local time of its result
  Grid head;
  ColumnDefinition nameColumn, typeColumn, timeColumn;
  nameColumn.Width(GridLength{1, GridUnitType::Star});
  typeColumn.Width(GridLength{0, GridUnitType::Auto});
  timeColumn.Width(GridLength{0, GridUnitType::Auto});
  head.ColumnDefinitions().Append(nameColumn);
  head.ColumnDefinitions().Append(typeColumn);
  head.ColumnDefinitions().Append(timeColumn);
  head.ColumnSpacing(8);
  const hstring name = H(lookup.name);
  auto nameText = MakeText(name, 13);
  nameText.TextTrimming(TextTrimming::CharacterEllipsis);
  nameText.VerticalAlignment(VerticalAlignment::Center);
  ToolTipService::SetToolTip(nameText, winrt::box_value(name));
  Grid::SetColumn(nameText, 0);
  head.Children().Append(nameText);
  if (!lookup.type.empty()) {
    auto typeChip = MakeChip(H(lookup.type), colors::kTextMuted, false);
    Grid::SetColumn(typeChip, 1);
    head.Children().Append(typeChip);
  }
  auto timeText = MakeText(H(FormatLocalTime(lookup.timeMillis)), 11, FaintBrush());
  timeText.FontFamily(FontFamily(L"Consolas"));
  timeText.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(timeText, 2);
  head.Children().Append(timeText);
  row.Children().Append(head);

  // the result: the sdk's word for it, else what the answer carried, its
  // addresses or its response code
  hstring result =
      DnsKeyText(dnspresets::Known(lookup.resultKey, dnspresets::kLookupResultKeys));
  if (result.empty()) {
    std::string carried;
    for (auto const& addr : lookup.addrs) {
      if (!carried.empty()) carried += ", ";
      carried += addr;
    }
    result = H(carried.empty() ? lookup.rcode : carried);
  }
  if (!result.empty()) {
    // a block in the routing activity's blocked color (the coral as text), a
    // failure muted
    Brush brush{nullptr};
    if (lookup.result == urnet::DnsLookupResultBlocked) {
      brush = colors::MakeBrush(colors::kErrorText);
    } else if (lookup.result == urnet::DnsLookupResultFailed) {
      brush = MutedBrush();
    }
    row.Children().Append(MakeText(result, 12, brush, true));
  }

  // who answered, a cached or stale answer, how long it took, and the DoH
  // server that answered now
  std::wstring meta = LookupSourceLabel(lookup);
  auto add = [&meta](std::wstring_view part) {
    if (part.empty()) return;
    if (!meta.empty()) meta += L" · ";
    meta += part;
  };
  if (lookup.cached) add(Localized("dns_lookup_cached"));
  if (lookup.stale) add(Localized("dns_lookup_stale"));
  add(DnsKeyText("dns_lookup_latency", lookup.latencyMillis));
  add(Widen(lookup.server));
  if (!meta.empty()) row.Children().Append(MakeText(hstring{meta}, 11, MutedBrush(), true));
  return row;
}

std::wstring DnsEditorSheet::LookupSourceLabel(DnsLookupItem const& lookup) const {
  // a preset by its name, with its adblock provider's
  if (*dnspresets::Known(lookup.sourceKey, dnspresets::kNameKeys) != '\0') {
    return DnsPresetName(lookup.sourceKey, lookup.sourceNameProvider);
  }
  // URnetwork's default, Custom, or a regional pick with its country's name,
  // as the pick's label
  if (const char* label = dnspresets::Known(lookup.sourceKey, dnspresets::kPickLabelKeys);
      *label != '\0') {
    return std::wstring{DnsKeyText(label, CountryDisplayName(lookup.sourceCountryCode))};
  }
  // the backup, Fast DNS on connect, the ad blocker or the device itself
  return std::wstring{
      DnsKeyText(dnspresets::Known(lookup.sourceKey, dnspresets::kLookupSourceKeys))};
}

void DnsEditorSheet::RenderListRows(ListUi& list) {
  list.rows.Children().Clear();
  if (!draft_) return;
  const auto& listed = (*draft_).*(list.member);
  if (!listed) return;
  std::weak_ptr<DnsEditorSheet> weak = weak_from_this();
  for (const auto& value : *listed) {
    Grid row = MakeStarAutoRow();
    row.ColumnSpacing(8);
    auto text = MakeText(H(value), 13);
    text.FontFamily(FontFamily(L"Consolas"));
    text.VerticalAlignment(VerticalAlignment::Center);
    text.TextTrimming(TextTrimming::CharacterEllipsis);
    // a DoH server whose resolver is not post-quantum shows its label under
    // the url
    const hstring postQuantum = list.doh ? DnsResolverPostQuantumText(value) : hstring{};
    if (postQuantum.empty()) {
      Grid::SetColumn(text, 0);
      row.Children().Append(text);
    } else {
      StackPanel cell;
      cell.Spacing(1);
      cell.VerticalAlignment(VerticalAlignment::Center);
      cell.Children().Append(text);
      cell.Children().Append(MakeText(postQuantum, 11, MutedBrush(), true));
      Grid::SetColumn(cell, 0);
      row.Children().Append(cell);
    }
    Button remove = MakeSubtleButton(L"✕");
    Automation::AutomationProperties::SetName(remove, Loc("remove"));
    remove.FontSize(11);
    remove.Padding(Thickness{8, 4, 8, 4});
    ListUi* ui = &list;
    std::string removed = value;
    remove.Click([weak, ui, removed](IInspectable const&, RoutedEventArgs const&) {
      auto self = weak.lock();
      if (!self || !self->draft_) return;
      auto& values = self->DraftList(ui->member);
      values.erase(std::remove(values.begin(), values.end(), removed), values.end());
      self->SyncFromDraft();
    });
    Grid::SetColumn(remove, 1);
    row.Children().Append(remove);
    list.rows.Children().Append(row);
  }
}

void DnsEditorSheet::UpdateAddEnabled(ListUi& list) {
  const std::string value = TrimWhitespace(winrt::to_string(list.input.Text()));
  bool duplicate = false;
  if (draft_) {
    const auto& values = (*draft_).*(list.member);
    duplicate = values && std::find(values->begin(), values->end(), value) != values->end();
  }
  const bool valid = list.doh ? IsValidDohUrl(value) : IsIpAddressValue(value);
  list.add.IsEnabled(draft_.has_value() && valid && !duplicate);
}

void DnsEditorSheet::AddValue(ListUi& list) {
  if (!draft_) return;
  const std::string value = TrimWhitespace(winrt::to_string(list.input.Text()));
  if (!(list.doh ? IsValidDohUrl(value) : IsIpAddressValue(value))) return;
  auto& values = DraftList(list.member);
  if (std::find(values.begin(), values.end(), value) != values.end()) return;
  values.push_back(value);
  list.input.Text(L"");
  SyncFromDraft();
}

void DnsEditorSheet::SetDraft(std::optional<urnet::DnsResolverSettings> draft) {
  // a nullopt from a helper is a failed sdk call, not settings: keep the draft
  if (draft) draft_ = std::move(draft);
  SyncFromDraft();
}

void DnsEditorSheet::SyncFromDraft() {
  // programmatic control updates must not re-enter the Toggled handlers
  updating_ = true;
  if (draft_) {
    if (remoteDohToggle_) remoteDohToggle_.IsOn(draft_->EnableRemoteDoh);
    if (localDohToggle_) localDohToggle_.IsOn(draft_->EnableLocalDoh);
    if (remoteDnsToggle_) remoteDnsToggle_.IsOn(draft_->EnableRemoteDns);
    if (localDnsToggle_) localDnsToggle_.IsOn(draft_->EnableLocalDns);
    const auto& remoteDns = draft_->RemoteDnsIpv4;
    for (auto& suggestion : suggestions_) {
      suggestion.toggle.IsOn(remoteDns && std::find(remoteDns->begin(), remoteDns->end(),
                                                    suggestion.server.Ipv4) != remoteDns->end());
    }
  }
  if (fallbackToggle_) fallbackToggle_.IsOn(urnw::fast_dns_on_connect::FromSettings(draft_));
  for (auto& list : lists_) {
    RenderListRows(*list);
    UpdateAddEnabled(*list);
  }
  updating_ = false;
  OnDraftChanged();
}

void DnsEditorSheet::OnDraftChanged() {
  // Update stays off while the draft names no resolver, no toggle on with a
  // server in its list: it would answer no lookup, connected with nothing
  // loading, and the sdk would apply URnetwork's default in its place
  // (dnsResolverSettingsHasResolver; a selection always names one)
  dialog_.IsPrimaryButtonEnabled(editorapply::DnsReadingKnown(opened_) && !pickPending_ &&
                                 !DnsDraftSame(draft_, original_) &&
                                 urnet::dnsResolverSettingsHasResolver(draft_));
  RenderFastDnsNote();
}

void DnsEditorSheet::SaveDefaultAndClose() {
  if (!opened_) return;
  // over the reading in force, whose Fast DNS on connect and mask stay; the
  // draft's unsaved edits are dropped with the editor
  const auto settings = DnsHelper("dnsResolverSettingsWithPreset", [this] {
    return urnet::dnsResolverSettingsWithPreset(opened_, urnet::DnsPresetIdDefault,
                                                std::string());
  });
  if (!settings) return;
  sdk_.ApplyDnsSettings(opened_, *settings);
  dialog_.Hide();
}

bool DnsEditorSheet::DraftIsApplied() const {
  return !pickPending_ && draft_ && opened_ && draft_->PresetId == opened_->PresetId &&
         draft_->PresetPersonalId == opened_->PresetPersonalId;
}

urnet::StringList& DnsEditorSheet::DraftList(ListMember member) {
  auto& list = (*draft_).*member;
  if (!list) list = urnet::StringList{};
  return *list;
}

std::wstring DnsEditorSheet::CountryDisplayName(std::string const& countryCode) const {
  const std::string code = ToLower(countryCode);
  if (!code.empty() && code == countryCode_ && !countryName_.empty()) return Widen(countryName_);
  if (!code.empty()) return Widen(ToUpper(code));
  return Localized("this_region");
}

// ---- TransportSettingsSheet ------------------------------------------------

namespace {

// The transport surface's not-yet-in-store strings: the same id family and
// mechanism as TransportBar.cpp (see the note there); the store wins the moment
// a key lands. Extract with: grep -ohE '"transport_[a-z0-9_]+"' app/src/App/*.cpp
hstring TransportText(std::string_view key, const wchar_t* english) {
  return pages::Adv(key, english);
}

}  // namespace

std::shared_ptr<TransportSettingsSheet> TransportSettingsSheet::Create(
    XamlRoot const& root, SdkHost& sdk, TransportSettingsKind kind,
    std::optional<urnet::TransportSettings> const& current) {
  auto sheet = std::shared_ptr<TransportSettingsSheet>(new TransportSettingsSheet(sdk, kind));
  // The SDK default policy for the kind: what the editor opens on when nothing
  // is known, and the "Restore default transports" target. Struct-shaped, but
  // routed through the guard like every other read that happens while BUILDING
  // A SHEET on the UI thread out of a click handler.
  static std::atomic<bool> loggedDefaults{false};
  sheet->defaults_ = urnw::ReadSdkList(loggedDefaults, "defaultTransportSettings", [&] {
    return kind == TransportSettingsKind::Provider ? urnet::defaultProviderTransportSettings()
                                                   : urnet::defaultTransportSettings();
  });
  if (!sheet->defaults_) {
    // a bare Auto policy: the SDK normalizes it to the full default on every
    // helper call, so this is the default by another name
    urnet::TransportSettings bare;
    bare.mode = urnet::TransportModeAuto;
    sheet->defaults_ = bare;
  }
  sheet->opened_ = current;
  sheet->original_ = current ? current : sheet->defaults_;
  sheet->draft_ = sheet->original_;
  sheet->status_ = sdk.CurrentTransportStatus(kind);
  // The selectable modes in the SDK's preference order (h3, h1, dns, dnspump).
  // Every transport list in the app shows them in this order and never a
  // hardcoded one; a StringList getter, so it carries the *List null-unwrap
  // hazard the guard exists for.
  static std::atomic<bool> loggedModes{false};
  if (auto modes = urnw::ReadSdkList(loggedModes, "selectableTransportModes",
                                     [] { return urnet::selectableTransportModes(); })) {
    sheet->selectableModes_ = *modes;
  }
  sheet->Build(root);
  return sheet;
}

void TransportSettingsSheet::Build(XamlRoot const& root) {
  const bool provider = kind_ == TransportSettingsKind::Provider;
  dialog_ = MakeDialog(root, provider ? TransportText("provider_transports",
                                                      L"Provider transports")
                                      : TransportText("transports", L"Transports"));
  dialog_.PrimaryButtonText(Loc("update"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  dialog_.IsPrimaryButtonEnabled(false);
  {
    std::weak_ptr<TransportSettingsSheet> weak = weak_from_this();
    dialog_.PrimaryButtonClick(
        [weak](ContentDialog const&, ContentDialogButtonClickEventArgs const&) {
          // apply the draft together; the dialog closes after this handler. The
          // applied policy comes back through the device's change listener.
          // Over the reading it opened on (compare and set, EditorApply.h):
          // none opens on the default, which is written only while none is
          // still the policy in force.
          auto self = weak.lock();
          if (self && self->draft_) {
            self->sdk_.ApplyTransportSettings(self->kind_, self->opened_, *self->draft_);
          }
        });
  }

  StackPanel body;
  body.Spacing(12);

  // the transport: Auto, then one row per selectable mode in the SDK order
  body.Children().Append(SectionHeader(TransportText("transport", L"Transport")));
  StackPanel modeList;
  modeList.Spacing(4);
  BuildModeRow(modeList, std::string());  // Auto
  for (const auto& mode : selectableModes_) BuildModeRow(modeList, mode);
  body.Children().Append(modeList);
  body.Children().Append(MakeText(
      provider ? TransportText("transport_provider_footer",
                               L"The transport this device uses while providing for others. "
                               L"Auto tries the enabled transports in preference order and "
                               L"keeps every healthy transport of the same tier connected in "
                               L"parallel.")
               : TransportText("transport_client_footer",
                               L"The transport this device uses to reach providers. Auto "
                               L"tries the enabled transports in preference order and keeps "
                               L"every healthy transport of the same tier connected in "
                               L"parallel."),
      11, FaintBrush(), true));

  // enabled under Auto: a switch per selectable mode, in the SDK order (shown
  // only while Auto is selected; SyncFromDraft toggles the section)
  autoSection_ = StackPanel();
  autoSection_.Spacing(12);
  autoSection_.Children().Append(
      SectionHeader(TransportText("enabled_under_auto", L"Enabled under Auto")));
  degradedNotice_ = MakeText(
      TransportText("transport_auto_degraded_memory",
                    L"Auto is degraded because system memory limits prevent some enabled "
                    L"transports from running."),
      12, colors::MakeBrush(colors::kUrAmber), true);
  autoSection_.Children().Append(degradedNotice_);
  StackPanel autoList;
  autoList.Spacing(4);
  for (const auto& mode : selectableModes_) BuildAutoRow(autoList, mode);
  autoSection_.Children().Append(autoList);
  autoSection_.Children().Append(MakeText(
      TransportText("enabled_under_auto_footer",
                    L"Listed in preference order: H1 first, then H3, whodis, and whodis pump. "
                    L"The order is fixed. At least one transport stays enabled."),
      11, FaintBrush(), true));
  body.Children().Append(autoSection_);

  // restore the SDK default policy, when the draft is not it
  restoreSection_ = StackPanel();
  {
    Button restore;
    restore.Content(winrt::box_value(
        TransportText("restore_default_transports", L"Restore default transports")));
    restore.HorizontalAlignment(HorizontalAlignment::Stretch);
    std::weak_ptr<TransportSettingsSheet> weak = weak_from_this();
    restore.Click([weak](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.lock()) self->SetDraft(self->defaults_);
    });
    restoreSection_.Children().Append(restore);
  }
  body.Children().Append(restoreSection_);

  dialog_.Content(MakeSheetScroll(root, body));
  SyncFromDraft();
}

void TransportSettingsSheet::BuildModeRow(StackPanel const& parent, std::string const& mode) {
  const bool isAuto = mode.empty();
  Grid row;
  ColumnDefinition c0, c1, c2;
  c0.Width(GridLength{0, GridUnitType::Auto});
  c1.Width(GridLength{1, GridUnitType::Star});
  c2.Width(GridLength{0, GridUnitType::Auto});
  row.ColumnDefinitions().Append(c0);
  row.ColumnDefinitions().Append(c1);
  row.ColumnDefinitions().Append(c2);
  row.ColumnSpacing(8);
  row.Padding(Thickness{0, 8, 0, 8});
  row.Background(SolidColorBrush(kTransparent));  // hit-testable across the gaps

  if (!isAuto) {
    // the carrier's brand color, the same dot the bar's legend uses
    auto dot = MakeDot(TransportColor(mode), 10);
    dot.VerticalAlignment(VerticalAlignment::Top);
    dot.Margin(Thickness{0, 4, 0, 0});
    Grid::SetColumn(dot, 0);
    row.Children().Append(dot);
  }

  StackPanel text;
  text.Spacing(4);
  text.Children().Append(MakeText(isAuto ? Loc("auto") : TransportName(mode), 13));
  const hstring detail =
      isAuto ? TransportText("transport_auto_description",
                             L"Recommended. Uses the enabled transports below.")
             : TransportDetail(mode);
  if (!detail.empty()) text.Children().Append(MakeText(detail, 12, MutedBrush(), true));
  Grid::SetColumn(text, 1);
  row.Children().Append(text);

  // the check on the selected row (opacity-toggled by SyncFromDraft so the
  // trailing column keeps its width)
  FontIcon check;
  check.Glyph(L"\uE73E");  // CheckMark, as the location rows use
  check.FontSize(14);
  check.Foreground(colors::MakeBrush(colors::kUrGreen));
  check.VerticalAlignment(VerticalAlignment::Center);
  check.Opacity(0);
  Grid::SetColumn(check, 2);
  row.Children().Append(check);

  // The row is a Button, not a Grid with Tapped: a Panel has no automation peer
  // and no keyboard activation, so a screen reader could list the transports and
  // never pick one. The text and the check are Raw so the Button's name is the
  // row's one accessible node.
  Automation::AutomationProperties::SetAccessibilityView(
      text, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetAccessibilityView(
      check, Automation::Peers::AccessibilityView::Raw);

  std::weak_ptr<TransportSettingsSheet> weak = weak_from_this();
  const std::string selected = isAuto ? std::string(urnet::TransportModeAuto) : mode;
  const hstring modeName = isAuto ? Loc("auto") : TransportName(mode);
  std::wstring announced{modeName};
  if (!detail.empty()) announced += L", " + std::wstring{detail};
  Button rowButton = kit::MakeRowButton(row, hstring{announced});
  rowButton.Click([weak, selected](IInspectable const&, RoutedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    // selecting a mode sets the policy mode THROUGH THE SDK; the Auto policy is
    // retained by the SDK while a single mode is selected, so switching back to
    // Auto restores the same enabled set
    self->SetDraft(urnet::transportSettingsWithMode(self->draft_, selected));
  });
  modeRows_.push_back(ModeRowUi{mode, rowButton, check});
  parent.Children().Append(rowButton);
}

void TransportSettingsSheet::BuildAutoRow(StackPanel const& parent, std::string const& mode) {
  Grid row = MakeStarAutoRow();
  StackPanel label;
  label.Orientation(Orientation::Horizontal);
  label.Spacing(8);
  label.VerticalAlignment(VerticalAlignment::Center);
  label.Children().Append(MakeDot(TransportColor(mode), 10));
  label.Children().Append(MakeText(TransportName(mode), 13));
  // a runtime warning, not an editing restriction: the toggle stays editable
  FontIcon constrained;
  constrained.Glyph(L"\uE7BA");  // Segoe Fluent Warning
  constrained.FontSize(14);
  constrained.Foreground(colors::MakeBrush(colors::kUrAmber));
  constrained.Visibility(Visibility::Collapsed);
  const hstring constraintLabel = TransportText("transport_unavailable_system_constraints",
                                                L"Unavailable due to system constraints");
  ToolTipService::SetToolTip(constrained, winrt::box_value(constraintLabel));
  // announce the reason to Narrator too; color + tooltip alone are not
  // discoverable
  Automation::AutomationProperties::SetName(constrained, constraintLabel);
  label.Children().Append(constrained);
  Grid::SetColumn(label, 0);
  row.Children().Append(label);

  ToggleSwitch toggle = MakeBareToggle();
  {
    std::weak_ptr<TransportSettingsSheet> weak = weak_from_this();
    const std::string captured = mode;
    // the switch from the sender: a handler holding it would own its own
    // switch (tests/handler_self_capture_test.go)
    toggle.Toggled([weak, captured](IInspectable const& sender, RoutedEventArgs const&) {
      auto self = weak.lock();
      if (!self || self->updating_) return;
      // through the SDK: a newly enabled carrier takes its default priority so
      // the fixed preference order is preserved, and disabling the LAST enabled
      // carrier is refused (the returned copy equals the input) -- SyncFromDraft
      // then puts the switch back to the truth
      self->SetDraft(urnet::transportSettingsWithAutoModeEnabled(
          self->draft_, captured, sender.as<ToggleSwitch>().IsOn()));
    });
  }
  Grid::SetColumn(toggle, 1);
  row.Children().Append(toggle);
  autoRows_.push_back(AutoRowUi{mode, toggle, constrained});
  parent.Children().Append(row);
}

void TransportSettingsSheet::SetDraft(std::optional<urnet::TransportSettings> draft) {
  // a nullopt from a helper is a failed sdk call, not a policy: keep the draft
  if (draft) draft_ = std::move(draft);
  SyncFromDraft();
}

std::string TransportSettingsSheet::SelectedMode() const {
  if (!draft_) return std::string();
  // only a selectable mode is a single-mode selection; Auto and anything the
  // SDK would normalize to Auto (an unrecognized mode) read as Auto
  const std::string& mode = draft_->mode;
  if (std::find(selectableModes_.begin(), selectableModes_.end(), mode) !=
      selectableModes_.end()) {
    return mode;
  }
  return std::string();
}

bool TransportSettingsSheet::IsDirty() const {
  return !urnet::transportSettingsEqual(draft_, original_);
}

bool TransportSettingsSheet::IsDefault() const {
  return urnet::transportSettingsEqual(draft_, defaults_);
}

void TransportSettingsSheet::SyncFromDraft() {
  // programmatic switch updates must not re-enter the Toggled handlers
  updating_ = true;
  const std::string selected = SelectedMode();
  for (auto& row : modeRows_) {
    const bool chosen = row.mode == selected;
    row.check.Opacity(chosen ? 1.0 : 0.0);
    // the check is drawn, not spoken: the row says it is the selected one
    Automation::AutomationProperties::SetFullDescription(
        row.button, chosen ? pages::Adv("adv_selected", L"selected") : hstring{});
  }
  const bool isAuto = selected.empty();
  autoSection_.Visibility(isAuto ? Visibility::Visible : Visibility::Collapsed);
  // the carriers enabled under Auto, from the SDK (retained while a single mode
  // is selected, so the section reads the same when Auto is re-selected)
  std::vector<std::string> autoModes;
  static std::atomic<bool> loggedAutoModes{false};
  if (auto modes = urnw::ReadSdkList(loggedAutoModes, "transportSettingsAutoModes",
                                     [&] { return urnet::transportSettingsAutoModes(draft_); })) {
    autoModes = *modes;
  }
  // the status was fetched at Create() paired with the applied policy of that
  // moment (original_), so decorations render only while the draft equals it:
  // a status must never be interpreted against an unrelated draft
  std::vector<std::string> eligibleModes;
  if (status_ && status_->auto_eligible_modes) {
    eligibleModes.assign(status_->auto_eligible_modes->begin(),
                         status_->auto_eligible_modes->end());
  }
  const TransportStatusPresentation decorations = TransportStatusDecorations(
      isAuto, urnet::transportSettingsEqual(draft_, original_), autoModes,
      status_.has_value(), status_ && status_->auto_degraded, eligibleModes,
      status_ ? status_->auto_constraint : "");
  degradedNotice_.Visibility(decorations.showBanner ? Visibility::Visible
                                                    : Visibility::Collapsed);
  if (decorations.showBanner) {
    // memory has its own wording, any other constraint the generic
    // system-constraint wording
    degradedNotice_.Text(
        decorations.memoryConstraint
            ? TransportText("transport_auto_degraded_memory",
                            L"Auto is degraded because system memory limits prevent some "
                            L"enabled transports from running.")
            : TransportText("transport_auto_degraded",
                            L"Auto is degraded because system constraints prevent some "
                            L"enabled transports from running."));
  }
  for (auto& row : autoRows_) {
    const bool on = std::find(autoModes.begin(), autoModes.end(), row.mode) != autoModes.end();
    row.toggle.IsOn(on);
    // the last enabled carrier can't be turned off (the SDK refuses the edit:
    // an empty Auto policy would resolve to the full default), so show it
    // disabled rather than let a flip snap back
    row.toggle.IsEnabled(!(on && autoModes.size() == 1));
    row.constrained.Visibility(decorations.constrainedModes.count(row.mode) != 0
                                   ? Visibility::Visible
                                   : Visibility::Collapsed);
  }
  restoreSection_.Visibility(IsDefault() ? Visibility::Collapsed : Visibility::Visible);
  dialog_.IsPrimaryButtonEnabled(IsDirty());
  updating_ = false;
}

// ---- Per-app split tunnel --------------------------------------------------

// The one key for an app on this sheet (AppRuleRows.h): the row cache, the
// rule lookup and the chips all go through it.
static std::string LowerAscii(std::string s) { return apprules::RowKey(std::move(s)); }

std::shared_ptr<AppRulesSheet> AppRulesSheet::Create(XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<AppRulesSheet>(new AppRulesSheet(sdk));
  sheet->Build(root);
  return sheet;
}

void AppRulesSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc("app_split_rules"));
  installed_ = EnumerateInstalledApps();

  StackPanel body;
  body.Spacing(8);

  // plain-language one-liner at the top: what including vs excluding an app
  // means (store id pending: Adv renders the English until the key lands)
  body.Children().Append(MakeText(
      pages::Adv("adv_app_rules_note",
                 L"Including an app sends its traffic through the VPN, while excluding "
                 L"it keeps that app's traffic off the VPN."),
      12, MutedBrush(), true));

  // summary card: the active behavior + the include-precedence note (mirrors
  // Android AppSplitSummary)
  Border banner;
  banner.CornerRadius(CornerRadius{12, 12, 12, 12});
  banner.Padding(Thickness{urnw::kit::kPaneInset, 12, urnw::kit::kPaneInset, 12});
  // a card inside the sheet
  banner.Background(colors::SheetCardBrush());
  {
    StackPanel summary;
    summary.Spacing(8);

    Grid statusRow;
    ColumnDefinition s0, s1;
    s0.Width(GridLength{0, GridUnitType::Auto});
    s1.Width(GridLength{1, GridUnitType::Star});
    statusRow.ColumnDefinitions().Append(s0);
    statusRow.ColumnDefinitions().Append(s1);
    statusRow.ColumnSpacing(8);
    statusDot_ = Border();
    statusDot_.Width(8);
    statusDot_.Height(8);
    statusDot_.CornerRadius(CornerRadius{4, 4, 4, 4});
    statusDot_.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(statusDot_, 0);
    statusRow.Children().Append(statusDot_);
    statusText_ = MakeText(L"", 13, nullptr, true);
    Grid::SetColumn(statusText_, 1);
    statusRow.Children().Append(statusText_);
    summary.Children().Append(statusRow);

    // why per-app split tunneling is not available on this PC, shown in the
    // precedence note's place while it is not (RefreshRuleState)
    unavailableNote_ = MakeText(L"", 12, MutedBrush(), true);
    unavailableNote_.Visibility(Visibility::Collapsed);
    summary.Children().Append(unavailableNote_);
    precedenceNote_ = MakeText(Loc("app_split_precedence_note"), 12, MutedBrush(), true);
    summary.Children().Append(precedenceNote_);
    banner.Child(summary);
  }
  body.Children().Append(banner);

  // search-as-you-type over the app list by name/path substring (the store
  // carries this field's placeholder key); each keystroke re-runs RenderList,
  // which reconciles rows instead of rebuilding them
  auto search = kit::MakePaneSearchRow(Loc("search_apps_placeholder"));
  searchBox_ = search.box;
  std::weak_ptr<AppRulesSheet> weak = weak_from_this();
  searchBox_.TextChanged([weak](IInspectable const&, auto const&) {
    if (auto self = weak.lock()) self->RenderList();
  });
  body.Children().Append(search.root);

  // the group headers + empty-state lines live as long as the sheet: RenderList
  // moves them in and out of the list rather than recreating them, so a cached
  // element never replays an entrance fade ("Configured" has no store key yet,
  // hence Adv)
  configuredHeader_ = SectionHeader(pages::Adv("adv_configured", L"Configured"));
  appsHeader_ = SectionHeader(Loc("apps"));
  searchEmptyLine_ = kit::MakePaneEmptyLine(Loc("no_apps_found"));
  noAppsLine_ = MakeText(Loc("no_installed_apps_found"), 12, FaintBrush(), true);

  appsList_ = StackPanel();
  appsList_.Spacing(4);
  // search-driven row inserts/removals glide: bounded add/delete + reposition
  // theme transitions, and only while the system animation setting is on --
  // the standing motion rule (UISettings::AnimationsEnabled, and theme
  // transitions are compositor-driven, never idle/repeating)
  if (winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) {
    anim::TransitionCollection transitions;
    transitions.Append(anim::AddDeleteThemeTransition());
    transitions.Append(anim::RepositionThemeTransition());
    appsList_.ChildrenTransitions(transitions);
  }
  body.Children().Append(appsList_);

  dialog_.Content(MakeSheetScroll(root, body));
  RenderList();
}

namespace {

// The words and colour of an app rule's mode (sdk SplitMode*): the combo's
// item, and the chip a ruled app shows (amber around the tunnel, green
// through it; muted while the mode is not applied).
const char* AppModeChoiceKey(std::string const& mode) {
  if (mode == urnet::SplitModeBypass) return "bypass_vpn";
  if (mode == urnet::SplitModeInclude) return "include_in_vpn";
  if (mode == urnet::SplitModePin) return "pin_app";
  return "default_option";
}
const char* AppModeChipKey(std::string const& mode) {
  if (mode == urnet::SplitModeBypass) return "local";
  if (mode == urnet::SplitModePin) return "pinned";
  return "included";
}

}  // namespace

void AppRulesSheet::RenderList() {
  // the sdk's reading of the rules (SdkHost::CurrentAppSplitSheet), by row key
  state_ = sdk_.CurrentAppSplitSheet();
  std::vector<AppRule> rules;
  for (const auto& [path, row] : state_.rows) rules.push_back(AppRule{path, row.mode});

  // ruled apps pinned on top (rule order), then the remaining installed apps,
  // ONE ROW PER APP: two rules whose paths differ only in case are one app's,
  // and its one cached row wanted twice is what the reconcile below cannot
  // place (AppRuleRows.h). A ruled app that wasn't enumerated still gets a row
  // (name = image basename) so an existing rule stays visible + changeable.
  const std::vector<InstalledApp> ruled = apprules::RuledApps(rules, installed_);
  const std::vector<InstalledApp> unruled = apprules::UnruledApps(rules, installed_);

  // the search row's substring filter over name + path (case-insensitive);
  // an empty query shows every app
  const std::string query = LowerAscii(TrimWhitespace(Narrow(searchBox_.Text().c_str())));
  auto matches = [&](const InstalledApp& app) {
    return query.empty() || LowerAscii(app.name).find(query) != std::string::npos ||
           LowerAscii(app.exePath).find(query) != std::string::npos;
  };

  // rows are built once per app path and cached (the combo's selection is row
  // state), so a search re-render reuses them instead of rebuilding
  auto rowFor = [&](const InstalledApp& app) -> UIElement {
    const std::string key = apprules::RowKey(app.exePath);
    if (auto it = rowUis_.find(key); it != rowUis_.end()) return it->second;
    Grid row = BuildRow(app);
    rowUis_.emplace(key, row);
    return row;
  };

  // the wanted children in order: a group header only while its group has a
  // visible row (a header over nothing reads as a bug), else the one
  // empty-state line (never a blank dialog)
  std::vector<UIElement> want;
  if (ruled.empty() && unruled.empty()) {
    want.push_back(noAppsLine_);  // no catalog at all: searching cannot help
  } else {
    std::vector<InstalledApp> ruledShown, unruledShown;
    for (const auto& app : ruled) {
      if (matches(app)) ruledShown.push_back(app);
    }
    for (const auto& app : unruled) {
      if (matches(app)) unruledShown.push_back(app);
    }
    if (!ruledShown.empty()) {
      want.push_back(configuredHeader_);
      for (const auto& app : ruledShown) want.push_back(rowFor(app));
    }
    if (!unruledShown.empty()) {
      want.push_back(appsHeader_);
      for (const auto& app : unruledShown) want.push_back(rowFor(app));
    }
    if (want.empty()) want.push_back(searchEmptyLine_);  // the search matched nothing
  }

  // reconcile the children to `want` instead of rebuilding: drop the rows the
  // filter hid, insert the ones it admitted, keep the survivors in place (the
  // ClientContractsSheet move-in-place idiom), so the list's theme transitions
  // animate the difference. Membership compares the IUIElement pointer: COM QI
  // determinism makes it stable per object.
  apprules::Reconcile(appsList_.Children(), want, [](UIElement const& a, UIElement const& b) {
    return winrt::get_abi(a) == winrt::get_abi(b);
  });

  RefreshRuleState();
}

Grid AppRulesSheet::BuildRow(const InstalledApp& app) {
  Grid row;
  ColumnDefinition c0, c1, c2;
  c0.Width(GridLength{1, GridUnitType::Star});
  c1.Width(GridLength{0, GridUnitType::Auto});
  c2.Width(GridLength{0, GridUnitType::Auto});
  row.ColumnDefinitions().Append(c0);
  row.ColumnDefinitions().Append(c1);
  row.ColumnDefinitions().Append(c2);
  row.ColumnSpacing(8);
  row.Padding(Thickness{0, 4, 0, 4});

  StackPanel labels;
  labels.Children().Append(MakeText(H(app.name), 13, nullptr, true));
  labels.Children().Append(MakeText(H(app.exePath), 10, FaintBrush(), true));
  Grid::SetColumn(labels, 0);
  row.Children().Append(labels);

  // state chip slot: RefreshRuleState fills it for ruled apps
  Border chipSlot;
  chipSlot.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(chipSlot, 1);
  row.Children().Append(chipSlot);

  // Default, then the platform's modes in the sdk's order; items rather than
  // bare strings, so RefreshRuleState can turn off a mode the row does not
  // offer now (the sdk's row modes)
  ComboBox combo;
  combo.MinWidth(130);
  combo.VerticalAlignment(VerticalAlignment::Center);
  RowControlsUi controls;
  controls.key = apprules::RowKey(app.exePath);
  controls.modes = state_.modes;
  ComboBoxItem defaultItem;
  defaultItem.Content(LocBox(AppModeChoiceKey("")));
  combo.Items().Append(defaultItem);
  for (const auto& mode : controls.modes) {
    ComboBoxItem item;
    item.Content(LocBox(AppModeChoiceKey(mode)));
    combo.Items().Append(item);
    controls.modeItems.push_back(item);
  }
  controls.chipSlot = chipSlot;
  controls.combo = combo;
  combo.SelectedIndex(ChoiceFor(controls, ModeOf(app.exePath)));
  rowControls_.push_back(controls);
  std::string path = app.exePath;
  std::weak_ptr<AppRulesSheet> weak = weak_from_this();
  combo.SelectionChanged(
      [weak, path, modes = controls.modes](IInspectable const& sender, SelectionChangedEventArgs const&) {
        auto self = weak.lock();
        if (!self || self->revertingChoice_) return;
        ComboBox changed = sender.as<ComboBox>();
        const int idx = changed.SelectedIndex();
        const std::string mode = 0 < idx && static_cast<size_t>(idx) <= modes.size() ? modes[idx - 1] : "";
        // A mode the sdk's row does not offer now writes nothing, however it
        // reached the combo (no rule is added while app rules are unavailable
        // here); the combo goes back to the stored rule.
        if (!mode.empty() && !self->Offers(path, mode)) {
          self->revertingChoice_ = true;
          for (const auto& row : self->rowControls_) {
            if (row.key == apprules::RowKey(path)) changed.SelectedIndex(ChoiceFor(row, self->ModeOf(path)));
          }
          self->revertingChoice_ = false;
          self->RefreshRuleState();
          return;
        }
        self->sdk_.SetAppMode(path, mode);
        self->RefreshRuleState();
      });
  Grid::SetColumn(combo, 2);
  row.Children().Append(combo);
  return row;
}

int AppRulesSheet::ChoiceFor(const RowControlsUi& row, const std::string& mode) {
  if (mode.empty()) return 0;
  for (size_t i = 0; i < row.modes.size(); ++i) {
    if (row.modes[i] == mode) return static_cast<int>(i) + 1;
  }
  return 0;
}

std::string AppRulesSheet::ModeOf(const std::string& path) const {
  const std::string key = apprules::RowKey(path);
  std::string mode;
  for (const auto& [rulePath, row] : state_.rows) {
    if (apprules::RowKey(rulePath) == key) mode = row.mode;
  }
  return mode;
}

bool AppRulesSheet::Offers(const std::string& path, const std::string& mode) const {
  const std::string key = apprules::RowKey(path);
  for (const auto& [rulePath, row] : state_.rows) {
    if (apprules::RowKey(rulePath) == key)
      return std::find(row.modes.begin(), row.modes.end(), mode) != row.modes.end();
  }
  // an app with no rule: any of the platform's modes while a rule can be added
  return state_.canAddRule &&
         std::find(state_.modes.begin(), state_.modes.end(), mode) != state_.modes.end();
}

void AppRulesSheet::ApplyAvailability() { RefreshRuleState(); }

// Re-draws the summary, the row chips and the row combos from the sdk's
// reading of the rules (SdkHost::CurrentAppSplitSheet) and the driver's
// availability. The chips and the summary track every combo change and
// availability change in place; group membership only re-sorts on the next
// open or search keystroke (rows keep position while the user edits).
void AppRulesSheet::RefreshRuleState() {
  state_ = sdk_.CurrentAppSplitSheet();
  // Why the rules cannot take effect on this PC, in the service's words
  // (AppSplitPresentation.h); the rules already set stay stored, apply once
  // the driver loads, and can be cleared (the sdk's row modes).
  const appsplit::Notice notice = appsplit::NoticeFor(sdk_.CurrentAppSplit());
  if (notice.shown) {
    statusDot_.Background(colors::MakeBrush(colors::kTextMuted));
    statusText_.Text(Loc(notice.titleKey));
    unavailableNote_.Text(Loc(notice.noteKey));
  } else {
    // palette rule for the whole sheet: urGreen = included in the tunnel
    // (protected series), amber = excluded / local bypass; muted = none
    const bool includeMode = state_.appMode == urnet::SplitAppModeAllowlist;
    const bool excludeMode = state_.appMode == urnet::SplitAppModeDenylist;
    statusDot_.Background(colors::MakeBrush(includeMode   ? colors::kUrGreen
                                            : excludeMode ? colors::kUrAmber
                                                          : colors::kTextMuted));
    statusText_.Text(Loc(includeMode   ? "app_split_active_include"
                         : excludeMode ? "app_split_active_exclude"
                                       : "app_split_active_none"));
  }
  unavailableNote_.Visibility(notice.shown ? Visibility::Visible : Visibility::Collapsed);
  precedenceNote_.Visibility(!notice.shown && state_.includeNotice ? Visibility::Visible
                                                                   : Visibility::Collapsed);

  for (auto& row : rowControls_) {
    const AppSplitRowState* rule = nullptr;
    for (const auto& [rulePath, rowState] : state_.rows) {
      if (apprules::RowKey(rulePath) == row.key) rule = &rowState;
    }
    // the sdk's row modes: an app with no rule may take any mode while a rule
    // can be added, a ruled one the modes its row offers
    for (size_t i = 0; i < row.modes.size(); ++i) {
      const std::string& mode = row.modes[i];
      const bool offered = rule ? std::find(rule->modes.begin(), rule->modes.end(), mode) !=
                                      rule->modes.end()
                                : state_.canAddRule;
      row.modeItems[i].IsEnabled(offered);
    }
    row.combo.IsEnabled(rule != nullptr || state_.canAddRule);
    if (!rule) {
      row.chipSlot.Child(nullptr);
      continue;
    }
    const bool bypass = rule->mode == urnet::SplitModeBypass;
    row.chipSlot.Child(MakeChip(Loc(AppModeChipKey(rule->mode)),
                                rule->active ? (bypass ? colors::kUrAmber : colors::kUrGreen)
                                             : colors::kTextMuted,
                                rule->active));
  }
}

}  // namespace urnw
