// Search (B5): the mail and categories that match what the person types, in the place it
// was opened from until they widen it, and what older mail needs before it is searched.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/MailRow.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Search = urnet::SidecarMailSearchViewController;
using SearchSnapshot = urnet::SidecarMailSearchSnapshot;
using Match = urnet::SidecarMailMatch;
using Scope = urnet::SidecarMailSearchScope;

// the chip that has the place, beside those of the times
constexpr const char* kWhere = "where";
constexpr const char* kText = "text";

class SearchScreen final : public ControllerScreen<Search, SearchSnapshot> {
 public:
  explicit SearchScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("burner_search_title")),
        scope_(std::make_shared<SharedText>(route().argument)),
        typed_(std::make_shared<SharedText>()) {
    LoadLook();
  }
  ~SearchScreen() override {
    // what was typed is gone once the person leaves
    Act([](const Search& search) { search.clear(); });
  }

  void Connect() {
    Open([scope = scope_, typed = typed_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Search search = sidecar.openMailSearchViewController(api);
      if (!search) return search;
      const std::string to = scope->Get();
      search.setScope(PartOf(to, 0), PartOf(to, 2), PartOf(to, 1));
      const std::string text = typed->Get();
      if (!text.empty()) search.setText(text);
      return search;
    });
  }

  void Draw(const SearchSnapshot* snapshot) override {
    if (!snapshot) {
      choosing_ = false;
      scopeSheet_.Close();
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      return;
    }
    // every snapshot is taken, for its lists are only what changed
    held_ = *snapshot;
    scopes_.Take(snapshot->scope_list, snapshot->scopes);
    matches_.Take(snapshot->list, snapshot->matches);
    Redraw();
    // the field has the keyboard as the page opens
    if (!began_ && HasContent(held_)) began_ = FocusRow({kText});
  }

 private:
  // Typed text, as against none: only then is there anything to say of a search.
  bool Asked() const { return held_.text.find_first_not_of(" \t\r\n") != std::string::npos; }

  void Redraw() {
    ReadWords words;
    words.empty = words.failed = words.unavailable = Localized("burner_search_unavailable");
    const kit::Item read = ReadItem(&held_, words);
    const bool shown = std::get<kit::Read>(read.part).view.body == ReadBody::Content;
    std::vector<kit::Item> items{read};
    if (shown) {
      AddField(items);
      AddAsks(items);
      AddFound(items);
      AddEnd(items);
    }
    Show(std::move(items));
    DrawScopes();
  }

  // ---- what is searched, and where ----

  void AddField(std::vector<kit::Item>& items) {
    const bool everywhere = held_.scope_name.empty();
    items.push_back({.key = kText,
                     .part = kit::Search{.name = everywhere ? Loc("burner_search_hint")
                                                            : Say("burner_search_one",
                                                                  std::wstring{AddressText(held_.scope_name)}),
                                         .query = winrt::to_hstring(held_.text),
                                         .changed = [this](std::string text) {
                                           typed_->Set(text);
                                           Act([text](const Search& search) { search.setText(text); });
                                         }}});
    const auto since = [this](const char* id, const char* key) {
      return kit::Filter{id, Loc(key), held_.time == id};
    };
    items.push_back(
        {.key = "filters",
         .part = kit::Filters{.filters = {{kWhere,
                                           everywhere ? Loc("burner_search_inboxes_categories")
                                                      : AddressText(held_.scope_name),
                                           !everywhere},
                                          since(urnet::SidecarMailSearchWeek, "burner_search_past_week"),
                                          since(urnet::SidecarMailSearchMonth, "burner_search_past_month"),
                                          since(urnet::SidecarMailSearchYear, "burner_search_past_year")},
                              .toggled = [this](const std::string& key, bool on) { Toggle(key, on); }}});
  }

  void Toggle(const std::string& key, bool on) {
    if (key == kWhere) {
      choosing_ = true;
      // the chip is on for the place that is searched, and not for its press
      Redraw();
      return;
    }
    // the time that is on goes off: any time
    const std::string time = on ? key : urnet::SidecarMailSearchAnyTime;
    Act([time](const Search& search) { search.setTime(time); });
  }

  void DrawScopes() {
    if (!choosing_) return;
    const bool everywhere = held_.address.empty() && held_.group_repo_id.empty() && held_.category.empty();
    std::vector<kit::Row> rows;
    rows.push_back({.key = "all",
                    .title = Loc("burner_search_all"),
                    .end = kit::End::Choice(everywhere),
                    .press = [this] { Choose({}); }});
    for (const auto& scope : scopes_.rows()) {
      const bool chosen = !everywhere && scope->address == held_.address &&
                          scope->group_repo_id == held_.group_repo_id && scope->category == held_.category;
      rows.push_back({.key = "scope:" + scope->key,
                      .title = AddressText(scope->name),
                      .end = kit::End::Choice(chosen),
                      .press = [this, scope] { Choose(*scope); }});
    }
    scopeSheet_.Show(root(), context(), Loc("burner_search_inboxes_categories"),
                     {{.key = "scopes", .part = kit::Group{std::move(rows)}}}, {}, [this] { choosing_ = false; });
  }

  void Choose(const Scope& scope) {
    choosing_ = false;
    // the row that was pressed goes with the sheet, and what it asks for is its own
    const Scope chosen = scope;
    scopeSheet_.Close();
    scope_->Set(JoinParts({chosen.address, chosen.category, chosen.group_repo_id}));
    Act([chosen](const Search& search) { search.setScope(chosen.address, chosen.group_repo_id, chosen.category); });
  }

  // ---- what the search waits for ----

  void AddAsks(std::vector<kit::Item>& items) {
    const kit::Action retry{.label = Loc("retry"), .run = [this] { Refresh(); }};
    if (!held_.error_id.empty()) items.push_back(MessageItem("error", Loc("burner_search_unavailable"), retry));
    if (held_.group_unavailable) items.push_back(MessageItem("group", Loc("burner_group_unavailable")));
    if (held_.notice) AddNotice(items, *held_.notice);
    if (held_.download) {
      const urnet::SidecarMailSearchDownload& download = *held_.download;
      items.push_back(
          {.key = "download",
           .part = kit::Attention{
               .title = Loc("burner_search_older"),
               // a sentence, so no dot between
               .text = Loc("burner_search_metered") + L" " + SizeText(download.byte_count),
               .actions = {{.label = Loc("burner_search_download"),
                            .run = [this, number = download.number, bytes = download.byte_count] {
                              Act([number, bytes](const Search& search) { search.allowDownload(number, bytes); });
                            }}}}});
    }
    if (held_.waiting == "update") {
      items.push_back(MessageItem("waiting", Loc("burner_search_update")));
    } else if (!held_.waiting.empty()) {
      items.push_back(MessageItem("waiting", Loc("sidecar_state_offline"), retry));
    }
  }

  // Another person's device: who has it, whose inbox it would search, and that it sees
  // the words typed.
  void AddNotice(std::vector<kit::Item>& items, const urnet::SidecarMailSearchNotice& notice) {
    const auto answer = [this, &notice](const char* label, bool allow) {
      return kit::Action{.label = Loc(label),
                         .run =
                             [this, number = notice.number, allow] {
                               Act([number, allow](const Search& search) { search.answerNotice(number, allow); });
                             },
                         .enabled = !IsRunning(notice.task)};
    };
    kit::Attention part{.title = Loc("burner_search_older")};
    if (notice.can_allow) {
      part.text = Say("burner_search_notice", InSentence(notice.device), InSentence(notice.member),
                      std::wstring{AddressText(notice.inbox)});
      part.actions.push_back(answer("burner_search_title", true));
    } else {
      part.text = Loc("burner_search_notice_unavailable");
    }
    part.actions.push_back(answer("burner_search_own_devices", false));
    items.push_back({.key = "notice", .part = std::move(part)});
    if (notice.task && (notice.task->state == urnet::SidecarMailTaskRefused ||
                        notice.task->state == urnet::SidecarMailTaskUnknown)) {
      AddSaid(items, "notice-said", Loc("please_try_again"), kit::Tone::Caution);
    }
  }

  // ---- what it found ----

  // A screen reader hears how many there are once, when the search is done. That there
  // is none says itself.
  bool TellsCount() {
    if (!Asked() || !held_.done || held_.searching || matches_.rows().empty()) return false;
    const std::string search = JoinParts({held_.text, held_.time, held_.scope_name, held_.older ? "older" : ""});
    return std::exchange(told_, search) != search;
  }

  hstring StatusText() const {
    if (!Asked() || (!held_.done && !held_.searching && matches_.rows().empty())) return {};
    hstring by;
    if (held_.remote == urnet::SidecarSearchRemoteStateAnswered ||
        held_.remote == urnet::SidecarSearchRemoteStatePartial) {
      by = Loc("burner_search_indexer_answered");
    } else if (held_.remote == urnet::SidecarSearchRemoteStateFallback ||
               held_.remote == urnet::SidecarSearchRemoteStateOff) {
      by = Loc("burner_search_fallback_local");
    }
    return FactsLine({Loc(held_.older ? "burner_search_older_status" : "burner_search_recent"), by,
                      matches_.rows().empty()
                          ? hstring{}
                          : Say("burner_search_matches",
                                std::wstring{CountText(static_cast<int64_t>(matches_.rows().size()))})});
  }

  void AddFound(std::vector<kit::Item>& items) {
    const hstring status = StatusText();
    if (!status.empty()) {
      items.push_back({.key = "status",
                       .part = kit::Custom{.make = [] { return kit::MakeText(L"KitDetailTextStyle"); },
                                           .update = [status, tells = TellsCount()](const kit::FrameworkElement& line) {
                                             line.as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>().Text(status);
                                             if (tells) Announce(line);
                                           }}});
    }

    std::vector<kit::Row> found;
    for (const Scope& category : ValuesOf(held_.categories)) {
      found.push_back({.key = "category:" + category.key,
                       .title = NameText(category.name),
                       .end = kit::End::Go(),
                       .press = [this, label = category.category] { context().open({place::kCategory, label}); }});
    }
    if (!found.empty()) items.push_back({.key = "categories", .part = kit::Group{std::move(found)}});

    // one card, or one to each inbox under its name
    const auto& matches = matches_.rows();
    for (size_t start = 0; start < matches.size();) {
      const std::string& inbox = matches[start]->inbox_name;
      MailCard::Rows rows;
      std::vector<hstring> facts;
      size_t end = start;
      for (; end < matches.size() && (!held_.grouped || matches[end]->inbox_name == inbox); ++end) {
        rows.push_back(MailOf(*matches[end]));
        facts.push_back(StateText(*matches[end]));
      }
      const std::string key = held_.grouped ? "in:" + inbox : "matches";
      if (held_.grouped && !inbox.empty()) {
        items.push_back({.key = key + ":title", .part = kit::SectionTitle{.text = AddressText(inbox)}});
      }
      CardOf(key).Add(items, key, rows, std::move(facts));
      start = end;
    }
    AddMore(items, "more", matches_.end(), [this] { Act([](const Search& search) { search.loadMore(); }); });
  }

  // A match drawn as the message it is.
  std::shared_ptr<const urnet::SidecarMailRow> MailOf(const Match& match) const {
    urnet::SidecarMailRow row;
    row.key = match.message_id;
    // whether the inbox is on the row or over the card changes the row too
    row.version = match.version * 2 + (held_.grouped ? 1 : 0);
    row.sender_name = match.sender_name;
    row.sender_address = match.sender_address;
    row.sender_initial = match.sender_initial;
    row.sender_color = match.sender_color;
    row.subject = match.subject;
    row.snippet = match.snippet;
    row.time_millis = match.time_millis;
    if (!held_.grouped) row.inbox_name = match.inbox_name;
    return std::make_shared<const urnet::SidecarMailRow>(std::move(row));
  }

  static hstring StateText(const Match& match) {
    if (match.state == urnet::SidecarSearchHitNear) {
      return FactsLine({Loc("burner_search_close_match"), NameText(match.correction)});
    }
    if (match.state == urnet::SidecarSearchHitVerified) {
      return match.by.empty() ? hstring{} : Say("burner_search_verified_by", InSentence(match.by));
    }
    return match.state == urnet::SidecarSearchHitConfirmed ? hstring{} : Loc("burner_search_possible_match");
  }

  MailCard& CardOf(const std::string& key) {
    std::unique_ptr<MailCard>& card = cards_[key];
    if (!card) {
      card = std::make_unique<MailCard>(
          MailRowActs{.open = [this](const std::string& message) { context().open({place::kMessage, message}); }});
    }
    return *card;
  }

  // ---- what was not looked at, that there was nothing, and the way to older mail ----

  void AddEnd(std::vector<kit::Item>& items) {
    if (held_.searching && matches_.rows().empty()) {
      items.push_back({.key = "searching", .part = kit::Read{.skeletonRowCount = 3, .inCard = true}});
    }
    AddLimits(items);
    const bool nothing = held_.done && matches_.rows().empty() && ValuesOf(held_.categories).empty() &&
                         held_.error_id.empty() && held_.waiting.empty() && !held_.download && !held_.limited;
    if (nothing) items.push_back(MessageItem("none", Loc("burner_search_no_matches")));
    if (held_.can_search_older) {
      items.push_back({.key = "older",
                       .part = kit::Actions{{{.label = Loc("burner_search_older"), .run = [this] {
                                               Act([](const Search& search) { search.searchOlder(); });
                                             }}}}});
    }
  }

  void AddLimits(std::vector<kit::Item>& items) {
    std::vector<hstring> limits;
    if (held_.indexer_offline && Asked()) {
      limits.push_back(held_.indexer_offline_name.empty()
                           ? Loc("burner_search_indexer_offline")
                           : Say("burner_search_device_offline", InSentence(held_.indexer_offline_name)));
    }
    for (const std::string& name : ValuesOf(held_.unmatched_by)) {
      limits.push_back(Say("burner_search_unmatched_by", InSentence(name)));
    }
    if (held_.limited && !held_.group_unavailable) limits.push_back(Loc("burner_search_scope_limited"));
    for (size_t i = 0; i < limits.size(); ++i) {
      items.push_back({.key = "limit:" + std::to_string(i), .part = kit::Note{limits[i]}});
    }
  }

  // what a controller opened anew goes on with: the place, and the words
  const std::shared_ptr<SharedText> scope_;
  const std::shared_ptr<SharedText> typed_;
  SearchSnapshot held_;
  HeldList<Scope> scopes_;
  HeldList<Match> matches_;
  // a card for each inbox, by its name
  std::map<std::string, std::unique_ptr<MailCard>> cards_;
  // the search whose count was said
  std::string told_;
  bool began_ = false;
  bool choosing_ = false;
  SheetSlot scopeSheet_;
};

}  // namespace

ScreenPtr MakeSearchScreen(const ScreenContext& context) {
  auto screen = std::make_shared<SearchScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewSearch(const ScreenContext& context, const std::string& search) {
  auto screen = std::make_shared<SearchScreen>(context);
  screen->ShowSample(SnapshotOf<SearchSnapshot>(search).value_or(SearchSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
