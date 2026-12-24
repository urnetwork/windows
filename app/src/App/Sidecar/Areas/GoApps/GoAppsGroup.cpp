// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppsGroup.h"

#include <utility>

#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/GoApps/GoAppSamples.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr char kGoAppRoute[] = "T76";
constexpr char kGoAppsRoute[] = "go_apps";
constexpr char kRowKey[] = "go-app:";

ReadWords ListWords(const std::optional<urnet::SidecarReadState>& read) {
  const hstring failed = Loc("go_apps_failed");
  return GoAppReadWords(read, failed, failed, failed);
}

hstring GroupTitle(const std::string& id) {
  if (id == urnet::SidecarGoAppGroupNeedsYou) return Loc("programs_group_needs_you");
  if (id == urnet::SidecarGoAppGroupRunning) return Loc("go_app_state_running");
  return Loc("programs_group_not_running");
}

std::string Trimmed(const std::string& text) {
  const size_t from = text.find_first_not_of(" \t\r\n");
  return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}

}  // namespace

GoAppsGroup::GoAppsGroup(kit::FrameworkElement over, const ScreenContext& context, std::function<void()> redraw)
    : over_(std::move(over)), context_(context), redraw_(std::move(redraw)) {}

std::function<GoAppsGroup::Controller(const urnet::Sidecar&, const urnet::Api&)> GoAppsGroup::Opens() const {
  return [search = search_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
    Controller controller = sidecar.openGoAppsViewController(api);
    if (const std::string words = search->Get(); controller && !words.empty()) controller.setSearch(words);
    return controller;
  };
}

void GoAppsGroup::Act(std::function<void(const Controller&)> action) {
  if (holder_) holder_->Act(std::move(action));
}

void GoAppsGroup::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  if (shown_) {
    // the window holds the rows
    shown_->rows.reset();
    if (snapshot->list) window_.Apply(*snapshot->list, snapshot->rows);
  }
  DrawNew();
  redraw_();
}

bool GoAppsGroup::HasContent() const {
  return shown_ && shown_->read && shown_->read->state == urnet::SidecarReadContent;
}

// How many of them wait for the person.
hstring GoAppsGroup::WaitingWords() const {
  if (!HasContent() || shown_->needs_you_count == 0) return {};
  return Say("bot_sessions_group_count", std::wstring(Loc("programs_group_needs_you")), CountIn(shown_->needs_you_count));
}

// ---- the group ----

void GoAppsGroup::AddTo(std::vector<kit::Item>& items, bool asRow) {
  if (!shown_ || !shown_->read) return;
  const bool failed = shown_->read->state == urnet::SidecarReadFailed;
  if (!HasContent() && !failed) return;
  if (asRow) {
    items.push_back({.key = "go-apps-row",
                     .part = kit::Group{{{.key = kGoAppsRoute,
                                          .title = Loc("go_apps_title"),
                                          .supporting = WaitingWords(),
                                          .end = kit::End::Go(failed ? hstring{} : hstring{CountIn(shown_->count)}),
                                          .press = [this] { context_.open({kGoAppsRoute, ""}); }}}}});
    return;
  }
  items.push_back({.key = "go-apps-title", .part = kit::SectionTitle{Loc("go_apps_title")}});
  AddRows(items);
}

void GoAppsGroup::AddAlone(std::vector<kit::Item>& items) { AddRows(items); }

void GoAppsGroup::AddRows(std::vector<kit::Item>& items) {
  const auto read = shown_ ? shown_->read : std::optional<urnet::SidecarReadState>{};
  const bool isContent = HasContent();
  if (isContent && shown_->can_search) {
    items.push_back({.key = "go-apps-search",
                     .part = kit::Search{.name = Loc("go_apps_search"),
                                         .query = winrt::to_hstring(shown_->search),
                                         .changed = [this](std::string query) {
                                           search_->Set(query);
                                           Act([query](const Controller& c) { c.setSearch(query); });
                                         }}});
  }
  items.push_back({.key = "go-apps-read",
                   .part = kit::Read{.view = ViewOfRead(read, ListWords(read)),
                                     .retry = [this] { Act([](const Controller& c) { c.refresh(); }); }}});
  if (!isContent) return;
  const Snapshot& now = *shown_;
  if (now.found == 0 && 0 < now.count) {
    items.push_back({.key = "go-apps-none", .part = kit::Note{Say("go_apps_none_found", InSentence(now.search))}});
  }
  const auto& groups = ValuesOf(now.groups);
  if (groups.empty()) {
    kit::Group all;
    for (const auto& app : window_.rows()) all.rows.push_back(RowOf(*app));
    if (!all.rows.empty()) items.push_back({.key = "go-apps", .part = std::move(all)});
  } else {
    kit::Sections sections{.totalCount = now.count};
    for (const auto& group : groups) {
      kit::SectionRows rows{.key = "go-apps:" + group.id,
                            .title = GroupTitle(group.id),
                            .urgent = group.urgent,
                            .count = group.count};
      for (const auto& app : window_.rows()) {
        if (app->group_id == group.id) rows.rows.push_back(RowOf(*app));
      }
      sections.groups.push_back(std::move(rows));
    }
    items.push_back({.key = "go-apps-groups", .part = std::move(sections)});
  }
  if (!now.list) return;
  const auto older = [this] { Act([](const Controller& c) { c.loadOlder(); }); };
  if (now.list->older == urnet::SidecarListFailed) {
    items.push_back(MessageItem("go-apps-more", Loc("go_apps_failed"), kit::Action{.label = Loc("retry"), .run = older}));
  } else if (now.list->has_older) {
    items.push_back({.key = "go-apps-more",
                     .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"),
                                                       .run = older,
                                                       .busy = now.list->older == urnet::SidecarListLoading}}}});
  }
}

// Its name, where it runs and what it does now.
kit::Row GoAppsGroup::RowOf(const urnet::SidecarGoAppRow& app) {
  std::vector<hstring> devices;
  if (app.on_this_device) devices.push_back(Loc("manage_devices_this_device"));
  for (const std::string& name : ValuesOf(app.device_names)) devices.push_back(NameText(name));
  kit::Row row{.key = kRowKey + app.key,
               .title = NameText(app.name),
               .supporting = FactsLine(
                   {ListedText(devices), app.host.empty() ? hstring{} : PathText(app.host),
                    // the others are on its page
                    app.more_host_count == 0 ? hstring{} : Signed(L'+', hstring{CountIn(app.more_host_count)}),
                    app.building ? Loc("go_app_building") : hstring{}, GoAppSeenWords(app.seen_at_millis),
                    app.agent_name.empty() ? hstring{} : Say("go_app_built_by", InSentence(app.agent_name)),
                    app.has_hole ? Loc("go_app_hole") : hstring{}}),
               .press = [this, key = app.key] { context_.open({kGoAppRoute, key}); }};
  if (app.state_id == urnet::SidecarGoAppStateWaiting) {
    row.end = kit::End::Chip(GoAppStateWords(app.state_id), kit::Tone::Caution);
  } else if (app.idle) {
    row.end = kit::End::Chip(Loc("go_app_still_needed"), kit::Tone::Caution);
  } else {
    row.end = kit::End::Go(GoAppDot(app.state_id, app.seen_at_millis != 0), GoAppStateWords(app.state_id));
  }
  return row;
}

std::string GoAppsGroup::RowKeyOf(const Route& closed) {
  if (closed.screen == kGoAppRoute) return kRowKey + closed.argument;
  return closed.screen == kGoAppsRoute ? kGoAppsRoute : std::string();
}

// ---- New Go app ----

std::optional<kit::Action> GoAppsGroup::NewAction() {
  if (!shown_ || !shown_->can_make) return std::nullopt;
  return kit::Action{.label = Loc("go_app_new"), .run = [this] { OpenNew(); }};
}

void GoAppsGroup::OpenNew() {
  naming_ = true;
  // one that is still being made goes on under its name
  name_ = shown_ && shown_->make ? shown_->make->name : std::string();
  DrawNew();
}

void GoAppsGroup::Make() {
  if (Trimmed(name_).empty() || (shown_ && shown_->make && shown_->make->making)) return;
  Act([name = name_](const Controller& c) { c.makeGoApp(name); });
}

// It opens the Go app once it is made. One that is made after the person closed this only
// joins the list, and an answer that nobody waits for isn't kept for the next time.
void GoAppsGroup::DrawNew() {
  const std::optional<urnet::SidecarGoAppMake> make = shown_ ? shown_->make : std::nullopt;
  const bool making = make && make->making;
  if (make && !making && (!naming_ || !make->key.empty())) {
    Act([](const Controller& c) { c.dismissMake(); });
    if (std::exchange(naming_, false)) {
      sheet_.Close([open = context_.open, key = make->key] { open({kGoAppRoute, key}); });
      return;
    }
  }
  if (!naming_) {
    sheet_.Close();
    return;
  }
  // what went wrong with one name isn't said of the next
  const bool failed = make && !make->error_id.empty() && make->name == Trimmed(name_);
  hstring aboutName;
  if (failed && make->error_id == urnet::SidecarGoAppErrorName) aboutName = Loc("go_app_new_name");
  if (failed && make->error_id == urnet::SidecarGoAppErrorExists) aboutName = Loc("go_app_new_exists");
  SheetParts parts{.title = Loc("go_app_new")};
  parts.items.push_back({.key = "body", .part = kit::Note{Loc("go_app_new_body")}});
  parts.items.push_back({.key = "name",
                         .part = kit::Field{.label = Loc("name_label"),
                                            .text = winrt::to_hstring(name_),
                                            .enabled = !making,
                                            .line = aboutName,
                                            .tone = aboutName.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                            .edited =
                                                [this](std::string name) {
                                                  name_ = std::move(name);
                                                  DrawNew();
                                                },
                                            .entered = [this] { Make(); }}});
  if (failed && aboutName.empty()) AddSaid(parts.foot, "problem", GoAppMakeProblemWords(*make), kit::Tone::Danger);
  parts.action = {.label = Loc("create"), .run = [this] { Make(); }, .enabled = !Trimmed(name_).empty(), .busy = making};
  sheet_.Show(over_, context_, std::move(parts), [this] {
    naming_ = false;
    DrawNew();
  });
}

// ---- the page of its own ----

namespace {

class GoAppsScreen final : public ControllerScreen<GoAppsGroup::Controller, GoAppsGroup::Snapshot> {
 public:
  explicit GoAppsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("go_apps_title")), group_(root(), context, [this] { DrawPage(); }) {}

  void OpenController() {
    group_.SetHolder(&Hold<GoAppsGroup::Controller, GoAppsGroup::Snapshot>(
        group_.Opens(), [this](const GoAppsGroup::Snapshot* snapshot) { Draw(snapshot); }));
  }
  bool FocusRow(const Route& closed) override { return Screen::FocusRow({GoAppsGroup::RowKeyOf(closed), ""}); }

 protected:
  void Draw(const GoAppsGroup::Snapshot* snapshot) override { group_.Draw(snapshot); }

 private:
  void DrawPage() {
    std::vector<kit::Item> items;
    group_.AddAlone(items);
    Show(std::move(items));
    std::vector<kit::Action> menu;
    if (auto make = group_.NewAction()) menu.push_back(std::move(*make));
    page().SetMenu(std::move(menu));
  }

  GoAppsGroup group_;
};

}  // namespace

void AddGoAppsPage(Areas& areas) {
  areas.AddScreen(kGoAppsRoute, [](const ScreenContext& context) {
    auto screen = std::make_shared<GoAppsScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, GoAppsGroup::Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<GoAppsScreen>(std::move(sample)));
  };
  add("goapps.list", SampleGoApps(SampleCount::Few));
  add("goapps.list-medium", SampleGoApps(SampleCount::Some));
  add("goapps.list-long", SampleGoApps(SampleCount::Many));
  add("goapps.list-loading", SampleGoAppsState(urnet::SidecarReadLoading));
  add("goapps.list-failed", SampleGoAppsState(urnet::SidecarReadFailed));
  add("goapps.list-unavailable", SampleGoAppsState(urnet::SidecarReadUnavailable));
}

}  // namespace urnw::sidecar::bot
