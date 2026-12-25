// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/PickerScreen.h"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Windows.Foundation.h>

#include <charconv>
#include <cmath>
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
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarModelPickerViewController;
using Snapshot = urnet::SidecarModelPickerSnapshot;
using Row = urnet::SidecarModelRow;

constexpr wchar_t kPickedGlyph[] = L"\xE73E";
// a figure that could not be read
constexpr wchar_t kNoFigure[] = L"\x2014";
// the page on how the tags are made; no model's key has a line's end
constexpr char kMethod[] = "method\n";
// from here on the list has a search, as every list of the app
constexpr int64_t kSearchFrom = 12;

struct Target {
  std::string use = urnet::SidecarModelUsePersonal;
  std::string task;
  // of a program, or the ask of a caller
  std::string id;
  std::string version;
  std::string pick;

  static Target Of(const std::string& argument) {
    std::vector<std::string> parts = IdsOf(argument);
    parts.resize(5);
    if (parts[0].empty()) return {};
    return {parts[0], parts[1], parts[2], parts[3], parts[4]};
  }
};

// What a search costs is written as an exact decimal number.
std::optional<int64_t> NanoUsdOf(const std::string& usd) {
  double value = 0;
  const auto read = std::from_chars(usd.data(), usd.data() + usd.size(), value);
  if (read.ec != std::errc{} || read.ptr != usd.data() + usd.size()) return std::nullopt;
  return std::llround(value * 1e9);
}

class PickerScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PickerScreen(const ScreenContext& context, std::shared_ptr<RunLink> link = std::make_shared<RunLink>())
      : ControllerScreen(context, Loc("models_title")),
        target_(Target::Of(context.route.argument)),
        link_(std::move(link)),
        confirm_([this](const std::string&) { return ConfirmSheet(); },
                 [this](const std::string&) { Act([](const Controller& c) { c.cancelPick(); }); }) {
    LoadLook();
    // the person's own list alone leads to the settings of the models
    if (IsPersonal()) {
      page().SetAction(kit::Action{.label = Loc("settings"), .run = [this] { this->context().open({"T49", ""}); }});
    }
  }

  void OpenController() {
    const std::string task = IsPersonal() ? link_->models()->task() : target_.task;
    Open([target = target_, task, query = query_, shown = shownTask_](const urnet::Sidecar& sidecar,
                                                                     const urnet::Api& api) {
      // a new one is told what the page holds
      const std::string now = shown->Get().empty() ? task : shown->Get();
      const bool isProgram = target.use == urnet::SidecarModelUseProgram;
      Controller controller = sidecar.openModelPickerViewController(
          api, target.use, now, isProgram ? target.id : std::string(), target.version, target.pick);
      if (const std::string words = query->Get(); controller && !words.empty()) controller.setQuery(words);
      return controller;
    });
  }

  void ShowMethod() {
    method_ = true;
    DrawDetail();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      rows_ = {};
      method_ = false;
      Show({ReadItem(nullptr, Words())});
      DrawDetail();
      DrawConfirm();
      return;
    }
    if (snapshot->list) rows_.Apply(*snapshot->list, snapshot->rows);
    shown_ = *snapshot;
    // the window holds them
    shown_->rows.reset();
    shownTask_->Set(shown_->task);
    if (IsPersonal() && !shown_->task.empty()) link_->models()->SetTask(shown_->task);
    Show(ListItems());
    DrawDetail();
    DrawConfirm();
    if (snapshot->saved || !snapshot->chosen.empty()) Finish(snapshot->chosen);
  }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("bot_run_models_empty")), .failed = std::wstring(Loc("models_unread"))};
  }
  bool IsPersonal() const { return target_.use == urnet::SidecarModelUsePersonal; }

  // A program's pick was saved, or the caller has its model: the list is done.
  void Finish(const std::string& chosen) {
    if (std::exchange(finished_, true)) return;
    if (target_.use == urnet::SidecarModelUseChoice) link_->models()->Choose(target_.id, chosen);
    // not while the snapshot is still being drawn: going back takes this page away
    root().DispatcherQueue().TryEnqueue([weak = weak_from_this(), back = context().back] {
      if (weak.lock()) back();
    });
  }

  // ---- the list ----

  std::vector<kit::Item> ListItems() {
    const Snapshot& now = *shown_;
    std::vector<kit::Item> items;
    // where it can't run, nothing could answer a press
    if (now.read && now.read->state == urnet::SidecarReadUnavailable) return {ReadItem(&now, Words())};
    AddTasks(items);
    if (now.settings_unreadable) items.push_back(MessageItem("unreadable", Loc("models_unreadable")));
    if (!now.error_id.empty()) {
      items.push_back(NoticeItem("failed", ModelErrorWords(now.error_act, now.error_id), kit::Tone::Danger,
                                 [this] { Act([](const Controller& c) { c.clearError(); }); }));
    }
    if (now.no_model) {
      AddNoModel(items, *now.no_model);
      // the person's own tiers can be what leaves none
      AddTiersOff(items);
      return items;
    }
    items.push_back(ReadItem(&now, Words()));
    if (HasContent(now)) {
      AddRecommended(items);
      if (kSearchFrom < TotalCount() || !now.query.empty()) AddSearch(items);
      AddModels(items);
      if (now.can_connect_google) {
        kit::Action connect{.label = Loc("plans_connect"),
                            .run = [this] { this->context().open({"A6", "google"}); }};
        items.push_back({.key = "google",
                         .part = kit::Group{{{.key = "google-row",
                                              .title = Loc("google_plan_title"),
                                              .end = kit::End::Act(std::move(connect))}}}});
      }
      items.push_back({.key = "add-key",
                       .part = kit::Group{{{.key = "add-key-row",
                                            .title = Loc("provider_keys_add"),
                                            .end = kit::End::Go(),
                                            .press = [this] { this->context().open({"A6", ArgumentOf({"key", ""})}); }}}}});
      AddSearches(items);
    }
    AddTiersOff(items);
    if (now.read && now.read->state != urnet::SidecarReadLoading) AddOptions(items);
    return items;
  }

  void AddTiersOff(std::vector<kit::Item>& items) {
    if (shown_->tiers_off_count <= 0) return;
    items.push_back({.key = "tiers",
                     .part = kit::Group{{{.key = "tiers-off",
                                          .title = CountOf("model_tiers_off_count", shown_->tiers_off_count),
                                          .end = kit::End::Go(),
                                          .press = [this] { this->context().open({"T86", ""}); }}}}});
  }

  // In the list's place: why the person has no model, and what gives them one.
  void AddNoModel(std::vector<kit::Item>& items, const urnet::SidecarNoModel& none) {
    items.push_back(MessageItem("no-model", NoModelWords(none.why_id)));
    kit::Group ways;
    for (const auto& way : ValuesOf(none.ways)) {
      std::optional<kit::Row> row = NoModelWayRow(way);
      if (!row) continue;
      if (way.way_id == urnet::SidecarNoModelWayDownload) {
        // under way, or it failed: the row of its file says which
        if (std::optional<kit::Row> file = FileAtWork(way.model)) {
          ways.rows.push_back(std::move(*file));
          continue;
        }
        row->end = kit::End::Act({.label = Loc(way.started ? "models_pull_resume" : "models_pull"),
                                  .run = [this, key = way.model] {
                                    Act([key](const Controller& c) { c.download(key); });
                                  }});
      } else {
        const char* page = way.way_id == urnet::SidecarNoModelWayPlans ? "A6" : "T2";
        row->end = kit::End::Go();
        row->press = [this, page] { this->context().open({page, ""}); };
      }
      ways.rows.push_back(std::move(*row));
    }
    if (ways.rows.empty()) return;
    items.push_back({.key = "ways-title", .part = kit::SectionTitle{Loc("model_none_ways")}});
    items.push_back({.key = "ways", .part = std::move(ways)});
  }

  std::optional<kit::Row> FileAtWork(const std::string& key) {
    for (const auto& row : rows_.rows()) {
      if (row->key != key || !row->on_device) continue;
      const std::string& state = row->on_device->state;
      if (state == urnet::SidecarModelFileDownloading || state == urnet::SidecarModelFileRemoving ||
          state == urnet::SidecarModelFileFailed) {
        return FileRow(*row, "way");
      }
    }
    return std::nullopt;
  }

  int64_t TotalCount() const { return shown_->list ? shown_->list->total_count : 0; }

  void AddTasks(std::vector<kit::Item>& items) {
    kit::Filters tasks;
    for (const std::string& task : ModelTasks()) {
      tasks.filters.push_back({"task-" + task, TaskWords(task), task == shown_->task});
    }
    // one is always shown: the one in use again changes nothing
    tasks.toggled = [this](const std::string& filter, bool) {
      Act([task = filter.substr(std::string_view("task-").size())](const Controller& c) { c.setTask(task); });
    };
    items.push_back({.key = "tasks", .part = std::move(tasks)});
  }

  void AddRecommended(std::vector<kit::Item>& items) {
    const auto& best = ValuesOf(shown_->recommended);
    if (best.empty()) return;
    items.push_back({.key = "recommended-title",
                     .part = kit::SectionTitle{Say("picker_recommended", std::wstring(TaskWords(shown_->task)))}});
    kit::Group group;
    for (const Row& row : best) AddRow(group.rows, row, "recommended-", true);
    items.push_back({.key = "recommended", .part = std::move(group)});
    if (!shown_->baseline.empty()) {
      items.push_back({.key = "baseline", .part = kit::Note{NameText(shown_->baseline)}});
    }
  }

  void AddSearch(std::vector<kit::Item>& items) {
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("burner_search_title"),
                                         .query = winrt::to_hstring(shown_->query),
                                         .changed = [this](std::string words) {
                                           query_->Set(words);
                                           Act([words](const Controller& c) { c.setQuery(words); });
                                         }}});
  }

  void AddModels(std::vector<kit::Item>& items) {
    kit::Sections sections{.totalCount = TotalCount()};
    for (const auto& row : rows_.rows()) {
      if (sections.groups.empty() || sections.groups.back().key != row->group) {
        sections.groups.push_back({.key = row->group, .title = ModelGroupWords(row->group)});
      }
      AddRow(sections.groups.back().rows, *row, {}, false);
    }
    if (sections.groups.empty()) {
      if (!shown_->query.empty()) items.push_back(MessageItem("none", Loc("picker_none")));
    } else if (shown_->query.empty()) {
      items.push_back({.key = "models", .part = std::move(sections)});
    } else {
      // what was searched for is never under a fold
      for (auto& group : sections.groups) {
        items.push_back({.key = "found-title-" + group.key, .part = kit::SectionTitle{group.title}});
        items.push_back({.key = "found-" + group.key, .part = kit::Group{std::move(group.rows)}});
      }
    }
    AddOlder(items);
    if (const hstring none = LocalNoneWords(shown_->local_none_id); !none.empty() && shown_->query.empty()) {
      items.push_back({.key = "local-none", .part = kit::Note{none}});
    }
  }

  // The rows after the ones that are here.
  void AddOlder(std::vector<kit::Item>& items) {
    if (!shown_->list) return;
    const urnet::SidecarListWindow& list = *shown_->list;
    const bool isLoading = list.older == urnet::SidecarListLoading;
    if (!list.has_older && !isLoading) return;
    if (list.older == urnet::SidecarListFailed) items.push_back(MessageItem("older-failed", Loc("models_unread")));
    items.push_back({.key = "older",
                     .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"),
                                                       .run =
                                                           [this] {
                                                             Act([](const Controller& c) { c.loadOlder(); });
                                                           },
                                                       .busy = isLoading}}}});
  }

  void AddSearches(std::vector<kit::Item>& items) {
    kit::Group group;
    for (const auto& search : ValuesOf(shown_->search)) {
      const auto nanoUsd = NanoUsdOf(search.usd_per_search);
      group.rows.push_back(
          {.key = "search-" + search.key,
           .title = NameText(search.provider_name),
           .pill = TierPill(search.tier_id),
           .supporting = NameText(search.disclosure),
           .end = nanoUsd ? kit::End::Value(kit::MoneyText(*nanoUsd, kit::MoneyForm::Exact)) : kit::End{}});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "searches-title", .part = kit::SectionTitle{Loc("compute_service_web_search")}});
    items.push_back({.key = "searches", .part = std::move(group)});
  }

  // What the list holds, and the way to how its tags are made.
  void AddOptions(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    kit::Group group;
    if (now.show_all || now.hidden_count != 0) {
      group.rows.push_back({.key = "show-all",
                            .title = Loc("bot_agents_show_all"),
                            .supporting = now.show_all ? hstring{} : CountOf("picker_hidden", now.hidden_count),
                            .end = kit::End::Switch(now.show_all, [this](bool on) {
                              Act([on](const Controller& c) { c.setShowAll(on); });
                            })});
    }
    group.rows.push_back(MethodRow());
    items.push_back({.key = "options", .part = std::move(group)});
  }

  kit::Row MethodRow() {
    return {.key = kMethod, .title = Loc("picker_method"), .end = kit::End::Go(), .press = [this] { ShowMethod(); }};
  }

  // ---- a model ----

  // A press picks it. Its tag opens what the tag says, and what keeps it from being picked
  // is said with what helps. `why` says once why it is recommended, and not again in the list.
  void AddRow(std::vector<kit::Row>& rows, const Row& row, const std::string& before, bool why) {
    if (row.session) {
      rows.push_back(SessionRow(row));
      return;
    }
    const std::string id = before + row.key;
    const kit::Action fix = FixOf(row);
    kit::Row drawn{.key = id,
                   .title = NameText(row.name),
                   .whole = true,
                   .pill = TierPill(row.tier_id),
                   .supporting = Paragraphs(
                       {FullNamesWords(row.full_names), why ? ModelWhyWords(row.why_id) : hstring{},
                        FactsLine({ModelPriceWords(row), row.local ? hstring{} : LabelWithout(row.tier_id, row.privacy),
                                   NameText(row.holder), row.any_seller ? Loc("models_any_seller") : hstring{},
                                   row.label_signed ? hstring{} : Loc("models_unsigned")}),
                        NameText(row.reason)}),
                   .ifRoom = row.picked ? Loc("overrun_active") : hstring{},
                   .glyph = row.picked ? hstring{kPickedGlyph} : hstring{},
                   .enabled = row.can_pick || !fix.label.empty()};
    if (!fix.label.empty()) {
      drawn.end = kit::End::Act(fix);
    } else if (row.can_pick) {
      const auto open = [this, id, key = row.key, says = SaysMore(row)] {
        if (says) {
          Act([key](const Controller& c) { c.toggleDetail(key); });
        } else {
          OpenCombination(id, key);
        }
      };
      drawn.end = kit::End::Act({.label = ModelTagWords(row.tag), .run = open});
    }
    if (row.can_pick) {
      drawn.press = [this, key = row.key, revision = row.revision] {
        Act([key, revision](const Controller& c) { c.pick(key, revision); });
      };
    }
    rows.push_back(std::move(drawn));
    if (row.tag_open && SaysMore(row)) {
      rows.push_back({.key = id + "-tag",
                      .title = NameText(row.tag->detail),
                      .whole = true,
                      .end = kit::End::Go(),
                      .press = [this, id = id + "-tag", key = row.key] { OpenCombination(id, key); }});
    }
    if (row.on_device && row.on_device->state != urnet::SidecarModelFileWhole) rows.push_back(FileRow(row, id));
  }

  static bool SaysMore(const Row& row) { return row.tag && !row.tag->detail.empty(); }

  void OpenCombination(const std::string& from, const std::string& key) {
    openedFrom_ = from;
    Act([key](const Controller& c) { c.openCombination(key); });
  }

  // What helps with a model that can't be picked; without a label nothing here does.
  kit::Action FixOf(const Row& row) {
    if (row.fix == urnet::SidecarModelFixProviders) {
      return {.label = Loc("overrun_title"), .run = [this] { this->context().open({"T60", ""}); }};
    }
    // a Google AI plan comes from a computer, and not from a sign-in here
    if (row.fix == urnet::SidecarModelFixGoogle) {
      return {.label = Loc("plans_connect"), .run = [this] { this->context().open({"A6", "google"}); }};
    }
    if (row.fix == urnet::SidecarModelFixPlans) {
      return {.label = Loc("plans_connect"), .run = [this] { this->context().open({"A6", ""}); }};
    }
    // its page says what the key needs
    if (row.fix == urnet::SidecarModelFixKey) {
      return {.label = Loc("migration_bar_open"),
              .run = [this, key = row.provider] { this->context().open({"A6", ArgumentOf({"key", key})}); }};
    }
    return {};
  }

  // The file of a model of this device: what it takes, how far its download is, and the one
  // thing to do about it.
  kit::Row FileRow(const Row& row, const std::string& id) {
    const urnet::SidecarModelLocal& file = *row.on_device;
    const hstring facts = ModelFileWords(file);
    kit::Row drawn{.key = id + "-file", .title = facts.empty() ? NameText(row.name) : facts, .whole = true};
    if (file.state == urnet::SidecarModelFileDownloading) {
      drawn.title = file.percent < 0 ? Loc("models_downloading") : Say("models_downloading_percent", file.percent);
      drawn.supporting = facts;
      drawn.end = kit::End::Busy(Loc("models_downloading"));
      return drawn;
    }
    if (file.state == urnet::SidecarModelFileRemoving) {
      drawn.end = kit::End::Busy(Loc("remove"));
      return drawn;
    }
    if (file.state == urnet::SidecarModelFileFailed) drawn.supporting = ModelFileErrorWords(file.error_id);
    const bool isPart = file.state == urnet::SidecarModelFilePart;
    if (isPart) drawn.supporting = Loc("models_part");
    drawn.end = kit::End::Act({.label = Loc(isPart ? "models_pull_resume" : "models_pull"),
                               .run = [this, key = row.key] {
                                 Act([key](const Controller& c) { c.download(key); });
                               }});
    return drawn;
  }

  // A harness that was left open: a whole task goes there, after a review of its own.
  kit::Row SessionRow(const Row& row) {
    const urnet::SidecarModelSession& session = *row.session;
    kit::Row drawn{.key = row.key,
                   .title = NameText(row.name),
                   .whole = true,
                   .pill = TierPill(row.tier_id),
                   .supporting = FactsLine({ModelSessionWords(session), NameText(session.harness),
                                            NameText(session.device), NameText(session.effort),
                                            NameText(session.permission), PathText(session.path),
                                            Loc("models_unsigned")}),
                   .enabled = !session.offer_id.empty() && IsPersonal()};
    if (drawn.enabled) {
      drawn.end = kit::End::Go();
      drawn.press = [this, offer = session.offer_id] {
        link_->WriteTask(offer);
        context().follow(Section::Bot, {});
      };
    }
    return drawn;
  }

  // ---- a combination, and how the tags are made ----

  void DrawDetail() {
    if (method_) {
      OpenInner(kMethod, Loc("picker_method"), [this] {
        method_ = false;
        DrawDetail();
      });
      inner().SetFoot({});
      ShowInner(MethodItems());
      return;
    }
    const auto* open = shown_ && shown_->combination && shown_->combination->row ? &*shown_->combination : nullptr;
    if (!open) {
      openedFrom_.clear();
      CloseInner();
      return;
    }
    const Row& row = *open->row;
    OpenInner(openedFrom_.empty() ? row.key : openedFrom_, NameText(row.name),
              [this] { Act([](const Controller& c) { c.closeCombination(); }); });
    std::vector<kit::Action> foot;
    if (row.can_pick && !row.picked) {
      foot.push_back({.label = Say("picker_use_for", std::wstring(TaskWords(shown_->task))),
                      .run = [this, key = row.key, revision = row.revision] {
                        Act([key, revision](const Controller& c) { c.pick(key, revision); });
                      }});
    }
    inner().SetFoot(std::move(foot));
    ShowInner(CombinationItems(*open));
  }

  std::vector<kit::Item> MethodItems() {
    std::vector<kit::Item> items;
    items.push_back({.key = "explanation", .part = kit::Words{Loc("picker_explanation")}});
    kit::Group tasks;
    for (const std::string& task : ModelTasks()) {
      tasks.rows.push_back({.key = "example-" + task, .title = TaskWords(task), .supporting = TaskExample(task)});
    }
    items.push_back({.key = "examples", .part = std::move(tasks)});
    kit::Group sources;
    if (shown_) {
      for (const auto& source : ValuesOf(shown_->sources)) {
        const bool isDated = !source.price_date.empty();
        kit::Row row{.key = "source-" + source.source + source.price_date,
                     .title = isDated ? ModelDayText(source.price_date) : PathText(source.source),
                     .whole = true,
                     .supporting = isDated ? PathText(source.source) : hstring{}};
        if (source.opens) {
          row.end = kit::End::Go();
          row.press = [address = source.source] { OpenLink(address); };
        }
        sources.rows.push_back(std::move(row));
      }
    }
    if (!sources.rows.empty()) {
      items.push_back({.key = "sources-title", .part = kit::SectionTitle{Loc("picker_sources")}});
      items.push_back({.key = "sources", .part = std::move(sources)});
    }
    return items;
  }

  std::vector<kit::Item> CombinationItems(const urnet::SidecarModelCombination& open) {
    const Row& row = *open.row;
    std::vector<kit::Item> items;

    kit::Group what;
    std::vector<hstring> facts{LabelWithout(row.tier_id, row.privacy), NameText(row.holder), NameText(row.reason)};
    for (const auto& effort : ValuesOf(row.efforts)) facts.push_back(NameText(effort));
    what.rows.push_back({.key = "price",
                         .title = ModelPriceWords(row),
                         .whole = true,
                         .pill = TierPill(row.tier_id),
                         .supporting = FactsLine(facts)});
    int member = 0;
    for (const auto& each : ValuesOf(open.members)) {
      what.rows.push_back({.key = "member-" + std::to_string(++member),
                           .title = NameText(each.name),
                           .whole = true,
                           .pill = TierPill(each.tier_id),
                           .supporting = ModelMemberWords(each)});
    }
    items.push_back({.key = "what", .part = std::move(what)});
    items.push_back({.key = "harness", .part = kit::Note{Loc("picker_harness_note")}});

    if (row.on_device) items.push_back({.key = "file", .part = kit::Group{{HereRow(row)}}});
    AddCells(items, open);
    AddFigures(items, open);
    if (row.seller_eligible) {
      items.push_back(
          {.key = "seller",
           .part = kit::Group{{{.key = "any-seller",
                                .title = Loc("models_any_seller"),
                                .supporting = row.sellers ? ModelSellersWords(*row.sellers) : hstring{},
                                .end = kit::End::Switch(row.any_seller, [this, key = row.key](bool on) {
                                  Act([key, on](const Controller& c) { c.setAnySeller(key, on); });
                                })}}}});
    }
    AddAlternates(items, open);
    kit::Row method = MethodRow();
    method.key = "how";
    items.push_back({.key = "method", .part = kit::Group{{std::move(method)}}});
    return items;
  }

  // Its file, with Remove where all of it is here.
  kit::Row HereRow(const Row& row) {
    if (row.on_device->state != urnet::SidecarModelFileWhole) return FileRow(row, "open");
    return {.key = "open-file",
            .title = Loc("picker_group_device"),
            .supporting = ModelFileWords(*row.on_device),
            .end = kit::End::Act({.label = Loc("remove"),
                                  .run =
                                      [this, key = row.key, name = row.name] {
                                        Ask({.title = Say("models_remove_title", InSentence(name)),
                                             .text = Loc("models_remove_line_device"),
                                             .action = {.label = Loc("remove"),
                                                        .run =
                                                            [this, key] {
                                                              Act([key](const Controller& c) { c.remove(key); });
                                                            },
                                                        .danger = true}});
                                      },
                                  .danger = true})};
  }

  // How it does for each type of task, beside this device's own model.
  static void AddCells(std::vector<kit::Item>& items, const urnet::SidecarModelCombination& open) {
    kit::Group cells;
    for (const auto& cell : ValuesOf(open.cells)) {
      kit::Row row{.key = "cell-" + cell.task, .title = TaskWords(cell.task)};
      if (cell.own_tag) {
        row.supporting = FactsLine({NameText(cell.own_name), Loc("picker_free"), ModelTagWords(cell.own_tag)});
      }
      if (cell.absent) {
        row.end = kit::End::Value(Loc("picker_cant"));
      } else if (cell.tag) {
        row.end = kit::End::Value(ModelTagWords(cell.tag));
      } else if (cell.state == urnet::SidecarReadFailed) {
        row.end = kit::End::Value(kNoFigure);
      } else {
        row.end = kit::End::Busy(Loc("loading"));
      }
      cells.rows.push_back(std::move(row));
    }
    if (!cells.rows.empty()) items.push_back({.key = "cells", .part = std::move(cells)});
  }

  // What the type's work costs with it, and with what the tags compare with.
  void AddFigures(std::vector<kit::Item>& items, const urnet::SidecarModelCombination& open) {
    if (!open.figures) return;
    const Row& row = *open.row;
    kit::Group figures;
    figures.rows.push_back({.key = "figures-own",
                            .title = NameText(row.name),
                            .whole = true,
                            .supporting = ModelFiguresWords(*open.figures)});
    if (open.reference) {
      figures.rows.push_back({.key = "figures-reference",
                              .title = NameText(shown_->baseline),
                              .whole = true,
                              .supporting = ModelFiguresWords(*open.reference)});
    }
    if (row.tag && !row.tag->measured.empty()) {
      figures.rows.push_back({.key = "figures-day",
                              .title = Say("picker_rounds", InSentence(ModelDayText(row.tag->measured))),
                              .whole = true});
    }
    items.push_back({.key = "figures", .part = std::move(figures)});
    const hstring source =
        FactsLine({open.price_date.empty() ? hstring{} : ModelDayText(open.price_date), PathText(open.source)});
    if (!source.empty()) items.push_back({.key = "source", .part = kit::Note{source}});
  }

  void AddAlternates(std::vector<kit::Item>& items, const urnet::SidecarModelCombination& open) {
    kit::Group others;
    for (const auto& other : ValuesOf(open.alternates)) {
      others.rows.push_back({.key = "alternate-" + other.key,
                             .title = NameText(other.provider_name.empty() ? other.name : other.provider_name),
                             .whole = true,
                             .pill = TierPill(other.tier_id),
                             .supporting = Paragraphs({FullNamesWords(other.full_names),
                                                       FactsLine({NameText(other.price), NameText(other.disclosure)})}),
                             .end = kit::End::Switch(other.on, [this, key = other.key](bool on) {
                               Act([key, on](const Controller& c) { c.setAlternate(key, on); });
                             })});
    }
    if (others.rows.empty()) return;
    items.push_back({.key = "alternates-title", .part = kit::SectionTitle{Loc("picker_alternates")}});
    items.push_back({.key = "alternates", .part = std::move(others)});
  }

  // ---- what the pick's companies are told, before it is saved ----

  void DrawConfirm() {
    confirm_.Show(root(), context(), shown_ && shown_->confirm ? "confirm-" + shown_->confirm->key : std::string());
  }

  SheetParts ConfirmSheet() {
    const urnet::SidecarModelReview& review = *shown_->confirm;
    SheetParts sheet{.title = NameText(review.name)};
    if (review.changed) sheet.items.push_back(MessageItem("changed", Loc("models_changed")));
    sheet.items.push_back(
        {.key = "price",
         .part = kit::Words{FactsLine({NameText(review.price), LabelWithout(review.tier_id, review.privacy)})}});
    if (const kit::Pill pill = TierPill(review.tier_id); !pill.text.empty()) {
      sheet.items.push_back(PillLineItem("tier", {}, pill));
    }
    kit::Group members;
    int number = 0;
    for (const auto& member : ValuesOf(review.members)) {
      members.rows.push_back({.key = "member-" + std::to_string(++number),
                              .title = NameText(member.name),
                              .whole = true,
                              .pill = TierPill(member.tier_id),
                              .supporting = ModelMemberWords(member)});
    }
    if (!members.rows.empty()) sheet.items.push_back({.key = "members", .part = std::move(members)});
    sheet.action = {.label = Say("picker_use_for", std::wstring(TaskWords(shown_->task))),
                    .run = [this, revision = review.revision] {
                      Act([revision](const Controller& c) { c.confirmPick(revision); });
                    }};
    return sheet;
  }

  const Target target_;
  const std::shared_ptr<RunLink> link_;
  std::optional<Snapshot> shown_;  // without its rows
  ListWindow<Row> rows_;
  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  const std::shared_ptr<KeptText> shownTask_ = std::make_shared<KeptText>();
  // the row that the open combination was opened from
  std::string openedFrom_;
  bool method_ = false;
  bool finished_ = false;
  // last, so it closes while what it draws still stands
  OneSheet confirm_;
};

}  // namespace

void AddPicker(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T4", [link](const ScreenContext& context) {
    auto screen = std::make_shared<PickerScreen>(context, link);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<PickerScreen>(std::move(sample)));
  };
  add("bot.models", SampleModels());
  add("bot.models-all", SampleModelsAll());
  add("bot.models-found", SampleModelsFound());
  add("bot.models-combination", SampleModelsCombination());
  add("bot.models-own", SampleModelsOwn());
  add("bot.models-confirm", SampleModelsConfirm());
  add("bot.models-failed", SampleModelsFailed());
  add("bot.models-local-none", SampleModelsLocalNone());
  add("bot.models-no-model", SampleModelsNoModel());
  AddBotPreview(areas, "bot.models-method", {}, [](const ScreenContext& context) {
    auto screen = std::make_shared<PickerScreen>(context);
    screen->ShowSample(SampleModels());
    screen->ShowMethod();
    return screen;
  });
}

}  // namespace urnw::sidecar::bot
