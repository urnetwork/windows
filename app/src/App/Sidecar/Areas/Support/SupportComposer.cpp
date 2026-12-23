// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportComposer.h"

#include <algorithm>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include "PageContext.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"
#include "StatsFormat.h"
#include "Strings.h"

namespace urnw::sidecar::support {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using pages::Loc;
using xaml::Visibility;

namespace {

using Snapshot = urnet::SidecarSupportSnapshot;

constexpr double kTight = 8;
constexpr double kReadableWidth = 720;
constexpr double kControlHeight = 36;
// lines of the field's text before it scrolls, each 20 high with 14 round them
constexpr int kFieldLines = 6;
constexpr wchar_t kGlyphAttach[] = L"\uE723";
constexpr wchar_t kGlyphRemove[] = L"\uE711";

void SetShown(const xaml::UIElement& element, bool shown) {
  element.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void PutAt(const controls::Grid& grid, const kit::FrameworkElement& element, int column) {
  controls::Grid::SetColumn(element, column);
  grid.Children().Append(element);
}

controls::ColumnDefinition ColumnOf(xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return column;
}

}  // namespace

SupportComposer::SupportComposer(Acts acts)
    : acts_(std::move(acts)),
      banner_({.label = Loc("retry"), .run = [this] { acts_.refresh(); }}),
      noNotice_({.label = Loc("retry"), .run = [this] { acts_.refresh(); }}),
      notice_({.label = Loc("support_read_more"), .run = [this] { acts_.notice(); }}) {
  root_.Spacing(kTight);
  root_.MaxWidth(kReadableWidth);

  newest_ = kit::MakeButton({.run = [this] { acts_.newest(); }}, kit::Weight::Text);
  newest_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  SetShown(newest_, false);
  tags_ = winrt::make<kit::FlowPanel>(kTight, kTight);

  attach_ = MakeIconButton(kGlyphAttach, Loc("support_attach_title"), [this] { acts_.attach(); });
  attach_.VerticalAlignment(xaml::VerticalAlignment::Bottom);

  const hstring write = Loc("support_write");
  text_.Style(kit::StyleOf(L"KitFieldTextStyle"));
  text_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  // the frame shows the focus, and the text stands in the middle of one line
  text_.Resources().Insert(winrt::box_value(L"TextControlBorderThemeThicknessFocused"),
                           winrt::box_value(xaml::ThicknessHelper::FromUniformLength(0)));
  text_.Padding(xaml::ThicknessHelper::FromLengths(0, 7, 0, 7));
  text_.AcceptsReturn(true);
  text_.TextWrapping(xaml::TextWrapping::Wrap);
  text_.MaxHeight(kFieldLines * 20.0 * std::max(1.0, kit::TextScale()) + 14);
  controls::ScrollViewer::SetVerticalScrollBarVisibility(text_, controls::ScrollBarVisibility::Auto);
  text_.PlaceholderText(write);
  xaml::Automation::AutomationProperties::SetName(text_, write);
  xaml::Automation::AutomationProperties::SetAutomationId(text_, L"sidecar.support-write");
  text_.TextChanged(Living([this](const auto&, const auto&) { OnText(); }));
  text_.TextCompositionStarted(Living([this](const auto&, const auto&) { composing_ = true; }));
  text_.TextCompositionEnded(Living([this](const auto&, const auto&) { composing_ = false; }));
  // before the field makes a new line of it
  text_.PreviewKeyDown(
      Living([this](const auto&, const xaml::Input::KeyRoutedEventArgs& args) { OnKey(args); }));
  text_.GotFocus(Living([this](const auto&, const auto&) { ShowEdge(true); }));
  text_.LostFocus(Living([this](const auto&, const auto&) { ShowEdge(false); }));
  frame_.Child(text_);
  ShowEdge(false);

  firstWords_ = kit::MakeText(L"KitBodyMutedTextStyle");
  firstWords_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  first_.Style(kit::StyleOf(L"KitSecondaryButtonStyle"));
  first_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  first_.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
  first_.Content(firstWords_);
  first_.Click(Living([this](const auto&, const auto&) { acts_.notice(); }));

  send_ = kit::MakeButton({.label = Loc("send"), .run = [this] { acts_.send(); }}, kit::Weight::Primary);
  sending_.Width(16);
  sending_.Height(16);
  xaml::Automation::AutomationProperties::SetName(sending_, Loc("support_status_sending"));
  sendPlace_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  sendPlace_.Children().Append(send_);
  sendPlace_.Children().Append(sending_);

  line_.ColumnSpacing(kTight);
  line_.MinHeight(kControlHeight);
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Star));
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  PutAt(line_, attach_, 0);
  PutAt(line_, frame_, 1);
  PutAt(line_, first_, 1);
  PutAt(line_, sendPlace_, 2);

  for (const kit::FrameworkElement& part :
       std::vector<kit::FrameworkElement>{newest_, banner_.root(), failure_.root(), failureMore_.root(),
                                          noNotice_.root(), closed_.root(), noticeChanged_.root(), notice_.root(),
                                          tags_, line_}) {
    root_.Children().Append(part);
  }
}

void SupportComposer::Show(const Snapshot& snapshot) {
  const std::string& composer = snapshot.composer_id;
  unread_ = snapshot.counts ? snapshot.counts->unread_count : 0;
  ShowNewest();
  // a connection that comes back is noticed by itself
  banner_.Show(snapshot.banner_id.empty() ? hstring{} : Loc("support_unreached"),
               snapshot.banner_id == urnet::SidecarSupportBannerUnreached);
  ShowFailure(snapshot);
  noNotice_.Show(composer == urnet::SidecarSupportComposerNoNotice ? Loc("support_notice_unavailable") : hstring{});
  hstring closed;
  if (composer == urnet::SidecarSupportComposerClosed) {
    closed = ClosedWords(snapshot.closed_reason_id);
    if (closed.empty()) closed = Loc("support_not_open");
  }
  closed_.Show(closed);

  const bool asksFirst = composer == urnet::SidecarSupportComposerAsksFirst;
  const bool writes = asksFirst || composer == urnet::SidecarSupportComposerOpen;
  // the room it will take, so nothing moves when it comes
  const bool waits = composer == urnet::SidecarSupportComposerWaiting;
  noticeChanged_.Show(writes && snapshot.notice && snapshot.notice->changed ? Loc("support_notice_changed")
                                                                            : hstring{});
  notice_.Show(writes && snapshot.notice ? winrt::to_hstring(snapshot.notice->summary) : hstring{}, true, false);
  ShowTags(snapshot);
  SetShown(tags_, writes && 0 < tags_.Children().Size());

  SetShown(line_, writes || waits);
  line_.Opacity(waits ? 0 : 1);
  line_.IsHitTestVisible(!waits);
  SetShown(first_, asksFirst);
  SetShown(frame_, !asksFirst);
  SetShown(attach_, !asksFirst);
  SetShown(sendPlace_, !asksFirst);
  const std::string draft = Draft();
  firstWords_.Text(draft.empty() ? Loc("support_write") : winrt::to_hstring(draft.substr(0, draft.find('\n'))));
  // disabled, the field would let the keyboard go
  text_.IsReadOnly(snapshot.sending || waits);
  text_.IsTabStop(!waits);
  attach_.IsEnabled(!snapshot.sending && !waits);
  canSend_ = snapshot.can_send && !snapshot.sending;
  send_.IsEnabled(canSend_);
  // the words stay, unseen, so the button keeps its size
  send_.Opacity(snapshot.sending ? 0 : 1);
  sending_.IsActive(snapshot.sending);
  SetShown(sending_, snapshot.sending);

  // the field takes the keyboard when the person said to reply, and never because the
  // page was drawn again
  if (replyTo_ != snapshot.reply_entry) {
    replyTo_ = snapshot.reply_entry;
    if (!replyTo_.empty() && !asksFirst) text_.Focus(xaml::FocusState::Programmatic);
  }
}

// What just went wrong, until the next act.
void SupportComposer::ShowFailure(const Snapshot& snapshot) {
  hstring line = RefusalWords(snapshot.refusal_id);
  if (line.empty()) {
    if (snapshot.failed_act_id == urnet::SidecarSupportActDelete) {
      line = Say("support_delete_failed", InSentence(snapshot.failed_id));
    } else if (snapshot.failed_act_id == urnet::SidecarSupportActResend) {
      line = Loc("support_refused");
    } else if (snapshot.failed_act_id == urnet::SidecarSupportActDiscard) {
      line = Loc("support_discard_failed");
    }
  }
  hstring more;
  if (!line.empty()) {
    more = snapshot.retry_at_millis != 0
               ? Say("support_retry_at", InSentence(FormatLocalDateTime(snapshot.retry_at_millis)))
               : NameText(snapshot.refusal_detail);
  }
  failure_.Show(line);
  failureMore_.Show(more);
}

// What goes with the message: the item it goes on with, the pictures and the support
// bundle, each with its Remove.
void SupportComposer::ShowTags(const Snapshot& snapshot) {
  struct Tag {
    hstring text;
    std::function<void()> remove;
  };
  std::vector<Tag> tags;
  std::string shown;
  if (!snapshot.reply_entry.empty()) {
    shown += "reply " + snapshot.reply_entry + "\n";
    tags.push_back({Say("support_reply_on", InSentence(snapshot.reply_entry)), acts_.clearReply});
  }
  if (snapshot.attached && snapshot.attached->files_checked) {
    for (const auto& file : ValuesOf(snapshot.attached->files)) {
      shown += "file " + file.key + "\n";
      tags.push_back({NameText(file.name), [remove = acts_.removeFile, key = file.key] { remove(key); }});
    }
  }
  if (snapshot.attached && snapshot.attached->bundle_checked) {
    shown += "bundle\n";
    tags.push_back({Loc("support_attach_bundle"), acts_.removeBundle});
  }
  if (std::exchange(tagsShown_, shown) != shown) {
    tags_.Children().Clear();
    for (const Tag& tag : tags) {
      controls::StackPanel parts;
      parts.Orientation(controls::Orientation::Horizontal);
      const controls::TextBlock words = kit::MakeText(L"KitDetailTextStyle", tag.text);
      words.VerticalAlignment(xaml::VerticalAlignment::Center);
      parts.Children().Append(words);
      parts.Children().Append(MakeIconButton(kGlyphRemove, FactsLine({Loc("remove"), tag.text}), tag.remove));
      controls::Border card;
      card.Style(kit::StyleOf(L"SupportTagStyle"));
      card.Child(parts);
      tags_.Children().Append(card);
    }
  }
  tags_.IsHitTestVisible(!snapshot.sending);
}

void SupportComposer::SetAway(bool away) {
  away_ = away;
  ShowNewest();
}

void SupportComposer::ShowNewest() {
  SetShown(newest_, away_ && 0 < unread_);
  if (0 < unread_) newest_.Content(winrt::box_value(SayCount("support_unread", unread_, Widen(FormatLocalCount(unread_)))));
}

std::string SupportComposer::Draft() const { return kit::WithLineFeeds(winrt::to_string(text_.Text())); }

void SupportComposer::SetDraft(const std::string& draft) {
  if (Draft() == draft) return;
  told_ = draft;
  text_.Text(winrt::to_hstring(draft));
  text_.Select(static_cast<int32_t>(text_.Text().size()), 0);
}

void SupportComposer::OnText() {
  // the event comes a turn after the text: what this wrote itself is no edit
  const std::string draft = Draft();
  if (draft == told_) return;
  told_ = draft;
  acts_.draft(draft);
}

// Enter sends and Shift+Enter breaks the line, as a desktop's messages do. An input
// method's own Enter is its own.
void SupportComposer::OnKey(const xaml::Input::KeyRoutedEventArgs& args) {
  using winrt::Windows::System::VirtualKey;
  if (args.Key() != VirtualKey::Enter || composing_) return;
  const auto shift = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift);
  if ((shift & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) ==
      winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) {
    return;
  }
  args.Handled(true);
  // the sdk decides whether there is a message to send: its last answer may be of the
  // letter before
  if (!text_.IsReadOnly() && !Draft().empty()) acts_.send();
}

void SupportComposer::ShowEdge(bool focused) {
  frame_.Style(kit::StyleOf(focused ? L"KitFieldFrameFocusedStyle" : L"KitFieldFrameStyle"));
}

}  // namespace urnw::sidecar::support
