// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ThreadViews.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/CalendarOffer.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/ThreadRows.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Settings/RecordErase.h"
#include "Sidecar/Core/RunActWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using controls::TextBlock;
using winrt::Windows::Foundation::IInspectable;

namespace {

constexpr int kThinkingLineCount = 3;
constexpr int kOutputLineCount = 3;
// a quicker call shows no time
constexpr int64_t kShownMillis = 1'000;
constexpr const wchar_t* kGlyphOpen = L"\xE70D";
constexpr const wchar_t* kGlyphClose = L"\xE70E";
// a card's own edge is in the room of what it holds
constexpr double kCardEdge = kEdge - 1;

hstring Text(std::string_view text) { return winrt::to_hstring(text); }

controls::FontIcon MakeChevron() {
  controls::FontIcon chevron;
  chevron.Style(kit::StyleOf(L"KitChevronStyle"));
  chevron.VerticalAlignment(xaml::VerticalAlignment::Center);
  return chevron;
}

void ShowOpen(const controls::Button& button, const controls::FontIcon& chevron, const hstring& name, bool open) {
  chevron.Glyph(open ? kGlyphClose : kGlyphOpen);
  xaml::Automation::AutomationProperties::SetName(
      button, FactsLine({name, open ? Loc("bot_run_show_less") : Loc("bot_run_show_more")}));
}

controls::Grid MakeAcross(std::initializer_list<double> stars) {
  controls::Grid grid;
  for (const double star : stars) {
    controls::ColumnDefinition column;
    column.Width(0 < star ? xaml::GridLengthHelper::FromValueAndType(star, xaml::GridUnitType::Star)
                          : xaml::GridLengthHelper::Auto());
    grid.ColumnDefinitions().Append(column);
  }
  return grid;
}

void PutAt(const controls::Grid& grid, const kit::FrameworkElement& element, int column) {
  controls::Grid::SetColumn(element, column);
  grid.Children().Append(element);
}

// A text the person can select, with what the run offers for a selection.
void OfferMenu(const TextBlock& text, const ThreadLinks& links) {
  if (!links.menu) return;
  text.ContextFlyout(links.menu);
  text.SelectionFlyout(links.menu);
}
// Its menu has Erase while the record has the row (RedactMenu).
void SetErases(const TextBlock& text, const ThreadRow& row) {
  text.Tag(row.entry_ids.empty()
               ? nullptr
               : winrt::box_value(winrt::to_hstring(settings::EraseMessageArgument(row.run_id, row.entry_ids))));
}

}  // namespace

// The form of one kind of rows.
class ThreadRowView::Part : protected Lives {
 public:
  virtual ~Part() = default;
  virtual kit::FrameworkElement root() const = 0;
  virtual void Set(const ThreadRow& row, const ListText& text, bool open) = 0;
  virtual hstring Name() const = 0;
  virtual bool Focus() { return false; }
};

// What was said: the person's words by their mark and their weight, a program's or
// another agent's quieter, an answer, and what the model thought, folded.
class ThreadRowView::TextPart final : public Part {
 public:
  explicit TextPart(const ThreadLinks& links) : links_(links) {
    root_ = MakeAcross({0, 1});
    mark_ = kit::MakeText(L"BotPromptMarkStyle");
    PutAt(root_, mark_, 0);
    controls::StackPanel stack;
    title_ = kit::MakeText(L"KitDetailTextStyle", Loc("bot_run_thinking"));
    controls::Grid head = MakeAcross({0, 0});
    head.ColumnSpacing(kit::kSpaceXs);
    foldText_ = kit::MakeText(L"KitDetailTextStyle");
    chevron_ = MakeChevron();
    PutAt(head, foldText_, 0);
    PutAt(head, chevron_, 1);
    fold_.Style(kit::StyleOf(L"KitFoldButtonStyle"));
    fold_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    fold_.Content(head);
    fold_.Click(Living([this, &links](const IInspectable&, const xaml::RoutedEventArgs&) { links.fold(key_); }));
    working_ = MakeAcross({0, 1});
    working_.ColumnSpacing(kTight);
    PutAt(working_, kit::MakeDot(kit::Dot::Working), 0);
    PutAt(working_, kit::MakeText(L"KitDetailTextStyle", Loc("bot_work_working")), 1);
    whole_ = TextBlock();
    OfferMenu(whole_, links);
    for (const xaml::UIElement& element :
         {xaml::UIElement{title_}, xaml::UIElement{fold_}, xaml::UIElement{working_}, xaml::UIElement{whole_},
          xaml::UIElement{growing_.root()}, xaml::UIElement{files_->root()}}) {
      stack.Children().Append(element);
    }
    PutAt(root_, stack, 1);
  }

  kit::FrameworkElement root() const override { return root_; }

  void Set(const ThreadRow& row, const ListText& text, bool open) override {
    key_ = row.key;
    const bool asks = row.kind == urnet::SidecarThreadUser;
    // a teammate's task: never the person's own, whatever else the row says
    const bool guest = asks && row.is_guest;
    const bool own = asks && row.person && !guest;
    const bool thinks = row.kind == urnet::SidecarThreadThinking;
    const bool writes = row.writing && !asks;
    // while it is written its last lines are the ones to see, and after that its first
    const std::optional<std::string_view> folded =
        thinks ? FoldedLines(text.text, kThinkingLineCount, writes) : std::nullopt;

    SetShown(mark_, asks && !guest);
    mark_.Text(row.continues ? L"" : L"\x203A");
    const hstring from = !guest                   ? hstring{}
                         : row.guest_name.empty() ? Loc("agent_access_from_teammate")
                                                  : Say("agent_access_from", InSentence(row.guest_name));
    title_.Text(guest ? from : Loc("bot_run_thinking"));
    SetShown(title_, !row.continues && (guest || (thinks && !folded)));
    SetShown(fold_, folded.has_value());
    if (folded) {
      foldText_.Text(!row.continues ? Loc("bot_run_thinking")
                     : open         ? Loc("bot_run_show_less")
                                    : Loc("bot_run_show_more"));
      ShowOpen(fold_, chevron_, Loc("bot_run_thinking"), open);
    }
    const bool waits = writes && !thinks && text.text.empty();
    SetShown(working_, waits);

    const wchar_t* styleKey = thinks               ? L"KitDetailTextStyle"
                              : !asks              ? L"KitBodyTextStyle"
                              : own                ? L"BotPromptTextStyle"
                                                   : L"KitBodyMutedTextStyle";
    const NamedFiles* files =
        links_.files && !asks && !thinks && !writes ? links_.files(row.key, text.text) : nullptr;
    const bool hasFiles = files && !files->empty();
    SetShown(files_->root(), hasFiles);
    std::vector<kit::Item> items;
    if (hasFiles) items = NamedFileItems(*files, links_.file);
    firstFile_ = items.empty() ? std::string() : items.front().key;
    files_->Show(std::move(items));
    const bool grows = writes && !(folded && !open);
    SetShown(growing_.root(), grows);
    if (grows) {
      growing_.Show(styleKey, row.key, text);
      SetWords(whole_, {});
      name_ = thinks ? Loc("bot_run_thinking") : Loc("bot_work_working");
      return;
    }
    growing_.Clear();
    if (styleKey_ != styleKey) {
      styleKey_ = styleKey;
      whole_.Style(kit::StyleOf(styleKey));
    }
    // what still comes would take a selection with it
    whole_.IsTextSelectionEnabled(!writes);
    SetErases(whole_, row);
    SetWords(whole_, Text(folded && !open ? *folded : TrimmedEnd(text.text)));
    name_ = writes ? Loc("bot_run_thinking")
                   : FactsLine({thinks                      ? Loc("bot_run_thinking")
                                : own                       ? Loc("bot_agents_you")
                                                            : from,
                                whole_.Text()});
  }

  hstring Name() const override { return name_; }
  bool Focus() override {
    if (!firstFile_.empty()) return files_->Focus(firstFile_);
    return fold_.Visibility() == xaml::Visibility::Visible && fold_.Focus(xaml::FocusState::Programmatic);
  }

 private:
  std::string key_;
  std::string firstFile_;
  std::wstring styleKey_;
  hstring name_;
  controls::Grid root_{nullptr};
  TextBlock mark_{nullptr};
  TextBlock title_{nullptr};
  controls::Button fold_;
  TextBlock foldText_{nullptr};
  controls::FontIcon chevron_{nullptr};
  controls::Grid working_{nullptr};
  TextBlock whole_{nullptr};
  GrowingText growing_;
  const ThreadLinks& links_;
  const std::shared_ptr<kit::Column> files_ = kit::Column::MakeHead();
};

// A call: its name and what it was called with, how it stands, and under that the end
// of its output, or what an edit changed, or what a search found.
class ThreadRowView::CallPart final : public Part {
 public:
  explicit CallPart(const ThreadLinks& links) : links_(links) {
    root_.Spacing(kTight);
    head_ = MakeAcross({0, 1, 0, 0});
    head_.ColumnSpacing(kTight);
    name_ = kit::MakeText(L"BotCallNameStyle");
    summary_ = kit::MakeText(L"BotCallTextStyle");
    chevron_ = MakeChevron();
    PutAt(head_, name_, 0);
    PutAt(head_, summary_, 1);
    PutAt(head_, state_, 2);
    PutAt(head_, chevron_, 3);
    state_.VerticalAlignment(xaml::VerticalAlignment::Center);
    press_.Style(kit::StyleOf(L"KitRowButtonStyle"));
    press_.Click(Living([this](const IInspectable&, const xaml::RoutedEventArgs&) { links_.fold(key_); }));
    plain_.Padding(xaml::ThicknessHelper::FromLengths(kCardEdge, kit::kSpaceXs, kCardEdge, kit::kSpaceXs));
    plain_.MinHeight(kit::kRowHeight);
    head_.VerticalAlignment(xaml::VerticalAlignment::Center);
    plain_.Child(head_);
    SetShown(press_, false);

    mailbox_ = kit::MakeText(L"BotCallTextStyle");
    mail_ = kit::MakeText(L"KitDetailStrongTextStyle");
    notAdded_ = kit::MakeText(L"KitDetailStrongTextStyle");
    for (const TextBlock& each : {mailbox_, mail_, notAdded_}) {
      each.TextWrapping(xaml::TextWrapping::Wrap);
      each.Margin(xaml::ThicknessHelper::FromLengths(kCardEdge, 0, kCardEdge, kit::kSpaceXs));
    }
    line_ = kit::MakeText(L"KitDetailTextStyle");
    line_.Margin(xaml::ThicknessHelper::FromLengths(kCardEdge, 0, kCardEdge, kTight));
    calendars_ = kit::MakeButton({.label = Loc("calendar_links_title"),
                                  .run = Living([this] {
                                    if (links_.calendars) links_.calendars();
                                  })},
                                 kit::Weight::Text);
    calendars_.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceXs, 0, kit::kSpaceXs, kit::kSpaceXs));
    output_ = kit::MakeText(L"BotOutputTextStyle");
    OfferMenu(output_, links);
    controls::StackPanel out;
    out.Children().Append(output_);
    out.Children().Append(growing_.root());
    out.Children().Append(diff_);
    out_.Padding(xaml::ThicknessHelper::FromLengths(kCardEdge, 0, kCardEdge, kit::kSpaceM));
    out_.Child(out);
    all_ = kit::MakeButton({.label = Loc("bot_agents_show_all"),
                            .run = Living([this] {
                              if (links_.output) links_.output(key_);
                            })},
                           kit::Weight::Text);
    all_.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceXs, 0, kit::kSpaceXs, kit::kSpaceXs));
    stopJob_ = kit::MakeButton({.label = Loc("run_act_stop_job"),
                                .run = Living([this] {
                                  if (links_.stopJob) links_.stopJob(jobId_);
                                })},
                               kit::Weight::Text);
    stopJob_.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceXs, 0, kit::kSpaceXs, kit::kSpaceXs));
    stopping_ = kit::MakeText(L"KitDetailTextStyle");
    stopping_.Margin(xaml::ThicknessHelper::FromLengths(kCardEdge, 0, kCardEdge, kTight));
    controls::StackPanel card;
    for (const xaml::UIElement& element : {xaml::UIElement{plain_}, xaml::UIElement{press_}, xaml::UIElement{mailbox_},
                                           xaml::UIElement{mail_}, xaml::UIElement{line_},
                                           xaml::UIElement{notAdded_}, xaml::UIElement{calendars_},
                                           xaml::UIElement{offers_}, xaml::UIElement{stopJob_},
                                           xaml::UIElement{stopping_},
                                           xaml::UIElement{out_}, xaml::UIElement{all_}}) {
      card.Children().Append(element);
    }
    card_.Style(kit::StyleOf(L"KitCardStyle"));
    card_.Child(card);
    terms_ = kit::MakeText(L"KitDetailTextStyle");
    root_.Children().Append(card_);
    passed_ = kit::MakeText(L"KitDetailTextStyle");
    root_.Children().Append(found_.root());
    root_.Children().Append(passed_);
    root_.Children().Append(seenBy_);
    root_.Children().Append(terms_);
  }

  kit::FrameworkElement root() const override { return root_; }

  void Set(const ThreadRow& row, const ListText& text, bool open) override {
    const urnet::SidecarThreadToolView& tool = *row.tool;
    const bool another = std::exchange(key_, row.key) != row.key;
    // what it was called with and what it answered go together
    SetErases(output_, row);
    const std::vector<urnet::SidecarThreadDiffLine>& lines =
        tool.diff ? ValuesOf(tool.diff->lines) : ValuesOf(std::optional<urnet::SidecarThreadDiffLineList>{});
    // the sentence for it takes the place of the output, which is the core's own English
    const bool isRefused = tool.state == urnet::SidecarThreadToolFailed &&
                           tool.needs == urnet::SidecarThreadNeedsPrivateInputNotHere;
    const bool showsText = !tool.diff && !tool.search && !isRefused;
    const std::optional<std::string_view> folded =
        showsText ? FoldedLines(text.text, kOutputLineCount, true) : std::nullopt;
    const bool folds = folded || static_cast<size_t>(kOutputLineCount) < lines.size();
    const bool whole = open || !folds;

    // the words of the call change with the row's version, and not with its output
    if (another || version_ != row.version || open_ != open || folds_ != folds) {
      version_ = row.version;
      open_ = open;
      SetHead(tool, open, folds);
      ShowDiff(tool, lines, open);
      SetShown(all_, open && !isRefused && tool.can_read_output && 0 < tool.omitted_line_count && links_.output != nullptr);
    }
    // told to stop, which the row's version doesn't say
    ShowStop(tool, another);
    ShowOutput(row.key, text, folded, whole, tool.state == urnet::SidecarThreadToolRunning, showsText);
    ShowFound(tool);
  }

  hstring Name() const override { return FactsLine({spoken_, stopping_.Text()}); }
  bool Focus() override { return folds_ && press_.Focus(xaml::FocusState::Programmatic); }

 private:
  void SetHead(const urnet::SidecarThreadToolView& tool, bool open, bool folds) {
    SetWords(name_, Text(tool.name));
    // the mail that a call read says more to a person than the id it was asked by
    const hstring summary = tool.mail ? hstring{} : Text(tool.summary);
    SetWords(summary_, summary);
    SetWords(mailbox_, tool.mail && !tool.mail->address.empty() ? LeftToRight(std::wstring{Text("ur://mail/" + tool.mail->address)})
                                                                : hstring{});
    SetWords(mail_, tool.mail ? FactsLine({NameText(tool.mail->sender), NameText(tool.mail->subject)}) : hstring{});
    summary_.TextWrapping(open ? xaml::TextWrapping::Wrap : xaml::TextWrapping::NoWrap);
    const hstring state = ShowState(tool);
    if (std::exchange(folds_, folds) != folds) {
      plain_.Child(nullptr);
      press_.Content(nullptr);
      if (folds) {
        press_.Content(head_);
      } else {
        plain_.Child(head_);
      }
    }
    SetShown(plain_, !folds);
    SetShown(press_, folds);
    SetShown(chevron_, folds);

    std::vector<hstring> facts;
    if (tool.diff) {
      facts.push_back(
          LeftToRight(L"+" + CountIn(tool.diff->added_count) + L" \x2212" + CountIn(tool.diff->removed_count)));
    }
    facts.push_back(NeedsWords(tool, links_.device));
    if (tool.state == urnet::SidecarThreadToolParked) facts.push_back(Loc("bot_run_carries_on"));
    facts.push_back(ParkedOutcomeWords(tool.parked_outcome));
    SetWords(line_, FactsLine(facts));

    const std::string offer = tool.calendar_not_added && links_.host ? tool.calendar_not_added->offer : std::string{};
    if (!offer.empty() && !offer_) {
      offer_ = std::make_unique<CalendarOffer>(*links_.host);
      offers_.Child(offer_->root());
    }
    if (offer_) offer_->Set(offer);
    SetShown(offers_, !offer.empty());
    // the cards say what the titles would
    SetWords(notAdded_, !tool.calendar_not_added ? hstring{}
                        : offer.empty()          ? NotAddedWords(*tool.calendar_not_added)
                                                 : Loc("calendar_not_added"));
    SetShown(calendars_, tool.calendar_not_added && links_.calendars);

    const hstring called = FactsLine({Text(tool.name), summary, mailbox_.Text(), mail_.Text(), state});
    spoken_ = FactsLine({called, line_.Text(), notAdded_.Text()});
    ShowOpen(press_, chevron_, called, open);
  }

  // One job of a run that goes on: stopping it leaves the agent with the rest.
  void ShowStop(const urnet::SidecarThreadToolView& tool, bool another) {
    jobId_ = tool.job_id;
    const ThreadLinks::JobStop stop = links_.jobStop && IsJobToStop(tool.job_id, tool.state)
                                          ? links_.jobStop(tool.job_id)
                                          : ThreadLinks::JobStop::No;
    SetShown(stopJob_, stop == ThreadLinks::JobStop::Offered && links_.stopJob != nullptr);
    const hstring words = stop == ThreadLinks::JobStop::Asked ? Loc("run_act_stopping") : hstring{};
    const bool isNews = !another && !words.empty() && stopping_.Text().empty();
    SetWords(stopping_, words);
    // not of one that only scrolled into view
    if (isNews) Announce(stopping_);
  }

  // Events that no linked calendar took. It says what the call came to, and not whether the
  // person added them since. Their titles are the agent's words.
  static hstring NotAddedWords(const urnet::SidecarThreadCalendarNotAdded& events) {
    constexpr size_t kTitleCount = 3;
    std::wstring words{Loc("calendar_not_added")};
    const std::vector<std::string>& titles = ValuesOf(events.titles);
    const size_t count = std::min(titles.size(), kTitleCount);
    if (0 < count) words += L"\n" + std::wstring(Loc("calendar_not_added_proposed"));
    for (size_t i = 0; i < count; ++i) words += L"\n" + std::wstring(NameText(titles[i]));
    const int64_t more = events.count - static_cast<int64_t>(count);
    if (0 < count && 0 < more) words += L"\n" + std::wstring(SayCount("bridge_holds_more", more, CountIn(more)));
    return hstring{words};
  }

  // Beside the call; its words, for a screen reader.
  hstring ShowState(const urnet::SidecarThreadToolView& tool) {
    const std::string& state = tool.state;
    if (state == urnet::SidecarThreadToolDone) {
      const hstring took = kShownMillis <= tool.duration_millis ? TookText(tool.duration_millis) : hstring{};
      state_.Child(took.empty() ? nullptr : kit::MakeText(L"KitDetailTextStyle", took));
      return took;
    }
    if (state == urnet::SidecarThreadToolRunning) {
      state_.Child(kit::MakeDot(kit::Dot::Working));
      return Loc("bot_run_tool_running");
    }
    if (state == urnet::SidecarThreadToolFailed) {
      state_.Child(kit::MakeText(L"KitChipDangerTextStyle", Loc("bot_run_tool_failed")));
      return Loc("bot_run_tool_failed");
    }
    const hstring words = state == urnet::SidecarThreadToolBackground ? Loc("bot_run_tool_background")
                          : state == urnet::SidecarThreadToolQueued   ? Loc("attached_queued")
                          : state == urnet::SidecarThreadToolParked   ? Loc("bot_wait_parked")
                                                                      : Loc("bot_run_stopped");
    state_.Child(kit::MakeChip(words, kit::Tone::Neutral));
    return words;
  }

  // One text for each run of lines of a kind.
  void ShowDiff(const urnet::SidecarThreadToolView& tool, const std::vector<urnet::SidecarThreadDiffLine>& lines,
                bool open) {
    const auto views = diff_.Children();
    views.Clear();
    const size_t count = open ? lines.size() : std::min<size_t>(lines.size(), kOutputLineCount);
    for (size_t i = 0; i < count;) {
      const urnet::SidecarThreadDiffLine& first = lines[i];
      std::string words = first.text;
      for (++i; i < count && lines[i].added == first.added && lines[i].removed == first.removed; ++i) {
        words += "\n" + lines[i].text;
      }
      views.Append(kit::MakeText(first.added     ? L"BotDiffAddedStyle"
                                 : first.removed ? L"BotDiffRemovedStyle"
                                                 : L"BotOutputTextStyle",
                                 Text(words)));
    }
    if (open && tool.diff && 0 < tool.diff->omitted_line_count) {
      views.Append(kit::MakeText(L"BotOutputTextStyle", L"\x2026"));
    }
    SetShown(diff_, 0 < views.Size());
  }

  void ShowOutput(const std::string& key, const ListText& text, const std::optional<std::string_view>& folded,
                  bool whole, bool runs, bool shows) {
    const bool has = shows && !TrimmedEnd(text.text).empty();
    const bool grows = has && whole && runs;
    SetShown(growing_.root(), grows);
    if (grows) {
      growing_.Show(L"BotOutputTextStyle", key, text);
    } else {
      growing_.Clear();
    }
    output_.IsTextSelectionEnabled(!runs);
    SetWords(output_, !has || grows ? hstring{} : Text(whole ? TrimmedEnd(text.text) : *folded));
    SetShown(out_, has || 0 < diff_.Children().Size());
  }

  // What a search found shows only with who saw it: its provider and tier, or for an older
  // run the words that the person accepted.
  void ShowFound(const urnet::SidecarThreadToolView& tool) {
    const bool named = tool.search && !tool.search->provider_name.empty();
    const hstring terms = tool.search && !named && links_.disclosure ? links_.disclosure(tool.search->disclosure_id)
                                                                     : hstring{};
    const hstring cost = tool.search && 0 < tool.search->nano_usd ? PriceText(tool.search->nano_usd) : hstring{};
    std::vector<kit::Row> rows;
    if (named || !terms.empty()) {
      int number = 0;
      for (const auto& result : ValuesOf(tool.search->results)) {
        kit::Row row{.key = "found-" + std::to_string(++number),
                     .title = result.title.empty() ? PathText(result.url) : NameText(result.title),
                     .supporting = NameText(result.site + (result.site.empty() ? "" : "\n") + result.excerpt),
                     .supportingLines = 3};
        if (!result.url.empty() && links_.link) {
          row.end = kit::End::Go();
          row.press = Living([this, url = result.url] { links_.link(url); });
        }
        rows.push_back(std::move(row));
      }
    }
    SetShown(found_.root(), !rows.empty());
    found_.Show(rows);
    // another company may have read the search before: that shows always, whatever is folded
    std::vector<hstring> passed;
    if (named) {
      for (const auto& each : ValuesOf(tool.search->passed_over)) {
        passed.push_back(SearchPassedWords(each, tool.search->provider_name));
      }
    }
    SetWords(passed_, RowLines(passed));
    SetShown(seenBy_, named);
    if (named) ShowPillLine(seenBy_, NameText(tool.search->provider_name), TierPill(tool.search->tier_id), cost);
    SetWords(terms_, terms.empty() ? terms : FactsLine({terms, cost}));
  }

  const ThreadLinks& links_;
  std::string key_;
  int64_t version_ = 0;
  bool open_ = false;
  bool folds_ = false;
  hstring spoken_;
  controls::StackPanel root_;
  controls::Border card_;
  controls::Grid head_{nullptr};
  controls::Border plain_;
  controls::Button press_;
  TextBlock name_{nullptr};
  TextBlock summary_{nullptr};
  controls::Border state_;
  controls::FontIcon chevron_{nullptr};
  // the inbox that a mail was read in, and the mail
  TextBlock mailbox_{nullptr};
  TextBlock mail_{nullptr};
  TextBlock line_{nullptr};
  // the events that it wanted to add, and the way to the calendars
  TextBlock notAdded_{nullptr};
  controls::Button calendars_{nullptr};
  // a card for each, where they can be added by hand
  controls::Border offers_;
  std::unique_ptr<CalendarOffer> offer_;
  controls::Border out_;
  TextBlock output_{nullptr};
  GrowingText growing_;
  controls::StackPanel diff_;
  controls::Button all_{nullptr};
  // the way to stop this one job, and what stands there once it was pressed
  std::string jobId_;
  controls::Button stopJob_{nullptr};
  TextBlock stopping_{nullptr};
  kit::GroupView found_;
  // who was asked before the one that answered
  TextBlock passed_{nullptr};
  const controls::Panel seenBy_ = MakePillLine();
  TextBlock terms_{nullptr};
};

namespace {

// ---- the quiet lines -----------------------------------------------------------

// After each answer: what it cost and what the run did.
hstring CostWords(const urnet::SidecarThreadStatusView& status) {
  return FactsLine({0 < status.nano_usd ? Say("bot_run_cost_answer", PriceIn(status.nano_usd)) : hstring{},
                    0 < status.run_nano_usd ? Say("bot_run_cost_run", PriceIn(status.run_nano_usd)) : hstring{},
                    0 < status.mentor_count ? Say("amp_mentor_count", CountIn(status.mentor_count)) : hstring{},
                    0 < status.mentor_nano_usd ? PriceText(status.mentor_nano_usd) : hstring{},
                    1 < status.attempt ? Say("amp_attempt", CountIn(status.attempt)) : hstring{}});
}

// The same with its model and how that was seen, for a call whose tier nobody said.
std::vector<QuietLine> LinesOf(const urnet::SidecarThreadStatusView& status) {
  return {{FactsLine({ModelName(status.model_name, status.model), EvidenceWords(status.label), CostWords(status)})}};
}

// An approval that was decided, where it was asked. The ones that wait stand over the
// field.
std::vector<QuietLine> LinesOf(const urnet::SidecarThreadApprovalView& approval) {
  std::vector<QuietLine> lines{{FactsLine({ApprovalOutcomeWords(approval), NameText(approval.note)})}};
  if (approval.tainted) lines.push_back({Loc("private_outside"), kit::Tone::Caution});
  lines.push_back({.text = Text(approval.text), .selects = true, .code = true});
  if (approval.shortened) lines.push_back({.text = L"\x2026", .code = true});
  return lines;
}

std::vector<QuietLine> LinesOf(const urnet::SidecarThreadRequestView& request) {
  return {{FactsLine({NameText(request.title), request.closed ? Loc("bot_run_request_answered") : hstring{}})},
          {.text = NameText(request.message), .selects = true}};
}

std::vector<QuietLine> LinesOf(const urnet::SidecarThreadLineView& line, bool untrusted) {
  const hstring words = LineWords(line);
  if (words.empty()) return {};
  std::vector<QuietLine> lines{
      {FactsLine({words, untrusted ? Loc("bot_run_untrusted_text") : hstring{}}), LineTone(line.what)}};
  // A problem's text can come from outside, and the line says so. That of a failure is
  // the core's own, and its cause has words here.
  if (line.what == urnet::SidecarThreadLineProblem) {
    lines.push_back({.text = NameText(line.text), .selects = true});
  } else if (const hstring cause = RunFailedWords(line.failed_id); !cause.empty()) {
    lines.push_back({.text = cause});
  }
  return lines;
}

std::vector<QuietLine> LinesOf(const ThreadRow& row) {
  if (row.gone == urnet::SidecarThreadGoneHidden && !row.gone_device.empty()) {
    return {{Say("thread_gone_hidden", InSentence(row.gone_device))}};
  }
  if (!row.gone.empty()) return {{GoneWords(row.gone)}};
  if (row.status) return LinesOf(*row.status);
  if (row.approval) return LinesOf(*row.approval);
  if (row.request) return LinesOf(*row.request);
  return row.line ? LinesOf(*row.line, row.untrusted) : std::vector<QuietLine>{};
}

// ---- the cards -----------------------------------------------------------------

// What changed in the plan, which opens it.
std::vector<kit::Item> ItemsOf(const urnet::SidecarThreadPlanView& plan, const ThreadLinks& links) {
  const bool saysGoal = plan.new_goal && !plan.goal.empty();
  kit::Group group;
  group.rows.push_back(
      {.key = "plan",
       .title = saysGoal ? NameText(plan.goal) : Loc("bot_work_plan_updated"),
       .whole = true,
       .supporting = FactsLine(
           {plan.new_goal ? Loc("bot_work_new_goal") : hstring{},
            0 < plan.total_step_count
                ? Say("bot_work_of", CountIn(plan.done_count), CountIn(plan.total_step_count))
                : hstring{},
            CountOf("bot_work_added", plan.added_count), CountOf("bot_work_failed", plan.failed_count),
            CountOf("bot_work_blocked", plan.blocked_count), CountOf("bot_work_skipped", plan.skipped_count),
            1 < plan.together_count ? Say("plan_simultaneous", CountIn(plan.together_count)) : hstring{}}),
       .end = links.plan ? kit::End::Go() : kit::End{},
       .press = links.plan});
  for (const auto& step : ValuesOf(plan.steps)) {
    group.rows.push_back({.key = "step-" + step.id,
                          .title = NameText(step.title),
                          .whole = true,
                          .supporting = NameText(step.note),
                          .supportingLines = 2,
                          .end = kit::End::Value(StepWords(step.state))});
  }
  return {{.key = "plan", .part = std::move(group)}};
}

// A step that left the first pass, and why, whole: a change of the plan, which it opens.
std::vector<kit::Item> CutItems(const urnet::SidecarThreadLineView& cut, bool untrusted, const ThreadLinks& links) {
  return {{.key = "cut",
           .part = kit::Group{{{.key = "cut",
                                .title = LineWords(cut),
                                .whole = true,
                                .supporting = FactsLine(
                                    {untrusted ? Loc("bot_run_untrusted_text") : hstring{}, NameText(cut.detail)}),
                                .end = links.plan ? kit::End::Go() : kit::End{},
                                .press = links.plan}}}}};
}

bool IsCut(const ThreadRow& row) { return row.line && row.line->what == urnet::SidecarThreadLinePlanCut; }

// The independent review of a delivery (T69), whole: only the request that waits can be
// answered.
std::vector<kit::Item> ItemsOf(const urnet::SidecarThreadReviewView& review) {
  const hstring severity = SeverityWords(review.severity);
  kit::Row verdict{
      .key = "verdict",
      .title = review.passed ? Loc("delivery_review_passed") : Loc("delivery_review_failed"),
      .whole = true,
      .supporting = FactsLine({ModelName(review.model_name, review.model), Loc("delivery_review_check"), PriceText(review.nano_usd)})};
  if (!severity.empty()) {
    verdict.end = kit::End::Chip(severity, review.passed ? kit::Tone::Neutral : kit::Tone::Danger);
  }
  std::vector<kit::Item> items;
  items.push_back({.key = "verdict", .part = kit::Group{{verdict}}});
  AddFindings(items, "review", ValuesOf(review.reasons));
  if (!ValuesOf(review.reasons).empty()) {
    items.push_back({.key = "reading", .part = kit::Note{Loc("delivery_review_reading")}});
  }
  return items;
}

// What a run came to: whether it was checked, its tries, what it left open and what it
// keeps for later runs.
std::vector<kit::Item> ItemsOf(const urnet::SidecarThreadResultView& result, const ThreadLinks& links,
                               const std::string& rowKey, bool open) {
  const bool more = !result.check_detail.empty() || !ValuesOf(result.attempts).empty() ||
                    !ValuesOf(result.remembered).empty();
  kit::Group group;
  kit::Row check{.key = "check",
                 .title = CheckWords(result.check),
                 .supporting = NameText(result.check_detail),
                 .supportingLines = open ? 0 : 1};
  if (more) {
    check.end = kit::End::Value(open ? Loc("bot_run_show_less") : Loc("bot_run_show_more"));
    check.press = [fold = links.fold, rowKey] { fold(rowKey); };
  }
  group.rows.push_back(std::move(check));
  if (open) {
    for (const auto& attempt : ValuesOf(result.attempts)) {
      group.rows.push_back({.key = "attempt-" + std::to_string(attempt.index),
                            .title = Say("amp_attempt", CountIn(attempt.index)),
                            .supporting = NameText(attempt.status),
                            .end = kit::End::Value(PriceText(attempt.nano_usd))});
    }
    for (const auto& memory : ValuesOf(result.remembered)) {
      group.rows.push_back({.key = "memory-" + memory.id,
                            .title = NameText(memory.text),
                            .whole = true,
                            .supporting = Loc("amp_memory")});
    }
  }
  std::vector<kit::Item> items;
  items.push_back({.key = "result", .part = std::move(group)});

  kit::Group left;
  for (const auto& item : ValuesOf(result.left_open)) {
    kit::Row row{.key = "open-" + item.id,
                 .title = NameText(item.title),
                 .whole = true,
                 .supporting = FactsLine(
                     {item.untrusted ? Loc("bot_run_untrusted_text") : hstring{}, NameText(item.why)})};
    if (item.can_preview && links.leftOpen) {
      row.end = kit::End::Go();
      row.press = [opens = links.leftOpen, id = item.id] { opens(id); };
    }
    left.rows.push_back(std::move(row));
  }
  if (!left.rows.empty()) {
    items.push_back({.key = "left-title", .part = kit::SectionTitle{Loc("amp_left_open")}});
    items.push_back({.key = "left", .part = std::move(left)});
  }
  if (result.can_retry && links.model) {
    items.push_back({.key = "retry", .part = kit::Actions{{{.label = Loc("amp_retry_model"), .run = links.model}}}});
  }
  return items;
}

std::vector<kit::Item> ItemsOf(const ThreadRow& row, const ThreadLinks& links, bool open) {
  if (row.plan) return ItemsOf(*row.plan, links);
  if (IsCut(row)) return CutItems(*row.line, row.untrusted, links);
  if (row.review) return ItemsOf(*row.review);
  return ItemsOf(*row.result, links, row.key, open);
}

// What cards say, one after another, for the row's name.
hstring NameOf(const std::vector<kit::Item>& items) {
  std::vector<hstring> texts;
  for (const kit::Item& item : items) {
    if (const auto* group = std::get_if<kit::Group>(&item.part)) {
      for (const kit::Row& row : group->rows) {
        texts.push_back(row.title);
        texts.push_back(row.supporting);
        texts.push_back(row.end.text);
      }
    } else if (const auto* words = std::get_if<kit::Words>(&item.part)) {
      texts.push_back(words->text);
    } else if (const auto* facts = std::get_if<kit::Facts>(&item.part)) {
      for (const kit::Fact& fact : facts->facts) {
        texts.push_back(fact.label);
        texts.push_back(fact.value);
      }
    }
  }
  return FactsLine(texts);
}

}  // namespace

class ThreadRowView::LinesPart final : public Part {
 public:
  explicit LinesPart(const ThreadLinks& links) : links_(links) {
    press_.Style(kit::StyleOf(L"KitRowButtonStyle"));
    press_.MinHeight(0);
    press_.Padding(xaml::ThicknessHelper::FromUniformLength(0));
    press_.Click(Living([this](const auto&, const auto&) {
      const std::string callId = callId_;
      if (links_.call) links_.call(callId);
    }));
    slot_.Child(lines_.root());
    review_ = kit::MakeButton({.label = Loc("thread_gone_hidden_review")}, kit::Weight::Text);
    review_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    review_.Visibility(xaml::Visibility::Collapsed);
    review_.Click(Living([this](const auto&, const auto&) {
      const std::string entryIds = entryIds_;
      if (links_.review) links_.review(entryIds);
    }));
    root_.Children().Append(slot_);
    root_.Children().Append(review_);
  }
  kit::FrameworkElement root() const override { return root_; }
  void Set(const ThreadRow& row, const ListText&, bool) override {
    lines_.Show(LinesOf(row));
    // a row that another device erased keeps its text until the thread's own Erase
    const bool hidden = row.gone == urnet::SidecarThreadGoneHidden;
    if (hidden || erases_) {
      erases_ = hidden;
      const auto words = lines_.root().as<controls::Panel>().Children().GetAt(0).as<TextBlock>();
      words.IsTextSelectionEnabled(hidden);
      if (hidden) {
        OfferMenu(words, links_);
        SetErases(words, row);
      } else {
        words.ContextFlyout(nullptr);
        words.SelectionFlyout(nullptr);
        words.Tag(nullptr);
      }
    }
    entryIds_ = hidden ? row.entry_ids : std::string();
    SetShown(review_, links_.review && !entryIds_.empty());
    // what the run waited for leads to the card of its call, while that is here
    const bool waited = row.gone.empty() && row.line && row.line->what == urnet::SidecarThreadLineWaited;
    callId_ = waited && links_.hasCall && links_.hasCall(row.line->detail) ? row.line->detail : std::string();
    if (const bool leads = !callId_.empty(); leads != leads_) {
      leads_ = leads;
      slot_.Child(nullptr);
      press_.Content(nullptr);
      if (leads_) press_.Content(lines_.root());
      slot_.Child(leads_ ? kit::FrameworkElement{press_} : lines_.root());
    }
    xaml::Automation::AutomationProperties::SetName(press_, lines_.Name());
  }
  hstring Name() const override { return lines_.Name(); }
  bool Focus() override {
    if (leads_) return press_.Focus(xaml::FocusState::Programmatic);
    return !entryIds_.empty() && review_.Focus(xaml::FocusState::Programmatic);
  }

 private:
  const ThreadLinks& links_;
  controls::StackPanel root_;
  controls::Border slot_;
  controls::Button press_;
  controls::Button review_{nullptr};
  std::string entryIds_;
  QuietLines lines_;
  std::string callId_;
  bool leads_ = false;
  // its words offer Erase
  bool erases_ = false;
};

// The line after an answer: its model with the tier that the call had, and what it cost. A
// press says who ran it and what was checked.
class ThreadRowView::StatusPart final : public Part {
 public:
  explicit StatusPart(const ThreadLinks& links) : links_(links) {
    more_ = kit::MakeText(L"KitDetailTextStyle");
    more_.TextWrapping(xaml::TextWrapping::Wrap);
    words_.Spacing(kit::kSpaceXs);
    words_.Children().Append(line_);
    words_.Children().Append(more_);
    press_.Style(kit::StyleOf(L"KitRowButtonStyle"));
    press_.MinHeight(0);
    press_.Padding(xaml::ThicknessHelper::FromUniformLength(0));
    press_.Click(Living([this](const auto&, const auto&) { links_.fold(key_); }));
    press_.Content(words_);
  }
  kit::FrameworkElement root() const override { return press_; }
  void Set(const ThreadRow& row, const ListText&, bool open) override {
    const urnet::SidecarThreadStatusView& status = *row.status;
    key_ = row.key;
    const kit::Pill pill = TierPill(status.tier_id);
    const hstring model = ModelName(status.model_name, status.model);
    const hstring cost = CostWords(status);
    ShowPillLine(line_, model, pill, cost);
    const hstring more = FactsLine({NameText(status.provider_name), NameText(status.holder_text),
                                    EvidenceWords(status.label)});
    SetWords(more_, open ? more : hstring{});
    name_ = FactsLine({model, pill.text, cost, open ? more : hstring{}});
    press_.IsEnabled(!more.empty());
    xaml::Automation::AutomationProperties::SetName(
        press_, more.empty() ? name_ : FactsLine({name_, open ? Loc("bot_run_show_less") : Loc("bot_run_show_more")}));
  }
  hstring Name() const override { return name_; }
  bool Focus() override { return press_.IsEnabled() && press_.Focus(xaml::FocusState::Programmatic); }

 private:
  const ThreadLinks& links_;
  std::string key_;
  hstring name_;
  controls::Button press_;
  controls::StackPanel words_;
  const controls::Panel line_ = MakePillLine();
  TextBlock more_{nullptr};
};

class ThreadRowView::ItemsPart final : public Part {
 public:
  explicit ItemsPart(const ThreadLinks& links) : links_(links) {}
  kit::FrameworkElement root() const override { return column_->root(); }
  void Set(const ThreadRow& row, const ListText&, bool open) override {
    std::vector<kit::Item> items = ItemsOf(row, links_, open);
    name_ = NameOf(items);
    column_->Show(std::move(items));
  }
  hstring Name() const override { return name_; }

 private:
  const ThreadLinks& links_;
  const std::shared_ptr<kit::Column> column_ = kit::Column::MakeHead();
  hstring name_;
};

ThreadRowView::ThreadRowView(const ThreadLinks& links, Draw draw) : links_(links), draw_(std::move(draw)) {
  root_.MaxWidth(kReadableWidth);
}

ThreadRowView::~ThreadRowView() = default;

bool ThreadRowView::Focus() { return part_ && part_->Focus(); }

winrt::hstring ThreadRowView::Name() const {
  const winrt::hstring name = part_ ? part_->Name() : winrt::hstring{};
  // no row is marked for the eye: the line over the thread says it once for all
  return notChecked_ ? FactsLine({name, Loc("thread_not_checked_part")}) : name;
}

ThreadRowView::Form ThreadRowView::FormOf(const ThreadRow& row) {
  if (row.gone.empty() && IsCut(row)) return Form::Parts;
  if (row.gone.empty() && row.status && !TierPill(row.status->tier_id).text.empty()) return Form::Status;
  if (!row.gone.empty() || row.status || row.approval || row.request || row.line) return Form::Lines;
  if (row.tool) return Form::Call;
  if (row.plan || row.review || row.result) return Form::Parts;
  return Form::Text;
}

std::unique_ptr<ThreadRowView::Part> ThreadRowView::MakePart(Form form) const {
  switch (form) {
    case Form::Call:
      return std::make_unique<CallPart>(links_);
    case Form::Lines:
      return std::make_unique<LinesPart>(links_);
    case Form::Status:
      return std::make_unique<StatusPart>(links_);
    case Form::Parts:
      return std::make_unique<ItemsPart>(links_);
    case Form::Text:
    case Form::None:
      break;
  }
  return std::make_unique<TextPart>(links_);
}

void ThreadRowView::Set(const ThreadRow& row, const ListText& text, bool first, bool open) {
  const Form form = FormOf(row);
  if (form != form_) {
    form_ = form;
    part_ = MakePart(form);
    root_.Child(part_->root());
  }
  // a line that is drawn as a card stands off as one
  const double gap = form == Form::Parts && row.line && !first && !row.continues ? DefaultRowGaps().thing
                                                                                 : GapOver(row, first);
  root_.Margin(xaml::ThicknessHelper::FromLengths(0, gap, 0, 0));
  part_->Set(row, text, open);
  notChecked_ = row.not_checked;
}

}  // namespace urnw::sidecar::bot
