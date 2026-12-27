// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ModelSettingsScreen.h"

#include <winrt/Windows.Foundation.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ModelSamples.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Kit/WindowedList.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarModelSettingsViewController;
using Snapshot = urnet::SidecarModelSettingsSnapshot;
using AllowRow = urnet::SidecarModelAllowRow;
// Asks something of the controller, on its worker.
using Asks = std::function<void(std::function<void(const Controller&)>)>;

// the rows whose pages are open beside the list
constexpr char kPlacesRow[] = "where-run";
constexpr char kAllowedRow[] = "which-run";
constexpr int64_t kSearchFrom = 12;

bool HasPlaces(const std::string& rule) {
  return rule == urnet::SidecarModelResidencyAllow || rule == urnet::SidecarModelResidencyDeny;
}

std::wstring Lower(const std::wstring& text) {
  if (text.empty()) return text;
  const int length = static_cast<int>(text.size());
  std::wstring lower(text.size() * 3, L'\0');
  lower.resize(static_cast<size_t>(::LCMapStringEx(LOCALE_NAME_USER_DEFAULT, LCMAP_LOWERCASE | LCMAP_LINGUISTIC_CASING,
                                                   text.data(), length, lower.data(),
                                                   static_cast<int>(lower.size()), nullptr, nullptr, 0)));
  return lower;
}

// Where models may run (T62). What is chosen is a draft of the controller's until Save.
// The names of the countries are Windows' own, in the person's language, so it is this
// page that puts them in their order and searches them.
class PlacesPage {
 public:
  explicit PlacesPage(Asks ask)
      : ask_(std::move(ask)),
        list_(kit::WindowedList::Make(NewestAt::Start,
                                      {.makeRow = kit::KitWindowRows([this](size_t index) { return RowAt(index); })},
                                      Loc("models_residency"), Loc("something_went_wrong"))) {}

  kit::FrameworkElement root() const { return list_->root(); }

  void Show(const Snapshot& now) {
    now_ = now;
    const std::vector<std::string>& places = ValuesOf(now.places);
    if (places.size() != places_.size()) SetPlaces(places);
    Draw();
  }

 private:
  struct Place {
    std::string code;
    std::wstring name;
    std::wstring lower;
  };

  void SetPlaces(const std::vector<std::string>& places) {
    places_.clear();
    for (const std::string& code : places) {
      const std::wstring name{PlaceName(code)};
      places_.push_back({code, name, Lower(name + L" " + std::wstring{winrt::to_hstring(code)})});
    }
    // the bloc first, and the others as the person's language orders them
    std::ranges::sort(places_, [](const Place& a, const Place& b) {
      const bool isBlocA = a.code == urnet::SidecarModelPlaceEurope;
      const bool isBlocB = b.code == urnet::SidecarModelPlaceEurope;
      if (isBlocA != isBlocB) return isBlocA;
      return ::CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a.name.c_str(), -1, b.name.c_str(),
                               -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
  }

  bool IsChosen(const std::string& code) const {
    return now_.residency && std::ranges::count(ValuesOf(now_.residency->places), code) != 0;
  }
  void Choose(const std::string& code, bool on) {
    ask_([code, on](const Controller& c) { c.setResidencyPlace(code, on); });
  }

  void Draw() {
    const std::string rule = now_.residency ? now_.residency->rule : std::string();
    list_->ShowHead(Head(rule));
    shown_.clear();
    if (HasPlaces(rule)) {
      const std::wstring words = Lower(std::wstring{winrt::to_hstring(search_)});
      for (const Place& place : places_) {
        if (Finds(place, words)) shown_.push_back(&place);
      }
    }
    std::vector<kit::WindowedList::RowId> ids;
    ids.reserve(shown_.size());
    for (const Place* place : shown_) {
      ids.push_back({.key = "place-" + place->code,
                     .version = (IsChosen(place->code) ? 2u : 0u) + (now_.can_change ? 1u : 0u)});
    }
    list_->Show(ids, {}, {});
  }

  // Each word that was typed is somewhere in its name or its code.
  static bool Finds(const Place& place, const std::wstring& words) {
    for (size_t at = 0; at < words.size();) {
      const size_t end = std::min(words.find(L' ', at), words.size());
      if (at < end && place.lower.find(words.substr(at, end - at)) == std::wstring::npos) return false;
      at = end + 1;
    }
    return true;
  }

  std::vector<kit::Item> Head(const std::string& rule) {
    std::vector<kit::Item> items;
    if (now_.team_residency) {
      items.push_back({.key = "team-title", .part = kit::SectionTitle{Loc("models_team_rule")}});
      items.push_back({.key = "team",
                       .part = kit::Group{{{.key = "team-rule",
                                            .title = ResidencyWords(*now_.team_residency),
                                            .whole = true,
                                            .enabled = false}}}});
    }
    kit::Group rules;
    for (const char* each : {urnet::SidecarModelResidencyAnywhere, urnet::SidecarModelResidencyCustodian,
                             urnet::SidecarModelResidencyAllow, urnet::SidecarModelResidencyDeny}) {
      rules.rows.push_back({.key = std::string("rule-") + each,
                            .title = ResidencyRuleWords(each),
                            .whole = true,
                            .end = kit::End::Choice(rule == each),
                            .enabled = now_.can_change,
                            .press = [this, each = std::string(each)] {
                              ask_([each](const Controller& c) { c.setResidencyRule(each); });
                            }});
    }
    items.push_back({.key = "rules", .part = std::move(rules)});
    if (rule != urnet::SidecarModelResidencyAnywhere) {
      AddTurnedOff(items, "holders", "models_residency_off_holder", now_.unnamed_holders);
      AddTurnedOff(items, "no-tee", "models_residency_off_tee", now_.no_tee_providers);
    }
    items.push_back({.key = "means", .part = kit::Note{Loc("models_residency_line")}});
    if (!HasPlaces(rule)) return items;
    if (search_.empty()) AddNear(items);
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("country"),
                                         .query = winrt::to_hstring(search_),
                                         .changed = [this](std::string words) {
                                           search_ = std::move(words);
                                           Draw();
                                         }}});
    return items;
  }

  static void AddTurnedOff(std::vector<kit::Item>& items, const char* id, std::string_view words,
                           const std::optional<urnet::StringList>& providers) {
    std::vector<hstring> names;
    for (const auto& name : ValuesOf(providers)) names.push_back(NameText(name));
    if (!names.empty()) items.push_back({.key = id, .part = kit::Note{Say(words, NamesIn(names))}});
  }

  // The likely ones: the bloc, the United States, and where the person's Windows is.
  void AddNear(std::vector<kit::Item>& items) {
    wchar_t region[LOCALE_NAME_MAX_LENGTH] = {};
    ::GetUserDefaultGeoName(region, LOCALE_NAME_MAX_LENGTH);
    kit::Filters nearby;
    for (const std::string& code :
         {std::string(urnet::SidecarModelPlaceEurope), std::string("US"), winrt::to_string(region)}) {
      const bool isThere = std::ranges::any_of(nearby.filters, [&](const kit::Filter& f) { return f.key == code; });
      const auto place = std::ranges::find(places_, code, &Place::code);
      if (isThere || place == places_.end()) continue;
      nearby.filters.push_back({code, hstring{place->name}, IsChosen(code)});
    }
    nearby.toggled = [this](const std::string& code, bool on) { Choose(code, on); };
    if (!nearby.filters.empty()) items.push_back({.key = "near", .part = std::move(nearby)});
  }

  kit::Row RowAt(size_t index) const {
    const Place& place = *shown_[index];
    const bool isChosen = IsChosen(place.code);
    return {.key = "place-" + place.code,
            .title = hstring{place.name},
            .whole = true,
            .end = kit::End::Choice(isChosen),
            .enabled = now_.can_change,
            .press = [this, code = place.code, isChosen] { const_cast<PlacesPage*>(this)->Choose(code, !isChosen); }};
  }

  const Asks ask_;
  Snapshot now_;
  std::vector<Place> places_;
  // of places_, which stays as it is while they show
  std::vector<const Place*> shown_;
  std::string search_;
  const std::shared_ptr<kit::WindowedList> list_;
};

// The models that may run: all, or those that are checked.
class AllowedPage {
 public:
  explicit AllowedPage(Asks ask)
      : ask_(std::move(ask)),
        rows_(Loc("models_allow"), Loc("models_unread"), {.row = [this](const AllowRow& row) { return RowOf(row); }},
              {.loadOlder = [this] { ask_([](const Controller& c) { c.loadMoreAllowed(); }); }}) {}

  kit::FrameworkElement root() const { return rows_.root(); }

  void Show(const urnet::SidecarModelAllowPage& page) {
    const bool wasSaving = std::exchange(saving_, page.saving);
    std::vector<kit::Item> head{{.key = "line", .part = kit::Note{Loc("models_allow_line")}}};
    if (page.name_max_count < page.name_count) {
      head.push_back(MessageItem("too-many", SayCount("models_allow_too_many", page.name_count, page.name_count,
                                                      page.name_max_count)));
    }
    const int64_t count = page.list ? page.list->total_count : 0;
    if (kSearchFrom < count || !page.query.empty()) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("burner_search_title"),
                                          .query = winrt::to_hstring(page.query),
                                          .changed = [this](std::string words) {
                                            ask_([words](const Controller& c) { c.setAllowedQuery(words); });
                                          }}});
    }
    if (count == 0) head.push_back(MessageItem("none", Loc("picker_none")));
    rows_.ShowHead(std::move(head));
    rows_.Show(page.list, page.rows);
    if (wasSaving != saving_) rows_.Redraw();
  }

 private:
  kit::Row RowOf(const AllowRow& row) {
    return {.key = row.key,
            .title = NameText(row.name),
            .whole = true,
            .pill = TierPill(row.tier_id),
            .supporting =
                RowLines({FullNamesWords(row.full_names),
                          FactsLine({NameText(row.provider_name),
                                     row.local ? Loc("picker_free") : LabelWithout(row.tier_id, row.label)})}),
            .end = kit::End::Choice(row.allowed),
            .enabled = !saving_,
            .press = [this, key = row.key, on = !row.allowed] {
              ask_([key, on](const Controller& c) { c.setAllowed(key, on); });
            }};
  }

  const Asks ask_;
  bool saving_ = false;
  RowList<AllowRow> rows_;
};

class ModelSettingsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit ModelSettingsScreen(const ScreenContext& context,
                               std::shared_ptr<RunLink> link = std::make_shared<RunLink>())
      : ControllerScreen(context, Loc("models_title")),
        link_(std::move(link)),
        reset_([this](const std::string&) { return ResetSheet(); },
               [this](const std::string&) { Act([](const Controller& c) { c.cancelReset(); }); }) {
    LoadLook();
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openModelSettingsViewController(api);
    });
  }

  void OpenPlaces() {
    placesOpen_ = true;
    Act([](const Controller& c) { c.cancelAllowed(); });
    DrawDetail();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (!shown_) placesOpen_ = false;
    Show(ListItems());
    DrawDetail();
    reset_.Show(root(), context(), shown_ && shown_->reset ? "reset" : "");
  }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("bot_run_models_empty")), .failed = std::wstring(Loc("models_unread"))};
  }

  std::vector<kit::Item> ListItems() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words())};
    const Snapshot& now = *shown_;
    if (now.unreadable) {
      items.push_back(MessageItem("unreadable", Loc("models_unreadable")));
    }
    if (!now.error_id.empty()) {
      items.push_back(NoticeItem("failed", ModelErrorWords(now.error_act, now.error_id), kit::Tone::Danger,
                                 [this] { Act([](const Controller& c) { c.clearError(); }); }));
    }
    items.push_back(ReadItem(&now, Words()));
    if (!HasContent(now) || now.unreadable) return items;
    AddPicks(items);
    AddDefault(items);
    AddRules(items);
    if (now.can_set_cache) AddCache(items);
    AddSearch(items);
    items.push_back({.key = "more",
                     .part = kit::Group{{{.key = "to-tuning",
                                          .title = Loc("tuning_title"),
                                          .end = kit::End::Go(),
                                          .press = [this] { this->context().open({"tuning", ""}); }},
                                         {.key = "to-plans",
                                          .title = Loc("account_plans"),
                                          .end = kit::End::Go(),
                                          .press = [this] { this->context().open({"A6", ""}); }},
                                         {.key = "to-reset",
                                          .title = Loc("picker_reset"),
                                          .end = kit::End::Go(),
                                          .enabled = now.can_change,
                                          .press = [this] { Act([](const Controller& c) { c.openReset(); }); }}}}});
    return items;
  }

  void AddPicks(std::vector<kit::Item>& items) {
    kit::Group picks;
    for (const auto& pick : ValuesOf(shown_->picks)) {
      const bool isNone = pick.uses == urnet::SidecarModelUsesNone;
      picks.rows.push_back(
          {.key = "pick-" + pick.task,
           .title = TaskWords(pick.task),
           .pill = TierPill(pick.tier_id),
           .supporting =
               isNone ? Loc("models_allow_none")
                      : FactsLine({NameText(pick.worker), NameText(pick.mentor),
                                   pick.local ? Loc("picker_free") : hstring{},
                                   pick.uses == urnet::SidecarModelUsesPick ? hstring{} : Loc("models_default"),
                                   pick.unavailable ? Loc("picker_group_gone") : hstring{}}),
           .end = kit::End::Go(),
           .press = [this, task = pick.task] {
             link_->models()->SetTask(task);
             context().open({"T4", ""});
           }});
    }
    if (picks.rows.empty()) return;
    items.push_back({.key = "picks-title", .part = kit::SectionTitle{Loc("models_picks_title")}});
    items.push_back({.key = "picks", .part = std::move(picks)});
  }

  // What runs where a type of task has no pick, and how hard it thinks.
  void AddDefault(std::vector<kit::Item>& items) {
    if (!shown_->default_model) return;
    const urnet::SidecarModelDefault& now = *shown_->default_model;
    kit::Group group;
    group.rows.push_back(
        {.key = "default-model",
         .title = Loc("models_default"),
         .pill = TierPill(now.tier_id),
         .supporting = now.uses == urnet::SidecarModelUsesNone
                           ? Loc("models_allow_none")
                           : FactsLine({NameText(now.name), now.local ? Loc("picker_free") : hstring{},
                                        now.unavailable ? Loc("picker_group_gone") : hstring{}}),
         .end = kit::End::Go(),
         .enabled = shown_->can_change,
         .press = [this, key = now.key] {
           const auto chosen = [this](const std::string& model) {
             Act([model](const Controller& c) { c.setDefault(model, ""); });
           };
           context().open({"T4", link_->models()->Ask("", chosen, weak_from_this(), key)});
         }});
    if (now.uses == urnet::SidecarModelUsesDefault && !ValuesOf(now.efforts).empty()) {
      std::vector<kit::Action> efforts;
      for (const auto& effort : *now.efforts) {
        efforts.push_back({.label = NameText(effort),
                           .run =
                               [this, key = now.key, effort] {
                                 Act([key, effort](const Controller& c) { c.setDefault(key, effort); });
                               },
                           .checked = effort == now.effort});
      }
      group.rows.push_back({.key = "default-effort",
                            .title = Loc("models_effort"),
                            .supporting = NameText(now.effort),
                            .end = kit::End::Menu(std::move(efforts)),
                            .enabled = shown_->can_change});
    }
    items.push_back({.key = "default", .part = std::move(group)});
  }

  // What the person lets their models do: who may read the work, how their calls leave,
  // where they run, and which.
  void AddRules(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    kit::Group rules;
    rules.rows.push_back(TiersRow("to-tiers", now.tiers_off_count, [this] { this->context().open({"T86", ""}); }));
    if (const auto& exits = ValuesOf(now.exits); !exits.empty()) {
      const auto own = std::count_if(exits.begin() + 1, exits.end(), [](const auto& exit) { return exit.own; });
      rules.rows.push_back({.key = "to-exits",
                            .title = Loc("models_exits_row"),
                            .supporting = FactsLine({WayWords(exits.front().kind, exits.front().target),
                                                     own == 0 ? hstring{} : Signed(L'+', hstring{CountIn(own)})}),
                            .end = kit::End::Go(),
                            .press = [this] { this->context().open({"T24", ""}); }});
    }
    if (now.residency_saved) {
      rules.rows.push_back({.key = kPlacesRow,
                            .title = Loc("models_residency"),
                            .supporting = ResidencyWords(*now.residency_saved),
                            .end = kit::End::Go(),
                            .press = [this] { OpenPlaces(); }});
    }
    rules.rows.push_back({.key = kAllowedRow,
                          .title = Loc("models_allow"),
                          .supporting = now.allows_every         ? Loc("models_allow_every")
                                        : now.allowed_count == 0 ? Loc("models_allow_none")
                                                                 : CountOf("models_allow_some", now.allowed_count),
                          .end = kit::End::Go(),
                          .enabled = now.can_change,
                          .press = [this] {
                            ClosePlaces();
                            Act([](const Controller& c) { c.editAllowed(); });
                          }});
    items.push_back({.key = "rules", .part = std::move(rules)});
  }

  void AddCache(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    items.push_back({.key = "cache-title", .part = kit::SectionTitle{Loc("models_cache_longer")}});
    items.push_back({.key = "cache",
                     .part = kit::Choice{.name = Loc("models_cache_longer"),
                                         .options = {{urnet::SidecarModelCacheAuto, Loc("auto"), {}},
                                                     {urnet::SidecarModelCacheOff, Loc("off"), {}}},
                                         .chosenKey = now.cache_longer,
                                         .chosen = [this](const std::string& mode) {
                                           Act([mode](const Controller& c) { c.setCacheLonger(mode); });
                                         }}});
    if (!now.cache_line.empty()) items.push_back({.key = "cache-line", .part = kit::Note{NameText(now.cache_line)}});
    kit::Group shares;
    int number = 0;
    for (const auto& share : ValuesOf(now.cache_rows)) {
      shares.rows.push_back({.key = "cache-share-" + std::to_string(++number),
                             .title = NameText(share.name),
                             .whole = true,
                             .supporting = RowLines({FullNamesWords(share.full_names), Loc("models_cache_share")}),
                             .end = kit::End::Value(ShareText((share.cached_basis_points + 50) / 100))});
    }
    if (!shares.rows.empty()) items.push_back({.key = "cache-shares", .part = std::move(shares)});
  }

  // Who reads what is searched for: each choice says whom a search goes to and what it
  // costs. With an older daemon there is nothing to choose.
  void AddSearch(std::vector<kit::Item>& items) {
    std::vector<urnet::SidecarModelSearchEngineRow> engines = ValuesOf(shown_->search_engines);
    if (engines.empty()) return;
    kit::Group group;
    for (size_t at = 0; at < engines.size(); ++at) {
      const std::string& id = engines[at].id;
      group.rows.push_back({.key = "search-" + id,
                            .title = SearchEngineName(engines[at]),
                            .whole = true,
                            .supporting = SearchEngineNote(engines, at),
                            .end = kit::End::Choice(id == shown_->search_engine),
                            .enabled = shown_->can_change && engines[at].state_id.empty(),
                            .press = [this, id] { Act([id](const Controller& c) { c.setSearchEngine(id); }); }});
    }
    items.push_back({.key = "search-title", .part = kit::SectionTitle{Loc("models_search_engine")}});
    items.push_back({.key = "search", .part = std::move(group)});
  }

  // ---- the page beside it ----

  // What was chosen and not saved goes.
  void ClosePlaces() {
    if (!std::exchange(placesOpen_, false)) return;
    Act([](const Controller& c) { c.cancelResidency(); });
    DrawDetail();
  }

  void DrawDetail() {
    const Asks ask = [this](std::function<void(const Controller&)> act) { Act(std::move(act)); };
    if (shown_ && shown_->allow) {
      const urnet::SidecarModelAllowPage& page = *shown_->allow;
      if (!allowed_) allowed_ = std::make_unique<AllowedPage>(ask);
      OpenInner(kAllowedRow, Loc("models_allow"), [this] { Act([](const Controller& c) { c.cancelAllowed(); }); },
                allowed_->root());
      allowed_->Show(page);
      // its rows came once: drawn again they are the ones it holds
      if (auto& list = shown_->allow->list) {
        list->edits.reset();
        list->reset = false;
      }
      inner().SetFoot({{.label = Loc("save"),
                        .run = [this] { Act([](const Controller& c) { c.saveAllowed(); }); },
                        .enabled = page.can_save,
                        .busy = page.saving},
                       {.label = Loc("models_allow_every_action"),
                        .run = [this] { Act([](const Controller& c) { c.allowEvery(); }); },
                        .enabled = !page.saving}});
      placesPage_.reset();
      return;
    }
    if (shown_ && placesOpen_ && shown_->residency) {
      if (!placesPage_) placesPage_ = std::make_unique<PlacesPage>(ask);
      OpenInner(kPlacesRow, Loc("models_residency"), [this] { ClosePlaces(); }, placesPage_->root());
      placesPage_->Show(*shown_);
      inner().SetFoot({{.label = Loc("save"),
                        .run =
                            [this] {
                              // what comes of it stands on the list
                              placesOpen_ = false;
                              Act([](const Controller& c) { c.saveResidency(); });
                              DrawDetail();
                            },
                        .enabled = shown_->can_save_residency}});
      allowed_.reset();
      return;
    }
    CloseInner();
    allowed_.reset();
    placesPage_.reset();
  }

  // ---- what Reset picks for each type of task, read before the one press that does it ----

  SheetParts ResetSheet() {
    const urnet::SidecarModelResetReview& review = *shown_->reset;
    SheetParts sheet{.title = Loc("picker_reset")};
    if (review.changed) sheet.items.push_back(MessageItem("changed", Loc("models_changed")));
    kit::Group rows;
    for (const auto& row : ValuesOf(review.rows)) {
      std::vector<hstring> facts{NameText(row.name),
                                 row.local && row.free ? Loc("picker_free") : NameText(row.price),
                                 row.local ? hstring{} : LabelWithout(row.tier_id, row.privacy)};
      for (const auto& line : ValuesOf(row.disclosures)) facts.push_back(NameText(line));
      rows.rows.push_back({.key = "reset-" + row.task,
                           .title = TaskWords(row.task),
                           .pill = TierPill(row.tier_id),
                           .supporting = FactsLine(facts)});
    }
    // what isn't read yet asks for nothing
    const bool asks = !rows.rows.empty();
    if (!asks) {
      sheet.items.push_back(PartReadItem("read", review.read, Words()));
    } else {
      sheet.items.push_back({.key = "rows", .part = std::move(rows)});
    }
    sheet.action = {.label = Loc("picker_reset"),
                    .run =
                        [this, revision = review.revision] {
                          Act([revision](const Controller& c) { c.confirmReset(revision); });
                        },
                    .enabled = asks && !review.revision.empty(),
                    .busy = review.saving,
                    .agrees = asks};
    // each model with its price, and who would see the work
    if (asks) sheet.asked = AskedBy(ValuesOf(review.rows));
    return sheet;
  }

  const std::shared_ptr<RunLink> link_;
  std::optional<Snapshot> shown_;
  bool placesOpen_ = false;
  std::unique_ptr<PlacesPage> placesPage_;
  std::unique_ptr<AllowedPage> allowed_;
  // last, so it closes while what it draws still stands
  OneSheet reset_;
};

}  // namespace

void AddModelSettings(Areas& areas, std::shared_ptr<RunLink> link) {
  const Areas::Factory make = [link](const ScreenContext& context) {
    auto screen = std::make_shared<ModelSettingsScreen>(context, link);
    screen->OpenController();
    return screen;
  };
  areas.AddScreen("T49", make);
  // Settings opens its pages by the row
  areas.AddScreen("models", make);
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<ModelSettingsScreen>(std::move(sample)));
  };
  add("bot.model-settings", SampleModelSettings());
  add("bot.model-settings-allowed", SampleModelsAllowed());
  add("bot.model-settings-reset", SampleModelsReset());
  Snapshot searches = SampleModelSettings();
  searches.search_engine = urnet::SidecarModelSearchEngineParallel;
  (*searches.search_engines)[1].state_id = urnet::SidecarModelSearchEngineTeamOff;
  add("bot.model-settings-search", std::move(searches));
  Snapshot unreadable = SampleModelSettings();
  unreadable.unreadable = true;
  unreadable.unreadable_reason = "A newer app wrote them.";
  add("bot.model-settings-unreadable", std::move(unreadable));
  AddBotPreview(areas, "bot.model-settings-places", {}, [](const ScreenContext& context) {
    auto screen = std::make_shared<ModelSettingsScreen>(context);
    screen->ShowSample(SampleModelSettings());
    screen->OpenPlaces();
    return screen;
  });
}

}  // namespace urnw::sidecar::bot
