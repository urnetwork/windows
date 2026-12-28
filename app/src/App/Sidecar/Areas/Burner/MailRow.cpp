// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/MailRow.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "PageContext.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;
using winrt::Windows::Foundation::IInspectable;
using xaml::ThicknessHelper;
using xaml::VerticalAlignment;
using xaml::Visibility;

namespace {

constexpr double kGap = kit::kSpaceM;
constexpr double kTight = kit::kSpaceS;
// a row's own padding with its focus edge, as KitRowButtonStyle's, and the circle: the
// line's words start here, and what is under them too
constexpr double kWordsStart = kit::kSpaceL + kit::kControlHeight + kGap;
constexpr double kRadius = kit::kRadiusCard - kit::kHairline;
// between a text button's edge and its words
constexpr double kTextButtonInset = kit::kSpaceS - kit::kHairline;

void SetShown(const xaml::UIElement& element, bool shown) {
  element.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void SetText(const controls::TextBlock& block, const hstring& text) {
  SetShown(block, !text.empty());
  kit::SetText(block, text);
}

controls::ColumnDefinition ColumnOf(double value, xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(value, unit));
  return column;
}

controls::RowDefinition AutoRow() {
  controls::RowDefinition row;
  row.Height(xaml::GridLengthHelper::FromValueAndType(0, xaml::GridUnitType::Auto));
  return row;
}

void Hide(const xaml::UIElement& element) {
  automation::AutomationProperties::SetAccessibilityView(element, automation::Peers::AccessibilityView::Raw);
}

}  // namespace

MailRow::MailRow(std::shared_ptr<const MailRowActs> acts)
    : acts_(std::move(acts)), still_(!acts_->open), code_(acts_->copyCode) {
  LoadLook();
  controls::Grid words;
  for (const auto& [value, unit] : {std::pair{1.0, xaml::GridUnitType::Star}, {0.0, xaml::GridUnitType::Auto},
                                    {0.0, xaml::GridUnitType::Auto}, {0.0, xaml::GridUnitType::Auto}}) {
    words.ColumnDefinitions().Append(ColumnOf(value, unit));
  }
  for (int i = 0; i < 4; ++i) words.RowDefinitions().Append(AutoRow());
  const auto put = [&words](const kit::FrameworkElement& element, int row, int column, int span) {
    controls::Grid::SetRow(element, row);
    controls::Grid::SetColumn(element, column);
    controls::Grid::SetColumnSpan(element, span);
    words.Children().Append(element);
  };
  sender_ = kit::MakeText(L"BurnerMailSenderTextStyle");
  put(sender_, 0, 0, 1);
  flag_ = controls::FontIcon();
  flag_.Style(kit::StyleOf(L"BurnerFlagStyle"));
  flag_.Margin(ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  Hide(flag_);
  put(flag_, 0, 1, 1);
  time_ = kit::MakeText(L"KitDetailTextStyle");
  time_.Margin(ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  time_.VerticalAlignment(VerticalAlignment::Center);
  put(time_, 0, 2, 1);
  // in the time's place: what there is to know of the message now
  left_ = kit::MakeChip(Loc("burner_cleanup_unsubscribed"), kit::Tone::Good);
  left_.Margin(ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  left_.VerticalAlignment(VerticalAlignment::Center);
  put(left_, 0, 2, 1);
  unread_ = xaml::Shapes::Ellipse();
  unread_.Style(kit::StyleOf(L"BurnerUnreadStyle"));
  unread_.Margin(ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  put(unread_, 0, 3, 1);
  subject_ = kit::MakeText(L"BurnerMailSubjectTextStyle");
  put(subject_, 1, 0, 4);
  snippet_ = kit::MakeText(L"BurnerMailSnippetTextStyle");
  put(snippet_, 2, 0, 4);
  facts_ = kit::MakeText(L"KitDetailTextStyle");
  put(facts_, 3, 0, 4);

  controls::Grid line;
  line.Margin(ThicknessHelper::FromLengths(0, kit::kSpaceXs, 0, kit::kSpaceXs));
  line.ColumnSpacing(kGap);
  line.ColumnDefinitions().Append(ColumnOf(0, xaml::GridUnitType::Auto));
  line.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Star));
  line.Children().Append(circle_.root());
  controls::Grid::SetColumn(words, 1);
  line.Children().Append(words);
  if (!still_) {
    open_.Style(kit::StyleOf(L"KitRowButtonStyle"));
    open_.Content(line);
    open_.Click([acts = acts_, key = key_](const IInspectable&, const xaml::RoutedEventArgs&) { acts->open(*key); });
  }

  // beside the row's button and not in it, so each is pressed and read by itself
  actions_ = controls::StackPanel();
  actions_.Orientation(controls::Orientation::Horizontal);
  actions_.Spacing(kTight);
  actions_.Margin(ThicknessHelper::FromLengths(kWordsStart, 0, kit::kSpaceL, kTight));
  actions_.Children().Append(code_.root());
  notSpam_ = kit::MakeButton({.label = Loc("burner_not_spam"),
                              .run =
                                  [acts = acts_, key = key_] {
                                    if (acts->notSpam) acts->notSpam(*key);
                                  }},
                             kit::Weight::Text);
  actions_.Children().Append(notSpam_);

  root_.RowDefinitions().Append(AutoRow());
  root_.RowDefinitions().Append(AutoRow());
  if (still_) {
    // where the button has its words
    line.Margin(ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceS, kit::kSpaceL, kit::kSpaceS));
    line.VerticalAlignment(VerticalAlignment::Center);
    root_.Children().Append(line);
  } else {
    root_.Children().Append(open_);
  }
  controls::Grid::SetRow(actions_, 1);
  root_.Children().Append(actions_);
  // over the first row's edge there is none
  line_ = controls::Border();
  line_.Style(kit::StyleOf(L"KitLineStyle"));
  root_.Children().Append(line_);
}

void MailRow::Show(const urnet::SidecarMailRow& row, const std::string& day, kit::Place place, bool chosen,
                   const hstring& fact) {
  *key_ = row.key;
  circle_.Show(row.sender_initial, row.sender_color);

  hstring from = NameText(row.sender_name);
  if (from.empty()) from = AddressText(row.sender_address);
  if (from.empty()) from = Loc("burner_no_sender");
  const bool unread = row.unread && !still_;
  sender_.Style(kit::StyleOf(still_   ? L"BurnerMailSubjectTextStyle"
                             : unread ? L"BurnerMailSenderUnreadTextStyle"
                                      : L"BurnerMailSenderTextStyle"));
  SetText(sender_, from);
  SetShown(flag_, row.flagged);
  const hstring time = MailTime(row.time_millis, day);
  const char* rule = RuleNameKey(row.unsubscribed_rule_id);
  SetText(time_, time);
  SetShown(time_, rule == nullptr);
  SetShown(left_, rule != nullptr);
  SetShown(unread_, unread);
  hstring subject = NameText(row.subject);
  if (subject.empty()) subject = Loc("burner_no_subject");
  subject_.Style(kit::StyleOf(still_   ? L"BurnerMailSnippetTextStyle"
                              : unread ? L"BurnerMailSubjectUnreadTextStyle"
                                       : L"BurnerMailSubjectTextStyle"));
  SetText(subject_, subject);
  const hstring snippet = NameText(row.snippet);
  SetText(snippet_, snippet);

  const Line label = LabelWords(row.label);
  const std::wstring files{CountText(row.attachment_count)};
  const hstring facts =
      FactsLine({fact, SpamText(row.spam_reason, row.spam_percent, row.spam_model_name, row.spam_reported),
                 AddressText(row.inbox_name), WordsOf(label.key),
                 0 < row.attachment_count ? SayCount("burner_attachments", row.attachment_count, files) : hstring{},
                 rule ? Say("burner_rule_by", InSentence(Loc(rule))) : hstring{}});
  facts_.Style(kit::StyleOf(!row.spam_reason.empty()          ? L"KitChipDangerTextStyle"
                            : label.shade == Shade::Caution ? L"KitChipCautionTextStyle"
                                                        : L"KitDetailTextStyle"));
  facts_.TextWrapping(xaml::TextWrapping::Wrap);
  SetText(facts_, facts);

  SetShown(code_.root(), !row.code.empty());
  if (!row.code.empty()) code_.Show(row.code, row.code_text);
  const bool offers = row.can_not_spam && acts_->notSpam;
  SetShown(notSpam_, offers);
  // its words start where the row's do, and not its edge, which shows only under the pointer
  notSpam_.Margin(ThicknessHelper::FromLengths(row.code.empty() ? -kTextButtonInset : 0, 0, 0, 0));
  const bool under = offers || !row.code.empty();
  SetShown(actions_, under);

  const bool first = place == kit::Place::First || place == kit::Place::Only;
  const bool last = place == kit::Place::Last || place == kit::Place::Only;
  SetShown(line_, !first);
  if (still_) return;
  open_.Style(kit::StyleOf(chosen ? L"KitRowButtonSelectedStyle" : L"KitRowButtonStyle"));
  const double top = first ? kRadius : 0;
  const double bottom = last && !under ? kRadius : 0;
  open_.CornerRadius(xaml::CornerRadiusHelper::FromRadii(top, top, bottom, bottom));

  // one sentence to a screen reader, with what the dot and the flag show
  const hstring spoken =
      FactsLine({row.unread ? Loc("burner_unread_mark") : hstring{}, row.flagged ? Loc("burner_flagged") : hstring{},
                 from, subject, snippet, rule ? Loc("burner_cleanup_unsubscribed") : hstring{}, facts, time});
  automation::AutomationProperties::SetName(open_, spoken);
  automation::AutomationProperties::SetAutomationId(open_, L"sidecar.mail." + winrt::to_hstring(row.key));
  automation::AutomationProperties::SetItemStatus(open_, chosen ? Loc("adv_selected") : hstring{});
}

bool MailRow::Focus() { return open_.Focus(xaml::FocusState::Programmatic); }

hstring MailRow::Name() const { return automation::AutomationProperties::GetName(open_); }

void MailCard::Add(std::vector<kit::Item>& items, const std::string& key, const Rows& rows,
                   std::vector<hstring> facts) {
  if (rows.empty()) return;
  items.push_back({.key = key,
                   .part = kit::Custom{.make =
                                           [this] {
                                             controls::Border card;
                                             card.Style(kit::StyleOf(L"KitCardStyle"));
                                             list_ = controls::StackPanel();
                                             card.Child(list_);
                                             views_.clear();
                                             drawn_.clear();
                                             return kit::FrameworkElement(card);
                                           },
                                       .update = [this, rows, facts = std::move(facts)](
                                                     const kit::FrameworkElement&) { Draw(rows, facts); }}});
}

void MailCard::Draw(const Rows& rows, const std::vector<hstring>& facts) {
  std::vector<std::pair<std::string, int64_t>> now;
  now.reserve(rows.size());
  for (const auto& row : rows) now.emplace_back(row->key, row->version);
  if (now == drawn_) return;
  drawn_ = std::move(now);
  while (rows.size() < views_.size()) {
    views_.pop_back();
    list_.Children().RemoveAtEnd();
  }
  while (views_.size() < rows.size()) {
    views_.push_back(std::make_shared<MailRow>(acts_));
    list_.Children().Append(views_.back()->root());
  }
  for (size_t i = 0; i < rows.size(); ++i) {
    views_[i]->Show(*rows[i], {}, kit::PlaceOf(static_cast<int>(i), static_cast<int>(rows.size())), false,
                    i < facts.size() ? facts[i] : hstring{});
  }
}

}  // namespace urnw::sidecar::burner
