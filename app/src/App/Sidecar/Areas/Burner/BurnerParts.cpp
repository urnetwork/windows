// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/BurnerParts.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.Globalization.NumberFormatting.h>
#include <winrt/Windows.System.h>

#include "Localization.h"
#include "Log.h"
#include "Strings.h"
#include "UrComponents.h"

namespace urnw::sidecar::burner {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;
namespace peers = automation::Peers;
namespace numbers = winrt::Windows::Globalization::NumberFormatting;
using winrt::Windows::Foundation::IInspectable;
using xaml::RoutedEventArgs;
using xaml::ThicknessHelper;
using xaml::VerticalAlignment;
using xaml::Visibility;

namespace {

constexpr double kEdge = kit::kSpaceL;
constexpr double kTight = kit::kSpaceS;
constexpr double kReadableWidth = kit::kReadableWidth;
constexpr int64_t kSenderFillCount = 8;
constexpr std::chrono::seconds kNoticeTime{6};

hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

void SetShown(const xaml::UIElement& element, bool shown) {
  const auto now = shown ? Visibility::Visible : Visibility::Collapsed;
  if (element.Visibility() != now) element.Visibility(now);
}

controls::ColumnDefinition ColumnOf(double value, xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(value, unit));
  return column;
}

bool LocalSystemTime(int64_t millis, SYSTEMTIME& local) {
  // 100 ns since 1601
  const int64_t ticks = (millis + 11'644'473'600'000) * 10'000;
  FILETIME file{static_cast<DWORD>(ticks & 0xFFFFFFFF), static_cast<DWORD>(ticks >> 32)};
  SYSTEMTIME utc{};
  return ::FileTimeToSystemTime(&file, &utc) && ::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
}

// How many of the person's days before today `local` was; below 0 for one to come.
int64_t DaysAgo(const SYSTEMTIME& local) {
  const auto dayOf = [](const SYSTEMTIME& time) {
    return std::chrono::year_month_day{std::chrono::year{time.wYear}, std::chrono::month{time.wMonth},
                                       std::chrono::day{time.wDay}};
  };
  SYSTEMTIME now{};
  ::GetLocalTime(&now);
  return DaysBetween(dayOf(local), dayOf(now));
}

std::wstring ReceiverName(const std::string& name) {
  return name.empty() ? Localized("burner_provider_other_device") : InSentence(name);
}

}  // namespace

void LoadLook() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  // its styles stand on the kit's
  kit::Load();
  xaml::ResourceDictionary look;
  look.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Sidecar/Areas/Burner/Burner.xaml"));
  xaml::Application::Current().Resources().MergedDictionaries().Append(look);
}

// ---- words ---------------------------------------------------------------------

hstring WordsOf(const char* key) { return key ? Loc(key) : hstring{}; }

kit::Tone ToneOf(Shade shade) {
  switch (shade) {
    case Shade::Good:
      return kit::Tone::Good;
    case Shade::Caution:
      return kit::Tone::Caution;
    case Shade::Danger:
      return kit::Tone::Danger;
    case Shade::Quiet:
      break;
  }
  return kit::Tone::Neutral;
}

hstring AddressText(std::string_view address) {
  return address.empty() ? hstring{} : hstring{InSentence(address)};
}

hstring UnreadText(const urnet::SidecarMailCount& unread) {
  return unread.more ? CountText(unread.count) + L"+" : CountText(unread.count);
}

kit::End UnreadEnd(const std::optional<urnet::SidecarMailCount>& unread, bool zero) {
  if (!unread || (!zero && unread->count <= 0 && !unread->more)) return kit::End::Go();
  const std::wstring count{UnreadText(*unread)};
  kit::End end = kit::End::Go(hstring{count});
  end.spoken = SayCount("burner_unread", unread->count, count);
  return end;
}

hstring MailDayText(const std::string& day) {
  if (day == "today") return Loc("burner_today");
  if (day == "yesterday") return Loc("burner_yesterday");
  if (day == "week") return Loc("burner_this_week");
  // a month, as 2026-11
  SYSTEMTIME time{};
  const char* const end = day.data() + day.size();
  const auto year = std::from_chars(day.data(), end, time.wYear);
  if (year.ec != std::errc{} || year.ptr == end || *year.ptr != '-') return winrt::to_hstring(day);
  if (std::from_chars(year.ptr + 1, end, time.wMonth).ec != std::errc{}) return winrt::to_hstring(day);
  time.wDay = 1;
  wchar_t text[128] = {};
  if (!::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_YEARMONTH, &time, nullptr, text, 128, nullptr)) {
    return winrt::to_hstring(day);
  }
  return kit::OwnDigits(winrt::to_string(text));
}

hstring MailTime(int64_t millis, const std::string& day) {
  SYSTEMTIME local{};
  wchar_t text[128] = {};
  if (!LocalSystemTime(millis, local)) return {};
  switch (WhenShown(day, DaysAgo(local))) {
    case When::Time:
      if (::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, text, 128)) {
        return kit::OwnDigits(winrt::to_string(text));
      }
      break;
    case When::Weekday:
      if (::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &local, L"ddd", text, 128, nullptr)) return hstring{text};
      break;
    case When::Date:
      break;
  }
  return DayText(millis);
}

hstring StartsAtText(int64_t millis) {
  return 0 < millis ? Say("burner_mail_starts_at", InSentence(MomentText(millis))) : hstring{};
}

hstring MomentText(int64_t millis) {
  SYSTEMTIME local{};
  const bool today = LocalSystemTime(millis, local) && DaysAgo(local) == 0;
  return today ? MailTime(millis, "today") : DateTimeText(millis);
}

hstring MailSizeText(const std::optional<urnet::SidecarMailSize>& size) {
  if (!size) return {};
  const wchar_t* unit = size->unit == urnet::SidecarMailSizeByte       ? L" B"
                        : size->unit == urnet::SidecarMailSizeKilobyte ? L" kB"
                        : size->unit == urnet::SidecarMailSizeMegabyte ? L" MB"
                                                                       : L" GB";
  numbers::DecimalFormatter formatter;
  formatter.FractionDigits(static_cast<int32_t>(size->fraction_digit_count));
  formatter.IsGrouped(true);
  return formatter.FormatDouble(static_cast<double>(size->tenths) / 10) + unit;
}

namespace {

hstring SpamReason(const std::string& reason, int64_t percent, const std::string& model) {
  const char* key = SpamKey(reason, percent, !model.empty());
  if (reason == urnet::SidecarMailSpamModel && !model.empty()) return Say(key, InSentence(model));
  if (reason != urnet::SidecarMailSpamFilter || percent < 0) return WordsOf(key);
  numbers::PercentFormatter formatter;
  formatter.FractionDigits(0);
  const std::wstring sure{formatter.FormatDouble(static_cast<double>(percent) / 100)};
  return Say(key, sure);
}

}  // namespace

hstring SpamText(const std::string& reason, int64_t percent, const std::string& model, bool reported) {
  return FactsLine({SpamReason(reason, percent, model), reported ? Loc("burner_spam_reported") : hstring{}});
}

hstring ReceiverText(const urnet::SidecarMailReceiver& receiver) {
  const std::wstring name = ReceiverName(receiver.name);
  if (receiver.online) return Say("burner_live_from", name);
  const std::wstring since{AgoText(receiver.offline_since_millis)};
  return FactsLine({Say("burner_search_device_offline", name),
                    since.empty() ? hstring{} : Say("widget_updated_ago", since)});
}

hstring GroupPeople(const urnet::SidecarBurnerInboxRow& row) {
  std::vector<std::string> named;
  if (row.you) named.push_back(Narrow(Localized("burner_group_you")));
  for (const std::string& person : ValuesOf(row.people)) named.push_back(winrt::to_string(NameText(person)));
  const std::wstring others{CountText(row.others_count)};
  if (named.empty()) {
    return row.others_count == 0 ? Loc("burner_group_nobody")
                                 : SayCount("burner_group_people", row.others_count, others);
  }
  if (0 < row.others_count) {
    named.push_back(winrt::to_string(SayCount("burner_group_others", row.others_count, others)));
  }
  return winrt::to_hstring(NamesText(named, 0));
}

hstring TaskText(const std::optional<urnet::SidecarMailTask>& task,
                 const std::function<const char*(std::string_view errorId)>& refused, const char* unknown) {
  if (!task) return {};
  if (task->state == urnet::SidecarMailTaskWaiting) return Loc("waiting_for_approval");
  if (task->state == urnet::SidecarMailTaskRefused) return WordsOf(refused(task->error_id));
  if (task->state == urnet::SidecarMailTaskUnknown) return WordsOf(unknown);
  return {};
}

bool IsRunning(const std::optional<urnet::SidecarMailTask>& task) {
  return task && task->state == urnet::SidecarMailTaskRunning;
}

bool IsWaiting(const std::optional<urnet::SidecarMailTask>& task) {
  return task && task->state == urnet::SidecarMailTaskWaiting;
}

hstring CategoryTaskText(const std::optional<urnet::SidecarMailTask>& task) {
  return TaskText(task, CategoryRefusalKey, "burner_category_write_unknown");
}

hstring ChangeTaskText(const std::optional<urnet::SidecarMailTask>& task) {
  return TaskText(task, ChangeRefusalKey, "burner_group_write_unknown");
}

// ---- items ---------------------------------------------------------------------

void AddMore(std::vector<kit::Item>& items, const std::string& key, ListEnd end, std::function<void()> more) {
  if (end == ListEnd::None) return;
  if (end == ListEnd::Loading) {
    items.push_back({.key = key + "-loading", .part = kit::Read{.skeletonRowCount = 1, .inCard = true}});
    return;
  }
  const char* label = end == ListEnd::Failed ? "retry" : "sessions_show_more";
  items.push_back({.key = key, .part = kit::Actions{{{.label = Loc(label), .run = std::move(more)}}}});
}

kit::Attention MailElsewhere(const std::optional<urnet::SidecarMailReceiver>& receiver, std::function<void()> pair,
                             std::function<void()> store) {
  std::vector<kit::Action> actions;
  if (receiver && receiver->can_pair) {
    actions.push_back({.label = Loc("burner_provider_pair"), .run = std::move(pair)});
  }
  if (receiver && receiver->can_store_indexer) {
    actions.push_back({.label = Loc("burner_provider_store"), .run = std::move(store)});
  }
  return {.title = Say("burner_provider_elsewhere", ReceiverName(receiver ? receiver->name : std::string())),
          .text = Loc("burner_provider_pair_or_store"),
          .actions = std::move(actions)};
}

void AddIndexerNotice(std::vector<kit::Item>& items, const urnet::SidecarMailIndexerNotice& notice,
                      const std::string& savedMail, std::vector<kit::Action> actions) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const NoticeKeys says =
      NoticeKeysOf(notice, savedMail, std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
  hstring lines;
  const auto add = [&lines](const hstring& line) { lines = lines.empty() ? line : lines + L"\n" + line; };
  if (says.restarted) {
    add(notice.started_by_device.empty() ? Loc(says.restarted) : Say(says.restarted, InSentence(notice.started_by_device)));
    add(Loc(says.unknownDevice));
  }
  if (says.setUp) {
    const std::wstring date = InSentence(DayText(notice.set_up_at_millis));
    add(notice.set_up_by_me || notice.set_up_by.empty() ? Say(says.setUp, date)
                                                        : Say(says.setUp, InSentence(notice.set_up_by), date));
  }
  if (says.receives) {
    add(notice.receiving ? Loc(says.receives)
                         : Say(says.receives, InSentence(DateTimeText(notice.receives_from_millis))));
  }
  if (says.saved) add(Loc(says.saved));
  const hstring title = Loc("burner_indexer_notice");
  if (says.readers) items.push_back({.key = "notice-title", .part = kit::SectionTitle{.text = title}});
  items.push_back({.key = "notice",
                   .part = kit::Attention{.title = says.readers ? Loc(says.readers) : title,
                                          .text = std::move(lines),
                                          .actions = std::move(actions)}});
}

kit::Item AllMailItem(const std::optional<urnet::SidecarReadState>& read,
                      const std::optional<urnet::SidecarMailCount>& unread, const Route& route,
                      std::function<void(const Route& route)> open) {
  const std::string state = read ? read->state : urnet::SidecarReadUnavailable;
  hstring line;
  if (state == urnet::SidecarReadEmpty) line = Loc("burner_no_mail");
  if (state == urnet::SidecarReadFailed || state == urnet::SidecarReadUnavailable) line = Loc("load_failed");
  return {.key = "all-mail",
          .part = kit::Group{{{.key = route.screen,
                               .title = Loc("burner_category_open_inbox"),
                               .supporting = line,
                               .end = UnreadEnd(unread, false),
                               .press = [open = std::move(open), route] { open(route); }}}}};
}

std::optional<kit::Item> RuleItem(const std::string& ruleId, std::function<void(const Route& route)> open) {
  const char* name = RuleNameKey(ruleId);
  if (!name) return std::nullopt;
  const Route blocked{place::kBlocked, urnet::SidecarMailBlockedFilterRule};
  return kit::Item{.key = "rule",
                   .part = kit::Group{{{.key = blocked.screen,
                                        .title = Loc("burner_cleanup_unsubscribed"),
                                        .supporting = Say("burner_rule_by", InSentence(Loc(name))),
                                        .end = kit::End::Go(),
                                        .press = [open = std::move(open), blocked] { open(blocked); }}}}};
}

kit::Row SendWhenApprovedRow(bool on, std::function<void(bool on)> toggled) {
  return {.key = "send-when-approved",
          .title = Loc("burner_send_when_approved"),
          .supporting = Loc("burner_send_when_approved_address"),
          .end = kit::End::Switch(on, std::move(toggled))};
}

// ---- views ---------------------------------------------------------------------

kit::Item ToApprovals(const std::string& key, std::function<void()> open) {
  return {.key = key,
          .part = kit::Actions{.actions = {{.label = Loc("settings_pending_approvals"), .run = std::move(open)}}, .text = true}};
}

void AddressField::Add(std::vector<kit::Item>& items, const std::string& key, const urnet::SidecarAddressForm& form) {
  if (fillNumber_ != form.fill_number) {
    fillNumber_ = form.fill_number;
    text_ = winrt::to_hstring(form.text);
    ++fill_;
  }
  const Line check = AddressCheck(form.check);
  kit::Field field{.label = Loc("burner_address_label"),
                   .text = text_,
                   .fill = fill_,
                   .placeholder = Loc("burner_name_hint"),
                   .suffix = winrt::to_hstring(form.suffix),
                   .enabled = !form.creating,
                   .line = WordsOf(check.key),
                   .tone = ToneOf(check.shade),
                   .edited = [this](std::string typed) { OnEdited(std::move(typed)); },
                   .entered = form.can_create ? acts_.create : std::function<void()>{}};
  if (form.check == urnet::SidecarAddressCheckFailed) {
    field.help = kit::Action{.label = Loc("retry"), .run = acts_.checkAgain};
  }
  items.push_back({.key = key, .part = std::move(field)});

  const Line result = AddressResult(form.result, form.result_error_id);
  AddSaid(items, key + "-result", WordsOf(result.key), ToneOf(result.shade));
  // the approval makes no address by itself
  if (form.result == urnet::SidecarAddressResultWaiting) {
    items.push_back({.key = key + "-waiting", .part = kit::Note{Loc("burner_waiting_address_line")}});
    items.push_back(ToApprovals(key + "-approvals", acts_.approvals));
  }
}

void AddressField::OnEdited(std::string typed) {
  // a name pasted with its domain is the name alone
  std::string name = urnet::sidecarMailNameOf(typed);
  const bool cut = name != typed;
  if (cut) {
    text_ = winrt::to_hstring(name);
    ++fill_;
  }
  acts_.edit(std::move(name));
  if (cut) acts_.redraw();
}

kit::Action CreateAction(const urnet::SidecarAddressForm& form, const char* key, std::function<void()> create) {
  return {.label = Loc(form.result == urnet::SidecarAddressResultWaiting ? "retry" : key),
          .run = std::move(create),
          .enabled = form.can_create || form.creating,
          .busy = form.creating};
}

SenderCircle::SenderCircle() {
  LoadLook();
  initial_ = kit::MakeText(L"BurnerSenderTextStyle");
  icon_ = controls::FontIcon();
  icon_.Style(kit::StyleOf(L"BurnerSenderIconStyle"));
  controls::Grid both;
  both.Children().Append(initial_);
  both.Children().Append(icon_);
  circle_.Child(both);
  automation::AutomationProperties::SetAccessibilityView(initial_, peers::AccessibilityView::Raw);
  automation::AutomationProperties::SetAccessibilityView(icon_, peers::AccessibilityView::Raw);
}

void SenderCircle::Show(const std::string& initial, int64_t color) {
  static constexpr const wchar_t* kFills[kSenderFillCount] = {
      L"BurnerSender0Style", L"BurnerSender1Style", L"BurnerSender2Style", L"BurnerSender3Style",
      L"BurnerSender4Style", L"BurnerSender5Style", L"BurnerSender6Style", L"BurnerSender7Style"};
  circle_.Style(kit::StyleOf(kFills[((color % kSenderFillCount) + kSenderFillCount) % kSenderFillCount]));
  initial_.Text(winrt::to_hstring(initial));
  SetShown(icon_, initial.empty());
}

CodeChip::CodeChip(std::function<void(const hstring& code)> copy) {
  LoadLook();
  button_.Style(kit::StyleOf(L"BurnerCodeButtonStyle"));
  button_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  // digits have no direction of their own: on a page read from the right "418 302" would
  // stand as "302 418"
  button_.FlowDirection(xaml::FlowDirection::LeftToRight);
  controls::ToolTipService::SetToolTip(button_, winrt::box_value(Loc("burner_copy_code")));
  button_.Click([code = code_, copy = std::move(copy)](const IInspectable&, const RoutedEventArgs&) { copy(*code); });
}

void CodeChip::Show(const std::string& code, const std::string& text) {
  *code_ = winrt::to_hstring(code);
  button_.Content(winrt::box_value(winrt::to_hstring(text)));
  automation::AutomationProperties::SetName(button_, Loc("burner_copy_code") + L", " + winrt::to_hstring(text));
}

std::shared_ptr<NoticeBar> NoticeBar::Make(const kit::FrameworkElement& over, const ScreenContext& context, Acts acts) {
  std::shared_ptr<NoticeBar> bar(new NoticeBar(over, context, std::move(acts)));
  bar->Build();
  return bar;
}

NoticeBar::~NoticeBar() {
  if (timer_) timer_.Stop();
}

void NoticeBar::Build() {
  const std::weak_ptr<NoticeBar> weak = weak_from_this();
  card_ = controls::Border();
  card_.Style(kit::StyleOf(L"KitCardStyle"));
  card_.MaxWidth(kReadableWidth);
  card_.Padding(ThicknessHelper::FromLengths(kit::kSpaceL, kTight, kTight, kTight));

  controls::StackPanel lines;
  lines.VerticalAlignment(VerticalAlignment::Center);
  words_ = kit::MakeText(L"KitBodyTextStyle");
  more_ = kit::MakeText(L"KitDetailTextStyle", Loc("burner_not_learned"));
  report_ = kit::MakeText(L"KitBodyTextStyle");
  // offered only once the person has read what a report sends
  send_ = kit::MakeButton({.label = Loc("burner_spam_report_yes"),
                           .run =
                               [weak] {
                                 if (const auto self = weak.lock()) self->acts_.answer(self->number_, true);
                               }},
                          kit::Weight::Text);
  review_ = kit::MakeButton({.label = Loc("bot_thr_review"),
                             .run =
                                 [weak] {
                                   if (const auto self = weak.lock()) {
                                     self->context_.follow(Section::Account, {{"settings"}, {"pending_approvals"}});
                                   }
                                 }},
                            kit::Weight::Text);
  for (const kit::FrameworkElement& line : {kit::FrameworkElement(words_), kit::FrameworkElement(more_),
                                            kit::FrameworkElement(report_), kit::FrameworkElement(send_),
                                            kit::FrameworkElement(review_)}) {
    lines.Children().Append(line);
  }
  undo_ = kit::MakeButton({.label = Loc("burner_undo"),
                           .run =
                               [weak] {
                                 if (const auto self = weak.lock()) self->acts_.undo(self->number_);
                               }},
                          kit::Weight::Text);
  undo_.VerticalAlignment(VerticalAlignment::Center);
  controls::Grid both;
  both.ColumnSpacing(kTight);
  both.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Star));
  both.ColumnDefinitions().Append(ColumnOf(0, xaml::GridUnitType::Auto));
  controls::Grid::SetColumn(undo_, 1);
  both.Children().Append(lines);
  both.Children().Append(undo_);
  card_.Child(both);

  timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
  timer_.Interval(kNoticeTime);
  timer_.IsRepeating(false);
  timer_.Tick([weak](const IInspectable&, const IInspectable&) {
    const auto self = weak.lock();
    if (self && !self->held_ && !self->asks_ && !self->sends_ && self->number_ != 0) self->acts_.dismiss(self->number_);
  });
  const auto hold = [weak](bool held) {
    if (const auto self = weak.lock()) self->Hold(held);
  };
  card_.PointerEntered([hold](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) { hold(true); });
  card_.PointerExited([hold](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) { hold(false); });
  card_.GotFocus([hold](const IInspectable&, const RoutedEventArgs&) { hold(true); });
  card_.LostFocus([hold](const IInspectable&, const RoutedEventArgs&) { hold(false); });
  SetShown(card_, false);
}

bool NoticeBar::Show(const std::optional<urnet::SidecarMailNotice>& notice) {
  const hstring words = notice ? WordsOf(NoticeKey(notice->state, notice->change, notice->undoes)) : hstring{};
  // the person's own tap on Report, which changes nothing about the message itself
  const bool tapped = notice && notice->change == urnet::SidecarMailActReport;
  const bool offers = notice && notice->asks_report && notice->report_notice_seen;
  hstring report = notice ? WordsOf(ReportKey(notice->report_state)) : hstring{};
  if (report.empty() && tapped && offers) report = WordsOf(ReportAskKey(notice->report_to));
  const bool isNumberNew = !notice || number_ != notice->number;
  const bool isWordsNew = isNumberNew || words_.Text() != words;
  const bool isReportNew = isNumberNew || report_.Text() != report;
  number_ = notice ? notice->number : 0;
  sends_ = notice && notice->report_state == urnet::SidecarMailReportSending;
  words_.Text(words);
  report_.Text(report);
  SetShown(words_, !words.empty());
  SetShown(report_, !report.empty());
  SetShown(more_, notice && notice->not_learned);
  SetShown(send_, offers);
  SetShown(review_, notice && notice->report_state == urnet::SidecarMailReportWaiting &&
                        !notice->report_approval_id.empty());
  SetShown(undo_, notice && notice->can_undo);
  const bool says = !words.empty() || !report.empty();
  SetShown(card_, says);
  const bool asked = asks_;
  Ask(notice && notice->asks_report && !notice->report_notice_seen && closed_ != number_ ? &*notice : nullptr);
  if (!says) {
    timer_.Stop();
    // one that says nothing is done with at once. Whom a report would tell is only being
    // asked at first, and then its question stands over the page
    if (notice && !tapped) acts_.dismiss(notice->number);
    return false;
  }
  if (isWordsNew && !words.empty()) Announce(words_);
  if (isReportNew && !report.empty()) Announce(report_);
  if (isWordsNew || isReportNew || asked != asks_) Wait();
  return true;
}

void NoticeBar::Ask(const urnet::SidecarMailNotice* notice) {
  asks_ = notice != nullptr;
  if (!notice) {
    sheet_.Close();
    return;
  }
  const std::weak_ptr<NoticeBar> weak = weak_from_this();
  const auto answer = [weak, number = number_](bool report) {
    if (const auto self = weak.lock()) self->acts_.answer(number, report);
  };
  const hstring sends = Loc("burner_spam_report_notice");
  SheetParts parts{.title = WordsOf(ReportAskKey(notice->report_to))};
  parts.items.push_back({.key = "sends", .part = kit::Words{sends}});
  parts.action = {.label = Loc("burner_spam_report_yes"), .run = [answer] { answer(true); }, .agrees = true};
  parts.asked = std::to_string(number_) + "\n" + notice->report_to + "\n" + winrt::to_string(sends);
  parts.foot.push_back({.key = "no",
                        .part = kit::Actions{.actions = {{.label = Loc("burner_spam_report_no"),
                                                          .run = [answer] { answer(false); },
                                                          .plain = true}}}});
  // the window shows one dialog, so the list and the message beside it can't both ask. What
  // didn't show was not closed by the person, and the notice stays.
  const auto shown = std::make_shared<bool>(false);
  ScreenContext context = context_;
  context.show = [show = context_.show, shown](const controls::ContentDialog& dialog) {
    return *shown = show(dialog);
  };
  const bool tapped = notice->change == urnet::SidecarMailActReport;
  sheet_.Show(over_, context, std::move(parts), [weak, shown, tapped, number = number_] {
    const auto self = weak.lock();
    if (!self || !*shown) return;
    closed_ = number;
    self->asks_ = false;
    // the next tap on Report asks again
    if (tapped) return self->acts_.dismiss(number);
    self->Wait();
  });
}

void NoticeBar::Hold(bool held) {
  held_ = held;
  Wait();
}

void NoticeBar::Wait() {
  timer_.Stop();
  if (!held_ && !asks_ && !sends_ && number_ != 0) timer_.Start();
}

// ---- a link --------------------------------------------------------------------

namespace {

// a message may link to a plain http page and to an address, which Shell/Links.h opens not
winrt::fire_and_forget OpenMailLink(std::string url) {
  try {
    const winrt::Windows::Foundation::Uri uri(winrt::to_hstring(url));
    const hstring scheme = uri.SchemeName();
    // the sdk marks no other, and the shell would run a program for one
    if (scheme != L"http" && scheme != L"https" && scheme != L"mailto") co_return;
    co_await winrt::Windows::System::Launcher::LaunchUriAsync(uri);
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a link did not open: {}", winrt::to_string(e.message()));
  }
}

}  // namespace

void AskLink(const ScreenContext& context, const xaml::XamlRoot& root, const std::string& url, const std::string& host,
             std::function<void(const hstring& text)> copy, const std::string& otherHost) {
  const auto column = kit::Column::Make(kit::Surface::Sheet);
  std::vector<kit::Item> items;
  if (!host.empty()) items.push_back({.key = "host", .part = kit::Words{AddressText(host)}});
  if (!otherHost.empty()) {
    AddSaid(items, "other", Say("burner_link_other", InSentence(AddressText(otherHost)), InSentence(AddressText(host))),
            kit::Tone::Danger);
  }
  items.push_back({.key = "url", .part = kit::Words{winrt::to_hstring(url), kit::WordsUse::Code}});
  items.push_back({.key = "line", .part = kit::Note{Loc("burner_link_line")}});
  items.push_back({.key = "copy",
                   .part = kit::Actions{{{.label = Loc("copy"),
                                          .run = [copy = std::move(copy), text = winrt::to_hstring(url)] { copy(text); }}}}});
  column->Show(std::move(items));
  // the sheet's own button closes it
  const auto held = std::make_shared<std::weak_ptr<kit::Sheet>>();
  const auto sheet = kit::Sheet::Make(root, Loc("burner_link_title"), column,
                                      {.label = Loc("burner_link_open"), .run = [held, url] {
                                         OpenMailLink(url);
                                         if (const auto open = held->lock()) open->Close();
                                       }});
  *held = sheet;
  context.show(sheet->dialog());
}

}  // namespace urnw::sidecar::burner
