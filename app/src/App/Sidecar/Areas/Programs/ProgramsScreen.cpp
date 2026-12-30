// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramsScreen.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/GoApps/GoAppSamples.h"
#include "Sidecar/Areas/GoApps/GoAppsGroup.h"
#include "Sidecar/Areas/Programs/ImportScreen.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Areas/Programs/ProgramSamples.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Kit/WindowedList.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarProgramsViewController;
using Snapshot = urnet::SidecarProgramsSnapshot;
using Program = urnet::SidecarProgramRow;

class ProgramsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ProgramsScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)
      : ControllerScreen(context, Loc("bot_programs_title")),
        opener_(root(), context, std::move(link),
                [this](auto open, auto draw) -> RunOpener::Holder& {
                  return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                                   std::move(draw));
                }),
        list_(kit::WindowedList::Make(
            NewestAt::Start,
            {.makeRow = kit::KitWindowRows([this](size_t index) { return RowOf(*window_.rows()[index]); }),
             .loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
             .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
             .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }},
            Loc("bot_programs_title"), Loc("programs_failed"))),
        goApps_(root(), context, [this] { DrawHead(); }) {
    SetBody(list_->root());
    page().SetAction(kit::Action{.label = Loc("programs_new_template"), .run = [this] { OpenTemplates(); }, .glyph = L"\xE710"});
    page().SetMenu(Menu());
  }

  void OpenController() {
    Open(
        [search = search_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Controller controller = sidecar.openProgramsViewController(api);
          if (const std::string words = search->Get(); controller && !words.empty()) controller.setSearch(words);
          return controller;
        });
    goApps_.SetHolder(&Hold<GoAppsGroup::Controller, GoAppsGroup::Snapshot>(
        goApps_.Opens(), [this](const GoAppsGroup::Snapshot* snapshot) { goApps_.Draw(snapshot); }));
  }
  void ShowGoApps(const GoAppsGroup::Snapshot& sample) { goApps_.Draw(&sample); }
  bool FocusRow(const Route& closed) override {
    if (opener_.Return()) return true;
    if (const std::string goApp = GoAppsGroup::RowKeyOf(closed); !goApp.empty()) return list_->Focus(goApp);
    // the plan was opened from its program's row
    const std::string programId = closed.screen == "T25" ? PlanRouteOf(IdsOf(closed.argument)).programId : closed.argument;
    return !programId.empty() && list_->Focus(programId);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      DrawHead();
      return;
    }
    shown_ = *snapshot;
    // the window holds the rows
    shown_->rows.reset();
    if (snapshot->list) window_.Apply(*snapshot->list, snapshot->rows);
    const bool large = IsLarge();
    DrawHead();
    list_->Show(large ? RowIds() : std::vector<kit::WindowedList::RowId>{}, large ? EdgeOf(shown_->list, true) : kit::WindowedList::Edge{},
                large ? EdgeOf(shown_->list, false) : kit::WindowedList::Edge{});
  }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("programs_empty")),
            .failed = std::wstring(Loc("programs_failed")),
            .unavailable = std::wstring(Loc("programs_failed")),
            .notAllowed = std::wstring(Loc("programs_failed"))};
  }

  void OpenTemplates() { context().open({"T50", ""}); }

  std::vector<kit::Action> Menu() {
    std::vector<kit::Action> menu;
    if (auto make = goApps_.NewAction()) menu.push_back(std::move(*make));
    menu.push_back({.label = Loc("programs_import_file"), .run = [this] { PickImport(context()); }});
    menu.push_back({.label = Loc("skills_featured"), .run = [this] { context().open({"T54", ""}); }});
    menu.push_back({.label = Loc("skills_link"), .run = [this] { context().open({"T56", ""}); }});
    return menu;
  }

  // ---- the list ----

  static kit::WindowedList::Edge EdgeOf(const std::optional<urnet::SidecarListWindow>& list, bool older) {
    if (!list) return {};
    const std::string& state = older ? list->older : list->newer;
    return {.hasMore = (older ? list->has_older : list->has_newer) || state == urnet::SidecarListLoading,
            .failed = state == urnet::SidecarListFailed};
  }
  std::vector<kit::WindowedList::RowId> RowIds() const {
    std::vector<kit::WindowedList::RowId> ids;
    ids.reserve(window_.rows().size());
    for (const auto& row : window_.rows()) {
      ids.push_back({.key = row->key,
                     .version = reinterpret_cast<uintptr_t>(row.get()),
                     .group = row->group,
                     .title = ProgramGroupTitle(row->group)});
    }
    return ids;
  }

  bool IsLarge() const { return shown_ && shown_->size == urnet::SidecarSizeLarge; }

  // The programs, and the person's Go apps under them: a row that opens their own page
  // where the programs fill this one.
  void DrawHead() {
    std::vector<kit::Item> head;
    if (shown_) {
      head = HeadOf(IsLarge());
    } else {
      head.push_back(ReadItem(nullptr, Words()));
    }
    goApps_.AddTo(head, IsLarge());
    list_->ShowHead(std::move(head));
    page().SetMenu(Menu());
  }

  std::vector<kit::Item> HeadOf(bool large) {
    const Snapshot& now = *shown_;
    std::vector<kit::Item> head;
    if (now.can_search) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("programs_search"),
                                          .query = winrt::to_hstring(now.search),
                                          .changed = [this](std::string query) {
                                            search_->Set(query);
                                            Act([query](const Controller& c) { c.setSearch(query); });
                                          }}});
      head.push_back({.key = "filters", .part = FiltersOf(now)});
    }
    head.push_back(ReadItem(&now, Words(),
                            kit::Action{.label = Loc("programs_new_template"), .run = [this] { OpenTemplates(); }}));
    if (!HasContent(now)) return head;
    if (now.partial || now.status_failed) head.push_back({.key = "partial", .part = kit::Note{Loc("programs_partial")}});
    if (now.found == 0 && 0 < now.count) {
      head.push_back({.key = "none", .part = kit::Note{Say("programs_none_found", InSentence(now.search))}});
    }
    if (large) return head;
    kit::Sections sections{.totalCount = now.count};
    for (const auto& group : ValuesOf(now.groups)) {
      kit::SectionRows rows{.key = group.id, .title = ProgramGroupTitle(group.id), .urgent = group.urgent};
      for (const auto& row : window_.rows()) {
        if (row->group == group.id) rows.rows.push_back(RowOf(*row));
      }
      sections.groups.push_back(std::move(rows));
    }
    head.push_back({.key = "programs", .part = std::move(sections)});
    AddExternal(head, ValuesOf(now.external));
    return head;
  }

  // One of each kind at a time, as the sdk filters.
  kit::Filters FiltersOf(const Snapshot& now) {
    kit::Filters filters;
    const auto add = [&filters](char kind, const std::string& id, const hstring& name, bool on) {
      filters.filters.push_back({kind + (":" + id), name, on});
    };
    for (const auto& group : ValuesOf(now.groups)) {
      add('a', group.id, FactsLine({ProgramGroupTitle(group.id), hstring{CountIn(group.count)}}), group.id == now.activity_group);
    }
    const auto addKind = [&](const char* id, const hstring& name) { add('k', id, name, now.kind == id); };
    addKind(urnet::SidecarProgramKindPrompt, Loc("programs_prompt"));
    addKind(urnet::SidecarProgramKindTemplate, Loc("templates"));
    addKind(urnet::SidecarProgramKindImport, Loc("programs_imported"));
    addKind(urnet::SidecarProgramKindDerived, Loc("programs_derived"));
    const auto addPlace = [&](const char* id, const hstring& name) { add('p', id, name, now.place == id); };
    addPlace(urnet::SidecarProgramPlaceThisDevice, Loc("manage_devices_this_device"));
    addPlace(urnet::SidecarProgramPlaceDevice, Loc("programs_place_device"));
    addPlace(urnet::SidecarProgramPlaceEnclave, Loc("programs_place_enclave"));
    filters.toggled = [this, activity = now.activity_group, kind = now.kind, place = now.place](const std::string& filter,
                                                                                                 bool on) {
      const std::string id = on ? filter.substr(2) : std::string();
      const char what = filter.front();
      Act([=](const Controller& c) {
        c.setFilter(what == 'a' ? id : activity, what == 'k' ? id : kind, what == 'p' ? id : place);
      });
    };
    return filters;
  }

  // Agents of no program, seen on the member's devices. A row opens the agent's card.
  void AddExternal(std::vector<kit::Item>& items, const std::vector<urnet::SidecarProgramExternal>& agents) {
    if (agents.empty()) return;
    kit::Group group;
    for (const auto& agent : agents) {
      group.rows.push_back(
          {.key = agent.name,
           .title = NameText(agent.name),
           .supporting = FactsLine({NameText(agent.harness), NameText(agent.model), agent.place ? PlaceText(*agent.place) : hstring{}}),
           .end = agent.running ? kit::End::Status(kit::Dot::Working, Loc("program_status_working")) : kit::End::Go(),
           .press = [this, name = agent.name] { context().open({"T8", name}); }});
    }
    items.push_back({.key = "external-title", .part = kit::SectionTitle{Loc("programs_external")}});
    items.push_back({.key = "external", .part = std::move(group)});
  }

  // ---- a program ----

  kit::Row RowOf(const Program& program) {
    const hstring name = NameText(program.name);
    const std::string id = program.key;
    const urnet::SidecarWorkStatus status = program.status.value_or(urnet::SidecarWorkStatus{});
    const bool running = 0 < program.agents_running;
    std::vector<hstring> facts;
    if (!program.failed.empty()) facts.push_back(Loc("connected_apps_unconfirmed"));
    if (program.favorite && program.group != urnet::SidecarProgramSectionFavorites) facts.push_back(Loc("programs_favorite"));
    // where any other came from is on its own page
    if (program.kind == urnet::SidecarProgramKindImport) facts.push_back(FromWords(program.kind, program.source));
    // no agents and no spend say nothing of a program that isn't running
    if (running && !program.not_checked) facts.push_back(AgentsWords(program));
    if (program.has_spend_today && (running || 0 < program.spend_today_nano_usd)) {
      facts.push_back(Say("programs_row_spend_today", SpentIn(program.spend_today_nano_usd)));
    }
    facts.push_back(program.not_checked ? hstring{}
                                        : NextRunWords(program.schedule_paused, program.next_run_at_millis));
    if (0 < program.problem_count) {
      facts.push_back(Say("bot_sessions_group_count", std::wstring(Loc("programs_open_problems")), CountIn(program.problem_count)));
    }
    if (status.state != urnet::SidecarWorkRun && !program.not_checked) facts.push_back(ProgressWords(status));
    // it says why it is off where its activity would stand
    if (program.not_checked) facts.push_back(Loc("programs_not_checked"));
    kit::Row row{.key = id,
                 .title = name,
                 .supporting = FactsLine(facts),
                 .end = program.making == urnet::SidecarProgramActStop ? kit::End::Busy(Loc("bot_run_stop"))
                                                                       : kit::End::Menu(MenuOf(program)),
                 .press = [this, id] { context().open({"T14", id}); },
                 .under = WorkUnder(
                     status, name,
                     [this, id, run = program.run_id] {
                       context().open({"T25", ArgumentOf({std::string(kProgramRoute), id, run})});
                     },
                     [this, run = program.run_id, name = program.name] { opener_.Open(run, name); })};
    if (program.not_checked) row.under = {};
    return row;
  }

  std::vector<kit::Action> MenuOf(const Program& program) {
    const std::string id = program.key;
    const auto opens = [this, id](const char* screen) { return [this, id, screen] { context().open({screen, id}); }; };
    std::vector<kit::Action> menu{
        {.label = program.favorite ? Loc("remove_from_favorites") : Loc("add_to_favorites"),
         .run = [this, id, on = !program.favorite] { Act([id, on](const Controller& c) { c.setFavorite(id, on); }); },
         .enabled = program.making.empty()},
        {.label = Loc("programs_export"), .run = opens("T15")},
        {.label = Loc("share"), .run = opens("T16")}};
    if (program.can_schedule) menu.push_back({.label = Loc("programs_schedule"), .run = opens("T18")});
    if (program.can_stop) {
      menu.push_back({.label = Loc("bot_run_stop"),
                      .run =
                          [this, id, name = program.name] {
                            Ask(StopQuestion(name, [this, id] { Act([id](const Controller& c) { c.stopProgram(id); }); }));
                          },
                      .danger = true});
    }
    return menu;
  }

  // without its rows
  std::optional<Snapshot> shown_;
  ListWindow<Program> window_;
  const std::shared_ptr<KeptText> search_ = std::make_shared<KeptText>();
  RunOpener opener_;
  const std::shared_ptr<kit::WindowedList> list_;
  // last, so its sheet closes while the page still stands
  GoAppsGroup goApps_;
};

}  // namespace

void AddProgramList(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T13", [link](const ScreenContext& context) {
    auto screen = std::make_shared<ProgramsScreen>(context, link);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, std::optional<GoAppsGroup::Snapshot> goApps = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), goApps = std::move(goApps)](const ScreenContext& context) {
      auto screen = std::make_shared<ProgramsScreen>(context, std::make_shared<RunLink>());
      screen->ShowSample(sample);
      if (goApps) screen->ShowGoApps(*goApps);
      return screen;
    });
  };
  add("programs.list", SamplePrograms(SampleCount::Few));
  add("programs.list-medium", SamplePrograms(SampleCount::Some));
  add("programs.list-long", SamplePrograms(SampleCount::Many));
  add("programs.list-empty", SampleProgramsState(urnet::SidecarReadEmpty));
  add("programs.list-loading", SampleProgramsState(urnet::SidecarReadLoading));
  add("programs.list-failed", SampleProgramsState(urnet::SidecarReadFailed));
  Snapshot offline = SamplePrograms(SampleCount::Few);
  offline.read = SampleRead(urnet::SidecarReadContent, "offline");
  add("programs.list-offline", offline);
  auto off = SamplePrograms(SampleCount::Few);
  if (off.rows && !off.rows->empty()) off.rows->front().not_checked = true;
  add("programs.list-not-checked", off);
  add("programs.list-goapps", SamplePrograms(SampleCount::Few), SampleGoApps(SampleCount::Few));
  add("programs.list-goapps-medium", SamplePrograms(SampleCount::Few), SampleGoApps(SampleCount::Some));
  add("programs.list-goapps-long", SamplePrograms(SampleCount::Many), SampleGoApps(SampleCount::Few));
}

}  // namespace urnw::sidecar::bot
