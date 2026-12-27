// Rules for folders: who can change files in which folders of a repository, how its branches
// stand, what was changed against the rules, and what each person can change. What holds, who
// may change it and what is said of it is the sdk's (sidecar_repository_folders_view_controller.go).
//
// Reading isn't what the rules are about, so the page and the sheet both say that everybody
// with access still reads all of it, never behind a tap. The names of people, roles, devices,
// branches and folders are other people's words: text, and nothing else. A folder stands
// there whole, or two of the same beginning would look alike.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Storage/RepositoryFolders.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/FoldersWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarRepositoryFoldersViewController;
using Snapshot = urnet::SidecarRepositoryFoldersSnapshot;
using Who = urnet::SidecarFoldersWho;
using Rule = urnet::SidecarFoldersRule;
using Person = urnet::SidecarFoldersPerson;
using Folder = urnet::SidecarFoldersFolder;
using Browse = urnet::SidecarFoldersBrowse;
using Branch = urnet::SidecarFoldersBranch;
using account::NoteItem;
using account::WordsItem;
using kit::hstring;
using OnFolder = std::function<void(const std::string& path)>;

// how the name of a sheet begins that asks before an act
constexpr const char* kQuestion = "question-";
constexpr wchar_t kGlyphUp[] = L"\uE74A";
constexpr wchar_t kGlyphFolder[] = L"\uE8B7";

// The words of a key that may be none.
hstring WordsOf(const char* key) { return key ? Loc(key) : hstring{}; }

hstring NameOrNone(const std::string& name) { return name.empty() ? Loc("repo_folders_who_unnamed") : NameText(name); }

// Whom a rule is about: the same in a row, a question and a notice.
hstring WhoName(const Who& who) {
  if (const char* key = FoldersWhoKey(who.kind_id)) return Loc(key);
  if (who.kind_id == urnet::SidecarFoldersWhoRole && !who.role_id.empty()) return account::TeamRole(who.role_id);
  if (who.kind_id == urnet::SidecarFoldersWhoDevice && who.own && who.name.empty()) {
    return Loc("manage_devices_this_device");
  }
  return NameOrNone(who.name);
}

hstring FolderName(const std::string& path) {
  return path.empty() ? Loc("repo_folders_folder_top") : bot::PathText(path);
}

// One a line, each whole.
hstring FolderLines(const std::optional<urnet::StringList>& folders) {
  std::vector<hstring> lines;
  for (const std::string& path : ValuesOf(folders)) lines.push_back(bot::PathText(path));
  return bot::RowLines(lines);
}

hstring WritesWords(const std::string& writes, const std::optional<urnet::StringList>& folders) {
  if (writes == urnet::SidecarFoldersWritesAll) return Loc("repo_folders_writes_all");
  if (writes == urnet::SidecarFoldersWritesNone) return Loc("repo_folders_writes_none");
  return FolderLines(folders);
}

std::wstring PersonInSentence(const std::string& name) {
  return InSentence(name.empty() ? Loc("repo_folders_somebody") : NameText(name));
}

hstring DeviceWords(const std::string& name) { return name.empty() ? hstring{} : NameText(name); }

kit::Row WhoRow(std::string key, const Who& who, const hstring& rule = {}) {
  kit::Row row{.key = std::move(key), .title = WhoName(who), .whole = true};
  if (who.own && who.kind_id == urnet::SidecarFoldersWhoPerson) row.pill.text = Loc("team_people_you");
  if (who.own && who.kind_id == urnet::SidecarFoldersWhoDevice && !who.name.empty()) {
    row.pill.text = Loc("manage_devices_this_device");
  }
  hstring count;
  if (who.kind_id == urnet::SidecarFoldersWhoRole) {
    count = SayCount("repo_folders_who_people_count", who.people_count, who.people_count);
  } else if (who.kind_id == urnet::SidecarFoldersWhoTag) {
    count = SayCount("repo_folders_who_device_count", who.device_count, who.device_count);
  }
  row.supporting = bot::RowLines({rule, count, who.can_change_rules ? Loc("repo_folders_who_changes_rules") : hstring{},
                                  who.gone ? Loc("repo_folders_who_gone") : hstring{}});
  if (who.gone) row.supportingTone = kit::Tone::Caution;
  return row;
}

kit::Row PersonRow(const Person& person, bool folders) {
  kit::Row row{.key = "person-" + person.key, .title = NameOrNone(person.name), .whole = true};
  if (person.own) row.pill.text = Loc("team_people_you");
  row.supporting =
      folders ? FolderLines(person.folders)
              : bot::RowLines({WritesWords(person.writes_id, person.folders), WordsOf(FoldersWhyKey(person.why_id)),
                               person.device_differs ? Loc("repo_folders_device_differs") : hstring{}});
  return row;
}

hstring NoticeWords(const urnet::SidecarFoldersNotice& notice) {
  if (const char* error = FoldersErrorKey(notice.error_id)) return Loc(error);
  const char* done = FoldersDoneKey(notice.act_id, 0 < notice.count);
  if (!done) return {};
  if (notice.act_id == urnet::SidecarFoldersActSave || notice.act_id == urnet::SidecarFoldersActRemove) {
    return Say(done, InSentence(WhoName(notice.who.value_or(Who{}))));
  }
  if (notice.act_id != urnet::SidecarFoldersActPutBack) return Loc(done);
  return bot::Paragraphs({0 < notice.count ? SayCount(done, notice.count, notice.count) : Loc(done),
                          0 < notice.left_count
                              ? SayCount("repo_folders_left_put_back", notice.left_count, notice.left_count)
                              : hstring{}});
}

// What a rule does, all of it and in the sdk's order.
void AddNotes(std::vector<kit::Item>& items, const std::optional<urnet::StringList>& notes) {
  for (const std::string& note : ValuesOf(notes)) {
    if (const char* key = FoldersNoteKey(note)) items.push_back(WordsItem("note-" + note, Loc(key)));
  }
}

class RepositoryFoldersScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit RepositoryFoldersScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("repo_folders_title")),
        sheets_([this](const std::string& sheet) { return SheetNow(sheet); },
                [this](const std::string& sheet) { LeaveSheet(sheet); }) {
    const std::vector<std::string> ids = bot::IdsOf(route().argument);
    const std::string key = ids.empty() ? std::string() : ids[0];
    if (1 < ids.size()) name_ = ids[1];
    Open([](const urnet::Sidecar& sidecar,
            const urnet::Api& api) { return sidecar.openRepositoryFoldersViewController(api); },
         [key, name = name_](const Controller& c) { c.openPage(key, name); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_ && !shown_->name.empty()) name_ = shown_->name;
    TakeTyped();
    ShowRules();
    ShowFolder();
    ShowSheets();
  }

 private:
  // ---- the page ----

  void ShowRules() {
    std::vector<kit::Item> items;
    AddActNotice(items);
    if (!name_.empty()) items.push_back(NoteItem("name", NameText(name_)));
    if (shown_) {
      AddNotes(items, shown_->note_ids);
      if (shown_->offers_repository) {
        items.push_back(MessageItem("new-repository", Loc("repo_folders_new_repository"),
                                    kit::Action{.label = Loc("storage_repository_new"),
                                                .run = [this] { context().open({"ST3", kNewRepository}); }}));
      }
    }
    items.push_back(
        ReadItem(shown_ ? &*shown_ : nullptr, {.failed = std::wstring(Loc("storage_repositories_failed"))}));
    if (shown_ && HasContent(*shown_)) {
      const Snapshot& now = *shown_;
      if (const char* state = FoldersStateKey(now.state_id)) {
        // no rule of now is known here: what an older one said would mislead
        items.push_back(MessageItem("state", Loc(state)));
      } else {
        AddOwn(items, now);
        AddRules(items, now);
        AddBranches(items, now);
        AddBreaches(items, now);
        AddPeople(items, now);
      }
      AddChanges(items, now);
    }
    Show(std::move(items));
  }

  void AddActNotice(std::vector<kit::Item>& items) {
    if (!shown_ || !shown_->notice) return;
    const hstring words = NoticeWords(*shown_->notice);
    if (words.empty()) return;
    items.push_back(MessageItem("notice", words, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                               Act([](const Controller& c) { c.dismissNotice(); });
                                                             }}));
  }

  void AddOwn(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.own) {
      if (const char* own = FoldersOwnKey(now.own->writes_id, now.own->why_id))
        items.push_back(WordsItem("own", Loc(own)));
      if (now.own->writes_id == urnet::SidecarFoldersWritesSome) {
        items.push_back({.key = "own-folders", .part = kit::Words{FolderLines(now.own->folders)}});
      }
    }
    const char* roles = FoldersRolesKey(now.role_change_id);
    if (!roles) return;
    std::optional<kit::Action> update;
    if (now.role_change_id == urnet::SidecarFoldersRolesAsk) {
      update = kit::Action{.label = Loc("repo_folders_roles_update"),
                           .run = [this] { Act([](const Controller& c) { c.updateRoles(); }); },
                           .busy = now.is_updating_role};
    }
    items.push_back(MessageItem("roles", Loc(roles), std::move(update)));
  }

  void AddRules(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.state_id == urnet::SidecarFoldersFree) {
      items.push_back(WordsItem("free", Loc("repo_folders_free")));
    } else if (!ValuesOf(now.rules).empty()) {
      items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("rules")}});
      items.push_back({.key = "rules", .part = RulesOf(now.rules)});
    }
    if (now.can_change) {
      items.push_back({.key = "start",
                       .part = kit::Actions{{{.label = Loc("repo_folders_start"),
                                              .run = [this] { Act([](const Controller& c) { c.startRule(); }); },
                                              .enabled = now.can_start}}}});
    }
    if (now.state_id == urnet::SidecarFoldersHeld) {
      const hstring label = Loc("repo_folders_others");
      kit::Row row{.key = "others", .title = label, .whole = true, .enabled = now.can_set_others};
      // the press asks, and the switch turns once it holds
      row.end = now.is_saving_others ? kit::End::Busy(label) : kit::End::Switch(now.others_write, [this](bool on) {
        Act([on](const Controller& c) { c.askOthersWrite(on); });
      });
      items.push_back({.key = "others", .part = kit::Group{{std::move(row)}}});
    }
    if (now.can_lift) {
      items.push_back({.key = "lift",
                       .part = kit::Actions{{{.label = Loc("repo_folders_lift"),
                                              .run = [this] { Act([](const Controller& c) { c.askLift(); }); },
                                              .danger = true}}}});
    }
  }

  kit::Group RulesOf(const std::optional<urnet::SidecarFoldersRuleList>& rules) {
    kit::Group group;
    for (const Rule& rule : ValuesOf(rules)) {
      kit::Row row = WhoRow("rule-" + rule.key, rule.who.value_or(Who{}),
                            rule.everywhere ? Loc("repo_folders_writes_all") : FolderLines(rule.folders));
      if (rule.is_changing) {
        row.end = kit::End::Busy(row.title);
      } else if (rule.can_change) {
        row.press = [this, key = rule.key] { Act([key](const Controller& c) { c.editRule(key); }); };
        row.end =
            kit::End::Menu({{.label = Loc("repo_folders_take_away"),
                             .run = [this, key = rule.key] { Act([key](const Controller& c) { c.askRemove(key); }); },
                             .danger = true}});
      }
      group.rows.push_back(std::move(row));
    }
    return group;
  }

  void AddBranches(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group group;
    for (const Branch& branch : ValuesOf(now.branches)) {
      const bool stopped = branch.state_id == urnet::SidecarFoldersBranchStopped;
      kit::Row row{
          .key = "branch-" + branch.key,
          .title = branch.name.empty() ? Loc("repo_folders_branch_files") : bot::PathText(branch.name),
          .whole = true,
          .supporting = bot::RowLines({BranchWords(branch), stopped ? DeviceWords(branch.device_name) : hstring{},
                                       branch.reset_elsewhere ? Loc("repo_folders_reset_elsewhere") : hstring{}}),
          .supportingTone = stopped ? kit::Tone::Caution : kit::Tone::Neutral};
      if (branch.can_reset || branch.is_resetting) {
        row.end =
            kit::End::Act({.label = Loc("repo_folders_reset"),
                           .run = [this, key = branch.key] { Act([key](const Controller& c) { c.askReset(key); }); },
                           .danger = true,
                           .busy = branch.is_resetting});
      }
      group.rows.push_back(std::move(row));
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "branches-title", .part = kit::SectionTitle{Loc("skills_branches")}});
    items.push_back({.key = "branches", .part = std::move(group)});
  }

  static hstring BranchWords(const Branch& branch) {
    const char* key = FoldersBranchKey(branch.state_id, !branch.path.empty());
    if (!key || branch.state_id != urnet::SidecarFoldersBranchStopped) return WordsOf(key);
    const std::wstring person = PersonInSentence(branch.person_name);
    return branch.path.empty() ? Say(key, person) : Say(key, person, InSentence(bot::PathText(branch.path)));
  }

  void AddBreaches(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.breach_count == 0) return;
    const auto& breaches = ValuesOf(now.breaches);
    const hstring title = Loc("repo_folders_breaches");
    const bool more = static_cast<int64_t>(breaches.size()) < now.breach_count;
    items.push_back({.key = "breaches-title",
                     .part = kit::SectionTitle{more ? FactsLine({title, CountText(now.breach_count)}) : title}});
    items.push_back(NoteItem("breaches-note", Loc("repo_folders_breaches_note")));
    kit::Group group;
    for (const auto& breach : breaches) {
      group.rows.push_back(
          {.key = "breach-" + breach.key,
           .title = Say(FoldersBreachKey(breach.kind_id), PersonInSentence(breach.person_name),
                        InSentence(bot::PathText(breach.path))),
           .whole = true,
           .supporting = FactsLine({DeviceWords(breach.device_name), DateTimeText(breach.at_millis)})});
    }
    if (!group.rows.empty()) items.push_back({.key = "breaches", .part = std::move(group)});
    if (!now.can_put_back && !now.is_putting_back) return;
    // it only restores what the rules say, so it asks nothing
    items.push_back({.key = "put-back",
                     .part = kit::Actions{{{.label = Loc("repo_folders_put_back"),
                                            .run = [this] { Act([](const Controller& c) { c.putBack(); }); },
                                            .busy = now.is_putting_back}}}});
  }

  void AddPeople(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "people-title", .part = kit::SectionTitle{Loc("repo_folders_people")}});
    items.push_back({.key = "look",
                     .part = kit::Group{{{.key = "look",
                                          .title = Loc("repo_folders_folder_look"),
                                          .whole = true,
                                          .glyph = kGlyphFolder,
                                          .end = kit::End::Go(),
                                          .press = [this] { OpenFolder({}); }}}}});
    items.push_back(
        {.key = "people-search",
         .part = kit::Search{.name = Loc("repo_folders_people"),
                             .query = winrt::to_hstring(now.person_query),
                             .changed = [this](std::string query) {
                               Act([query = std::move(query)](const Controller& c) { c.setPersonQuery(query); });
                             }}});
    kit::Group group;
    for (const Person& person : ValuesOf(now.people)) group.rows.push_back(PersonRow(person, false));
    if (!group.rows.empty()) {
      items.push_back({.key = "people", .part = std::move(group)});
    } else if (!now.person_query.empty()) {
      items.push_back(NoteItem("people-none", Say("search_none_found", InSentence(now.person_query))));
    }
    if (now.more_people) items.push_back(MoreItem("people-more", [](const Controller& c) { c.loadMorePeople(); }));
  }

  void AddChanges(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group group;
    for (const auto& change : ValuesOf(now.changes)) {
      group.rows.push_back(
          {.key = "change-" + change.key,
           .title = Say("repo_folders_change", PersonInSentence(change.person_name)),
           .whole = true,
           .supporting = bot::RowLines({FactsLine({DeviceWords(change.device_name), DateTimeText(change.at_millis)}),
                                        change.now ? Loc("repo_folders_change_now") : hstring{},
                                        change.unreadable ? Loc("repo_folders_change_unreadable") : hstring{}}),
           .supportingTone = change.unreadable ? kit::Tone::Caution : kit::Tone::Neutral});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "changes-title", .part = kit::SectionTitle{Loc("repo_folders_changes")}});
    items.push_back({.key = "changes", .part = std::move(group)});
  }

  kit::Item MoreItem(std::string key, std::function<void(const Controller&)> load) {
    return {.key = std::move(key),
            .part = kit::Actions{{{.label = Loc("bot_run_show_more"),
                                   .run = [this, load = std::move(load)] { Act(load); },
                                   .plain = true}}}};
  }

  // ---- one folder ----

  void OpenFolder(const std::string& path) {
    Act([path](const Controller& c) { c.openFolder(path); });
  }

  void ShowFolder() {
    if (!shown_ || !shown_->folder) {
      folder_.reset();
      CloseInner();
      return;
    }
    const Folder& folder = *shown_->folder;
    const bool moves = folder_ && *folder_ != folder.path;
    folder_ = folder.path;
    OpenInner("folder-" + folder.path, FolderName(folder.path),
              [this] { Act([](const Controller& c) { c.closeFolder(); }); });
    // a path cut at its end could be another folder's
    inner().SetTitleWhole(true);
    // the row that led to the page
    Mark("look");
    // from one folder to the next the row that was pressed is gone, and the focus with it
    if (moves) inner().FocusTitle();
    std::vector<kit::Item> items;
    AddActNotice(items);
    const OnFolder opens = [this](const std::string& path) { OpenFolder(path); };
    AddUp(items, folder.path, opens, true);
    if (folder.everybody) {
      items.push_back(WordsItem("everybody", Loc("repo_folders_folder_everybody")));
    } else {
      AddFolderPeople(items, "writers", Loc("repo_folders_folder_writers"), folder.writers, false);
      AddFolderPeople(items, "partly", Loc("repo_folders_folder_partly"), folder.partly, true);
      if (ValuesOf(folder.writers).empty() && ValuesOf(folder.partly).empty()) {
        items.push_back(WordsItem("nobody", Loc("repo_folders_folder_nobody")));
      }
    }
    if (!ValuesOf(folder.rules).empty()) {
      items.push_back({.key = "folder-rules-title", .part = kit::SectionTitle{Loc("repo_folders_folder_rules")}});
      items.push_back({.key = "folder-rules", .part = RulesOf(folder.rules)});
    }
    if (shown_->can_change && !folder.path.empty()) {
      items.push_back(
          {.key = "start-here",
           .part = kit::Actions{
               {{.label = Loc("repo_folders_start"),
                 .run = [this, path = folder.path] { Act([path](const Controller& c) { c.startRuleFor(path); }); },
                 .enabled = shown_->can_start}}}});
    }
    if (folder.browse) AddBrowse(items, *folder.browse, opens, {}, true);
    ShowInner(std::move(items));
  }

  static void AddFolderPeople(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                              const std::optional<urnet::SidecarFoldersPersonList>& people, bool folders) {
    if (ValuesOf(people).empty()) return;
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
    kit::Group group;
    for (const Person& person : ValuesOf(people)) {
      kit::Row row = PersonRow(person, folders);
      // the title says it: they can change files here
      if (!folders) row.supporting = WordsOf(FoldersWhyKey(person.why_id));
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = key, .part = std::move(group)});
  }

  // ---- the folders in one ----

  // The way to the folder that this one is in.
  static void AddUp(std::vector<kit::Item>& items, const std::string& path, const OnFolder& opens, bool enabled) {
    if (path.empty()) return;
    const std::string over = FolderOver(path);
    items.push_back({.key = "up",
                     .part = kit::Group{{{.key = "up",
                                          .title = FolderName(over),
                                          .whole = true,
                                          .glyph = kGlyphUp,
                                          .enabled = enabled,
                                          .press = [opens, over] { opens(over); }}}}});
  }

  // With `adds`, each has a button that takes it into the rule.
  void AddBrowse(std::vector<kit::Item>& items, const Browse& browse, const OnFolder& opens, const OnFolder& adds,
                 bool enabled) {
    urnet::SidecarReadState read;
    read.state = browse.read_id;
    const std::wstring unavailable{Loc("repo_folders_browse_unavailable")};
    items.push_back(PartReadItem("browse-read", std::optional(read),
                                 {.empty = std::wstring(Loc("repo_folders_folder_none")),
                                  .failed = unavailable,
                                  .unavailable = unavailable,
                                  .notAllowed = unavailable,
                                  .locked = unavailable}));
    if (browse.read_id != urnet::SidecarReadContent) return;
    kit::Group group;
    for (const std::string& name : ValuesOf(browse.names)) {
      const std::string path = FolderIn(browse.path, name);
      kit::Row row{.key = "in-" + path,
                   .title = bot::PathText(name),
                   .whole = true,
                   .glyph = kGlyphFolder,
                   .end = kit::End::Go(),
                   .enabled = enabled,
                   .press = [opens, path] { opens(path); }};
      if (adds) {
        row.end = kit::End::Act(
            {.label = Loc("repo_folders_add_folder"), .run = [adds, path] { adds(path); }, .enabled = enabled});
      }
      group.rows.push_back(std::move(row));
    }
    if (group.rows.empty()) {
      items.push_back(NoteItem("browse-none", Loc("repo_folders_folder_none")));
    } else {
      items.push_back({.key = "browse", .part = std::move(group)});
    }
    if (browse.more) items.push_back(NoteItem("browse-more", Loc("repo_folders_browse_more")));
  }

  // ---- the sheet with a rule, and the question before an act ----

  void ShowSheets() {
    std::string wanted;
    if (shown_ && shown_->question && FoldersAskOf(shown_->question->act_id, shown_->others_write).title) {
      wanted = kQuestion + std::to_string(shown_->question->id);
    } else if (shown_ && shown_->sheet) {
      wanted = "sheet-" + std::to_string(shown_->sheet->id);
    }
    sheets_.Show(root(), context(), wanted);
  }

  SheetParts SheetNow(const std::string& sheet) {
    return sheet.starts_with(kQuestion) ? QuestionParts(*shown_->question) : RuleParts(*shown_->sheet);
  }

  void LeaveSheet(const std::string& sheet) {
    if (sheet.starts_with(kQuestion)) {
      Act([](const Controller& c) { c.cancelQuestion(); });
    } else {
      Act([](const Controller& c) { c.closeSheet(); });
    }
  }

  SheetParts QuestionParts(const urnet::SidecarFoldersQuestion& question) {
    const FoldersAskKeys keys = FoldersAskOf(question.act_id, shown_->others_write);
    SheetParts parts{.title = Loc(keys.title)};
    if (question.act_id == urnet::SidecarFoldersActRemove) {
      parts.title = Say(keys.title, InSentence(WhoName(question.who.value_or(Who{}))));
    } else if (question.act_id == urnet::SidecarFoldersActReset) {
      parts.title = Say(keys.title, InSentence(question.branch_name.empty() ? Loc("repo_folders_branch_files")
                                                                            : bot::PathText(question.branch_name)));
    }
    parts.items.push_back(WordsItem("text", Loc(keys.text)));
    parts.action = {.label = Loc(keys.yes),
                    .run = [this, id = question.id] { Act([id](const Controller& c) { c.confirmQuestion(id); }); },
                    .danger = keys.danger,
                    .agrees = true};
    // whether the others may write is part of what a removal means
    parts.asked = AskedBy(question) + (shown_->others_write ? "+" : "-");
    return parts;
  }

  SheetParts RuleParts(const urnet::SidecarFoldersSheet& sheet) {
    const int64_t id = sheet.id;
    const bool sending = sheet.state_id == urnet::SidecarTeamStepSending;
    SheetParts parts{.title = sheet.is_new ? Loc("repo_folders_start") : Loc("repo_folders_edit")};
    AddWho(parts.items, sheet, !sending);
    AddFolders(parts.items, sheet, !sending);
    if (sheet.browse) {
      const OnFolder opens = [this, id](const std::string& path) {
        Act([id, path](const Controller& c) { c.browseTo(id, path); });
      };
      const OnFolder adds = [this, id](const std::string& path) {
        Act([id, path](const Controller& c) { c.addFolder(id, path); });
      };
      parts.items.push_back(NoteItem("browse-path", FolderName(sheet.browse->path)));
      AddUp(parts.items, sheet.browse->path, opens, !sending);
      AddBrowse(parts.items, *sheet.browse, opens, adds, !sending);
    }
    // over the button, in view: what came of Save, before the lines that may scroll in large
    // text, then what the rule does and doesn't do
    if (sheet.state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(parts.foot, "failed", WordsOf(FoldersErrorKey(sheet.error_id)), kit::Tone::Danger);
    }
    AddNotes(parts.foot, sheet.note_ids);
    parts.action = {.label = Loc("save"),
                    .run = [this, id] { Act([id](const Controller& c) { c.saveRule(id); }); },
                    .enabled = sheet.can_save && !sending,
                    .busy = sending};
    parts.canLeave = !sending;
    return parts;
  }

  void AddWho(std::vector<kit::Item>& items, const urnet::SidecarFoldersSheet& sheet, bool enabled) {
    const int64_t id = sheet.id;
    items.push_back({.key = "who-title", .part = kit::SectionTitle{Loc("repo_folders_who")}});
    if (sheet.who) {
      kit::Row row = WhoRow("who", *sheet.who);
      row.enabled = enabled;
      if (sheet.is_new) {
        // back to the choices
        row.end = kit::End::Go();
        row.press = [this, id] { Act([id](const Controller& c) { c.setWho(id, ""); }); };
      }
      items.push_back({.key = "who", .part = kit::Group{{std::move(row)}}});
      return;
    }
    items.push_back(
        {.key = "who-search",
         .part = kit::Search{.name = Loc("repo_folders_who_search"),
                             .query = winrt::to_hstring(sheet.who_query),
                             .changed = [this, id](std::string query) {
                               Act([id, query = std::move(query)](const Controller& c) { c.setWhoQuery(id, query); });
                             }}});
    kit::Group group;
    for (const Who& choice : ValuesOf(sheet.choices)) {
      kit::Row row = WhoRow("choice-" + choice.key, choice);
      row.enabled = enabled;
      row.press = [this, id, key = choice.key] { Act([id, key](const Controller& c) { c.setWho(id, key); }); };
      group.rows.push_back(std::move(row));
    }
    if (!group.rows.empty()) {
      items.push_back({.key = "choices", .part = std::move(group)});
    } else if (!sheet.who_query.empty()) {
      items.push_back(NoteItem("choices-none", Say("search_none_found", InSentence(sheet.who_query))));
    }
    if (sheet.more_choices) {
      items.push_back(MoreItem("choices-more", [id](const Controller& c) { c.loadMoreChoices(id); }));
    }
  }

  void AddFolders(std::vector<kit::Item>& items, const urnet::SidecarFoldersSheet& sheet, bool enabled) {
    const int64_t id = sheet.id;
    items.push_back({.key = "folders-title", .part = kit::SectionTitle{Loc("repo_folders_may_change")}});
    kit::Group group;
    for (const std::string& path : ValuesOf(sheet.folders)) {
      group.rows.push_back(
          {.key = "folder-" + path,
           .title = bot::PathText(path),
           .whole = true,
           .end = kit::End::Act(
               {.label = Loc("remove"),
                .run = [this, id, path] { Act([id, path](const Controller& c) { c.removeFolder(id, path); }); },
                .enabled = enabled})});
    }
    if (!group.rows.empty()) items.push_back({.key = "folders", .part = std::move(group)});
    const hstring wrong = WordsOf(FoldersPathKey(sheet.path_error_id));
    // one that isn't there yet may be written too: the rule holds once it is
    items.push_back({.key = "typed",
                     .part = kit::Field{.label = Loc("approval_field_folder"),
                                        .fill = fill_,
                                        .placeholder = Loc("repo_folders_folder_hint"),
                                        .enabled = enabled,
                                        .line = wrong,
                                        .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .exact = true,
                                        .edited =
                                            [this](std::string path) {
                                              const bool was = typed_.empty();
                                              typed_ = std::move(path);
                                              if (was != typed_.empty()) ShowSheets();
                                            },
                                        .entered = [this, id] { AddTyped(id); }}});
    items.push_back({.key = "add",
                     .part = kit::Actions{{{.label = Loc("repo_folders_add_folder"),
                                            .run = [this, id] { AddTyped(id); },
                                            .enabled = enabled && !typed_.empty()}}}});
  }

  void AddTyped(int64_t id) {
    if (typed_.empty()) return;
    sent_ = typed_;
    Act([id, path = sent_](const Controller& c) { c.addFolder(id, path); });
  }

  // The field is empty again once the rule has what was typed there. The sdk writes the path
  // its own way, and takes one in the place of those in it: that the list is another says it.
  void TakeTyped() {
    const auto* sheet = shown_ && shown_->sheet ? &*shown_->sheet : nullptr;
    if ((sheet ? sheet->id : 0) != sheetId_) {
      sheetId_ = sheet ? sheet->id : 0;
      typed_.clear();
      sent_.clear();
      ++fill_;
    } else if (sheet && !sent_.empty() && (!sheet->path_error_id.empty() || ValuesOf(sheet->folders) != folders_)) {
      // what is wrong stays there, to be put right
      if (sheet->path_error_id.empty() && typed_ == sent_) {
        typed_.clear();
        ++fill_;
      }
      sent_.clear();
    }
    folders_ = sheet ? ValuesOf(sheet->folders) : std::vector<std::string>{};
  }

  std::optional<Snapshot> shown_;
  // the repository's, from the page that opened this one until the sdk says it
  std::string name_;
  // the folder whose page is open
  std::optional<std::string> folder_;
  // the folder that is typed in the sheet, the one sent last, and those that the rule had
  std::string typed_;
  std::string sent_;
  int64_t fill_ = 0;
  int64_t sheetId_ = 0;
  std::vector<std::string> folders_;
  // last, so it closes while what it draws still stands
  bot::OneSheet sheets_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleTime = 1'766'000'000'000;

Who SampleWho(const char* kind, const char* id, const char* name) {
  Who who;
  who.key = id;
  who.kind_id = kind;
  who.name = name;
  return who;
}

Rule SampleRule(Who who, urnet::StringList folders) {
  Rule rule;
  rule.key = who.key;
  rule.who = std::move(who);
  rule.everywhere = folders.empty();
  rule.folders = std::move(folders);
  rule.can_change = true;
  return rule;
}

Person SamplePerson(const char* key, const char* name, const char* writes, const char* why) {
  Person person;
  person.key = key;
  person.name = name;
  person.writes_id = writes;
  person.why_id = why;
  if (person.writes_id == urnet::SidecarFoldersWritesSome) person.folders = urnet::StringList{"design/logos", "docs"};
  return person;
}

Snapshot SampleFree() {
  Snapshot now;
  now.key = "r1";
  now.name = "website";
  now.read = SampleRead("content");
  now.state_id = urnet::SidecarFoldersFree;
  now.can_change = now.can_start = now.offers_repository = true;
  now.note_ids = urnet::StringList{urnet::SidecarFoldersNoteReadsAll};
  now.own = SamplePerson("1", "sam@northwind.example", urnet::SidecarFoldersWritesAll, urnet::SidecarFoldersWhyOthers);
  now.own->own = true;
  now.people = urnet::SidecarFoldersPersonList{
      *now.own,
      SamplePerson("2", "ana@northwind.example", urnet::SidecarFoldersWritesAll, urnet::SidecarFoldersWhyOthers)};
  now.person_count = 2;
  return now;
}

// Each kind of whom a rule is about, and a branch in each state.
Snapshot SampleHeld() {
  Snapshot now = SampleFree();
  now.state_id = urnet::SidecarFoldersHeld;
  now.can_lift = now.can_set_others = true;
  now.role_change_id = urnet::SidecarFoldersRolesAsk;
  now.own->writes_id = urnet::SidecarFoldersWritesSome;
  now.own->why_id = urnet::SidecarFoldersWhyRule;
  now.own->folders = urnet::StringList{"design/logos", "docs"};
  Who own = SampleWho(urnet::SidecarFoldersWhoPerson, "p1", "sam@northwind.example");
  own.own = own.can_change_rules = true;
  Who role = SampleWho(urnet::SidecarFoldersWhoRole, "r1", "Designers");
  role.people_count = 3;
  Who device = SampleWho(urnet::SidecarFoldersWhoDevice, "d1", "office-desktop");
  device.own = true;
  Who tag = SampleWho(urnet::SidecarFoldersWhoTag, "t1", "build");
  tag.device_count = 1;
  Who gone = SampleWho(urnet::SidecarFoldersWhoPerson, "p2", "");
  gone.gone = true;
  now.rules = urnet::SidecarFoldersRuleList{
      SampleRule(own, {"design/logos", "docs"}),
      SampleRule(role,
                 {"design/a-folder-with-a-long-name/and-another-one-in-it-that-goes-on-for-more-than-a-line/icons"}),
      SampleRule(device, {}),
      SampleRule(tag, {"build"}),
      SampleRule(SampleWho(urnet::SidecarFoldersWhoServers, "s", ""), {"logs"}),
      SampleRule(gone, {"docs"})};
  now.rules->at(3).is_changing = true;
  now.people->front() = *now.own;
  now.people->push_back(
      SamplePerson("3", "kim@northwind.example", urnet::SidecarFoldersWritesNone, urnet::SidecarFoldersWhyReads));
  now.people->push_back(SamplePerson("4", "", urnet::SidecarFoldersWritesSome, urnet::SidecarFoldersWhyRole));
  now.people->back().device_differs = true;
  now.person_count = 60;
  now.more_people = true;
  const auto branch = [](const char* name, const char* state) {
    Branch made;
    made.key = made.name = name;
    made.state_id = state;
    return made;
  };
  now.branches = urnet::SidecarFoldersBranchList{
      branch("main", urnet::SidecarFoldersBranchHeld), branch("next", urnet::SidecarFoldersBranchNext),
      branch("logo", urnet::SidecarFoldersBranchStopped), branch("draft", urnet::SidecarFoldersBranchStopped),
      branch("", urnet::SidecarFoldersBranchStopped)};
  auto& stopped = now.branches->at(2);
  stopped.person_name = "ana@northwind.example";
  stopped.device_name = "ana-laptop";
  stopped.path = "src/main.go";
  stopped.can_reset = true;
  now.branches->at(3).reset_elsewhere = true;
  now.breaches = urnet::SidecarFoldersBreachList{};
  for (const char* kind :
       {urnet::SidecarFoldersBreachAdded, urnet::SidecarFoldersBreachChanged, urnet::SidecarFoldersBreachRemoved}) {
    urnet::SidecarFoldersBreach breach;
    breach.key = kind;
    breach.kind_id = kind;
    breach.path = "src/pages/index.html";
    breach.person_name = "ana@northwind.example";
    breach.device_name = "ana-laptop";
    breach.at_millis = kSampleTime;
    now.breaches->push_back(std::move(breach));
  }
  now.breach_count = 12;
  now.can_put_back = true;
  urnet::SidecarFoldersChange change;
  change.key = "3";
  change.at_millis = kSampleTime;
  change.person_name = "sam@northwind.example";
  change.device_name = "office-desktop";
  now.changes = urnet::SidecarFoldersChangeList{change, change};
  now.changes->front().now = true;
  now.changes->back().key = "2";
  now.changes->back().unreadable = true;
  return now;
}

urnet::SidecarFoldersSheet SampleSheet(bool isNew) {
  urnet::SidecarFoldersSheet sheet;
  sheet.id = 1;
  sheet.is_new = isNew;
  sheet.state_id = urnet::SidecarTeamStepEdit;
  sheet.note_ids = urnet::StringList{urnet::SidecarFoldersNoteReadsAll, urnet::SidecarFoldersNoteAgents,
                                     urnet::SidecarFoldersNoteOthersAll};
  Browse browse;
  browse.path = "design";
  browse.read_id = urnet::SidecarReadContent;
  browse.names = urnet::StringList{"icons", "logos", "photos"};
  browse.more = true;
  sheet.browse = std::move(browse);
  return sheet;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<RepositoryFoldersScreen>(sample),
                            .at = {{"ST3"}, {kRepositoryFolders, bot::ArgumentOf({sample.key, sample.name})}}});
  };
  const Snapshot free = SampleFree();
  const Snapshot held = SampleHeld();
  add("folders-free", free);
  add("folders", held);
  Snapshot failed;
  failed.key = free.key;
  failed.name = free.name;
  failed.read = SampleRead("failed", "none", true);
  add("folders-failed", failed);
  // one who may only read here, and looks at the rules
  Snapshot reads = held;
  reads.can_change = reads.can_start = reads.can_lift = reads.can_set_others = reads.can_put_back = false;
  reads.offers_repository = false;
  reads.role_change_id = urnet::SidecarFoldersRolesElsewhere;
  reads.own->writes_id = urnet::SidecarFoldersWritesNone;
  reads.own->why_id = urnet::SidecarFoldersWhyReads;
  for (Rule& rule : *reads.rules) rule.can_change = rule.is_changing = false;
  add("folders-reads", reads);
  Snapshot closed = reads;
  closed.state_id = urnet::SidecarFoldersWaiting;
  add("folders-waiting", closed);
  closed.state_id = urnet::SidecarFoldersUpdate;
  add("folders-update", closed);
  Snapshot none = held;
  none.person_query = "zzz";
  none.people.reset();
  none.person_count = 0;
  none.more_people = false;
  add("folders-no-match", none);

  Snapshot look = held;
  look.folder = Folder{};
  look.folder->path = "design/logos";
  look.folder->writers = urnet::SidecarFoldersPersonList{held.people->front()};
  look.folder->partly = urnet::SidecarFoldersPersonList{held.people->back()};
  look.folder->rules = urnet::SidecarFoldersRuleList{held.rules->at(4)};
  look.folder->browse = SampleSheet(true).browse;
  add("folders-folder", look);
  look.folder = Folder{};
  look.folder->everybody = true;
  look.folder->browse = Browse{};
  look.folder->browse->read_id = urnet::SidecarReadUnavailable;
  add("folders-folder-top", look);

  Snapshot rule = held;
  rule.sheet = SampleSheet(true);
  rule.sheet->choices = urnet::SidecarFoldersWhoList{};
  for (const Rule& one : *held.rules) rule.sheet->choices->push_back(*one.who);
  rule.sheet->more_choices = true;
  add("folders-rule", rule);
  rule.sheet = SampleSheet(false);
  rule.sheet->who = held.rules->at(1).who;
  rule.sheet->folders = urnet::StringList{"design/logos", "docs"};
  rule.sheet->note_ids->push_back(urnet::SidecarFoldersNoteRoleFollows);
  rule.sheet->can_save = true;
  add("folders-rule-edit", rule);
  rule.sheet->path_error_id = urnet::SidecarFoldersPathTwice;
  add("folders-rule-path", rule);
  rule.sheet->path_error_id.clear();
  rule.sheet->state_id = urnet::SidecarTeamStepSending;
  add("folders-rule-sending", rule);
  rule.sheet->state_id = urnet::SidecarTeamStepFailed;
  rule.sheet->error_id = urnet::SidecarFoldersErrorMoved;
  add("folders-rule-failed", rule);

  const auto ask = [&](const char* name, const char* act) {
    Snapshot asked = held;
    asked.question = urnet::SidecarFoldersQuestion{};
    asked.question->id = 1;
    asked.question->act_id = act;
    asked.question->who = held.rules->at(1).who;
    asked.question->branch_name = "logo";
    add(name, asked);
  };
  ask("folders-ask-remove", urnet::SidecarFoldersActRemove);
  ask("folders-ask-lift", urnet::SidecarFoldersActLift);
  ask("folders-ask-others-on", urnet::SidecarFoldersActOthersOn);
  ask("folders-ask-others-off", urnet::SidecarFoldersActOthersOff);
  ask("folders-ask-reset", urnet::SidecarFoldersActReset);

  Snapshot told = held;
  told.notice = urnet::SidecarFoldersNotice{};
  told.notice->act_id = urnet::SidecarFoldersActPutBack;
  told.notice->count = 11;
  told.notice->left_count = 1;
  add("folders-put-back", told);
  told.notice->error_id = urnet::SidecarFoldersErrorUnsure;
  add("folders-unsure", told);
}

}  // namespace

kit::Item RepositoryFoldersItem(const ScreenContext& context, const std::string& key, const std::string& name) {
  return {.key = "folders",
          .part = kit::Group{{{.key = kRepositoryFolders,
                               .title = Loc("repo_folders_title"),
                               .whole = true,
                               .end = kit::End::Go(),
                               .press = [open = context.open, argument = bot::ArgumentOf({key, name})] {
                                 open({kRepositoryFolders, argument});
                               }}}}};
}

void AddRepositoryFolders(Areas& areas) {
  areas.AddScreen(kRepositoryFolders, MakesScreen<RepositoryFoldersScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
