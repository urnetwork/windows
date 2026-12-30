// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/Kit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Globalization.NumberFormatting.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Kit/CodeText.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Kit/PillPanel.h"
#include "StatsFormat.h"
#include "Strings.h"
#include "Theme.h"
#include "UrComponents.h"  // urnw::kit::MakeSegmented

namespace urnw::sidecar::kit {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace shapes = xaml::Shapes;
namespace automation = xaml::Automation;
namespace peers = automation::Peers;
namespace animation = xaml::Media::Animation;

using controls::Border;
using controls::Button;
using controls::ColumnDefinition;
using controls::FontIcon;
using controls::Grid;
using controls::RowDefinition;
using controls::StackPanel;
using controls::TextBlock;
using winrt::Windows::Foundation::IInspectable;
using xaml::GridLength;
using xaml::GridLengthHelper;
using xaml::GridUnitType;
using xaml::HorizontalAlignment;
using xaml::RoutedEventArgs;
using xaml::ThicknessHelper;
using xaml::UIElement;
using xaml::VerticalAlignment;
using xaml::Visibility;

namespace {

// the measures that code lays out with are KitRules.h's; these are one part's own
constexpr double kEdge = kSpaceL;
constexpr double kTight = kSpaceS;
// KitIconButtonStyle's
constexpr double kIconButton = kControlHeight;
// the switch itself, of WinUI's template
constexpr double kSwitchWidth = 44;
constexpr double kSection = kSpaceXl;
// the width from which a pane shows the groups of a longer list all open
constexpr double kWidePane = 600;
constexpr std::chrono::milliseconds kPulse{850};

constexpr const wchar_t* kGlyphBack = L"\xE72B";
constexpr const wchar_t* kGlyphMore = L"\xE712";
constexpr const wchar_t* kGlyphChevron = L"\xE76C";
constexpr const wchar_t* kGlyphOpen = L"\xE70D";
constexpr const wchar_t* kGlyphClose = L"\xE70E";
constexpr const wchar_t* kGlyphCheck = L"\xE73E";
constexpr const wchar_t* kGlyphShow = L"\xE7B3";

hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

void SetShown(const UIElement& element, bool shown) {
  element.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void SetName(const xaml::DependencyObject& element, const hstring& name) {
  if (automation::AutomationProperties::GetName(element) != name) {
    automation::AutomationProperties::SetName(element, name);
  }
}

void HideFromReader(const UIElement& element) {
  automation::AutomationProperties::SetAccessibilityView(element, peers::AccessibilityView::Raw);
}

// The words are there, in place of others: said once, when the reader is free.
void Announce(const FrameworkElement& element) {
  automation::AutomationProperties::SetLiveSetting(element, peers::AutomationLiveSetting::Polite);
  if (const auto peer = peers::FrameworkElementAutomationPeer::FromElement(element)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

hstring JoinSpoken(std::initializer_list<hstring> parts) {
  std::wstring text;
  for (const hstring& part : parts) {
    if (part.empty()) continue;
    if (!text.empty()) text += L", ";
    text += part;
  }
  return hstring{text};
}

ColumnDefinition ColumnOf(double value, GridUnitType unit) {
  ColumnDefinition column;
  column.Width(GridLengthHelper::FromValueAndType(value, unit));
  return column;
}

RowDefinition RowOf(double value, GridUnitType unit) {
  RowDefinition row;
  row.Height(GridLengthHelper::FromValueAndType(value, unit));
  return row;
}

void PutAt(const Grid& grid, const FrameworkElement& element, int row, int column) {
  Grid::SetRow(element, row);
  Grid::SetColumn(element, column);
  grid.Children().Append(element);
}

FontIcon MakeIcon(const wchar_t* styleKey, const hstring& glyph) {
  FontIcon icon;
  icon.Style(StyleOf(styleKey));
  icon.Glyph(glyph);
  return icon;
}

// The width an element takes with nothing in its way.
double WidthOf(const FrameworkElement& element) {
  constexpr float kAny = std::numeric_limits<float>::infinity();
  element.Measure({kAny, kAny});
  return element.DesiredSize().Width;
}

double WidthOfText(const wchar_t* styleKey, const hstring& text) {
  return text.empty() ? 0 : WidthOf(MakeText(styleKey, text));
}

const wchar_t* ChipStyleKey(Tone tone) {
  switch (tone) {
    case Tone::Info:
      return L"KitChipInfoStyle";
    case Tone::Good:
      return L"KitChipGoodStyle";
    case Tone::Caution:
      return L"KitChipCautionStyle";
    case Tone::Danger:
      return L"KitChipDangerStyle";
    case Tone::Neutral:
      break;
  }
  return L"KitChipNeutralStyle";
}

const wchar_t* ChipTextStyleKey(Tone tone) {
  switch (tone) {
    case Tone::Info:
      return L"KitChipInfoTextStyle";
    case Tone::Good:
      return L"KitChipGoodTextStyle";
    case Tone::Caution:
      return L"KitChipCautionTextStyle";
    case Tone::Danger:
      return L"KitChipDangerTextStyle";
    case Tone::Neutral:
      break;
  }
  return L"KitChipNeutralTextStyle";
}

const wchar_t* PillStyleKey(PillTone tone) {
  return tone == PillTone::Good    ? L"KitPillGoodStyle"
         : tone == PillTone::Quiet ? L"KitPillQuietStyle"
                                   : L"KitPillPlainStyle";
}

const wchar_t* PillTextStyleKey(PillTone tone) {
  return tone == PillTone::Good    ? L"KitPillGoodTextStyle"
         : tone == PillTone::Quiet ? L"KitPillQuietTextStyle"
                                   : L"KitPillPlainTextStyle";
}

const wchar_t* StripStyleKey(Tone tone) {
  switch (tone) {
    case Tone::Info:
      return L"KitStripInfoStyle";
    case Tone::Good:
      return L"KitStripGoodStyle";
    case Tone::Caution:
      return L"KitStripCautionStyle";
    case Tone::Danger:
      return L"KitStripDangerStyle";
    case Tone::Neutral:
      break;
  }
  return L"KitStripNeutralStyle";
}

const wchar_t* DotStyleKey(Dot dot) {
  switch (dot) {
    case Dot::Working:
      return L"KitDotWorkingStyle";
    case Dot::Waiting:
      return L"KitDotWaitingStyle";
    case Dot::Offline:
      return L"KitDotOfflineStyle";
    case Dot::Good:
      return L"KitDotGoodStyle";
    case Dot::Caution:
      return L"KitDotCautionStyle";
    case Dot::Failed:
      return L"KitDotFailedStyle";
    case Dot::Idle:
      break;
  }
  return L"KitDotIdleStyle";
}

const wchar_t* ButtonStyleKey(Weight weight, bool danger) {
  switch (weight) {
    case Weight::Primary:
      return danger ? L"KitPrimaryDangerButtonStyle" : L"KitPrimaryButtonStyle";
    case Weight::Secondary:
      return danger ? L"KitSecondaryDangerButtonStyle" : L"KitSecondaryButtonStyle";
    case Weight::Text:
      break;
  }
  return danger ? L"KitTextDangerButtonStyle" : L"KitTextButtonStyle";
}

// A breath of the element's opacity while it is in the tree, on the compositor:
// nothing is laid out or drawn again for it.
void Pulse(const FrameworkElement& element) {
  if (!MotionAllowed()) return;
  animation::DoubleAnimation breath;
  breath.From(1.0);
  breath.To(0.45);
  breath.Duration(xaml::Duration{
      std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(kPulse),
      xaml::DurationType::TimeSpan});
  breath.AutoReverse(true);
  breath.RepeatBehavior(animation::RepeatBehavior{
      .Count = 0, .Duration = {}, .Type = animation::RepeatBehaviorType::Forever});
  animation::Storyboard::SetTarget(breath, element);
  animation::Storyboard::SetTargetProperty(breath, L"Opacity");
  animation::Storyboard storyboard;
  storyboard.Children().Append(breath);
  element.Loaded([storyboard](const IInspectable&, const RoutedEventArgs&) { storyboard.Begin(); });
  element.Unloaded([storyboard](const IInspectable&, const RoutedEventArgs&) { storyboard.Stop(); });
}

StackPanel MakeStatus(Dot dot, const TextBlock& words) {
  StackPanel status;
  status.Orientation(controls::Orientation::Horizontal);
  status.Spacing(kTight);
  status.Children().Append(MakeDot(dot));
  words.VerticalAlignment(VerticalAlignment::Center);
  status.Children().Append(words);
  return status;
}

controls::MenuFlyout MakeMenu(const std::vector<Action>& actions, size_t from) {
  controls::MenuFlyout menu;
  for (size_t i = from; i < actions.size(); ++i) {
    if (actions[i].checked) {
      controls::ToggleMenuFlyoutItem setting;
      setting.Text(actions[i].label);
      setting.IsEnabled(actions[i].enabled && !actions[i].busy);
      setting.IsChecked(*actions[i].checked);
      setting.Click([run = actions[i].run, on = *actions[i].checked](const IInspectable& sender,
                                                                     const RoutedEventArgs&) {
        // the change is the controller's to make, and its snapshot shows it
        sender.as<controls::ToggleMenuFlyoutItem>().IsChecked(on);
        if (run) run();
      });
      menu.Items().Append(setting);
      continue;
    }
    controls::MenuFlyoutItem item;
    item.Text(actions[i].label);
    item.IsEnabled(actions[i].enabled && !actions[i].busy);
    if (actions[i].danger) item.Style(StyleOf(L"KitMenuDangerItemStyle"));
    item.Click([run = actions[i].run](const IInspectable&, const RoutedEventArgs&) {
      if (run) run();
    });
    menu.Items().Append(item);
  }
  return menu;
}

bool LooksSame(const Action& a, const Action& b) {
  return a.label == b.label && a.danger == b.danger && a.enabled == b.enabled && a.busy == b.busy &&
         a.plain == b.plain && a.glyph == b.glyph && a.checked == b.checked;
}

bool LooksSame(const std::optional<Under>& a, const std::optional<Under>& b) {
  if (!a || !b) return !a && !b;
  const auto sameBar = [](const Progress& x, const Progress& y) {
    return x.form == y.form &&
           std::equal(x.parts.begin(), x.parts.end(), y.parts.begin(), y.parts.end(),
                      [](const Part& p, const Part& q) { return p.filled == q.filled && p.failed == q.failed; });
  };
  return a->progress.has_value() == b->progress.has_value() && (!a->progress || sameBar(*a->progress, *b->progress)) &&
         a->words == b->words && a->activity == b->activity && a->notes == b->notes && a->spoken == b->spoken &&
         a->chip == b->chip && a->chipTone == b->chipTone && a->chipSpoken == b->chipSpoken;
}

bool LooksSame(const Row& a, const Row& b) {
  return a.key == b.key && LooksSame(a.under, b.under) && a.title == b.title && a.code == b.code && a.whole == b.whole && a.pill == b.pill && a.spoken == b.spoken &&
         a.supporting == b.supporting && a.describes == b.describes && a.supportingLines == b.supportingLines && a.supportingTone == b.supportingTone && a.ifRoom == b.ifRoom && a.glyph == b.glyph &&
         a.selected == b.selected && a.enabled == b.enabled && a.says == b.says &&
         static_cast<bool>(a.press) == static_cast<bool>(b.press) &&
         a.end.kind == b.end.kind && a.end.text == b.end.text && a.end.dot == b.end.dot && a.end.tone == b.end.tone &&
         a.end.on == b.end.on && a.end.working == b.end.working && a.end.spoken == b.end.spoken &&
         std::equal(a.end.actions.begin(), a.end.actions.end(), b.end.actions.begin(), b.end.actions.end(),
                    [](const Action& x, const Action& y) { return LooksSame(x, y); });
}

// Where the keyboard's focus goes when buttons are made again: to the button at the
// same place, or only to the one of the same name.
enum class Keeps { Place, Name };

// Puts the buttons `made` in the place of those `host` shows, and keeps the keyboard's
// focus among them.
void Refill(const controls::Panel& host, const std::vector<FrameworkElement>& made, Keeps keeps = Keeps::Place) {
  const auto children = host.Children();
  uint32_t focusedAt = 0;
  hstring focused;
  xaml::FocusState focus = xaml::FocusState::Unfocused;
  for (uint32_t i = 0; i < children.Size(); ++i) {
    const auto control = children.GetAt(i).try_as<controls::Control>();
    if (!control || control.FocusState() == xaml::FocusState::Unfocused) continue;
    focusedAt = i;
    focused = automation::AutomationProperties::GetName(control);
    focus = control.FocusState();
  }
  children.Clear();
  for (const FrameworkElement& element : made) children.Append(element);
  if (focus == xaml::FocusState::Unfocused || made.empty()) return;
  host.UpdateLayout();
  if (keeps == Keeps::Name) {
    for (const FrameworkElement& element : made) {
      const auto same = element.try_as<controls::Control>();
      if (same && automation::AutomationProperties::GetName(same) == focused) same.Focus(focus);
    }
    return;
  }
  const auto next = made[std::min<size_t>(focusedAt, made.size() - 1)].try_as<controls::Control>();
  if (next) next.Focus(focus);
}

void LayAcross(const StackPanel& bar) {
  bar.Orientation(controls::Orientation::Horizontal);
  bar.Spacing(kTight);
}

// A filled part of a track: how much of it is full, and how much of that failed.
Border MakeTrack(const Part& part) {
  Border track;
  track.Style(StyleOf(L"KitTrackStyle"));
  Grid fill;
  fill.ColumnDefinitions().Append(ColumnOf(part.filled - part.failed, GridUnitType::Star));
  fill.ColumnDefinitions().Append(ColumnOf(part.failed, GridUnitType::Star));
  fill.ColumnDefinitions().Append(ColumnOf(1 - part.filled, GridUnitType::Star));
  const auto add = [&fill](const wchar_t* styleKey, int column) {
    Border bar;
    bar.Style(StyleOf(styleKey));
    bar.HorizontalAlignment(HorizontalAlignment::Stretch);
    PutAt(fill, bar, 0, column);
  };
  if (part.failed < part.filled) add(L"KitTrackFilledStyle", 0);
  if (0 < part.failed) add(L"KitTrackFailedStyle", 1);
  track.Child(fill);
  return track;
}

}  // namespace

// ---- the look ------------------------------------------------------------------

void Load() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  xaml::ResourceDictionary kit;
  kit.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Sidecar/Kit/Kit.xaml"));
  xaml::Application::Current().Resources().MergedDictionaries().Append(kit);
}

xaml::Style StyleOf(const wchar_t* key) {
  const auto resources = xaml::Application::Current().Resources();
  const auto name = winrt::box_value(hstring{key});
  // a key that is missing must not take a page down; the kit's test finds it
  if (!resources.HasKey(name)) return nullptr;
  return resources.Lookup(name).try_as<xaml::Style>();
}

TextBlock MakeText(const wchar_t* styleKey, const hstring& text) {
  TextBlock block;
  block.Style(StyleOf(styleKey));
  SetText(block, text);
  return block;
}

void SetText(const TextBlock& block, const hstring& text) {
  hstring shown = text;
  if (LaidOutFromRight()) {
    const bool fromLeft = !HasLetter(text);
    if (!block.IsTextSelectionEnabled()) {
      if (fromLeft) shown = hstring{LeftToRightText(text)};
    } else {
      // no marks here, for a copy would carry them
      block.ClearValue(TextBlock::TextAlignmentProperty());
      // a style with this one reads from the left as it is
      if (block.TextAlignment() != xaml::TextAlignment::DetectFromContent) {
        if (fromLeft) {
          block.FlowDirection(xaml::FlowDirection::LeftToRight);
          // the side where the page's lines begin
          block.TextAlignment(xaml::TextAlignment::Right);
        } else {
          block.ClearValue(FrameworkElement::FlowDirectionProperty());
        }
      }
    }
  }
  if (block.Text() != shown) block.Text(shown);
}

bool MotionAllowed() { return winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled(); }

// ---- small parts ---------------------------------------------------------------

FrameworkElement MakeDot(Dot dot) {
  shapes::Ellipse mark;
  mark.Style(StyleOf(DotStyleKey(dot)));
  Grid host;
  host.VerticalAlignment(VerticalAlignment::Center);
  host.Children().Append(mark);
  if (dot == Dot::Offline) {
    shapes::Line slash;
    slash.Style(StyleOf(L"KitDotSlashStyle"));
    host.Children().Append(slash);
  }
  if (dot == Dot::Working) Pulse(host);
  return host;
}

FrameworkElement MakeChip(const hstring& text, Tone tone) {
  Border chip;
  chip.Style(StyleOf(ChipStyleKey(tone)));
  chip.Child(MakeText(ChipTextStyleKey(tone), text));
  return chip;
}

FrameworkElement MakePill(const Pill& pill) {
  Border mark;
  mark.Style(StyleOf(PillStyleKey(pill.tone)));
  mark.Child(MakeText(PillTextStyleKey(pill.tone), pill.text));
  return mark;
}

Button MakeButton(const Action& action, Weight weight) {
  Button button;
  button.Style(StyleOf(ButtonStyleKey(weight, action.danger)));
  SetName(button, action.label);
  if (action.busy) {
    // the words stay, unseen, so the button keeps its size
    TextBlock words;
    words.Text(action.label);
    words.Opacity(0);
    controls::ProgressRing ring;
    ring.Width(kRingSize);
    ring.Height(kRingSize);
    ring.IsActive(true);
    Grid content;
    content.Children().Append(words);
    content.Children().Append(ring);
    button.Content(content);
  } else {
    button.Content(winrt::box_value(action.label));
  }
  button.IsEnabled(action.enabled);
  button.Click([run = action.run, busy = action.busy](const IInspectable&, const RoutedEventArgs&) {
    if (run && !busy) run();
  });
  return button;
}

FontIcon MakeGlyph(const hstring& glyph) {
  FontIcon icon = MakeIcon(L"KitSectionIconStyle", glyph);
  icon.FontSize(kGlyphSize);
  return icon;
}

namespace {

// An action of a page's bar as its picture.
Button MakeGlyphButton(const Action& action) {
  Button button = MakeButton(action, Weight::Text);
  button.Style(StyleOf(L"KitIconButtonStyle"));
  if (!action.busy) button.Content(MakeGlyph(action.glyph));
  controls::ToolTipService::SetToolTip(button, winrt::box_value(action.label));
  return button;
}

}  // namespace

Button MakeMenuButton(std::vector<Action> actions) {
  Button button;
  button.Style(StyleOf(L"KitIconButtonStyle"));
  button.Content(MakeGlyph(kGlyphMore));
  SetName(button, Loc("burner_more"));
  controls::ToolTipService::SetToolTip(button, winrt::box_value(Loc("burner_more")));
  button.Flyout(MakeMenu(actions, 0));
  return button;
}

double TextScale() {
  struct Kept {
    winrt::Windows::UI::ViewManagement::UISettings settings;
  };
  // kept for the process, never freed: it is asked for with every row
  static const auto* kept = new Kept();
  return kept->settings.TextScaleFactor();
}

bool Copy(const hstring& text, bool secret) {
  namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
  try {
    transfer::DataPackage package;
    package.SetText(text);
    transfer::ClipboardContentOptions options;
    options.IsAllowedInHistory(!secret);
    options.IsRoamable(!secret);
    // a refusal is not tried again without the options: that would be the leak
    if (transfer::Clipboard::SetContentWithOptions(package, options)) return true;
    LogWarn("sidecar: the clipboard refused a copy");
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: the clipboard refused a copy: {}", winrt::to_string(e.message()));
  }
  return false;
}

// The actions a part shows, kept apart from how they look: a snapshot that changes
// nothing in sight leaves the buttons as they are, with the focus and an open menu,
// and a press does what the last snapshot said.
class LiveActions {
 public:
  // True when they are to be drawn again, from Live().
  bool Set(std::vector<Action> actions) {
    const bool same = set_ && std::equal(now_->begin(), now_->end(), actions.begin(), actions.end(),
                                         [](const Action& a, const Action& b) { return LooksSame(a, b); });
    *now_ = std::move(actions);
    set_ = true;
    return !same;
  }

  std::vector<Action> Live() const {
    std::vector<Action> live = *now_;
    for (size_t i = 0; i < live.size(); ++i) {
      live[i].run = [now = now_, i] {
        if (now->size() <= i) return;
        // its own copy: what it runs may change these
        const std::function<void()> run = (*now)[i].run;
        if (run) run();
      };
    }
    return live;
  }

 private:
  const std::shared_ptr<std::vector<Action>> now_ = std::make_shared<std::vector<Action>>();
  bool set_ = false;
};

// A card's actions (Actions): the first as buttons at its start, and the menu with the
// rest of them at its end.
class ActionBar {
 public:
  ActionBar() {
    root_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    root_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    LayAcross(bar_);
    menu_.VerticalAlignment(VerticalAlignment::Top);
    PutAt(root_, bar_, 0, 0);
    PutAt(root_, menu_, 0, 1);
    sized_ = root_.SizeChanged(winrt::auto_revoke, [this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
      // the height is this bar's own doing
      if (args.PreviousSize().Width != args.NewSize().Width) Lay();
    });
  }
  ActionBar(const ActionBar&) = delete;
  ActionBar& operator=(const ActionBar&) = delete;

  const Grid& root() const { return root_; }

  // `first` is the weight of the first; the others are text, unless all are `equal`.
  // `folded` leaves the first alone and puts the others in the menu.
  void Show(const std::vector<Action>& actions, Weight first, bool equal, bool folded = false) {
    const bool sameForm = equal_ == equal && folded_ == folded;
    equal_ = equal;
    folded_ = folded;
    if (!actions_.Set(actions) && sameForm) return;
    const std::vector<Action> live = actions_.Live();
    const auto rest = live.begin() + ActionsShown(static_cast<int>(live.size()), equal, folded);
    std::vector<FrameworkElement> buttons;
    for (auto action = live.begin(); action != rest; ++action) {
      buttons.push_back(MakeButton(*action, equal ? Weight::Secondary : action == live.begin() ? first : Weight::Text));
    }
    // where one went, the focus stays by name: Enter meant for Deny must not approve
    const bool sameCount = bar_.Children().Size() == buttons.size();
    Refill(bar_, buttons, sameCount ? Keeps::Place : Keeps::Name);
    std::vector<FrameworkElement> menu;
    if (rest != live.end()) menu.push_back(MakeMenuButton(std::vector<Action>(rest, live.end())));
    Refill(menu_, menu);
    Lay();
  }

 private:
  void Lay() {
    double width = 0;
    for (const xaml::UIElement& button : bar_.Children()) {
      // its padding and edge on both sides
      width += WidthOfText(L"KitBodyTextStyle", automation::AutomationProperties::GetName(button)) + 2 * kEdge;
    }
    const double room = root_.ActualWidth() - (menu_.Children().Size() == 0 ? 0 : kIconButton + kTight);
    const bool under = 0 < root_.ActualWidth() && room < width + kTight * (bar_.Children().Size() - 1.0);
    bar_.Orientation(under ? controls::Orientation::Vertical : controls::Orientation::Horizontal);
    for (const xaml::UIElement& button : bar_.Children()) {
      button.as<FrameworkElement>().HorizontalAlignment(under && equal_ ? HorizontalAlignment::Stretch
                                                                        : HorizontalAlignment::Left);
    }
  }

  Grid root_;
  StackPanel bar_;
  Grid menu_;
  FrameworkElement::SizeChanged_revoker sized_;
  LiveActions actions_;
  bool equal_ = false;
  bool folded_ = false;
};

hstring StaleLine(const ReadView& view) {
  std::vector<std::string> facts;
  if (view.stale == Staleness::Offline) facts.push_back(Narrow(Localized("network_menu_offline")));
  if (0 < view.updatedAtMillis) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch());
    const hstring ago = OwnDigits(RelativeTime(view.updatedAtMillis, now.count()));
    facts.push_back(Narrow(Format("widget_updated_ago", std::wstring{ago})));
  }
  return winrt::to_hstring(JoinFacts(facts, LanguageZero()));
}

char32_t LanguageZero() {
  // asked of the system's own number: Arabic has Latin digits in some countries
  static const char32_t zero = [] {
    winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter;
    formatter.FractionDigits(0);
    const hstring none = formatter.FormatInt(0);
    const hstring one = formatter.FormatInt(1);
    const bool digits = none.size() == 1 && one.size() == 1 && one[0] == none[0] + 1;
    return digits ? static_cast<char32_t>(none[0]) : U'0';
  }();
  return zero;
}

hstring OwnDigits(std::string_view text) { return winrt::to_hstring(InDigits(text, LanguageZero())); }

hstring CountText(int64_t count) { return OwnDigits(FormatLocalCount(count)); }

bool ReadsFromRight() {
  static const bool fromRight = [] {
    DWORD layout = 0;
    ::GetLocaleInfoEx(Widen(PrimaryLanguage()).c_str(), LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER,
                      reinterpret_cast<wchar_t*>(&layout), sizeof(layout) / sizeof(wchar_t));
    return layout == 1;
  }();
  return fromRight;
}

namespace {

// UI thread only
bool gPreviewFromRight = false;

}  // namespace

bool LaidOutFromRight() { return ReadsFromRight() || gPreviewFromRight; }

void PreviewFromRight() { gPreviewFromRight = true; }

hstring MoneyText(int64_t nanoUsd, MoneyForm form) {
  const Money money = MoneyFor(nanoUsd, form);
  winrt::Windows::Globalization::NumberFormatting::CurrencyFormatter formatter(L"USD");
  formatter.FractionDigits(money.fractionDigits);
  formatter.IsGrouped(true);
  // a double carries 15 digits: every nano-dollar of a sum under $1,000,000
  const std::wstring amount{formatter.FormatDouble(static_cast<double>(money.nanoUsd) / 1e9)};
  const std::wstring text = Widen(money.bound) + amount;
  return ReadsFromRight() ? winrt::to_hstring(MarkedDollars(Narrow(text))) : hstring{text};
}

// ---- a row ---------------------------------------------------------------------

namespace {

// What stands under a row (Under): its lines as one button, and the chip as another,
// beside them where there is room.
class UnderView : public std::enable_shared_from_this<UnderView> {
 public:
  UnderView() {
    root_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    root_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
    root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
    lines_.Style(StyleOf(L"KitRowButtonStyle"));
    chip_.Style(StyleOf(L"KitRowButtonStyle"));
    // each as high as the other: a press anywhere in the line does one of the two
    lines_.VerticalAlignment(VerticalAlignment::Stretch);
    chip_.VerticalAlignment(VerticalAlignment::Stretch);
    chip_.HorizontalContentAlignment(HorizontalAlignment::Left);
    lines_.Content(column_->root());
    PutAt(root_, lines_, 0, 0);
    PutAt(root_, chip_, 0, 1);
  }
  // Once, after it is made: its handlers hold it weakly.
  void Build() {
    lines_.Click([weak = weak_from_this()](const IInspectable&, const RoutedEventArgs&) {
      const auto self = weak.lock();
      const std::function<void()> run = self ? self->under_.press : nullptr;
      if (run) run();
    });
    chip_.Click([weak = weak_from_this()](const IInspectable&, const RoutedEventArgs&) {
      const auto self = weak.lock();
      const std::function<void()> run = self ? self->under_.chipPress : nullptr;
      if (run) run();
    });
    root_.SizeChanged([weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
      const auto self = weak.lock();
      // the height is its own doing
      if (self && args.PreviousSize().Width != args.NewSize().Width) self->Lay();
    });
  }

  const Grid& root() const { return root_; }
  const Button& lines() const { return lines_; }
  const Button& chip() const { return chip_; }
  bool hasChip() const { return !under_.chip.empty(); }

  // What the presses do, of a snapshot that changed nothing in sight.
  void SetActs(const Under& under) {
    under_.press = under.press;
    under_.chipPress = under.chipPress;
  }
  void Show(const std::string& key, const Under& under, bool last) {
    under_ = under;
    last_ = last;
    std::vector<Item> items;
    if (under.progress) {
      items.push_back({.key = "bar", .part = ProgressLines{*under.progress, under.words, under.activity}});
    } else if (!under.words.empty()) {
      items.push_back({.key = "words", .part = Note{under.words}});
    }
    for (size_t i = 0; i < under.notes.size(); ++i) {
      if (!under.notes[i].empty()) items.push_back({.key = "note-" + std::to_string(i), .part = Note{under.notes[i]}});
    }
    column_->Show(std::move(items));
    const hstring id = hstring{L"sidecar."} + winrt::to_hstring(key);
    SetName(lines_, under.spoken);
    automation::AutomationProperties::SetAutomationId(lines_, id + L".under");
    SetShown(chip_, hasChip());
    chip_.Content(hasChip() ? MakeChip(under.chip, under.chipTone) : FrameworkElement{nullptr});
    SetName(chip_, under.chipSpoken);
    automation::AutomationProperties::SetAutomationId(chip_, id + L".chip");
    Lay();
  }

 private:
  void Lay() {
    // the least width the lines keep beside the chip
    constexpr double kLinesWidth = 160;
    const double width = root_.ActualWidth();
    const double chip = hasChip() ? WidthOfText(ChipTextStyleKey(under_.chipTone), under_.chip) + 3 * kEdge : 0;
    const bool below = hasChip() && 0 < width && width - chip < kLinesWidth * TextScale();
    const bool beside = hasChip() && !below;
    Grid::SetRow(chip_, below ? 1 : 0);
    Grid::SetColumn(chip_, below ? 0 : 1);
    Grid::SetColumnSpan(chip_, below ? 2 : 1);
    Grid::SetColumnSpan(lines_, beside ? 1 : 2);
    // the card's own corners
    const double corner = last_ ? 11 : 0;
    lines_.CornerRadius(xaml::CornerRadiusHelper::FromRadii(0, 0, hasChip() ? 0 : corner, below ? 0 : corner));
    chip_.CornerRadius(xaml::CornerRadiusHelper::FromRadii(0, 0, corner, below ? corner : 0));
  }

  Under under_;
  bool last_ = false;
  Grid root_;
  Button lines_;
  Button chip_;
  const std::shared_ptr<Column> column_ = Column::MakeHead();
};

}  // namespace

class RowView : public std::enable_shared_from_this<RowView> {
 public:
  // `inList`: Tab passes the list this row is in as one stop.
  explicit RowView(bool inList = false) : inList_(inList) {
    root_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    root_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
    root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));

    body_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    body_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    body_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    body_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    icon_ = MakeIcon(L"KitRowIconStyle", {});
    icon_.Margin(ThicknessHelper::FromLengths(0, 0, kEdge, 0));
    title_ = MakeText(L"KitBodyTextStyle");
    title_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    supporting_ = MakeText(L"KitDetailTextStyle");
    supporting_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    texts_.VerticalAlignment(VerticalAlignment::Center);
    titles_.Children().Append(title_);
    texts_.Children().Append(titles_);
    texts_.Children().Append(supporting_);
    texts_.Children().Append(under_);
    beside_.Margin(ThicknessHelper::FromLengths(kEdge, 0, 0, 0));
    beside_.VerticalAlignment(VerticalAlignment::Center);
    mark_.VerticalAlignment(VerticalAlignment::Center);
    PutAt(body_, icon_, 0, 0);
    PutAt(body_, texts_, 0, 1);
    PutAt(body_, beside_, 0, 2);
    PutAt(body_, mark_, 0, 3);

    asideHost_.VerticalAlignment(VerticalAlignment::Center);
    PutAt(root_, asideHost_, 0, 1);
    line_.Style(StyleOf(L"KitLineStyle"));
    Grid::SetColumnSpan(line_, 2);
    root_.Children().Append(line_);
  }

  const Grid& root() const { return root_; }
  const hstring& name() const { return name_; }

  void Show(const Row& given, kit::Place place, int index, int count) {
    const Row row = Steady(given);
    // most rows of a snapshot are as they were
    const bool counted = row.end.kind == End::Kind::Choice;
    const Drawn drawn{place, counted ? index : 0, counted ? count : 0, TextScale()};
    const bool same = drawn_ == drawn && LooksSame(row_, row);
    row_ = row;
    drawn_ = drawn;
    aside_.Set(row_.end.actions);
    if (below_ && row_.under) below_->SetActs(*row_.under);
    if (same) return;
    Hold(TouchOf(row));
    ShowWords();
    ShowEnd();
    ShowPlace(place, index, count);
    ShowUnder(place);
    LaySides();
  }

  bool Focus() {
    const auto control = touch_.try_as<controls::Control>();
    if (control && control.Focus(xaml::FocusState::Programmatic)) return true;
    // a row that only says something may still have a press under it
    return below_ && below_->lines().Focus(xaml::FocusState::Programmatic);
  }

 private:
  // A switch whose change is on its way (DESIGNSTYLE "Controls") is the same control
  // still, where the person put it: the focus stays on it, and its name and state are
  // still spoken, with "loading". It takes no second press.
  Row Steady(const Row& given) {
    Row row = given;
    if (row.end.kind == End::Kind::Busy && kind_ == Touch::Toggle && row.key == row_.key) {
      row.end = End{.kind = End::Kind::Switch,
                    .on = asked_.value_or(row_.end.on),
                    .toggled = row_.end.toggled,
                    .working = true};
      row.enabled = true;
    } else {
      asked_.reset();
    }
    return row;
  }

  // Its drawing gives way to a spinner after a second.
  void ShowWorking(bool working) {
    if (!working || !shownSwitch_) {
      StopWaiting();
      return;
    }
    if (wait_) return;
    wait_ = xaml::DispatcherTimer();
    wait_.Interval(std::chrono::seconds(1));
    wait_.Tick([weak = weak_from_this()](const IInspectable&, const IInspectable&) {
      if (const auto self = weak.lock()) self->ShowRing();
    });
    wait_.Start();
  }

  void ShowRing() {
    if (!wait_) return;
    wait_.Stop();
    if (ring_ || !shownSwitch_) return;
    ring_ = controls::ProgressRing();
    ring_.Width(kRingSize);
    ring_.Height(kRingSize);
    ring_.IsActive(true);
    HideFromReader(ring_);
    shownSwitch_.Opacity(0);
    mark_.Children().Append(ring_);
  }

  void StopWaiting() {
    if (wait_) wait_.Stop();
    wait_ = nullptr;
    uint32_t at = 0;
    if (ring_ && mark_.Children().IndexOf(ring_, at)) mark_.Children().RemoveAt(at);
    ring_ = nullptr;
    if (shownSwitch_) shownSwitch_.Opacity(1);
  }

  enum class Touch { Unset, None, Press, Toggle, Radio };
  // what an end is made of again for, beside its words
  struct EndForm {
    End::Kind kind = End::Kind::None;
    Dot dot{};
    Tone tone{};
    bool isAct = false;
    bool danger = false;
    bool goes = false;

    bool operator==(const EndForm&) const = default;
  };
  // what a row's look depends on beside the row
  struct Drawn {
    kit::Place place = kit::Place::Only;
    int index = 0;
    int count = 0;
    double textScale = 0;

    bool operator==(const Drawn&) const = default;
  };

  Touch TouchOf(const Row& row) const {
    switch (row.end.kind) {
      case End::Kind::Switch:
        return Touch::Toggle;
      case End::Kind::Choice:
        return row.press ? Touch::Radio : Touch::None;
      case End::Kind::Act:
        return Touch::Press;
      case End::Kind::Busy:
        // the control that asked for the change keeps the focus until it is done
        return kind_ == Touch::Unset ? (row.press ? Touch::Press : Touch::None) : kind_;
      default:
        return row.press ? Touch::Press : Touch::None;
    }
  }

  // Puts the row's words in the control its press needs, and keeps the one it has
  // while that is the right one.
  void Hold(Touch kind) {
    if (kind_ != kind) {
      kind_ = kind;
      if (touch_) {
        root_.Children().RemoveAt(0);
        if (const auto control = touch_.try_as<controls::ContentControl>()) {
          control.Content(nullptr);
        } else if (const auto still = touch_.try_as<Border>()) {
          still.Child(nullptr);
        }
      }
      if (kind == Touch::None) {
        Border still;
        still.MinHeight(kRowHeight);
        still.Padding(ThicknessHelper::FromLengths(kEdge, kSpaceXs, kEdge, kSpaceXs));
        body_.VerticalAlignment(VerticalAlignment::Center);
        still.Child(body_);
        touch_ = still;
      } else {
        controls::Primitives::ButtonBase press{nullptr};
        if (kind == Touch::Toggle) {
          press = controls::Primitives::ToggleButton();
        } else if (kind == Touch::Radio) {
          press = controls::RadioButton();
        } else {
          press = Button();
        }
        press.Content(body_);
        press.Click([weak = weak_from_this()](const IInspectable&, const RoutedEventArgs&) {
          if (const auto self = weak.lock()) self->OnPress();
        });
        touch_ = press;
      }
      Grid::SetColumn(touch_, 0);
      root_.Children().InsertAt(0, touch_);
    }
    const wchar_t* styleKey = nullptr;
    if (kind == Touch::Press) styleKey = row_.selected ? L"KitRowButtonSelectedStyle" : L"KitRowButtonStyle";
    if (kind == Touch::Toggle) styleKey = row_.selected ? L"KitRowToggleSelectedStyle" : L"KitRowToggleStyle";
    if (kind == Touch::Radio) styleKey = row_.selected ? L"KitRowRadioSelectedStyle" : L"KitRowRadioStyle";
    if (styleKey && styleKey_ != styleKey) {
      styleKey_ = styleKey;
      touch_.Style(StyleOf(styleKey));
    }
    if (const auto control = touch_.try_as<controls::Control>()) control.IsEnabled(row_.enabled);
    ShowOn();
  }

  // The control shows what the row says, not what a press did to it: the change is
  // the controller's, and its snapshot shows it.
  void ShowOn() {
    if (const auto toggle = touch_.try_as<controls::Primitives::ToggleButton>()) toggle.IsChecked(row_.end.on);
  }

  void OnPress() {
    ShowOn();
    if (row_.end.kind == End::Kind::Busy) return;
    // its own copy: what it runs may change this row
    const Row row = row_;
    if (row.end.working) return;
    if (row.end.kind == End::Kind::Switch) {
      asked_ = !row.end.on;
      if (row.end.toggled) row.end.toggled(!row.end.on);
    } else if (row.press) {
      row.press();
    } else if (row.end.kind == End::Kind::Act && !row.end.actions.empty() && row.end.actions[0].run) {
      row.end.actions[0].run();
    }
  }

  const wchar_t* TitleStyleKey() const {
    return row_.code ? L"KitRowCodeTextStyle" : row_.enabled ? L"KitBodyTextStyle" : L"KitBodyMutedTextStyle";
  }

  void ShowWords() {
    // a code is never cut, nor what the person decides by: a switch's title says what it
    // turns on
    const bool whole = row_.code || row_.whole || (row_.end.kind == End::Kind::Switch && row_.titleLines == 0);
    const int titleLines = whole ? 0 : std::max(row_.titleLines, TitleLines(TextScale()));
    title_.MaxLines(titleLines);
    title_.TextWrapping(titleLines == 1 ? xaml::TextWrapping::NoWrap : xaml::TextWrapping::Wrap);
    if (row_.code) {
      // exact text wraps by its own rule (CodeText.h)
      if (!code_) {
        code_ = CodeText::Make(TitleStyleKey());
        texts_.Children().InsertAt(1, code_->root());
      }
      code_->Show(row_.title);
    } else {
      if (titleStyle_ != TitleStyleKey()) {
        titleStyle_ = TitleStyleKey();
        title_.Style(StyleOf(titleStyle_));
      }
      SetText(title_, row_.title);
    }
    ShowPill();
    kit::SetShown(title_, !row_.code && !row_.title.empty());
    if (code_) kit::SetShown(code_->root(), row_.code);
    // with the last fact once its width is known (LaySides)
    all_ = row_.ifRoom.empty() ? row_.supporting
                               : winrt::to_hstring(JoinFacts({Narrow(row_.supporting), Narrow(row_.ifRoom)}));
    SetText(supporting_, row_.supporting);
    supporting_.MaxLines(row_.supportingLines);
    if (supportingTone_ != row_.supportingTone) {
      supportingTone_ = row_.supportingTone;
      supporting_.Style(
          StyleOf(supportingTone_ == Tone::Neutral ? L"KitDetailTextStyle" : ChipTextStyleKey(supportingTone_)));
      supporting_.TextWrapping(xaml::TextWrapping::Wrap);
    }
    kit::SetShown(supporting_, !row_.supporting.empty());
    icon_.Glyph(row_.glyph);
    kit::SetShown(icon_, !row_.glyph.empty());

    // one stop for a screen reader: the title, what supports it, and the end
    const bool endSpoken = row_.end.kind != End::Kind::None && row_.end.kind != End::Kind::Menu;
    hstring end = !endSpoken ? hstring{} : row_.end.spoken.empty() ? row_.end.text : row_.end.spoken;
    if (IsAct()) end = row_.end.actions[0].label;
    const bool named = !row_.spoken.empty();
    name_ = JoinSpoken({named ? row_.spoken : row_.title, named ? hstring{} : row_.pill.text,
                         row_.describes ? hstring{} : row_.supporting, row_.ifRoom, end});
    if (row_.end.working) name_ = JoinSpoken({name_, Loc("loading")});
    const FrameworkElement title = row_.code ? code_->words() : FrameworkElement(title_);
    if (kind_ == Touch::None) {
      SetName(touch_, {});
      SetName(title, name_);
      automation::AutomationProperties::SetAccessibilityView(title, peers::AccessibilityView::Content);
    } else {
      SetName(touch_, name_);
      HideFromReader(title);
    }
    HideFromReader(supporting_);
    automation::AutomationProperties::SetHelpText(touch_, row_.describes ? row_.supporting : hstring{});
    // a list uses a row's element again for another row
    const bool isNews = !row_.says.empty() && saidRow_ == row_.key && said_ != row_.says;
    saidRow_ = row_.key;
    said_ = row_.says;
    if (isNews) Announce(kind_ == Touch::None ? title : touch_);
    automation::AutomationProperties::SetAutomationId(touch_, hstring{L"sidecar."} + winrt::to_hstring(row_.key));
    automation::AutomationProperties::SetItemStatus(touch_, row_.selected ? Loc("adv_selected") : hstring{});
  }

  // The title's pill, which the row's name says.
  void ShowPill() {
    if (shownPill_ == row_.pill) return;
    shownPill_ = row_.pill;
    if (1 < titles_.Children().Size()) titles_.Children().RemoveAtEnd();
    if (row_.pill.text.empty()) return;
    const FrameworkElement pill = MakePill(row_.pill);
    HideFromReader(pill.as<Border>().Child());
    titles_.Children().Append(pill);
  }

  // The row's one action, which a press anywhere on it does: its end is only its words.
  bool IsAct() const { return row_.end.kind == End::Kind::Act && !row_.press && !row_.end.actions.empty(); }
  const hstring& EndText() const { return IsAct() ? row_.end.actions[0].label : row_.end.text; }
  const wchar_t* EndStyleKey() const {
    if (!IsAct()) return L"KitDetailTextStyle";
    return row_.end.actions[0].danger ? L"KitActionDangerTextStyle" : L"KitActionTextStyle";
  }

  void ShowEnd() {
    const End& end = row_.end;
    const EndForm form{.kind = end.kind,
                       .dot = end.dot,
                       .tone = end.tone,
                       .isAct = IsAct(),
                       .danger = IsAct() && end.actions[0].danger,
                       .goes = end.goes};
    if (endForm_ == form) {
      if (words_) {
        SetText(words_, EndText());
        kit::SetShown(endWords_, !EndText().empty());
      }
    } else {
      endForm_ = form;
      StopWaiting();
      beside_.Children().Clear();
      under_.Children().Clear();
      mark_.Children().Clear();
      words_ = nullptr;
      endWords_ = nullptr;
      MakeEnd(end);
    }
    if (const auto toggle = shownSwitch_) {
      toggle.IsOn(end.on);
      toggle.IsEnabled(row_.enabled);
    }
    ShowWorking(end.working);
    if (check_) check_.Opacity(end.on ? 1 : 0);
    ShowAside(end);
  }

  void AddChevron() {
    FontIcon chevron = MakeIcon(L"KitChevronStyle", kGlyphChevron);
    chevron.MirroredWhenRightToLeft(true);
    mark_.Children().Append(chevron);
  }

  void MakeEnd(const End& end) {
    shownSwitch_ = nullptr;
    check_ = nullptr;
    switch (end.kind) {
      case End::Kind::Go: {
        words_ = MakeText(L"KitDetailTextStyle", end.text);
        endWords_ = words_;
        AddChevron();
        break;
      }
      case End::Kind::Value:
        words_ = MakeText(L"KitDetailTextStyle", end.text);
        endWords_ = words_;
        break;
      case End::Kind::Status:
        words_ = MakeText(L"KitDetailTextStyle", end.text);
        endWords_ = MakeStatus(end.dot, words_);
        if (end.goes) AddChevron();
        break;
      case End::Kind::Chip: {
        const FrameworkElement chip = MakeChip(end.text, end.tone);
        words_ = chip.as<Border>().Child().as<TextBlock>();
        endWords_ = chip;
        break;
      }
      case End::Kind::Switch: {
        // the row is the switch; this one only shows it
        controls::ToggleSwitch shown;
        shown.Style(StyleOf(L"UrSwitchToggleStyle"));
        shown.IsHitTestVisible(false);
        shown.IsTabStop(false);
        // its template is 154 wide, words or none: without this the switch stands far from the row's end
        shown.Width(kSwitchWidth);
        HideFromReader(shown);
        mark_.Children().Append(shown);
        shownSwitch_ = shown;
        break;
      }
      case End::Kind::Act:
        // beside a press of the row's own it is a button, at the end (ShowAside)
        if (!IsAct()) break;
        words_ = MakeText(EndStyleKey(), EndText());
        endWords_ = words_;
        break;
      case End::Kind::Choice: {
        check_ = MakeIcon(L"KitCheckStyle", kGlyphCheck);
        mark_.Children().Append(check_);
        break;
      }
      case End::Kind::Busy: {
        controls::ProgressRing ring;
        ring.Width(kRingSize);
        ring.Height(kRingSize);
        ring.IsActive(true);
        HideFromReader(ring);
        mark_.Children().Append(ring);
        break;
      }
      default:
        break;
    }
    // without a mark the words end where the row's line does
    mark_.Margin(ThicknessHelper::FromLengths(mark_.Children().Size() == 0 ? 0 : kSpaceM, 0, 0, 0));
    if (words_) HideFromReader(words_);
    if (endWords_) {
      kit::SetShown(endWords_, !EndText().empty());
      beside_.Children().Append(endWords_);
      isUnder_ = false;
    }
  }

  // The buttons a row has beside its own press.
  void ShowAside(const End& end) {
    FillAside(end);
    asideHost_.Margin(ThicknessHelper::FromLengths(0, 0, asideHost_.Children().Size() == 0 ? 0 : kSpaceXs, 0));
  }

  void FillAside(const End& end) {
    if (end.kind == End::Kind::Menu) {
      Refill(asideHost_, {MakeMenuButton(aside_.Live())});
      return;
    }
    if (end.kind != End::Kind::Act || end.actions.empty() || IsAct()) {
      asideHost_.Children().Clear();
      return;
    }
    Refill(asideHost_, {MakeButton(aside_.Live()[0], Weight::Text)});
  }

  void ShowPlace(kit::Place place, int index, int count) {
    kit::SetShown(line_, place == kit::Place::Middle || place == kit::Place::Last);
    const double top = place == kit::Place::Only || place == kit::Place::First ? 11 : 0;
    const double bottom = !row_.under && (place == kit::Place::Only || place == kit::Place::Last) ? 11 : 0;
    if (const auto control = touch_.try_as<controls::Control>()) {
      control.CornerRadius(xaml::CornerRadiusHelper::FromRadii(top, top, bottom, bottom));
    }
    if (kind_ == Touch::Radio) {
      automation::AutomationProperties::SetPositionInSet(touch_, index + 1);
      automation::AutomationProperties::SetSizeOfSet(touch_, count);
    }
    if (!sized_) {
      sized_ = true;
      body_.SizeChanged([weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
        const auto self = weak.lock();
        // the height is this row's own doing
        if (self && args.PreviousSize().Width != args.NewSize().Width) self->LaySides();
      });
    }
  }

  // What stands under the row. An element that drew a row with it may draw one without,
  // which has none of it: not its lines, their busy dot or their presses.
  void ShowUnder(kit::Place place) {
    if (!row_.under) {
      uint32_t at = 0;
      if (below_ && root_.Children().IndexOf(below_->root(), at)) root_.Children().RemoveAt(at);
      below_.reset();
      return;
    }
    if (!below_) {
      below_ = std::make_shared<UnderView>();
      below_->Build();
      Grid::SetRow(below_->root(), 1);
      Grid::SetColumnSpan(below_->root(), 2);
      root_.Children().Append(below_->root());
      if (inList_) WalkByArrows();
    }
    below_->Show(row_.key, *row_.under, place == kit::Place::Only || place == kit::Place::Last);
    if (inList_) RestStops();
  }

  // Whether the row's own control takes the focus: not where it has none, or is off.
  bool TakesFocus() const {
    const auto press = touch_.try_as<controls::Control>();
    return press && press.IsEnabled();
  }
  // What stands under the row is a stop only while it has the focus. Where the row
  // itself can't have it, the lines are the way in, and stay one.
  void RestStops() {
    if (!below_) return;
    const Button& lines = below_->lines();
    const Button& chip = below_->chip();
    // one that has the focus would lose it with its stop
    if (!TakesFocus() || lines.FocusState() == xaml::FocusState::Unfocused) lines.IsTabStop(!TakesFocus());
    if (chip.FocusState() == xaml::FocusState::Unfocused) chip.IsTabStop(false);
  }

  // In a list the arrows go to what stands under the row, and only from the row itself:
  // up and down go from row to row, past it.
  void WalkByArrows() {
    for (const Button& press : {below_->lines(), below_->chip()}) {
      press.LostFocus([weak = weak_from_this()](const IInspectable&, const RoutedEventArgs&) {
        if (const auto self = weak.lock()) self->RestStops();
      });
    }
    if (walks_) return;
    walks_ = true;
    root_.KeyDown([weak = weak_from_this()](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
      const auto self = weak.lock();
      if (self && self->below_ && self->Walk(args.Key())) args.Handled(true);
    });
  }

  std::vector<controls::Control> Stops() const {
    std::vector<controls::Control> stops;
    if (TakesFocus()) stops.push_back(touch_.as<controls::Control>());
    for (const UIElement& button : asideHost_.Children()) stops.push_back(button.as<controls::Control>());
    stops.push_back(below_->lines());
    if (below_->hasChip()) stops.push_back(below_->chip());
    return stops;
  }

  bool Walk(winrt::Windows::System::VirtualKey key) {
    using Key = winrt::Windows::System::VirtualKey;
    const std::vector<controls::Control> stops = Stops();
    size_t at = stops.size();
    for (size_t i = 0; i < stops.size(); ++i) {
      if (stops[i].FocusState() != xaml::FocusState::Unfocused) at = i;
    }
    // the focus is in something one of them opened, such as the menu
    if (at == stops.size()) return false;
    const auto go = [&stops](size_t to) {
      stops[to].IsTabStop(true);
      return stops[to].Focus(xaml::FocusState::Keyboard);
    };
    if (key == Key::Up || key == Key::Down) {
      if (at == 0 || !go(0)) return false;
      xaml::Input::FindNextElementOptions options;
      options.SearchRoot(root_.XamlRoot().Content());
      xaml::Input::FocusManager::TryMoveFocus(
          key == Key::Up ? xaml::Input::FocusNavigationDirection::Up : xaml::Input::FocusNavigationDirection::Down,
          options);
      return true;
    }
    std::optional<StopKey> stopKey;
    if (key == Key::Escape) stopKey = StopKey::Leave;
    if (key == Key::Right) stopKey = LaidOutFromRight() ? StopKey::TowardsStart : StopKey::TowardsEnd;
    if (key == Key::Left) stopKey = LaidOutFromRight() ? StopKey::TowardsEnd : StopKey::TowardsStart;
    const std::optional<size_t> to = stopKey ? NextStop(at, stops.size(), *stopKey) : std::nullopt;
    return to && go(*to);
  }

  // An end too long to stand beside the title goes whole under it, and the line's last
  // fact shows where there is room for all of it.
  void LaySides() {
    const double width = body_.ActualWidth();
    if (width <= 0) return;
    const double lead = row_.glyph.empty() ? 0 : 24 + kEdge;
    const double mark = mark_.Children().Size() == 0 ? 0 : mark_.ActualWidth() + 12;
    double room = width - lead - mark;
    if (endWords_) {
      const double pill =
          row_.pill.text.empty() ? 0 : kTight + 2 * 9 + WidthOfText(PillTextStyleKey(row_.pill.tone), row_.pill.text);
      const double start = std::max(WidthOfText(TitleStyleKey(), row_.title) + pill,
                                    WidthOfText(L"KitDetailTextStyle", row_.supporting));
      double end = WidthOfText(EndStyleKey(), EndText());
      if (row_.end.kind == End::Kind::Status || row_.end.kind == End::Kind::Chip) end += kEdge;
      const bool under = SplitFor(start, end, kEdge, room) == Split::Under;
      if (under != isUnder_) {
        isUnder_ = under;
        (under ? beside_ : under_).Children().Clear();
        (under ? under_ : beside_).Children().Append(endWords_);
      }
      if (!under && 0 < end) room -= end + kEdge;
    }
    if (row_.ifRoom.empty()) return;
    SetText(supporting_, WidthOfText(L"KitDetailTextStyle", all_) <= room ? all_ : row_.supporting);
  }

  Row row_;
  Grid root_;
  Border line_;
  Grid body_;
  FontIcon icon_{nullptr};
  StackPanel texts_;
  // the title with its pill
  const controls::Panel titles_ = winrt::make<PillPanel>(kTight);
  Pill shownPill_;
  // the title stands in one of these two
  TextBlock title_{nullptr};
  std::shared_ptr<CodeText> code_;
  TextBlock supporting_{nullptr};
  Tone supportingTone_ = Tone::Neutral;
  // the end's words stand in one of these two
  Grid beside_;
  Grid under_;
  Grid mark_;
  Grid asideHost_;
  LiveActions aside_;
  std::optional<Drawn> drawn_;
  hstring name_;
  // what it does, as it was drawn last, and of which row
  hstring said_;
  std::string saidRow_;
  // the supporting line with the last fact
  hstring all_;
  Touch kind_ = Touch::Unset;
  FrameworkElement touch_{nullptr};
  const wchar_t* styleKey_ = nullptr;
  // the title's, by its key
  const wchar_t* titleStyle_ = nullptr;
  TextBlock words_{nullptr};
  FrameworkElement endWords_{nullptr};
  controls::ToggleSwitch shownSwitch_{nullptr};
  // a switch on its way: what the person asked for, and the second before its spinner
  std::optional<bool> asked_;
  xaml::DispatcherTimer wait_{nullptr};
  controls::ProgressRing ring_{nullptr};
  FontIcon check_{nullptr};
  std::optional<EndForm> endForm_;
  bool isUnder_ = false;
  bool sized_ = false;
  const bool inList_;
  bool walks_ = false;
  // what stands under the row, null for none
  std::shared_ptr<UnderView> below_;
};

std::shared_ptr<RowView> MakeRowView(bool inList) { return std::make_shared<RowView>(inList); }
FrameworkElement RootOf(const std::shared_ptr<RowView>& view) { return view->root(); }
hstring NameOf(const std::shared_ptr<RowView>& view) { return view->name(); }
void ShowRow(const std::shared_ptr<RowView>& view, const Row& row, Place place, int index, int count) {
  view->Show(row, place, index, count);
}

// ---- a group -------------------------------------------------------------------

GroupView::GroupView(Surface surface) {
  card_.Style(StyleOf(surface == Surface::Sheet ? L"KitSheetCardStyle" : L"KitCardStyle"));
  card_.Child(rows_);
}

void GroupView::Show(const std::vector<Row>& rows) {
  views_.Show(
      rows, [](const Row& row) -> const std::string& { return row.key; },
      [](const Row&) { return MakeRowView(); },
      [this](size_t at, const std::shared_ptr<RowView>& view) {
        rows_.Children().InsertAt(static_cast<uint32_t>(at), view->root());
      },
      [this](size_t at) { rows_.Children().RemoveAt(static_cast<uint32_t>(at)); });
  const int count = static_cast<int>(rows.size());
  for (int i = 0; i < count; ++i) {
    views_.entries()[static_cast<size_t>(i)].view->Show(rows[static_cast<size_t>(i)], PlaceOf(i, count), i, count);
  }
}

bool GroupView::Focus(const std::string& key) {
  const std::shared_ptr<RowView>* view = views_.Find(key);
  return view && (*view)->Focus();
}

FrameworkElement GroupView::At(const std::string& key) {
  const std::shared_ptr<RowView>* view = views_.Find(key);
  return view ? RootOf(*view) : nullptr;
}

// ---- a column's items ----------------------------------------------------------

// What a view needs to know of the pane it is in.
struct Pane {
  Surface surface = Surface::Page;
  bool wide = false;
};

class ItemView {
 public:
  virtual ~ItemView() = default;
  virtual FrameworkElement root() const = 0;
  virtual void Show(const Item& item, const Pane& pane) = 0;
  virtual bool Focus(const std::string&) { return false; }
  // The element of one of its rows, null for none.
  virtual FrameworkElement At(const std::string&) { return nullptr; }
  // The part that grows into what is left of the page, null for none, and its height.
  virtual FrameworkElement Filler() const { return nullptr; }
  virtual void SetFill(double) {}

 protected:
  // A handler of the view's own controls, which may still call after it is gone:
  // some of XAML's events come a turn later.
  template <class Handler>
  auto Living(Handler handler) const {
    return [alive = std::weak_ptr<bool>(alive_), handler = std::move(handler)](const auto& sender,
                                                                              const auto& args) {
      if (!alive.expired()) handler(sender, args);
    };
  }

 private:
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

namespace {

class SectionTitleView final : public ItemView {
 public:
  SectionTitleView() {
    root_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    root_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    text_ = MakeText(L"KitSectionTextStyle");
    PutAt(root_, text_, 0, 0);
    PutAt(root_, actionHost_, 0, 1);
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<SectionTitle>(item.part);
    SetText(text_, part.text);
    if (!action_.Set(part.action ? std::vector<Action>{*part.action} : std::vector<Action>{})) return;
    std::vector<FrameworkElement> buttons;
    for (const Action& action : action_.Live()) buttons.push_back(MakeButton(action, Weight::Text));
    Refill(actionHost_, buttons);
  }

 private:
  Grid root_;
  TextBlock text_{nullptr};
  Grid actionHost_;
  LiveActions action_;
};

class GroupItemView final : public ItemView {
 public:
  explicit GroupItemView(Surface surface) : group_(surface) {}
  FrameworkElement root() const override { return group_.root(); }
  void Show(const Item& item, const Pane&) override { group_.Show(std::get<Group>(item.part).rows); }
  bool Focus(const std::string& key) override { return group_.Focus(key); }
  FrameworkElement At(const std::string& key) override { return group_.At(key); }

 private:
  GroupView group_;
};

class WordsView final : public ItemView {
 public:
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane& pane) override {
    if (const auto* note = std::get_if<Note>(&item.part)) {
      Write(note->text, L"KitDetailTextStyle");
      return;
    }
    const auto& words = std::get<Words>(item.part);
    switch (words.use) {
      case WordsUse::Heading:
        return Write(words.text, L"KitHeadingTextStyle");
      case WordsUse::Figure:
        return Write(words.text, L"KitFigureTextStyle");
      case WordsUse::Code:
        return WriteCode(words.text, pane.surface);
      case WordsUse::Body:
        return Write(words.text, L"KitBodyTextStyle");
    }
  }

 private:
  void Write(const hstring& text, const wchar_t* styleKey) {
    if (styleKey_ != styleKey) {
      styleKey_ = styleKey;
      text_.Style(StyleOf(styleKey));
      root_.Style(nullptr);
      root_.Child(text_);
    }
    SetText(text_, text);
  }
  void WriteCode(const hstring& text, Surface surface) {
    if (!code_) code_ = CodeText::Make();
    if (root_.Child() != code_->root()) {
      styleKey_ = nullptr;
      root_.Style(StyleOf(surface == Surface::Sheet ? L"KitSheetCodeStyle" : L"KitCodeStyle"));
      root_.Child(code_->root());
    }
    code_->Show(text);
  }

  const wchar_t* styleKey_ = nullptr;
  Border root_;
  TextBlock text_;
  std::shared_ptr<CodeText> code_;
};

class FactsView final : public ItemView {
 public:
  explicit FactsView(Surface surface) {
    root_.Style(StyleOf(surface == Surface::Sheet ? L"KitSheetCardStyle" : L"KitCardStyle"));
    root_.Padding(ThicknessHelper::FromLengths(kEdge, kSpaceM, kEdge, kSpaceM));
    lines_.Spacing(kTight);
    lines_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
      if (args.PreviousSize().Width != args.NewSize().Width) Split();
    }));
    root_.Child(lines_);
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const std::vector<Fact> before = std::exchange(facts_, std::get<Facts>(item.part).facts);
    while (facts_.size() < values_.size()) {
      values_.pop_back();
      places_.pop_back();
      lines_.Children().RemoveAtEnd();
    }
    while (values_.size() < facts_.size()) {
      Grid line;
      line.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
      line.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
      line.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
      line.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
      const TextBlock label = MakeText(L"KitDetailTextStyle");
      // the value's name begins with it
      HideFromReader(label);
      PutAt(line, label, 0, 0);
      TextBlock value = MakeText(L"KitDetailStrongTextStyle");
      value.IsTextSelectionEnabled(true);
      const controls::Panel withPill = winrt::make<PillPanel>(kTight);
      withPill.Children().Append(value);
      PutAt(line, withPill, 0, 1);
      lines_.Children().Append(line);
      values_.push_back(value);
      places_.push_back(withPill);
    }
    for (size_t i = 0; i < facts_.size(); ++i) {
      SetText(lines_.Children().GetAt(static_cast<uint32_t>(i)).as<Grid>().Children().GetAt(0).as<TextBlock>(),
              facts_[i].label);
      if (facts_[i].code != (i < before.size() && before[i].code)) values_[i].Style(StyleOf(ValueStyleKey(facts_[i])));
      SetText(values_[i], facts_[i].value);
      // the value alone says nothing
      SetName(values_[i], JoinSpoken({facts_[i].label, facts_[i].value, facts_[i].pill.text}));
      if (facts_[i].pill == (i < before.size() ? before[i].pill : Pill{})) continue;
      const auto children = places_[i].Children();
      if (1 < children.Size()) children.RemoveAtEnd();
      if (facts_[i].pill.text.empty()) continue;
      const FrameworkElement pill = MakePill(facts_[i].pill);
      HideFromReader(pill.as<Border>().Child());
      children.Append(pill);
    }
    Split();
  }

 private:
  static const wchar_t* ValueStyleKey(const Fact& fact) {
    return fact.code ? L"KitFactCodeTextStyle" : L"KitDetailStrongTextStyle";
  }
  void Split() {
    const double width = lines_.ActualWidth();
    if (width <= 0) return;
    for (size_t i = 0; i < facts_.size(); ++i) {
      const kit::Pill& pill = facts_[i].pill;
      const double pillWidth =
          pill.text.empty() ? 0 : kTight + 2 * 9 + WidthOfText(PillTextStyleKey(pill.tone), pill.text);
      const bool under = SplitFor(WidthOfText(L"KitDetailTextStyle", facts_[i].label),
                                  WidthOfText(ValueStyleKey(facts_[i]), facts_[i].value) + pillWidth, kEdge,
                                  width) == kit::Split::Under;
      const controls::Panel& place = places_[i];
      Grid::SetRow(place, under ? 1 : 0);
      Grid::SetColumn(place, under ? 0 : 1);
      Grid::SetColumnSpan(place, under ? 2 : 1);
      place.Margin(ThicknessHelper::FromLengths(under ? 0 : kEdge, 0, 0, 0));
    }
  }

  Border root_;
  StackPanel lines_;
  std::vector<Fact> facts_;
  std::vector<TextBlock> values_;
  // what holds each value and its pill: Parent() can be null before the page is shown
  std::vector<controls::Panel> places_;
};

class AttentionView final : public ItemView {
 public:
  AttentionView() {
    root_.Style(StyleOf(L"KitAttentionStyle"));
    StackPanel content;
    content.Spacing(kTight);
    title_ = MakeText(L"KitAttentionTitleTextStyle");
    text_ = MakeText(L"KitDetailStrongTextStyle");
    well_.Style(StyleOf(L"KitPanelStyle"));
    well_.Child(command_->root());
    for (const UIElement& element : {UIElement{title_}, UIElement{text_}, UIElement{well_}, UIElement{bar_.root()}}) {
      content.Children().Append(element);
    }
    root_.Child(content);
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane& pane) override {
    const auto& part = std::get<Attention>(item.part);
    const bool sheet = pane.surface == Surface::Sheet;
    root_.Style(StyleOf(sheet ? L"KitSheetAttentionStyle" : L"KitAttentionStyle"));
    well_.Style(StyleOf(sheet ? L"KitSheetPanelStyle" : L"KitPanelStyle"));
    SetText(title_, part.title);
    SetText(text_, part.text);
    SetShown(text_, !part.text.empty());
    command_->Show(part.command);
    SetShown(well_, !part.command.empty());
    bar_.Show(part.actions, Weight::Secondary, part.equal);
    SetShown(bar_.root(), !part.actions.empty());
  }

 private:
  Border root_;
  TextBlock title_{nullptr};
  TextBlock text_{nullptr};
  Border well_;
  const std::shared_ptr<CodeText> command_ = CodeText::Make();
  ActionBar bar_;
};

class ProgressView final : public ItemView {
 public:
  ProgressView() {
    root_.Spacing(kTight);
    // drawn by hand, and read from the platform's own bar over it, unseen
    spoken_.Opacity(0);
    spoken_.IsHitTestVisible(false);
    spoken_.Maximum(1);
    Grid stack;
    stack.Children().Append(bar_);
    stack.Children().Append(spoken_);
    words_ = MakeText(L"KitDetailTextStyle");
    activity_ = MakeText(L"KitDetailTextStyle");
    activityLine_ = MakeStatus(Dot::Working, activity_);
    root_.Children().Append(stack);
    root_.Children().Append(words_);
    root_.Children().Append(activityLine_);
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<ProgressLines>(item.part);
    Draw(part.progress);
    const std::optional<double> share = part.progress.Share();
    spoken_.IsIndeterminate(!share);
    if (share) spoken_.Value(*share);
    SetName(spoken_, JoinSpoken({part.words, part.activity}));
    SetText(words_, part.words);
    HideFromReader(words_);
    SetShown(words_, !part.words.empty());
    SetText(activity_, part.activity);
    HideFromReader(activity_);
    SetShown(activityLine_, !part.activity.empty());
  }

 private:
  void Draw(const Progress& progress) {
    bar_.Children().Clear();
    bar_.ColumnDefinitions().Clear();
    if (progress.form == ProgressForm::Indefinite) {
      Border endless;
      endless.Style(StyleOf(L"KitTrackEndlessStyle"));
      bar_.Children().Append(endless);
      return;
    }
    bar_.ColumnSpacing(kSegmentGap);
    for (size_t i = 0; i < progress.parts.size(); ++i) {
      bar_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
      PutAt(bar_, MakeTrack(progress.parts[i]), 0, static_cast<int>(i));
    }
  }

  StackPanel root_;
  Grid bar_;
  controls::ProgressBar spoken_;
  TextBlock words_{nullptr};
  TextBlock activity_{nullptr};
  FrameworkElement activityLine_{nullptr};
};

class StripView final : public ItemView {
 public:
  StripView() {
    root_.Spacing(kTight);
    bar_.ColumnSpacing(kSegmentGap);
    HideFromReader(bar_);
    root_.Children().Append(bar_);
    root_.Children().Append(legend_);
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& states = std::get<Strip>(item.part).states;
    bar_.Children().Clear();
    bar_.ColumnDefinitions().Clear();
    legend_.Children().Clear();
    std::vector<int64_t> counts;
    for (const StripState& state : states) counts.push_back(state.count);
    const std::vector<double> shares = StripShares(counts);
    int column = 0;
    for (size_t i = 0; i < states.size(); ++i) {
      if (shares[i] <= 0) continue;
      bar_.ColumnDefinitions().Append(ColumnOf(shares[i], GridUnitType::Star));
      Border segment;
      segment.Style(StyleOf(StripStyleKey(states[i].tone)));
      PutAt(bar_, segment, 0, column++);
      TextBlock label = MakeText(L"KitDetailTextStyle", states[i].label);
      Border swatch;
      swatch.Style(StyleOf(StripStyleKey(states[i].tone)));
      swatch.Width(kDotSize);
      swatch.VerticalAlignment(VerticalAlignment::Center);
      StackPanel entry;
      entry.Orientation(controls::Orientation::Horizontal);
      entry.Spacing(kSpaceXs);
      entry.Children().Append(swatch);
      entry.Children().Append(label);
      legend_.Children().Append(entry);
    }
  }

 private:
  StackPanel root_;
  Grid bar_;
  controls::Panel legend_ = winrt::make<FlowPanel>(12.0, 4.0);
};

class ActionsView final : public ItemView {
 public:
  FrameworkElement root() const override { return bar_.root(); }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<Actions>(item.part);
    const Weight first = part.text ? Weight::Text : part.primary ? Weight::Primary : Weight::Secondary;
    bar_.Show(part.actions, first, part.equal, part.folded);
  }

 private:
  ActionBar bar_;
};

// The frame round a box is the field's edge: the box shows none, nor the line the
// platform draws under a focused text.
void TakeEdge(const controls::Control& box) {
  box.HorizontalAlignment(HorizontalAlignment::Stretch);
  box.Resources().Insert(winrt::box_value(L"TextControlBorderThemeThicknessFocused"),
                         winrt::box_value(ThicknessHelper::FromUniformLength(0)));
  // the template keeps 32 for the text and starts it at the top
  box.Padding(ThicknessHelper::FromLengths(0, kFieldInset, 0, kFieldInset));
}

class SearchView final : public ItemView {
 public:
  SearchView() {
    box_.Style(StyleOf(L"UrPaneSearchStyle"));
    TakeEdge(box_);
    FontIcon glyph;
    glyph.Style(StyleOf(L"KitSearchIconStyle"));
    Grid line;
    line.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    line.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    line.ColumnSpacing(kTight);
    PutAt(line, glyph, 0, 0);
    PutAt(line, box_, 0, 1);
    frame_.Style(StyleOf(L"KitSearchFrameStyle"));
    frame_.Child(line);
    box_.GotFocus(Living([this](const IInspectable&, const RoutedEventArgs&) {
      frame_.Style(StyleOf(L"KitSearchFrameFocusedStyle"));
    }));
    box_.LostFocus(Living([this](const IInspectable&, const RoutedEventArgs&) {
      frame_.Style(StyleOf(L"KitSearchFrameStyle"));
    }));
    box_.TextChanged(Living([this](const IInspectable&, const controls::TextChangedEventArgs&) {
      // the event comes a turn after the text, so what this wrote itself is told
      // apart by its words
      const std::string text = winrt::to_string(box_.Text());
      if (text == told_) return;
      told_ = text;
      const std::function<void(std::string)> changed = changed_;
      if (changed) changed(text);
    }));
  }
  FrameworkElement root() const override { return frame_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<Search>(item.part);
    key_ = item.key;
    changed_ = part.changed;
    box_.PlaceholderText(part.name);
    SetName(box_, part.name);
    if (box_.FocusState() != xaml::FocusState::Unfocused || box_.Text() == part.query) return;
    told_ = winrt::to_string(part.query);
    box_.Text(part.query);
  }
  bool Focus(const std::string& key) override {
    return key == key_ && box_.Focus(xaml::FocusState::Programmatic);
  }

 private:
  Border frame_;
  controls::TextBox box_;
  std::string key_;
  std::function<void(std::string)> changed_;
  // the query the controller has
  std::string told_;
};

class FieldView final : public ItemView {
 public:
  explicit FieldView(bool secret) {
    root_.Spacing(kSpaceXs);
    label_ = MakeText(L"KitDetailTextStyle");
    line_ = MakeText(L"KitDetailTextStyle");
    line_.VerticalAlignment(VerticalAlignment::Center);
    suffix_ = MakeText(L"KitBodyMutedTextStyle");
    suffix_.VerticalAlignment(VerticalAlignment::Center);
    // as far from the edge as the text is where nothing stands after it; a button stands closer
    suffix_.Margin(ThicknessHelper::FromLengths(0, 0, kTight, 0));
    Grid line;
    line.ColumnSpacing(kTight);
    line.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    line.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    PutAt(line, suffix_, 0, 1);
    if (secret) {
      hidden_ = controls::PasswordBox();
      hidden_.Style(StyleOf(L"KitFieldSecretStyle"));
      hidden_.PasswordRevealMode(controls::PasswordRevealMode::Hidden);
      hidden_.PasswordChanged(Living([this](const IInspectable&, const RoutedEventArgs&) { OnText(); }));
      box_ = hidden_;
      controls::Primitives::ToggleButton show;
      show.Style(StyleOf(L"KitFieldShowStyle"));
      show.Content(winrt::box_value(hstring{kGlyphShow}));
      SetName(show, Loc("show"));
      controls::ToolTipService::SetToolTip(show, winrt::box_value(Loc("show")));
      show.Click(Living([this](const IInspectable& sender, const RoutedEventArgs&) {
        const auto on = sender.as<controls::Primitives::ToggleButton>().IsChecked();
        hidden_.PasswordRevealMode(on && on.Value() ? controls::PasswordRevealMode::Visible
                                                    : controls::PasswordRevealMode::Hidden);
      }));
      PutAt(line, show, 0, 1);
    } else {
      text_ = controls::TextBox();
      text_.Style(StyleOf(L"KitFieldTextStyle"));
      text_.TextChanged(Living([this](const IInspectable&, const controls::TextChangedEventArgs&) { OnText(); }));
      box_ = text_;
    }
    TakeEdge(box_);
    PutAt(line, box_, 0, 0);
    frame_.Child(line);
    box_.GotFocus(Living([this](const IInspectable&, const RoutedEventArgs&) { ShowEdge(true); }));
    box_.LostFocus(Living([this](const IInspectable&, const RoutedEventArgs&) {
      ShowEdge(false);
      const std::function<void()> left = left_;
      if (left) left();
    }));
    box_.KeyDown(Living([this](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
      if (args.Key() != winrt::Windows::System::VirtualKey::Enter || !entered_) return;
      args.Handled(true);
      const std::function<void()> entered = entered_;
      entered();
    }));
    under_.ColumnSpacing(kTight);
    under_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    under_.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    PutAt(under_, line_, 0, 0);
    PutAt(under_, helpHost_, 0, 1);
    for (const UIElement& element : {UIElement{label_}, UIElement{frame_}, UIElement{under_}}) {
      root_.Children().Append(element);
    }
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<Field>(item.part);
    key_ = item.key;
    edited_ = part.edited;
    entered_ = 1 < part.lines ? nullptr : part.entered;
    left_ = part.left;
    SetText(label_, part.label);
    HideFromReader(label_);
    SetName(box_, part.suffix.empty() ? part.label : JoinSpoken({part.label, part.suffix}));
    SetText(suffix_, part.suffix);
    HideFromReader(suffix_);
    SetShown(suffix_, !part.suffix.empty());
    automation::AutomationProperties::SetAutomationId(box_, hstring{L"sidecar."} + winrt::to_hstring(item.key));
    box_.IsEnabled(part.enabled);
    if (text_ && part.exact) {
      text_.IsSpellCheckEnabled(false);
      text_.IsTextPredictionEnabled(false);
    }
    if (text_ && keys_ != part.keys) {
      keys_ = part.keys;
      xaml::Input::InputScopeName name;
      name.NameValue(keys_ == Keys::Address  ? xaml::Input::InputScopeNameValue::EmailSmtpAddress
                     : keys_ == Keys::Digits ? xaml::Input::InputScopeNameValue::Digits
                                             : xaml::Input::InputScopeNameValue::Default);
      xaml::Input::InputScope scope;
      scope.Names().Append(name);
      text_.InputScope(scope);
    }
    if (hidden_) {
      hidden_.PlaceholderText(part.placeholder);
    } else {
      text_.PlaceholderText(part.placeholder);
      const bool many = 1 < part.lines;
      text_.AcceptsReturn(many);
      text_.TextWrapping(many ? xaml::TextWrapping::Wrap : xaml::TextWrapping::NoWrap);
      // a line of the text is 20 high, and 14 stand round them
      least_ = many ? part.lines * 20.0 * ScaleOfText() + 14 : 0;
      fills_ = many && part.fills;
      if (!fills_) filled_ = 0;
      text_.MinHeight(std::max(least_, filled_));
    }
    if (fill_ != part.fill) {
      fill_ = part.fill;
      Fill(part.text, part.startsAbove);
    }
    const bool wrong = part.wrong || (part.tone == Tone::Danger && !part.line.empty());
    wrong_ = wrong;
    automation::AutomationProperties::SetIsDataValidForForm(box_, !wrong);
    if (tone_ != part.tone) {
      tone_ = part.tone;
      line_.Style(StyleOf(tone_ == Tone::Neutral ? L"KitDetailTextStyle" : ChipTextStyleKey(tone_)));
      line_.TextWrapping(xaml::TextWrapping::Wrap);
    }
    const bool newWords = line_.Text() != part.line;
    SetText(line_, part.line);
    if (help_.Set(part.help ? std::vector<Action>{*part.help} : std::vector<Action>{})) {
      std::vector<FrameworkElement> buttons;
      for (const Action& action : help_.Live()) buttons.push_back(MakeButton(action, Weight::Text));
      Refill(helpHost_, buttons);
    }
    SetShown(under_, !part.line.empty() || part.help);
    // read with the field, and what is wrong also when it comes up
    automation::AutomationProperties::SetHelpText(box_, part.line);
    if (wrong && newWords && !part.line.empty()) Announce(line_);
    ShowEdge(box_.FocusState() != xaml::FocusState::Unfocused);
  }
  bool Focus(const std::string& key) override {
    return key == key_ && box_.Focus(xaml::FocusState::Programmatic);
  }
  FrameworkElement Filler() const override { return fills_ ? text_ : nullptr; }
  void SetFill(double height) override {
    if (std::abs(filled_ - height) < 1) return;
    filled_ = height;
    text_.MinHeight(std::max(least_, filled_));
  }

 private:
  static double ScaleOfText() { return std::max(1.0, TextScale()); }

  // The platform gives a line's end back as \r: a controller has \n.
  std::string Text() const {
    return WithLineFeeds(winrt::to_string(hidden_ ? hidden_.Password() : text_.Text()));
  }

  void Fill(const hstring& text, bool startsAbove) {
    const std::string wanted = WithLineFeeds(winrt::to_string(text));
    if (Text() == wanted) return;
    told_ = wanted;
    if (hidden_) {
      hidden_.Password(text);
    } else {
      text_.Text(text);
      text_.Select(startsAbove ? 0 : static_cast<int32_t>(text_.Text().size()), 0);
    }
  }

  void OnText() {
    // the event comes a turn after the text: what this wrote itself is no edit
    const std::string text = Text();
    if (text == told_) return;
    told_ = text;
    const std::function<void(std::string)> edited = edited_;
    if (edited) edited(text);
  }

  void ShowEdge(bool focused) {
    const wchar_t* styleKey = focused  ? L"KitFieldFrameFocusedStyle"
                              : wrong_ ? L"KitFieldFrameWrongStyle"
                                       : L"KitFieldFrameStyle";
    if (edgeKey_ == styleKey) return;
    edgeKey_ = styleKey;
    frame_.Style(StyleOf(styleKey));
  }

  StackPanel root_;
  TextBlock label_{nullptr};
  Border frame_;
  TextBlock suffix_{nullptr};
  Grid under_;
  TextBlock line_{nullptr};
  Grid helpHost_;
  LiveActions help_;
  // the one of the two there is, and as what both are
  controls::TextBox text_{nullptr};
  controls::PasswordBox hidden_{nullptr};
  controls::Control box_{nullptr};
  std::string key_;
  std::function<void(std::string)> edited_;
  std::function<void()> entered_;
  std::function<void()> left_;
  std::optional<int64_t> fill_;
  // the text the controller has
  std::string told_;
  bool wrong_ = false;
  Keys keys_ = Keys::Any;
  // of the line under it
  Tone tone_ = Tone::Neutral;
  double least_ = 0;
  double filled_ = 0;
  bool fills_ = false;
  const wchar_t* edgeKey_ = nullptr;
};

class FiltersView final : public ItemView {
 public:
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<Filters>(item.part);
    toggled_ = part.toggled;
    chips_.Show(
        part.filters, [](const Filter& filter) -> const std::string& { return filter.key; },
        [this](const Filter& filter) {
          controls::Primitives::ToggleButton chip;
          chip.Style(StyleOf(L"KitFilterStyle"));
          automation::AutomationProperties::SetAutomationId(chip,
                                                            hstring{L"sidecar."} + winrt::to_hstring(filter.key));
          chip.Click(Living([this, key = filter.key](const IInspectable& sender, const RoutedEventArgs&) {
            const auto on = sender.as<controls::Primitives::ToggleButton>().IsChecked();
            const std::function<void(const std::string&, bool)> toggled = toggled_;
            if (toggled) toggled(key, on && on.Value());
          }));
          return chip;
        },
        [this](size_t at, const auto& chip) { root_.Children().InsertAt(static_cast<uint32_t>(at), chip); },
        [this](size_t at) { root_.Children().RemoveAt(static_cast<uint32_t>(at)); });
    for (size_t i = 0; i < part.filters.size(); ++i) {
      const auto& chip = chips_.entries()[i].view;
      chip.Content(winrt::box_value(part.filters[i].label));
      chip.IsChecked(part.filters[i].on);
    }
  }

 private:
  controls::Panel root_ = winrt::make<FlowPanel>(kTight, kTight);
  KeyedViews<controls::Primitives::ToggleButton> chips_;
  std::function<void(const std::string&, bool)> toggled_;
};

class ChoiceView final : public ItemView {
 public:
  explicit ChoiceView(Surface surface) : rows_(surface) {
    bar_.HorizontalAlignment(HorizontalAlignment::Left);
    urnw::kit::MakeSegmented(bar_);
    track_.Style(StyleOf(L"UrSegmentTrackStyle"));
    track_.Child(bar_);
    bar_.SelectionChanged(Living([this](const controls::SelectorBar& sender,
                                        const controls::SelectorBarSelectionChangedEventArgs&) {
      if (writing_) return;
      uint32_t index = 0;
      const auto item = sender.SelectedItem();
      if (!item || !sender.Items().IndexOf(item, index) || choice_.options.size() <= index) return;
      const std::string key = choice_.options[index].key;
      const std::function<void(const std::string&)> chosen = choice_.chosen;
      if (key != choice_.chosenKey && chosen) chosen(key);
    }));
    root_.Children().Append(track_);
    root_.Children().Append(rows_.root());
    root_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
      if (args.PreviousSize().Width != args.NewSize().Width) Draw();
    }));
  }
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    choice_ = std::get<Choice>(item.part);
    SetName(bar_, choice_.name);
    Draw();
  }
  bool Focus(const std::string& key) override { return rows_.Focus(key); }

 private:
  void Draw() {
    std::vector<double> widths;
    bool explained = false;
    for (const Option& option : choice_.options) {
      // a segment's own sides
      widths.push_back(WidthOfText(L"KitBodyTextStyle", option.label) + 2 * 12);
      // and the check before the chosen one's words
      if (option.key == choice_.chosenKey) widths.back() += 24;
      explained = explained || !option.supporting.empty();
    }
    const double width = root_.ActualWidth();
    const bool inOneRow = !explained && choice_.options.size() <= 4 && (width <= 0 || ChoiceFits(widths, width));
    SetShown(track_, inOneRow);
    SetShown(rows_.root(), !inOneRow);
    if (inOneRow) {
      DrawBar();
    } else {
      DrawRows();
    }
  }

  void DrawBar() {
    writing_ = true;
    while (choice_.options.size() < bar_.Items().Size()) bar_.Items().RemoveAtEnd();
    while (bar_.Items().Size() < choice_.options.size()) bar_.Items().Append(controls::SelectorBarItem());
    for (uint32_t i = 0; i < bar_.Items().Size(); ++i) {
      const auto item = bar_.Items().GetAt(i);
      if (item.Text() != choice_.options[i].label) item.Text(choice_.options[i].label);
      if (choice_.options[i].key == choice_.chosenKey && bar_.SelectedItem() != item) bar_.SelectedItem(item);
    }
    writing_ = false;
  }

  void DrawRows() {
    std::vector<Row> rows;
    for (const Option& option : choice_.options) {
      rows.push_back({.key = option.key,
                      .title = option.label,
                      .supporting = option.supporting,
                      .end = End::Choice(option.key == choice_.chosenKey),
                      .press = [chosen = choice_.chosen, key = option.key] {
                        if (chosen) chosen(key);
                      }});
    }
    rows_.Show(rows);
  }

  StackPanel root_;
  Border track_;
  controls::SelectorBar bar_;
  GroupView rows_;
  Choice choice_;
  bool writing_ = false;
};

class SectionsView final : public ItemView {
 public:
  explicit SectionsView(Surface surface) : surface_(surface) {}
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane& pane) override {
    sections_ = std::get<Sections>(item.part);
    wide_ = pane.wide;
    Draw();
  }
  bool Focus(const std::string& key) override {
    for (const auto& entry : groups_.entries()) {
      if (entry.view->rows.Focus(key)) return true;
    }
    return false;
  }

 private:
  struct GroupPart {
    explicit GroupPart(Surface surface) : rows(surface) {}
    StackPanel root;
    Button header;
    TextBlock title{nullptr};
    TextBlock count{nullptr};
    FontIcon chevron{nullptr};
    GroupView rows;
  };

  std::shared_ptr<GroupPart> MakeGroup(const std::string& key) {
    auto part = std::make_shared<GroupPart>(surface_);
    part->root.Spacing(kSpaceXs);
    part->header.Style(StyleOf(L"KitFoldButtonStyle"));
    // its words begin where the page's other titles do; its edge and padding are 4
    part->header.Margin(ThicknessHelper::FromLengths(-kSpaceXs, 0, -kSpaceXs, 0));
    Grid words;
    words.ColumnSpacing(kTight);
    words.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    words.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    words.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    part->title = MakeText(L"KitSectionTextStyle");
    part->count = MakeText(L"KitDetailTextStyle");
    part->chevron = MakeIcon(L"KitChevronStyle", kGlyphOpen);
    PutAt(words, part->title, 0, 0);
    PutAt(words, part->count, 0, 1);
    PutAt(words, part->chevron, 0, 2);
    part->header.Content(words);
    automation::AutomationProperties::SetHeadingLevel(part->header, peers::AutomationHeadingLevel::Level2);
    part->header.Click(Living([this, key](const IInspectable&, const RoutedEventArgs&) {
      chosen_[key] = !open_.contains(key);
      Draw();
    }));
    part->root.Children().Append(part->header);
    part->root.Children().Append(part->rows.root());
    return part;
  }

  void Draw() {
    std::vector<GroupInfo> infos;
    for (const SectionRows& group : sections_.groups) {
      const int64_t count = std::max<int64_t>(group.count, static_cast<int64_t>(group.rows.size()));
      const bool selected =
          std::any_of(group.rows.begin(), group.rows.end(), [](const Row& row) { return row.selected; });
      infos.push_back({group.key, count, group.urgent, selected});
    }
    const Tier tier = TierFor(sections_.totalCount);
    const bool folds = GroupsFold(tier, wide_);
    const std::vector<std::string> open = OpenGroups(infos, tier, wide_, chosen_);
    open_ = {open.begin(), open.end()};

    groups_.Show(
        sections_.groups, [](const SectionRows& group) -> const std::string& { return group.key; },
        [this](const SectionRows& group) { return MakeGroup(group.key); },
        [this](size_t at, const std::shared_ptr<GroupPart>& part) {
          root_.Children().InsertAt(static_cast<uint32_t>(at), part->root);
        },
        [this](size_t at) { root_.Children().RemoveAt(static_cast<uint32_t>(at)); });
    for (size_t i = 0; i < infos.size(); ++i) {
      const SectionRows& group = sections_.groups[i];
      GroupPart& part = *groups_.entries()[i].view;
      const bool isOpen = open_.contains(group.key);
      SetShown(part.root, 0 < infos[i].count);
      part.root.Margin(ThicknessHelper::FromLengths(0, i == 0 ? 0 : kTight, 0, 0));
      const hstring count = CountText(infos[i].count);
      SetText(part.title, group.title);
      SetText(part.count, count);
      // a short list needs no numbers: its rows are all here
      SetShown(part.count, tier != Tier::Small);
      SetShown(part.chevron, folds);
      part.chevron.Glyph(isOpen ? kGlyphClose : kGlyphOpen);
      part.header.IsHitTestVisible(folds);
      part.header.IsTabStop(folds);
      SetName(part.header, folds ? JoinSpoken({group.title, count, Loc(isOpen ? "expanded" : "collapsed")})
                                 : JoinSpoken({group.title, count}));
      SetShown(part.rows.root(), isOpen);
      // a closed group makes no rows until it opens
      if (isOpen) part.rows.Show(group.rows);
    }
  }

  const Surface surface_;
  StackPanel root_;
  Sections sections_;
  bool wide_ = false;
  // what the person opened or closed, until they leave
  std::map<std::string, bool> chosen_;
  std::set<std::string> open_;
  KeyedViews<std::shared_ptr<GroupPart>> groups_;
};

class ReadStateView final : public ItemView {
 public:
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane& pane) override {
    const auto& part = std::get<Read>(item.part);
    std::optional<Action> help = part.action;
    if (part.view.canRetry && part.retry) help = Action{.label = Loc("retry"), .run = part.retry};
    // what helps may change under the same words, as while it runs
    const bool sameHelp = !help_.Set(help ? std::vector<Action>{*help} : std::vector<Action>{});
    if (shown_ && shownView_ == part.view && shownInCard_ == part.inCard && shownRowCount_ == part.skeletonRowCount &&
        sameHelp) {
      return;
    }
    const hstring wordsBefore = words_ ? words_.Text() : hstring{};
    shown_ = true;
    shownView_ = part.view;
    shownInCard_ = part.inCard;
    shownRowCount_ = part.skeletonRowCount;
    root_.Children().Clear();
    words_ = nullptr;
    if (part.view.body == ReadBody::Loading) {
      root_.Children().Append(MakeSkeleton(part.skeletonRowCount, pane.surface));
      return;
    }
    const bool stale = part.view.body == ReadBody::Content;
    words_ = MakeText(L"KitDetailTextStyle", stale ? StaleLine(part.view) : hstring{part.view.message});
    words_.VerticalAlignment(VerticalAlignment::Center);
    std::optional<Action> action;
    if (help) action = help_.Live()[0];
    if (stale || part.inCard) {
      root_.Children().Append(MakeLine(action, part.inCard && !stale, pane.surface));
    } else {
      root_.Children().Append(MakeWhole(action));
    }
    if (words_.Text() != wordsBefore) Announce(words_);
  }

 private:
  // The words at the start, what helps at the end.
  FrameworkElement MakeLine(const std::optional<Action>& action, bool onCard, Surface surface) {
    Grid line;
    line.ColumnSpacing(kTight);
    line.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    line.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
    PutAt(line, words_, 0, 0);
    if (action) PutAt(line, MakeButton(*action, Weight::Text), 0, 1);
    if (!onCard) return line;
    Border card;
    card.Style(StyleOf(surface == Surface::Sheet ? L"KitSheetCardStyle" : L"KitCardStyle"));
    card.MinHeight(kRowHeight);
    card.Padding(ThicknessHelper::FromLengths(kEdge, kSpaceXs, kTight, kSpaceXs));
    card.Child(line);
    return card;
  }

  // In the middle of the column, in the content's place.
  FrameworkElement MakeWhole(const std::optional<Action>& action) {
    StackPanel whole;
    whole.Spacing(kTight);
    whole.HorizontalAlignment(HorizontalAlignment::Center);
    whole.Margin(ThicknessHelper::FromLengths(0, kSpaceXxl, 0, kSpaceXxl));
    words_.TextAlignment(xaml::TextAlignment::Center);
    whole.Children().Append(words_);
    if (action) {
      Button button = MakeButton(*action, Weight::Text);
      button.HorizontalAlignment(HorizontalAlignment::Center);
      whole.Children().Append(button);
    }
    return whole;
  }

  // Rows of the size of the ones to come, so nothing moves when they do.
  static FrameworkElement MakeSkeleton(int rowCount, Surface surface) {
    StackPanel rows;
    for (int i = 0; i < rowCount; ++i) {
      Grid row;
      row.Height(kRowHeight);
      StackPanel bars;
      bars.Spacing(kTight);
      bars.VerticalAlignment(VerticalAlignment::Center);
      bars.Margin(ThicknessHelper::FromLengths(kEdge, 0, kEdge, 0));
      // of different lengths, so they read as rows and not as a block
      for (const double width : {i % 2 == 0 ? 180.0 : 140.0, i % 2 == 0 ? 96.0 : 120.0}) {
        Border bar;
        bar.Style(StyleOf(L"KitSkeletonStyle"));
        bar.Width(width);
        bar.Height(bars.Children().Size() == 0 ? kSpaceL : kSpaceM);
        bars.Children().Append(bar);
      }
      row.Children().Append(bars);
      if (0 < i) {
        Border line;
        line.Style(StyleOf(L"KitLineStyle"));
        row.Children().Append(line);
      }
      rows.Children().Append(row);
    }
    Pulse(rows);
    Border card;
    card.Style(StyleOf(surface == Surface::Sheet ? L"KitSheetCardStyle" : L"KitCardStyle"));
    card.Child(rows);
    SetName(card, Loc("loading"));
    return card;
  }

  Grid root_;
  TextBlock words_{nullptr};
  LiveActions help_;
  bool shown_ = false;
  ReadView shownView_;
  bool shownInCard_ = false;
  int shownRowCount_ = 0;
};

class CustomView final : public ItemView {
 public:
  explicit CustomView(const Custom& part) : root_(part.make()) {}
  FrameworkElement root() const override { return root_; }
  void Show(const Item& item, const Pane&) override {
    const auto& part = std::get<Custom>(item.part);
    if (part.update) part.update(root_);
  }

 private:
  FrameworkElement root_;
};

std::shared_ptr<ItemView> MakeItemView(const Item& item, Surface surface) {
  struct Maker {
    Surface surface;
    std::shared_ptr<ItemView> operator()(const SectionTitle&) { return std::make_shared<SectionTitleView>(); }
    std::shared_ptr<ItemView> operator()(const Group&) { return std::make_shared<GroupItemView>(surface); }
    std::shared_ptr<ItemView> operator()(const Note&) { return std::make_shared<WordsView>(); }
    std::shared_ptr<ItemView> operator()(const Words&) { return std::make_shared<WordsView>(); }
    std::shared_ptr<ItemView> operator()(const Facts&) { return std::make_shared<FactsView>(surface); }
    std::shared_ptr<ItemView> operator()(const Attention&) { return std::make_shared<AttentionView>(); }
    std::shared_ptr<ItemView> operator()(const ProgressLines&) { return std::make_shared<ProgressView>(); }
    std::shared_ptr<ItemView> operator()(const Strip&) { return std::make_shared<StripView>(); }
    std::shared_ptr<ItemView> operator()(const Actions&) { return std::make_shared<ActionsView>(); }
    std::shared_ptr<ItemView> operator()(const Search&) { return std::make_shared<SearchView>(); }
    std::shared_ptr<ItemView> operator()(const Field& part) { return std::make_shared<FieldView>(part.secret); }
    std::shared_ptr<ItemView> operator()(const Filters&) { return std::make_shared<FiltersView>(); }
    std::shared_ptr<ItemView> operator()(const Choice&) { return std::make_shared<ChoiceView>(surface); }
    std::shared_ptr<ItemView> operator()(const Sections&) { return std::make_shared<SectionsView>(surface); }
    std::shared_ptr<ItemView> operator()(const Read&) { return std::make_shared<ReadStateView>(); }
    std::shared_ptr<ItemView> operator()(const Custom& part) { return std::make_shared<CustomView>(part); }
  };
  return std::visit(Maker{surface}, item.part);
}

// A read whose content is there and new, and an empty card, draw nothing and take
// no space.
bool Draws(const Item& item) {
  if (const auto* read = std::get_if<Read>(&item.part)) {
    return read->view.body != ReadBody::Content || read->view.stale != Staleness::None;
  }
  if (const auto* group = std::get_if<Group>(&item.part)) return !group->rows.empty();
  if (const auto* actions = std::get_if<Actions>(&item.part)) return !actions->actions.empty();
  if (const auto* facts = std::get_if<Facts>(&item.part)) return !facts->facts.empty();
  return true;
}

Block BlockOf(const Item& item) {
  if (std::holds_alternative<SectionTitle>(item.part)) return Block::Title;
  if (std::holds_alternative<Note>(item.part)) return Block::Note;
  if (std::holds_alternative<Group>(item.part) || std::holds_alternative<Facts>(item.part)) return Block::Card;
  return Block::Other;
}

double Pixels(Gap gap) {
  switch (gap) {
    case Gap::Tight:
      return kTight;
    case Gap::Block:
      return kEdge;
    case Gap::Section:
      return kSection;
    case Gap::None:
      break;
  }
  return 0;
}

}  // namespace

FrameworkElement MakeReadPart(const Read& read, Surface surface) {
  ReadStateView view;
  view.Show(Item{"read", read}, Pane{surface, false});
  return view.root();
}

// ---- a column ------------------------------------------------------------------

std::shared_ptr<Column> Column::Make(Surface surface) {
  std::shared_ptr<Column> column(new Column(surface));
  column->Build(true);
  return column;
}

std::shared_ptr<Column> Column::MakeHead() {
  std::shared_ptr<Column> column(new Column(Surface::Page));
  column->Build(false);
  return column;
}

void Column::Build(bool scrolls) {
  panel_ = StackPanel();
  panel_.MaxWidth(kReadableWidth);
  // a scroller centres a capped child by the width it asked for, not the one it was
  // given: a wide pane showed it off to the side. The grid fills, and centres it
  Grid whole;
  whole.Children().Append(panel_);
  root_ = whole;
  if (scrolls) {
    if (surface_ == Surface::Page) panel_.Margin(ThicknessHelper::FromUniformLength(kEdge));
    controls::ScrollViewer scroller;
    scroller.HorizontalScrollMode(controls::ScrollMode::Disabled);
    scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    scroller.Content(whole);
    root_ = scroller;
  }
  root_.SizeChanged([weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
    const auto self = weak.lock();
    if (!self) return;
    const bool wide = kWidePane <= args.NewSize().Width;
    if (wide == self->wide_) return;
    self->wide_ = wide;
    self->Layout();
  });
}

FrameworkElement Column::root() const { return root_; }

void Column::Show(std::vector<Item> items) {
  std::erase_if(items, [](const Item& item) { return !Draws(item); });
  items_ = std::move(items);
  SetSelected(marked_, true);
  Layout();
}

void Column::Mark(const std::string& rowKey) {
  if (marked_ == rowKey) return;
  SetSelected(marked_, false);
  marked_ = rowKey;
  SetSelected(marked_, true);
  Layout();
}

void Column::SetSelected(const std::string& rowKey, bool selected) {
  if (rowKey.empty()) return;
  for (Item& item : items_) {
    Group* group = std::get_if<Group>(&item.part);
    if (!group) continue;
    for (Row& row : group->rows) {
      if (row.key == rowKey) row.selected = selected;
    }
  }
}

void Column::Layout() {
  views_.Show(
      // one part that takes another's key is another view
      items_, [](const Item& item) { return item.key + "#" + std::to_string(item.part.index()); },
      [this](const Item& item) { return MakeItemView(item, surface_); },
      [this](size_t at, const std::shared_ptr<ItemView>& view) {
        panel_.Children().InsertAt(static_cast<uint32_t>(at), view->root());
      },
      [this](size_t at) { panel_.Children().RemoveAt(static_cast<uint32_t>(at)); });
  const Pane pane{surface_, wide_};
  std::optional<Block> previous;
  for (size_t i = 0; i < items_.size(); ++i) {
    const std::shared_ptr<ItemView> view = views_.entries()[i].view;
    const Block block = BlockOf(items_[i]);
    view->root().Margin(ThicknessHelper::FromLengths(0, Pixels(GapAbove(previous, block)), 0, 0));
    previous = block;
    view->Show(items_[i], pane);
  }
  const bool fills = std::any_of(views_.entries().begin(), views_.entries().end(),
                                 [](const auto& entry) { return entry.view->Filler() != nullptr; });
  if (!fills) {
    laidOut_.revoke();
  } else if (!laidOut_) {
    // what is typed, a line that comes and the foot's own change what is left
    laidOut_ = root_.LayoutUpdated(winrt::auto_revoke, [weak = weak_from_this()](const auto&, const auto&) {
      if (const auto self = weak.lock()) self->Fill();
    });
  }
}

void Column::Fill() {
  const double page = root_.ActualHeight();
  if (page <= 0) return;
  for (const auto& entry : views_.entries()) {
    const FrameworkElement filler = entry.view->Filler();
    if (!filler) continue;
    // both as they were measured: what is shorter than the page is stretched to it
    const double others = panel_.DesiredSize().Height - filler.DesiredSize().Height;
    entry.view->SetFill(std::max(0.0, std::floor(page - others)));
    return;
  }
}

bool Column::Focus(const std::string& rowKey) {
  for (const auto& entry : views_.entries()) {
    if (entry.view->Focus(rowKey)) return true;
  }
  return false;
}

FrameworkElement Column::At(const std::string& key) const {
  for (const auto& entry : views_.entries()) {
    if (entry.key == key) return entry.view->root();
  }
  for (const auto& entry : views_.entries()) {
    if (const FrameworkElement row = entry.view->At(key)) return row;
  }
  return nullptr;
}

// ---- a page --------------------------------------------------------------------

Button MakeBackButton(std::function<void()> back) {
  Button button;
  button.Style(StyleOf(L"KitIconButtonStyle"));
  FontIcon arrow = MakeGlyph(kGlyphBack);
  arrow.MirroredWhenRightToLeft(true);
  button.Content(arrow);
  SetName(button, Loc("back"));
  controls::ToolTipService::SetToolTip(button, winrt::box_value(Loc("back")));
  automation::AutomationProperties::SetAutomationId(button, L"sidecar.back");
  button.HorizontalAlignment(HorizontalAlignment::Left);
  button.Click([back = std::move(back)](const IInspectable&, const RoutedEventArgs&) {
    if (back) back();
  });
  return button;
}

Page::Page()
    : onBack_(std::make_shared<std::function<void()>>()),
      barActions_(std::make_shared<LiveActions>()),
      footActions_(std::make_shared<LiveActions>()) {
  root_.Style(StyleOf(L"KitPageStyle"));
  root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
  root_.RowDefinitions().Append(RowOf(1, GridUnitType::Star));
  root_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));

  Grid header;
  header.MinHeight(kRowHeight);
  header.Padding(ThicknessHelper::FromLengths(kSpaceXs, 0, kSpaceXs, 0));
  header.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
  header.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
  header.ColumnDefinitions().Append(ColumnOf(0, GridUnitType::Auto));
  back_ = MakeBackButton([onBack = onBack_] {
    // its own copy: Back may take this page down
    const std::function<void()> back = *onBack;
    if (back) back();
  });
  SetShown(back_, false);
  title_ = MakeText(L"KitTitleTextStyle");
  title_.Margin(ThicknessHelper::FromLengths(kSpaceM, 0, kSpaceM, 0));
  bar_ = StackPanel();
  bar_.Orientation(controls::Orientation::Horizontal);
  bar_.VerticalAlignment(VerticalAlignment::Center);
  PutAt(header, back_, 0, 0);
  PutAt(header, title_, 0, 1);
  head_ = Border();
  SetShown(head_, false);
  PutAt(header, head_, 0, 1);
  PutAt(header, bar_, 0, 2);
  body_ = Border();
  foot_ = Border();
  foot_.Padding(ThicknessHelper::FromUniformLength(kEdge));
  footButtons_ = Grid();
  footButtons_.MaxWidth(kReadableWidth);
  footButtons_.ColumnSpacing(kTight);
  footButtons_.RowSpacing(kTight);
  footSized_ = footButtons_.SizeChanged(
      winrt::auto_revoke, [this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
        if (args.PreviousSize().Width != args.NewSize().Width) LayFoot();
      });
  foot_.Child(footButtons_);
  SetShown(foot_, false);
  PutAt(root_, header, 0, 0);
  PutAt(root_, body_, 1, 0);
  PutAt(root_, foot_, 2, 0);
}

void Page::SetTitle(const hstring& title) { SetText(title_, title); }

void Page::SetTitleWhole(bool whole) {
  title_.TextWrapping(whole ? xaml::TextWrapping::Wrap : xaml::TextWrapping::NoWrap);
  title_.TextTrimming(whole ? xaml::TextTrimming::None : xaml::TextTrimming::CharacterEllipsis);
  const double over = whole ? kTight : 0;
  title_.Margin(ThicknessHelper::FromLengths(kSpaceM, over, kSpaceM, over));
}

void Page::SetHead(const FrameworkElement& head) {
  if (head_.Child() != head) head_.Child(head);
  SetShown(head_, static_cast<bool>(head));
  SetShown(title_, !head);
}

void Page::SetBack(std::function<void()> back) {
  SetShown(back_, static_cast<bool>(back));
  *onBack_ = std::move(back);
}

void Page::SetAction(std::optional<Action> action) {
  action_ = std::move(action);
  BuildBar();
}

void Page::SetMenu(std::vector<Action> actions) {
  menu_ = std::move(actions);
  BuildBar();
}

void Page::BuildBar() {
  std::vector<Action> all;
  if (action_) all.push_back(*action_);
  all.insert(all.end(), menu_.begin(), menu_.end());
  const bool hadAction = std::exchange(barHasAction_, action_.has_value());
  if (!barActions_->Set(std::move(all)) && hadAction == barHasAction_) return;
  std::vector<Action> live = barActions_->Live();
  std::vector<FrameworkElement> buttons;
  if (action_) {
    buttons.push_back(live[0].glyph.empty() ? MakeButton(live[0], Weight::Text) : MakeGlyphButton(live[0]));
    live.erase(live.begin());
  }
  if (!live.empty()) buttons.push_back(MakeMenuButton(std::move(live)));
  Refill(bar_, buttons);
}

void Page::SetBody(const FrameworkElement& body) {
  if (body_.Child() != body) body_.Child(body);
}

void Page::SetCovered(bool covered) {
  covered_ = covered;
  SetShown(bar_, !covered_);
  SetShown(foot_, !covered_ && 0 < footButtons_.Children().Size());
}

void Page::SetFoot(std::vector<Action> actions) {
  SetShown(foot_, !covered_ && !actions.empty());
  if (!footActions_->Set(std::move(actions))) return;
  std::vector<Action> live = footActions_->Live();
  if (2 < live.size()) live.resize(2);
  std::vector<FrameworkElement> buttons;
  for (size_t i = 0; i < live.size(); ++i) {
    const bool filled = i == 0 && !live[i].plain;
    Button button = MakeButton(live[i], filled ? Weight::Primary : Weight::Secondary);
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    // the primary is the last: Tab comes to it after the other
    buttons.insert(buttons.begin(), button);
  }
  // by name: Enter on a button that went must not press the one in its place
  Refill(footButtons_, buttons, Keeps::Name);
  LayFoot();
}

void Page::LayFoot() {
  const auto buttons = footButtons_.Children();
  const double half = (footButtons_.ActualWidth() - kTight) / 2;
  bool beside = true;
  for (const xaml::UIElement& button : buttons) {
    // its padding and edge on both sides
    const double width =
        WidthOfText(L"KitBodyTextStyle", automation::AutomationProperties::GetName(button)) + 2 * kEdge;
    beside = beside && (half <= 0 || width <= half);
  }
  const bool stacked = 1 < buttons.Size() && !beside;
  footButtons_.ColumnDefinitions().Clear();
  footButtons_.RowDefinitions().Clear();
  for (uint32_t i = 0; i < buttons.Size(); ++i) {
    if (stacked) footButtons_.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
    if (!stacked) footButtons_.ColumnDefinitions().Append(ColumnOf(1, GridUnitType::Star));
    const auto button = buttons.GetAt(i).as<FrameworkElement>();
    Grid::SetRow(button, stacked ? static_cast<int32_t>(buttons.Size() - 1 - i) : 0);
    Grid::SetColumn(button, stacked ? 0 : static_cast<int32_t>(i));
  }
}

void Page::FocusTitle() {
  // the first control of the page takes the focus, and the reader says the page's
  // name with it
  SetName(root_, title_.Text());
  if (const auto first = xaml::Input::FocusManager::FindFirstFocusableElement(root_)) {
    if (const auto control = first.try_as<controls::Control>()) control.Focus(xaml::FocusState::Programmatic);
  }
}

// ---- a text that grows ---------------------------------------------------------

StreamedText::StreamedText() : block_(MakeText(L"KitBodyTextStyle")) { block_.IsTextSelectionEnabled(true); }

void StreamedText::Show(const std::string& key, const ListText& text) {
  const TextGrowth::Step step = growth_.Next(key, text);
  const auto pieces = block_.Inlines();
  if (step.anew) pieces.Clear();
  if (step.added.empty()) return;
  const hstring added = winrt::to_hstring(step.added);
  const auto last = pieces.Size() == 0 ? nullptr : pieces.GetAt(pieces.Size() - 1).try_as<xaml::Documents::Run>();
  // the last piece takes the words that come until it is long; the next starts at a
  // space, where no letters join
  constexpr uint32_t kLongPiece = 2'000;
  if (last && (last.Text().size() < kLongPiece || !std::iswspace(added[0]))) {
    last.Text(last.Text() + added);
    return;
  }
  xaml::Documents::Run piece;
  piece.Text(added);
  pieces.Append(piece);
}

// ---- a sheet and a question ----------------------------------------------------

namespace {

// Where every dialog of the sidecar's starts: the button that closes it has the kit's
// shape, as the one beside it does.
controls::ContentDialog MakeDialog(const xaml::XamlRoot& root, const hstring& title, double width,
                                   dismiss::Dismissal dismissal = {}) {
  controls::ContentDialog dialog;
  dialog.Style(StyleOf(L"KitDialogStyle"));
  // Windows lays its own layer under the content; clear, the dialog's fill shows there too
  dialog.Resources().Insert(winrt::box_value(L"ContentDialogTopOverlay"),
                            xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  const double fits = std::min(width, static_cast<double>(root.Size().Width) - 2 * kSpaceL);
  if (0 < fits) {
    dialog.Resources().Insert(winrt::box_value(L"ContentDialogMinWidth"), winrt::box_value(fits));
    dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(fits));
  }
  dialog.XamlRoot(root);
  theme::Track(dialog);
  // it stands beside the shell in the window, and takes no direction from it
  if (LaidOutFromRight()) dialog.FlowDirection(xaml::FlowDirection::RightToLeft);
  // a dialog's title is a Heading, not Windows' own letters
  dialog.Title(MakeText(L"KitHeadingTextStyle", title));
  xaml::Automation::AutomationProperties::SetName(dialog, title);
  dialog.CloseButtonStyle(StyleOf(ButtonStyleKey(Weight::Secondary, false)));
  // Windows fills a default button with its own accent, whatever style it was given; and
  // Enter in a field of a sheet must not press Cancel
  dialog.DefaultButton(controls::ContentDialogButton::None);
  dismiss::CloseOnDismiss(dialog, std::move(dismissal));
  return dialog;
}

}  // namespace

controls::ContentDialog MakeQuestion(const xaml::XamlRoot& root, const Question& question,
                                     const FrameworkElement& body) {
  const controls::ContentDialog dialog = MakeDialog(root, question.title, kQuestionWidth);
  dialog.Content(body);
  dialog.PrimaryButtonText(question.action.label);
  dialog.PrimaryButtonStyle(StyleOf(ButtonStyleKey(Weight::Primary, question.action.danger)));
  dialog.CloseButtonText(Loc("cancel"));
  dialog.IsPrimaryButtonEnabled(false);
  dialog.PrimaryButtonClick([run = question.action.run](const controls::ContentDialog&,
                                                        const controls::ContentDialogButtonClickEventArgs&) {
    if (run) run();
  });
  return dialog;
}

controls::ContentDialog MakeSheet(const xaml::XamlRoot& root, const hstring& title,
                                  const std::shared_ptr<Column>& column) {
  const controls::ContentDialog dialog = MakeDialog(root, title, kSheetWidth);
  // a Sheet with an action says Cancel
  dialog.CloseButtonText(Loc("close"));
  dialog.Content(column->root());
  // the column's as long as the sheet is
  dialog.Closed([column](const controls::ContentDialog&, const controls::ContentDialogClosedEventArgs&) {});
  return dialog;
}

std::shared_ptr<Sheet> Sheet::Make(const xaml::XamlRoot& root, const hstring& title,
                                   const std::shared_ptr<Column>& column, Action action,
                                   std::function<void()> closed, const FrameworkElement& body) {
  std::shared_ptr<Sheet> sheet(new Sheet());
  sheet->dialog_ = MakeDialog(root, title, kSheetWidth, {.allowed = [weak = std::weak_ptr<Sheet>(sheet)] {
                                const auto self = weak.lock();
                                return !self || (self->canLeave_ && !self->givesOnce_);
                              }});
  sheet->working_ = controls::ProgressBar();
  sheet->working_.IsIndeterminate(true);
  Grid workingPlace;
  workingPlace.Height(kTight);
  workingPlace.Children().Append(sheet->working_);
  Grid content;
  content.RowDefinitions().Append(RowOf(1, GridUnitType::Star));
  content.RowDefinitions().Append(RowOf(0, GridUnitType::Auto));
  PutAt(content, body ? body : column->root(), 0, 0);
  PutAt(content, workingPlace, 1, 0);
  sheet->dialog_.Content(content);
  sheet->dialog_.PrimaryButtonClick([weak = std::weak_ptr<Sheet>(sheet)](
                                        const controls::ContentDialog&,
                                        const controls::ContentDialogButtonClickEventArgs& args) {
    // it closes when the work is done
    args.Cancel(true);
    const auto self = weak.lock();
    if (!self || self->action_.busy) return;
    const std::function<void()> run = self->action_.run;
    if (run) run();
  });
  // whatever asks it to
  sheet->dialog_.Closing([weak = std::weak_ptr<Sheet>(sheet)](const controls::ContentDialog&,
                                                              const controls::ContentDialogClosingEventArgs& args) {
    const auto self = weak.lock();
    if (self && !self->canLeave_) args.Cancel(true);
  });
  // while it is open, it is its own; a screen may let go of it
  sheet->dialog_.Opened([weak = std::weak_ptr<Sheet>(sheet)](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->open_ = self;
    self->SetAction(self->action_);
  });
  // the column's as long as the sheet is
  sheet->dialog_.Closed([weak = std::weak_ptr<Sheet>(sheet), closed = std::move(closed), column](const auto&,
                                                                                                 const auto&) {
    if (const auto self = weak.lock()) self->open_.reset();
    if (closed) closed();
  });
  sheet->SetAction(std::move(action));
  return sheet;
}

void Sheet::SetAction(Action action) {
  action_ = std::move(action);
  dialog_.PrimaryButtonText(action_.label);
  // nothing is given up where the sheet only shows, or each choice counts at once
  const hstring leave = leave_.empty() ? Loc(action_.label.empty() ? "close" : "cancel") : leave_;
  dialog_.CloseButtonText(canLeave_ && leave != action_.label ? leave : hstring{});
  dialog_.PrimaryButtonStyle(action_.plain ? dialog_.CloseButtonStyle()
                                           : StyleOf(ButtonStyleKey(Weight::Primary, action_.danger)));
  // off until the sheet is up, as a question's is: the keyboard starts in its first field
  // or at Cancel, and an Enter meant for what was there before does nothing
  dialog_.IsPrimaryButtonEnabled(open_ && action_.enabled && !action_.busy);
  SetShown(working_, action_.busy);
}

void Sheet::SetTitle(const hstring& title) {
  SetText(dialog_.Title().as<controls::TextBlock>(), title);
  xaml::Automation::AutomationProperties::SetName(dialog_, title);
}

void Sheet::SetLeave(const hstring& label, bool can) {
  leave_ = label;
  canLeave_ = can;
}

void Sheet::SetGivesOnce(bool gives) { givesOnce_ = gives; }

void Sheet::Close() {
  canLeave_ = true;
  dialog_.Hide();
}

}  // namespace urnw::sidecar::kit
