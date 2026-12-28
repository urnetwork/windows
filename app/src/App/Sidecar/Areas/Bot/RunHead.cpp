// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunHead.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Core/SectionDrawing.h"
#include "Sidecar/Kit/SectionIcon.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using controls::TextBlock;
using winrt::Windows::Foundation::IInspectable;
using xaml::Automation::AutomationProperties;

namespace {

constexpr const wchar_t* kGlyphOpen = L"\xE70D";
constexpr double kMarkSize = kit::kGlyphSize;
// from here on the agents are a number with its word
constexpr double kWideHead = 600;
// under this, by the text's size too, the session and the pills don't share a line
constexpr double kOneLineHead = 360;

controls::ColumnDefinition ColumnOf(xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return column;
}

}  // namespace

// A short fact with its page behind it, whole unless a name is wider than half the row.
struct RunHead::Pill {
  controls::Button button;
  // the Bot's own mark, where a count stands alone
  std::shared_ptr<kit::SectionIcon> mark = kit::SectionIcon::Make(Section::Bot, kMarkSize);
  TextBlock words{nullptr};
  // who can read what the model is given, after its name and never cut
  controls::Border tierPlace;
  kit::Pill tier;

  void ShowTier(const kit::Pill& now) {
    if (std::exchange(tier, now) == now) return;
    const bool has = !tier.text.empty();
    tierPlace.Child(has ? kit::MakePill(tier) : kit::FrameworkElement{nullptr});
    tierPlace.Margin(xaml::ThicknessHelper::FromLengths(has ? kit::kSpaceS : 0, 0, 0, 0));
  }
  double TierWidth() const {
    constexpr float kAny = std::numeric_limits<float>::infinity();
    if (tier.text.empty()) return 0;
    tierPlace.Measure({kAny, kAny});
    return tierPlace.DesiredSize().Width;
  }

  void Show(const hstring& text, const hstring& spoken = {}, bool waits = false) {
    words.Text(text);
    words.Style(kit::StyleOf(waits ? L"BotPillWaitingTextStyle" : L"BotPillTextStyle"));
    mark->root().Style(kit::StyleOf(waits ? L"BotPillWaitingMarkStyle" : L"BotPillMarkStyle"));
    mark->SetSize(SizeBesideText(kMarkSize, kit::TextScale()));
    const hstring name = spoken.empty() ? text : spoken;
    AutomationProperties::SetName(button, name);
    controls::ToolTipService::SetToolTip(button, winrt::box_value(name));
    SetShown(button, !text.empty());
  }
};

std::shared_ptr<RunHead::Pill> RunHead::AddPill(const wchar_t* automationId, std::function<void()> press) {
  auto pill = std::make_shared<Pill>();
  pill->words = kit::MakeText(L"BotPillTextStyle");
  pill->words.VerticalAlignment(xaml::VerticalAlignment::Center);
  const controls::IconElement mark = pill->mark->root();
  SetShown(mark, false);
  // no stack: in one the words have no end to be cut at
  controls::Grid content;
  content.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  content.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Star));
  content.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  pill->tierPlace.VerticalAlignment(xaml::VerticalAlignment::Center);
  mark.Margin(xaml::ThicknessHelper::FromLengths(0, 0, kit::kSpaceXs, 0));
  controls::Grid::SetColumn(pill->words, 1);
  controls::Grid::SetColumn(pill->tierPlace, 2);
  content.Children().Append(mark);
  content.Children().Append(pill->words);
  content.Children().Append(pill->tierPlace);
  pill->button.Style(kit::StyleOf(L"BotPillStyle"));
  pill->button.Content(content);
  AutomationProperties::SetAutomationId(pill->button, automationId);
  pill->button.Click(Living([press = std::move(press)](const IInspectable&, const xaml::RoutedEventArgs&) {
    const std::function<void()> now = press;
    if (now) now();
  }));
  row_.Children().Append(pill->button);
  return pill;
}

RunHead::RunHead(Ways ways) : ways_(std::move(ways)) {
  LoadLook();
  name_ = kit::MakeText(L"KitTitleTextStyle");
  name_.TextWrapping(xaml::TextWrapping::NoWrap);
  name_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  AutomationProperties::SetHeadingLevel(name_, xaml::Automation::Peers::AutomationHeadingLevel::Level1);
  share_ = kit::MakeText(L"KitDetailTextStyle");
  share_.VerticalAlignment(xaml::VerticalAlignment::Center);
  controls::FontIcon chevron;
  chevron.Style(kit::StyleOf(L"KitChevronStyle"));
  chevron.Glyph(kGlyphOpen);
  controls::Grid words;
  words.ColumnSpacing(kTight);
  for (const auto unit : {xaml::GridUnitType::Star, xaml::GridUnitType::Auto, xaml::GridUnitType::Auto}) {
    words.ColumnDefinitions().Append(ColumnOf(unit));
  }
  int column = 0;
  for (const kit::FrameworkElement& part : {kit::FrameworkElement{name_}, kit::FrameworkElement{share_},
                                            kit::FrameworkElement{chevron}}) {
    controls::Grid::SetColumn(part, column++);
    words.Children().Append(part);
  }
  session_.Style(kit::StyleOf(L"KitTextButtonStyle"));
  session_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  session_.Content(words);
  AutomationProperties::SetAutomationId(session_, L"sidecar.sessions");
  session_.Click(Living([this](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (ways_.sessions) ways_.sessions();
  }));

  row_.Orientation(controls::Orientation::Horizontal);
  row_.Spacing(kTight);
  scroller_.HorizontalScrollMode(controls::ScrollMode::Enabled);
  // a pointer over it sees that there is more, and can drag it
  scroller_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.VerticalScrollMode(controls::ScrollMode::Disabled);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  scroller_.Content(row_);
  pills_.VerticalAlignment(xaml::VerticalAlignment::Center);
  pills_.Children().Append(scroller_);
  before_.Style(kit::StyleOf(L"BotFadeStartStyle"));
  after_.Style(kit::StyleOf(L"BotFadeEndStyle"));
  for (const auto& fade : {before_, after_}) pills_.Children().Append(fade);
  ShowEnds();
  scroller_.ViewChanged(
      Living([this](const IInspectable&, const controls::ScrollViewerViewChangedEventArgs&) { ShowEnds(); }));
  scroller_.RegisterPropertyChangedCallback(
      controls::ScrollViewer::ScrollableWidthProperty(),
      Living([this](const xaml::DependencyObject&, const xaml::DependencyProperty&) { ShowEnds(); }));
  scroller_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
    // its height is the pills' own doing
    if (args.PreviousSize().Width == args.NewSize().Width) return;
    SetWidest();
    ShowLeftOpen();
  }));
  harness_ = AddPill(L"sidecar.harnesses", ways_.harnesses);
  model_ = AddPill(L"sidecar.models", ways_.models);
  plan_ = AddPill(L"sidecar.plan", ways_.plans);
  agents_ = AddPill(L"sidecar.agents", ways_.agents);
  balance_ = AddPill(L"sidecar.balance", ways_.balance);
  leftOpen_ = AddPill(L"sidecar.left-open", ways_.leftOpen);
  harness_->Show(Loc("bot_run_this_device"));

  title_.ColumnSpacing(kTight);
  title_.VerticalAlignment(xaml::VerticalAlignment::Center);
  title_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Star));
  title_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  title_.Children().Append(session_);
  line_.Child(pills_);
  Show(nullptr, nullptr);
}

void RunHead::Show(const urnet::SidecarBotRunSnapshot* run, const urnet::SidecarLeftOpenSnapshot* leftOpen) {
  const urnet::SidecarBotRunSession* session = run && run->session ? &*run->session : nullptr;
  name_.Text(session && !session->name.empty() ? NameText(session->name) : Loc("bot_run_new_session"));
  const bool measured = session && 0 < session->context_window;
  share_.Style(kit::StyleOf(measured && session->context_near_full ? ToneStyleKey(kit::Tone::Caution)
                                                                   : L"KitDetailTextStyle"));
  SetWords(share_, measured ? ShareText(session->context_percent) : hstring{});
  const hstring opens = FactsLine({name_.Text(), share_.Text(), Loc("bot_sessions_title")});
  AutomationProperties::SetName(session_, opens);
  controls::ToolTipService::SetToolTip(session_, winrt::box_value(opens));

  const urnet::SidecarBotRunModel* model = run && run->model ? &*run->model : nullptr;
  const kit::Pill tier = model ? TierPill(model->tier_id) : kit::Pill{};
  // the tier says who can read it; where there is none, as on this device, the place does
  model_->Show(model && !model->short_name.empty() ? NameText(model->short_name) : Loc("models_title"),
               model ? FactsLine({NameText(model->name), tier.text.empty() ? ModelSeenWords(model->seen) : tier.text})
                     : hstring{});
  model_->ShowTier(tier);
  plan_->Show(model && !model->plan_name.empty() ? Say("plans_using", InSentence(model->plan_name)) : hstring{});
  SetWidest();
  agentCount_ = run && run->has_agent_count ? run->agent_count : -1;
  agentsWait_ = run && run->agents_wait;
  ShowAgents();
  balance_->Show(run && run->has_balance ? kit::MoneyText(run->balance_nano_usd, kit::MoneyForm::Balance) : hstring{});
  leftOpenShort_ = leftOpen ? LeftOpenWords(*leftOpen, false) : hstring{};
  leftOpenLong_ = leftOpen ? LeftOpenWords(*leftOpen, true) : hstring{};
  leftOpenWaits_ = leftOpen && leftOpen->amber;
  ShowLeftOpen();
}

// A number alone says nothing: it has its word where there is room, and the Bot's own
// mark where there isn't.
void RunHead::ShowAgents() {
  SetShown(agents_->mark->root(), !wide_ && 0 <= agentCount_);
  if (agentCount_ < 0) {
    agents_->Show(Loc("bot_feed_title"));
    return;
  }
  const std::wstring count = CountIn(agentCount_);
  agents_->Show(wide_ ? SayCount("bot_harnesses_sessions", agentCount_, count) : hstring{count},
                Say(agentsWait_ ? "bot_run_agents_waiting" : "bot_run_agents_active", count), agentsWait_);
}

// By name where every pill of the row is whole on one line with that, else as a number;
// a screen reader hears the names either way.
void RunHead::ShowLeftOpen() {
  leftOpen_->Show(leftOpenLong_, leftOpenLong_, leftOpenWaits_);
  if (leftOpenLong_ == leftOpenShort_ || FitsWhole()) return;
  leftOpen_->Show(leftOpenShort_, leftOpenLong_, leftOpenWaits_);
}

// Whether the pills stand on one line, with none of them cut.
bool RunHead::FitsWhole() const {
  constexpr float kAny = std::numeric_limits<float>::infinity();
  const double room = scroller_.ActualWidth();
  // before the page has a width there is nothing to fit in
  if (room <= 0) return false;
  double width = 0;
  for (const xaml::UIElement& element : row_.Children()) {
    const auto button = element.as<controls::Button>();
    if (button.Visibility() == xaml::Visibility::Collapsed) continue;
    button.Measure({kAny, kAny});
    const double takes = button.DesiredSize().Width;
    // as wide as this pill may be: its words may be cut
    if (button.MaxWidth() <= takes) return false;
    width += takes + (width == 0 ? 0 : row_.Spacing());
  }
  return width <= room;
}

// Where the row goes on, it fades: what ends there isn't the last.
void RunHead::ShowEnds() {
  const double at = scroller_.HorizontalOffset();
  SetShown(before_, 1 < at);
  SetShown(after_, at + 1 < scroller_.ScrollableWidth());
}

void RunHead::SetRoom(double width, bool low) {
  const bool wide = kWideHead <= width;
  if (std::exchange(wide_, wide) != wide) {
    row_.Spacing(wide ? kTight : kTight / 2);
    const double side = (wide ? 12 : kTight) - 1;
    for (const auto& pill : {harness_, model_, plan_, agents_, balance_, leftOpen_}) {
      pill->button.Padding(xaml::ThicknessHelper::FromLengths(side, kit::kSpaceXs, side, kit::kSpaceXs));
    }
    ShowAgents();
    ShowLeftOpen();
  }
  // beside the pills the session has a third of the line
  const bool oneLine = low && kOneLineHead <= RoomFor(width);
  session_.MaxWidth(oneLine ? std::max(0.0, width / 3) : std::numeric_limits<double>::infinity());
  if (std::exchange(oneLine_, oneLine) == oneLine) return;
  line_.Child(nullptr);
  if (oneLine) {
    title_.ColumnDefinitions().GetAt(0).Width(xaml::GridLengthHelper::Auto());
    title_.ColumnDefinitions().GetAt(1).Width(
        xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
    controls::Grid::SetColumn(pills_, 1);
    title_.Children().Append(pills_);
  } else {
    title_.Children().RemoveAtEnd();
    title_.ColumnDefinitions().GetAt(0).Width(
        xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
    title_.ColumnDefinitions().GetAt(1).Width(xaml::GridLengthHelper::Auto());
    line_.Child(pills_);
  }
  SetShown(line_, !oneLine);
}

// Only a name wider than half of the row is cut, and never for the tier after it.
void RunHead::SetWidest() {
  const double widest = scroller_.ActualWidth() / 2;
  if (widest <= 0) return;
  for (const auto& pill : {harness_, model_, plan_, agents_, balance_, leftOpen_}) {
    pill->button.MaxWidth(widest + pill->TierWidth());
  }
}

}  // namespace urnw::sidecar::bot
