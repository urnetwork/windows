// The Team's repositories: what its people show, where the person stands with each, and the
// sheet that asks a teammate for access to one. It is answered among that person's
// approvals, and what this person shows is set on the repository's own page in Storage. One
// that this person can read has a page here, which leads to its rules for folders.
// Nothing here opens by a link, and only a press asks or takes a request back.
//
// Names, descriptions and reasons are other people's words: text, and nothing else.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/RepositoryFolders.h"
#include "Sidecar/Core/RepositoryWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamProjectsViewController;
using Snapshot = urnet::SidecarTeamProjectsSnapshot;
using Project = urnet::SidecarTeamProject;
using Asking = urnet::SidecarTeamProjectAsk;
using kit::hstring;
using pages::Loc;

// Where the person stands with it.
hstring StateWords(const Project& project) {
  if (project.state_id == urnet::SidecarTeamProjectWaiting) {
    return bot::RowLines({Say("repo_access_waiting", InSentence(DateTimeText(project.answer_until_millis))),
                          AnsweredOnText(project.answered_on_name)});
  }
  if (project.state_id == urnet::SidecarTeamProjectAllowed) {
    return FactsLine({SharedAccessText(project.access_id),
                      project.until_millis == 0 ? hstring{} : AccessEndText(project.until_millis)});
  }
  const char* key = TeamRepositoryStateKey(project.state_id, project.closed);
  return key ? Loc(key) : hstring{};
}

class TeamRepositoriesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamRepositoriesScreen(const ScreenContext& context) : ControllerScreen(context, Loc("git_repositories")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openTeamProjectsViewController(api);
    });
  }

  // The page of one of a preview's.
  void OpenOne(const std::string& key) {
    open_ = key;
    ShowOne();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot && Leaves(*snapshot)) return;
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    std::vector<kit::Item> items;
    if (snapshot) {
      AddTeamRepositoryNotice(items, snapshot->notice, [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
    }
    items.push_back(NoteItem("line", Loc("repo_access_line")));
    if (snapshot && ((0 < snapshot->project_count && snapshot->size_id != urnet::SidecarSizeSmall) ||
                     !snapshot->query.empty())) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("repo_access_search"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
    }
    items.push_back(ReadItem(
        snapshot, {.empty = std::wstring(bot::Paragraphs({Loc("repo_access_empty"), Loc("repo_access_empty_line")})),
                   .failed = std::wstring(Loc("storage_repositories_failed"))}));
    if (snapshot) {
      if (!snapshot->query.empty() && snapshot->match_count == 0 && 0 < snapshot->project_count) {
        items.push_back(NoteItem("no-match", Loc("repo_access_no_match")));
      }
      kit::Group projects;
      for (const Project& project : ValuesOf(snapshot->projects)) projects.rows.push_back(RowOf(project));
      if (!projects.rows.empty()) items.push_back({.key = "repositories", .part = std::move(projects)});
      if (snapshot->more_projects) {
        items.push_back({.key = "more",
                         .part = kit::Actions{{{.label = Loc("bot_run_show_more"),
                                                .run = [this] { Act([](const Controller& c) { c.loadMore(); }); },
                                                .plain = true}}}});
      }
    }
    Show(std::move(items));
    ShowOne();
    ShowAsk(snapshot && snapshot->ask ? &*snapshot->ask : nullptr);
  }

 private:
  // Not for this person, or not on this network any more: the page goes, and with it what
  // it had.
  bool Leaves(const Snapshot& snapshot) {
    if (!snapshot.read || (snapshot.read->state != urnet::SidecarReadUnavailable &&
                           snapshot.read->state != urnet::SidecarReadNotAllowed)) {
      return false;
    }
    if (!canGoBack()) return false;
    ask_.Close();
    if (!std::exchange(left_, true)) context().back();
    return true;
  }

  const Project* OneNow() const {
    if (!shown_ || open_.empty()) return nullptr;
    for (const Project& project : ValuesOf(shown_->projects)) {
      if (project.key == open_ && project.can_open_folders) return &project;
    }
    return nullptr;
  }

  // The page of the one that is open, which goes with it: from the list, by a search, or with
  // the right to read it.
  void ShowOne() {
    const Project* one = OneNow();
    if (!one) {
      open_.clear();
      CloseInner();
      return;
    }
    OpenInner("repository-" + one->key, NameText(one->name), [this] { OpenOne({}); });
    std::vector<kit::Item> items;
    if (!one->description.empty()) items.push_back(WordsItem("description", NameText(one->description)));
    const hstring about = bot::RowLines(
        {one->person_name.empty() ? hstring{} : PersonName(one->person_name), StateWords(*one)});
    if (!about.empty()) items.push_back(NoteItem("about", about));
    items.push_back(storage::RepositoryFoldersItem(context(), one->key, one->name));
    ShowInner(std::move(items));
  }

  kit::Row RowOf(const Project& project) {
    kit::Row row{.key = "repository-" + project.key,
                 .title = StartOf(project.name),
                 .supporting = bot::RowLines({StartOf(project.description),
                                              project.person_name.empty() ? hstring{} : PersonName(project.person_name),
                                              StateWords(project)})};
    if (project.can_take_back || project.is_taking_back) {
      row.end = kit::End::Act({.label = Loc("approvals_lasting_take_back"),
                               .run = [this, key = project.key] { Act([key](const Controller& c) { c.takeBack(key); }); },
                               .enabled = project.can_take_back,
                               .busy = project.is_taking_back});
    } else if (project.can_ask) {
      row.end = kit::End::Act({.label = Loc("repo_access_ask"), .run = [this, key = project.key] {
                                 Act([key](const Controller& c) { c.startAsk(key); });
                               }});
    }
    if (project.can_open_folders) {
      row.press = [this, key = project.key] { OpenOne(key); };
      if (row.end.kind == kit::End::Kind::None) row.end = kit::End::Go();
    }
    return row;
  }

  // ---- the sheet that asks ----

  void ShowAsk(const Asking* ask) {
    if (!ask || !ask->project) {
      ask_.Close();
      return;
    }
    const int64_t id = ask->id;
    const bool sending = ask->state_id == urnet::SidecarTeamStepSending;
    SheetParts parts{.title = Say("repo_access_ask_title", InSentence(StartOf(ask->project->name)))};
    if (const hstring where = AnsweredOnText(ask->project->answered_on_name); !where.empty()) {
      parts.items.push_back(WordsItem("where", where));
    }
    parts.items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    AddAccesses(parts.items, *ask, sending);
    parts.items.push_back({.key = "hours-title", .part = kit::SectionTitle{Loc("repo_access_how_long")}});
    kit::Group hours;
    for (const int64_t choice : ValuesOf(ask->hour_choices)) {
      hours.rows.push_back({.key = "hours-" + std::to_string(choice),
                            .title = AccessHoursText(choice),
                            .whole = true,
                            .end = kit::End::Choice(choice == ask->hours),
                            .enabled = !sending,
                            .press = [this, id, choice] {
                              Act([id, choice](const Controller& c) { c.setAskHours(id, choice); });
                            }});
    }
    if (!hours.rows.empty()) parts.items.push_back({.key = "hours", .part = std::move(hours)});
    parts.items.push_back(NoteItem("shorter", Loc("repo_access_shorter")));
    parts.items.push_back(
        {.key = "reason",
         .part = kit::Field{.label = Loc("repo_access_reason"),
                            .text = winrt::to_hstring(ask->reason),
                            .fill = id,
                            .lines = 3,
                            .enabled = !sending,
                            .line = ask->reason_too_long ? Loc("repo_access_reason_long") : hstring{},
                            .tone = ask->reason_too_long ? kit::Tone::Danger : kit::Tone::Neutral,
                            .edited = [this, id](std::string reason) {
                              Act([id, reason = std::move(reason)](const Controller& c) { c.setAskReason(id, reason); });
                            }}});
    // over the button, in view: what a yes takes from this person
    if (ask->replaces) {
      AddSaid(parts.foot, "replaces",
              ask->replaces_until_millis == 0
                  ? Loc("repo_access_replaces_yours_open")
                  : Say("repo_access_replaces_yours", InSentence(DateTimeText(ask->replaces_until_millis))),
              kit::Tone::Caution);
    }
    if (ask->state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(parts.foot, "failed", TeamRepositoryError(ask->error_id, ask->project->answered_on_name),
              kit::Tone::Danger);
    }
    parts.action = {.label = Loc("send"),
                    .run = [this, id] { Act([id](const Controller& c) { c.sendAsk(id); }); },
                    .enabled = ask->can_send && !sending,
                    .busy = sending};
    parts.canLeave = !sending;
    ask_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeAsk(); }); });
  }

  void AddAccesses(std::vector<kit::Item>& items, const Asking& ask, bool sending) {
    const auto& accesses = ValuesOf(ask.access_ids);
    // one that stands alone is no choice
    if (accesses.size() < 2) {
      items.push_back(WordsItem("access", SharedAccessText(ask.access_id)));
      return;
    }
    kit::Group group;
    for (const std::string& access : accesses) {
      const hstring words = SharedAccessText(access);
      // one that this app has no words for isn't offered
      if (words.empty()) continue;
      group.rows.push_back({.key = "access-" + access,
                            .title = words,
                            .whole = true,
                            .end = kit::End::Choice(access == ask.access_id),
                            .enabled = !sending,
                            .press = [this, id = ask.id, access] {
                              Act([id, access](const Controller& c) { c.setAskAccess(id, access); });
                            }});
    }
    if (!group.rows.empty()) items.push_back({.key = "access", .part = std::move(group)});
  }

  std::optional<Snapshot> shown_;
  // the repository whose page is open
  std::string open_;
  bool left_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot ask_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleUntil = 1'798'300'000'000;

Project SampleProject(const std::string& name, const char* state) {
  Project project;
  project.key = "019b5a10-" + name;
  project.name = name;
  project.description = "What we ship, and how it is built";
  project.member_id = "sam";
  project.person_name = "sam@northwind.example";
  project.answered_on_name = "office-desktop";
  project.state_id = state;
  return project;
}

// One of each state, and then as many as asked for.
Snapshot SampleProjects(size_t count) {
  Snapshot snapshot;
  snapshot.read = SampleRead(count == 0 ? "empty" : "content");
  urnet::SidecarTeamProjectList all;
  for (const char* state :
       {urnet::SidecarTeamProjectNone, urnet::SidecarTeamProjectWaiting, urnet::SidecarTeamProjectApproved,
        urnet::SidecarTeamProjectAllowed, urnet::SidecarTeamProjectDenied, urnet::SidecarTeamProjectExpired,
        urnet::SidecarTeamProjectEnded, urnet::SidecarTeamProjectOwn}) {
    all.push_back(SampleProject(std::string("site-") + state, state));
  }
  for (const size_t asks : {0, 3, 4, 5, 6}) all[asks].can_ask = true;
  all[1].can_take_back = true;
  all[1].answer_until_millis = all[3].until_millis = kSampleUntil;
  all[3].access_id = urnet::SidecarAccessReader;
  // those that this person can read
  all[3].can_open_folders = all[7].can_open_folders = true;
  Project closed = SampleProject("a-repository-with-a-very-long-name-of-its-own-that-goes-on-for-more-than-a-line",
                                 urnet::SidecarTeamProjectNone);
  closed.closed = true;
  closed.person_name.clear();
  closed.description.clear();
  all.push_back(std::move(closed));
  while (all.size() < count) {
    all.push_back(SampleProject("site-" + std::to_string(all.size()), urnet::SidecarTeamProjectNone));
    all.back().can_ask = true;
  }
  if (count < 2) all.resize(count);
  snapshot.project_count = snapshot.match_count = static_cast<int64_t>(all.size());
  snapshot.size_id = all.size() < 12 ? urnet::SidecarSizeSmall : urnet::SidecarSizeMedium;
  snapshot.more_projects = 50 < all.size();
  if (snapshot.more_projects) all.resize(50);
  snapshot.projects = std::move(all);
  return snapshot;
}

Asking SampleAsk(const Project& project) {
  Asking ask;
  ask.id = 1;
  ask.project = project;
  ask.state_id = urnet::SidecarTeamStepEdit;
  ask.access_ids = urnet::StringList{urnet::SidecarAccessReader, urnet::SidecarAccessWriter};
  ask.access_id = urnet::SidecarAccessReader;
  ask.hour_choices = urnet::Int64List{1, 24, 168, 720};
  ask.hours = 24;
  ask.can_send = true;
  return ask;
}

}  // namespace

void AddTeamRepositories(Areas& areas) {
  areas.AddScreen(kTeamRepositories, MakesScreen<TeamRepositoriesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamRepositoriesScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamRepositories, ""}}});
  };
  add("team-repositories-none", SampleProjects(0));
  add("team-repositories-one", SampleProjects(1));
  const Snapshot all = SampleProjects(9);
  add("team-repositories", all);
  areas.AddPreview("team-repository", {.section = Section::Account,
                                       .detail =
                                           [all](const ScreenContext& context) {
                                             auto screen = std::make_shared<TeamRepositoriesScreen>(context);
                                             screen->ShowSample(all);
                                             screen->OpenOne(all.projects->at(3).key);
                                             return screen;
                                           },
                                       .at = {{kTeam, ""}, {kTeamRepositories, ""}}});
  Snapshot many = SampleProjects(100);
  add("team-repositories-many", many);
  many.query = "zzz";
  many.match_count = 0;
  many.more_projects = false;
  many.projects.reset();
  add("team-repositories-no-match", many);
  Snapshot offline = all;
  offline.read = SampleRead("content", "offline", true);
  add("team-repositories-offline", offline);
  Snapshot told = all;
  told.notice = urnet::SidecarTeamProjectNotice{};
  told.notice->act_id = urnet::SidecarTeamProjectActAsk;
  told.notice->answered_on_name = "office-desktop";
  add("team-repositories-asked", told);
  told.notice->error_id = urnet::SidecarTeamProjectErrorUnsure;
  add("team-repositories-unsure", told);
  Snapshot ask = all;
  ask.ask = SampleAsk(all.projects->front());
  add("team-repository-ask", ask);
  ask.ask->access_ids->resize(1);
  add("team-repository-ask-read", ask);
  ask.ask = SampleAsk(all.projects->at(3));
  ask.ask->replaces = true;
  ask.ask->replaces_until_millis = kSampleUntil;
  add("team-repository-ask-replaces", ask);
  ask.ask = SampleAsk(all.projects->front());
  ask.ask->reason = "I fix the build there, and need to see how the pictures are made.";
  ask.ask->reason_too_long = true;
  ask.ask->can_send = false;
  add("team-repository-ask-long", ask);
  ask.ask->reason_too_long = false;
  ask.ask->can_send = true;
  ask.ask->state_id = urnet::SidecarTeamStepFailed;
  ask.ask->error_id = urnet::SidecarTeamProjectErrorLimit;
  add("team-repository-ask-failed", ask);
}

}  // namespace urnw::sidecar::account
