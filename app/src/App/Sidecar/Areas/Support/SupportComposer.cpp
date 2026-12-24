// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportComposer.h"

#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "PageContext.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"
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
constexpr double kLinesShare = 0.4;
constexpr wchar_t kGlyphAttach[] = L"\uE723";
constexpr wchar_t kGlyphRemove[] = L"\uE711";
constexpr wchar_t kGlyphUp[] = L"\uE74A";
constexpr wchar_t kGlyphDown[] = L"\uE74B";
constexpr double kArrowSize = 12;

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
      notice_({.label = Loc("support_read_more"), .run = [this] { acts_.notice(); }}),
      field_(Loc("support_write"), L"support-write",
             {.edited = [this](std::string draft) { acts_.draft(std::move(draft)); },
              .entered = [this] { acts_.send(); }}) {
  root_.Spacing(kTight);
  root_.MaxWidth(kReadableWidth);

  unread_ = kit::MakeButton({.run = [this] { acts_.unread(); }}, kit::Weight::Text);
  unread_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  // the button's own text style and colour
  unreadWords_ = controls::TextBlock();
  unreadWords_.TextWrapping(xaml::TextWrapping::Wrap);
  unreadArrow_.FontSize(kArrowSize);
  unreadArrow_.VerticalAlignment(xaml::VerticalAlignment::Center);
  controls::StackPanel unread;
  unread.Orientation(controls::Orientation::Horizontal);
  unread.Spacing(kTight);
  unread.Children().Append(unreadArrow_);
  unread.Children().Append(unreadWords_);
  unread_.Content(unread);
  SetShown(unread_, false);
  tags_ = winrt::make<kit::FlowPanel>(kTight, kTight);

  attach_ = MakeIconButton(kGlyphAttach, Loc("support_attach_title"), [this] { acts_.attach(); });
  attach_.VerticalAlignment(xaml::VerticalAlignment::Bottom);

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
  PutAt(line_, field_.root(), 1);
  PutAt(line_, first_, 1);
  PutAt(line_, sendPlace_, 2);

  lines_.Spacing(kTight);
  for (const kit::FrameworkElement& line :
       {banner_.root(), failure_.root(), failureMore_.root(), noNotice_.root(), closed_.root(), noticeChanged_.root(),
        notice_.root()}) {
    lines_.Children().Append(line);
  }
  linesView_.HorizontalScrollMode(controls::ScrollMode::Disabled);
  linesView_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  linesView_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  linesView_.IsTabStop(false);
  linesView_.Content(lines_);
  for (const kit::FrameworkElement& part : std::vector<kit::FrameworkElement>{unread_, linesView_, tags_, line_}) {
    root_.Children().Append(part);
  }
}

void SupportComposer::Fit(double pageHeight) { linesView_.MaxHeight(pageHeight * kLinesShare); }

// No line, no gap.
void SupportComposer::ShowLines() {
  bool any = false;
  for (const xaml::UIElement& line : lines_.Children()) any = any || line.Visibility() == Visibility::Visible;
  SetShown(linesView_, any);
}

void SupportComposer::Show(const Snapshot& snapshot) {
  const std::string& composer = snapshot.composer_id;
  ShowUnread(snapshot);
  // shown before its lines, or a screen reader isn't told of a new one
  SetShown(linesView_, true);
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
  ShowLines();
  ShowTags(snapshot);
  SetShown(tags_, writes && 0 < tags_.Children().Size());

  SetShown(line_, writes || waits);
  line_.Opacity(waits ? 0 : 1);
  line_.IsHitTestVisible(!waits);
  SetShown(first_, asksFirst);
  SetShown(field_.root(), !asksFirst);
  SetShown(attach_, !asksFirst);
  SetShown(sendPlace_, !asksFirst);
  // no gap beside what isn't there
  line_.ColumnSpacing(asksFirst ? 0 : kTight);
  const std::string draft = field_.Text();
  firstWords_.Text(draft.empty() ? Loc("support_write") : winrt::to_hstring(draft.substr(0, draft.find('\n'))));
  field_.SetReadOnly(snapshot.sending || waits);
  field_.SetTabStop(!waits);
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
    if (!replyTo_.empty() && !asksFirst) field_.Focus();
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
               ? Say("support_retry_at", InSentence(DateTimeText(snapshot.retry_at_millis)))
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

// The sdk says whether there is a link, and which way it leads.
void SupportComposer::ShowUnread(const Snapshot& snapshot) {
  SetShown(unread_, snapshot.unread.has_value());
  if (!snapshot.unread) return;
  const int64_t count = snapshot.counts ? snapshot.counts->unread_count : 0;
  const hstring words = SayCount("support_unread", count, count);
  if (unreadWords_.Text() != words) unreadWords_.Text(words);
  unreadArrow_.Glyph(snapshot.unread->direction_id == urnet::SidecarSupportUnreadUp ? kGlyphUp : kGlyphDown);
  xaml::Automation::AutomationProperties::SetName(unread_, words);
}

}  // namespace urnw::sidecar::support
