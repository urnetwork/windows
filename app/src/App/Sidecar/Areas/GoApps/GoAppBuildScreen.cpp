// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppBuildScreen.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/GoApps/GoAppPage.h"
#include "Sidecar/Areas/GoApps/GoAppRules.h"
#include "Sidecar/Areas/GoApps/GoAppSamples.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"

namespace urnw::sidecar::bot {

namespace {

using Fault = urnet::SidecarGoAppFault;
using Faults = urnet::SidecarGoAppFaults;

// Errors that name no file stand under words of their own.
hstring FileTitle(const std::string& path) { return path.empty() ? Loc("go_app_errors_no_file") : PathText(path); }

class GoAppBuildScreen final : public GoAppPage {
 public:
  explicit GoAppBuildScreen(const ScreenContext& context) : GoAppPage(context, Loc("go_app_build")) {}

  // Back from the editor leads to the error or the file that opened it.
  bool FocusRow(const Route& closed) override {
    return !openedBy_.empty() && Screen::FocusRow({closed.screen == "T44" ? openedBy_ : closed.screen, ""});
  }

 protected:
  void Take(const Snapshot& now) override {
    if (now.faults && now.faults->list) faults_.Apply(*now.faults->list, now.faults->rows);
  }
  void AddParts(std::vector<kit::Item>& items, const Snapshot& now) override {
    AddCannotBuild(items, now);
    AddBuild(items, now);
    AddFaults(items, now);
    AddFile(items, now);
    AddFiles(items, now);
  }

  std::vector<kit::Action> MenuOf(const Snapshot& now) override {
    // built, and only to run: the same source can still be built once more
    if (!now.can_build || now.build_primary_id != urnet::SidecarGoAppDoRun) return {};
    return {BuildAgain()};
  }

  // Cancel while it builds, then the one thing that comes next.
  kit::Action ActOf(const Snapshot& now) override {
    if (Builds(now)) {
      return {.label = Loc("cancel"),
              .run = [this] { Act([](const Controller& c) { c.cancelBuild(); }); },
              .enabled = now.can_cancel_build,
              .busy = Makes(urnet::SidecarGoAppDoCancelBuild),
              .plain = true};
    }
    if (now.build_primary_id == urnet::SidecarGoAppDoRun) return RunAction(now);
    if (now.build_primary_id == urnet::SidecarGoAppDoBuild) return BuildAction(now);
    return {};
  }

 private:
  // A build is out. The compiler that gets ready before one is none.
  static bool Builds(const Snapshot& now) {
    return now.build && !now.build->phase_id.empty() && !now.build->preparing;
  }

  void AddBuild(std::vector<kit::Item>& items, const Snapshot& now) {
    if (!now.build) return;
    const urnet::SidecarGoAppBuild& build = *now.build;
    if (!build.phase_id.empty()) AddPhase(items, now);
    if (Builds(now)) return;
    if (build.phase_id.empty() && build.tools_byte_count != 0) {
      items.push_back({.key = "tools-first",
                       .part = kit::Note{Say("go_app_tools_first", SizeInSentence(build.tools_byte_count))}});
    }
    if (const auto& missing = ValuesOf(build.missing_modules); !missing.empty()) {
      AddSaid(items, "modules-missing", Loc("go_app_modules_missing"), kit::Tone::Danger);
      kit::Group group;
      for (const std::string& module : missing) {
        group.rows.push_back({.key = "module:" + module, .title = PathText(module), .whole = true});
      }
      items.push_back({.key = "modules", .part = std::move(group)});
    } else if (!build.error_text.empty()) {
      AddSaid(items, "build-failed", Loc("go_app_build_failed"), kit::Tone::Danger);
      items.push_back({.key = "build-error", .part = kit::Note{NameText(build.error_text)}});
    }
  }

  // ---- the errors ----

  void AddFaults(std::vector<kit::Item>& items, const Snapshot& now) {
    // while the next build runs, nothing is known to be wrong
    if (!now.faults || now.faults->count == 0 || Builds(now)) return;
    const Faults& faults = *now.faults;
    items.push_back({.key = "errors-title", .part = kit::SectionTitle{GoAppErrorsWords(faults.count)}});
    if (faults.can_search) {
      items.push_back({.key = "errors-search",
                       .part = kit::Search{.name = Loc("go_app_errors_search"),
                                           .query = winrt::to_hstring(faults.search),
                                           .changed = [this, path = faults.path, filtered = faults.filtered](std::string words) {
                                             Act([=](const Controller& c) { c.findFaults(words, path, filtered); });
                                           }}});
      items.push_back({.key = "errors-files", .part = FilesOf(faults)});
    }
    if (faults.found == 0) {
      items.push_back({.key = "errors-none", .part = kit::Note{Say("go_app_errors_none_found", InSentence(faults.search))}});
    }
    AddFaultRows(items, now);
    if (faults.list) AddMore(items, *faults.list);
    if (now.file) items.push_back({.key = "file-kept", .part = kit::Note{Loc("go_app_file_kept")}});
  }

  // The files with errors, one at a time, with how many each has.
  kit::Filters FilesOf(const Faults& faults) {
    kit::Filters files;
    for (const auto& group : ValuesOf(faults.groups)) {
      files.filters.push_back({group.path, FactsLine({FileTitle(group.path), hstring{CountIn(group.count)}}),
                               faults.filtered && group.path == faults.path});
    }
    files.toggled = [this, words = faults.search](const std::string& path, bool on) {
      Act([=](const Controller& c) { c.findFaults(words, on ? path : std::string(), on); });
    };
    return files;
  }

  void AddFaultRows(std::vector<kit::Item>& items, const Snapshot& now) {
    if (faults_.rows().empty()) return;
    if (ValuesOf(now.faults->groups).empty()) {
      kit::Group all;
      for (const auto& fault : faults_.rows()) all.rows.push_back(FaultRow(now, *fault));
      items.push_back({.key = "errors", .part = std::move(all)});
      return;
    }
    kit::Sections files{.totalCount = now.faults->count};
    for (const auto& fault : faults_.rows()) {
      if (files.groups.empty() || files.groups.back().key != "errors:" + fault->path) {
        files.groups.push_back({.key = "errors:" + fault->path,
                                .title = FileTitle(fault->path),
                                .urgent = files.groups.empty(),
                                .count = CountOfFile(*now.faults, fault->path)});
      }
      files.groups.back().rows.push_back(FaultRow(now, *fault));
    }
    items.push_back({.key = "errors", .part = std::move(files)});
  }
  static int64_t CountOfFile(const Faults& faults, const std::string& path) {
    const auto& groups = ValuesOf(faults.groups);
    const auto group = std::ranges::find(groups, path, &urnet::SidecarGoAppFaultGroup::path);
    return group == groups.end() ? 0 : group->count;
  }

  // "main.go:14" and what is wrong there, read as one.
  kit::Row FaultRow(const Snapshot& now, const Fault& fault) {
    const hstring place = PathText(PlaceInFile(fault.path, fault.line));
    kit::Row row{.key = "error:" + fault.key,
                 .title = place.empty() ? NameText(fault.message) : place,
                 .whole = true,
                 .supporting = place.empty() ? hstring{} : NameText(fault.message)};
    if (!fault.address.empty()) {
      row.end = kit::End::Go();
      row.press = [this, key = row.key, address = fault.address, line = fault.line] { OpenFrom(key, address, line); };
    }
    if (!fault.missing_import.empty()) {
      row.end = kit::End::Act({.label = Loc("go_app_add_module"),
                               .run = [this] { AskAddModules(); },
                               .enabled = now.can_build});
    }
    return row;
  }
  void OpenFrom(const std::string& rowKey, const std::string& address, int64_t line) {
    openedBy_ = rowKey;
    OpenFile(address, line);
  }

  void AddMore(std::vector<kit::Item>& items, const urnet::SidecarListWindow& list) {
    const auto more = [this] { Act([](const Controller& c) { c.loadMoreFaults(); }); };
    if (list.older == urnet::SidecarListFailed) {
      items.push_back(MessageItem("errors-more", Loc("go_apps_failed"), kit::Action{.label = Loc("retry"), .run = more}));
    } else if (list.has_older) {
      items.push_back({.key = "errors-more",
                       .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"),
                                                         .run = more,
                                                         .busy = list.older == urnet::SidecarListLoading}}}});
    }
  }

  // The core adds one for each package that is missing, whichever row was pressed, so the
  // question names them all.
  void AskAddModules() {
    const Snapshot* page = now();
    if (!page || !page->build) return;
    std::vector<hstring> names;
    for (const std::string& path : ValuesOf(page->build->missing_imports)) names.push_back(PathText(path));
    if (names.empty()) return;
    Ask({.title = Loc("go_app_add_module"),
         .text = names.size() == 1 ? Say("go_app_add_module_body", InSentence(names[0]))
                                   : Say("go_app_add_modules_body", InSentence(ListedText(names))),
         .action = {.label = Loc("go_app_add_module"),
                    .run = [this] { Act([](const Controller& c) { c.addModules(); }); }}});
  }

  // ---- the file that was built last, and the source ----

  // The file stays when a later build fails.
  void AddFile(std::vector<kit::Item>& items, const Snapshot& now) {
    if (!now.file) return;
    const urnet::SidecarGoAppFile& file = *now.file;
    items.push_back({.key = "file-title", .part = kit::SectionTitle{Loc("go_app_last_build")}});
    items.push_back({.key = "file",
                     .part = kit::Facts{{{Loc("programs_size"), SizeText(file.byte_count)},
                                         {Loc("go_app_go_version"), NameText(file.go_version)},
                                         {Loc("go_app_built_at"), ClockText(file.built_at_millis)}}}});
    if (file.source_moved) items.push_back({.key = "source-moved", .part = kit::Note{Loc("go_app_source_moved")}});
    if (file.has_hole) {
      items.push_back(HoleItem(now));
    } else if (file.is_older_go) {
      items.push_back({.key = "older-go", .part = kit::Note{Loc("go_app_older_go")}});
    }
  }

  void AddFiles(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "files-title", .part = kit::SectionTitle{Loc("bot_thr_files")}});
    if (!now.folder.empty()) items.push_back({.key = "folder", .part = kit::Note{PathText(now.folder)}});
    if (now.no_source) items.push_back(MessageItem("no-source", Loc("go_app_no_source")));
    const auto& sources = ValuesOf(now.sources);
    if (sources.empty()) return;
    kit::Group group;
    for (const auto& source : sources) {
      kit::Row row{.key = "file:" + source.path,
                   .title = PathText(source.path),
                   .titleLines = 2,
                   .end = kit::End::Value(SizeText(source.byte_count))};
      if (!source.address.empty()) {
        row.end = kit::End::Go(row.end.text);
        row.press = [this, key = row.key, address = source.address] { OpenFrom(key, address, 0); };
      }
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "files", .part = std::move(group)});
    const int64_t more = now.source_count - static_cast<int64_t>(sources.size());
    if (0 < more) items.push_back({.key = "more-files", .part = kit::Note{SayCount("go_app_more_files", more, CountIn(more))}});
  }

  ListWindow<Fault> faults_;
  std::string openedBy_;
};

}  // namespace

void AddGoAppBuild(Areas& areas) {
  areas.AddScreen("T73", [](const ScreenContext& context) {
    auto screen = std::make_shared<GoAppBuildScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, urnet::SidecarGoAppSnapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<GoAppBuildScreen>(std::move(sample)));
  };
  add("goapps.source", SampleGoApp());
  add("goapps.source-building", SampleGoAppBuilding());
  add("goapps.source-errors", SampleGoAppErrors(SampleCount::Few));
  add("goapps.source-errors-many", SampleGoAppErrors(SampleCount::Many));
  add("goapps.source-modules", SampleGoAppNoModules());
  add("goapps.source-new", SampleNewGoApp());
  add("goapps.source-first", SampleFirstGoApp());
  add("goapps.source-no-compiler", SampleGoAppNoCompiler());
  add("goapps.source-preparing", SampleGoAppPreparing());
}

}  // namespace urnw::sidecar::bot
