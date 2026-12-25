// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppSamples.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kHour = 3'600'000;
constexpr int64_t kDay = 24 * kHour;
constexpr char kHost[] = "api.home.ur.network";
constexpr char kFolder[] = "home/notes-api";

int64_t Ago(int64_t millis) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - millis;
}

urnet::SidecarGoAppArea Area(const char* id) {
  urnet::SidecarGoAppArea area;
  area.id = id;
  area.name = id;
  return area;
}

// ---- the list ----

urnet::SidecarGoAppRow App(const std::string& name, const char* state, bool here) {
  urnet::SidecarGoAppRow row;
  row.key = "repo:" + name;
  row.name = name;
  row.state_id = state;
  row.on_this_device = here;
  row.group_id = state == std::string(urnet::SidecarGoAppStateWaiting)   ? urnet::SidecarGoAppGroupNeedsYou
                 : state == std::string(urnet::SidecarGoAppStateRunning) ? urnet::SidecarGoAppGroupRunning
                                                                         : urnet::SidecarGoAppGroupNotRunning;
  return row;
}

urnet::SidecarGoAppsSnapshot ListOf(std::vector<urnet::SidecarGoAppRow> rows, const char* size) {
  urnet::SidecarGoAppsSnapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.count = sample.found = static_cast<int64_t>(rows.size());
  sample.size = size;
  sample.can_make = true;
  if (size != std::string(urnet::SidecarSizeSmall)) {
    urnet::SidecarGoAppGroupList groups;
    for (const char* id : {urnet::SidecarGoAppGroupNeedsYou, urnet::SidecarGoAppGroupRunning, urnet::SidecarGoAppGroupNotRunning}) {
      urnet::SidecarGoAppGroup group;
      group.id = id;
      group.urgent = id == std::string(urnet::SidecarGoAppGroupNeedsYou);
      for (const auto& row : rows) group.count += row.group_id == id ? 1 : 0;
      if (group.count != 0) groups.push_back(std::move(group));
    }
    sample.groups = std::move(groups);
  }
  SampleRows(sample.list, sample.rows, urnet::SidecarGoAppRowList(std::make_move_iterator(rows.begin()),
                                                                  std::make_move_iterator(rows.end())));
  return sample;
}

// ---- one of them ----

urnet::SidecarGoAppRun RunHere(const char* state) {
  urnet::SidecarGoAppRun run;
  run.device_id = "here";
  run.this_device = true;
  run.state_id = state;
  run.since_millis = Ago(3 * kHour);
  run.can_stop = true;
  return run;
}

urnet::SidecarGoAppPermission Permission(const char* id, const char* area, const char* thing, const char* access) {
  urnet::SidecarGoAppPermission permission;
  permission.key = id;
  permission.area = Area(area);
  permission.thing = thing;
  permission.access_id = access;
  return permission;
}

urnet::SidecarGoAppAct Did(const char* id, int64_t hoursAgo, const char* call, const char* thing, const char* outcome) {
  urnet::SidecarGoAppAct act;
  act.key = id;
  act.at_millis = Ago(hoursAgo * kHour);
  act.call = call;
  act.thing = thing;
  act.outcome_id = outcome;
  return act;
}

urnet::SidecarGoAppSource Source(const char* path, int64_t byteCount) {
  urnet::SidecarGoAppSource source;
  source.path = path;
  source.address = std::string(kFolder) + "/" + path;
  source.byte_count = byteCount;
  return source;
}

urnet::SidecarGoAppFault Fault(int number, const std::string& path, int64_t line, const std::string& message) {
  urnet::SidecarGoAppFault fault;
  fault.key = path + ":" + std::to_string(line) + "#" + std::to_string(number);
  fault.path = path;
  fault.address = std::string(kFolder) + "/" + path;
  fault.line = line;
  fault.message = message;
  return fault;
}

}  // namespace

urnet::SidecarGoAppsSnapshot SampleGoApps(SampleCount count) {
  if (count == SampleCount::Few) {
    auto status = App("status-page", urnet::SidecarGoAppStateRunning, true);
    status.device_names = urnet::StringList{"nas"};
    status.host = "status.home.ur.network";
    status.more_host_count = 1;
    auto digest = App("digest", urnet::SidecarGoAppStateFailed, true);
    digest.agent_name = "build-helper";
    auto probe = App("probe", urnet::SidecarGoAppStateFinished, true);
    probe.has_hole = true;
    return ListOf({App("notes-api", urnet::SidecarGoAppStateWaiting, true), std::move(status), std::move(digest), std::move(probe)},
                  urnet::SidecarSizeSmall);
  }
  std::vector<urnet::SidecarGoAppRow> rows;
  const int all = count == SampleCount::Some ? 20 : 140;
  for (int i = 0; i < all; ++i) {
    rows.push_back(App("app-" + std::to_string(i + 1),
                       i == 0      ? urnet::SidecarGoAppStateWaiting
                       : i < all / 3 ? urnet::SidecarGoAppStateRunning
                                     : urnet::SidecarGoAppStateStopped,
                       i % 2 == 0));
    if (i % 2 != 0) rows.back().device_names = urnet::StringList{"nas"};
  }
  auto sample = ListOf(std::move(rows), count == SampleCount::Some ? urnet::SidecarSizeMedium : urnet::SidecarSizeLarge);
  sample.can_search = count == SampleCount::Many;
  return sample;
}

urnet::SidecarGoAppsSnapshot SampleGoAppsState(const char* state) {
  urnet::SidecarGoAppsSnapshot sample;
  sample.read = SampleRead(state, "none", state == std::string(urnet::SidecarReadFailed));
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoApp() {
  urnet::SidecarGoAppSnapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.key = "repo:notes-api";
  sample.name = "notes-api";
  sample.folder = kFolder;
  sample.state_id = urnet::SidecarGoAppStateRunning;
  sample.runs = urnet::SidecarGoAppRunList{RunHere(urnet::SidecarGoAppStateRunning)};
  sample.log_device_id = "here";
  urnet::SidecarGoAppAddress address;
  address.host = kHost;
  address.url = std::string("https://") + kHost;
  address.audience_id = urnet::SidecarBridgeAudienceMembers;
  address.expires_at_millis = Ago(-5 * kDay);
  sample.addresses = urnet::SidecarGoAppAddressList{address};
  sample.primary_id = urnet::SidecarGoAppDoStop;
  sample.build_primary_id = urnet::SidecarGoAppDoRun;
  sample.can_build = sample.can_run = sample.can_stop = sample.can_run_on = true;
  urnet::SidecarGoAppFile file;
  file.byte_count = 6'400'000;
  file.go_version = "go1.27.5";
  file.built_at_millis = Ago(4 * kHour);
  sample.file = file;
  sample.sources = urnet::SidecarGoAppSourceList{Source("go.mod", 48), Source("main.go", 1'900)};
  sample.source_count = 2;
  auto publishes = Permission("p1", urnet::SidecarGoAppAreaTls, kHost, urnet::SidecarGoAppAccessAllow);
  publishes.expires_at_millis = address.expires_at_millis;
  sample.permissions = urnet::SidecarGoAppPermissionList{
      publishes, Permission("p2", urnet::SidecarGoAppAreaEvs, "notes", urnet::SidecarGoAppAccessReadWrite)};
  sample.withdraw_stops = true;
  sample.spends = true;
  sample.day_budget_nano_usd = 2'500'000'000;
  sample.day_budget_usd = "2.50";
  sample.spent_today_nano_usd = 310'000'000;
  sample.acts = urnet::SidecarGoAppActList{
      Did("a3", 1, "ur.WriteFile", "notes/today.md", urnet::SidecarGoAppActDone),
      Did("a2", 2, "ur.ReadFile", "mail/keys.txt", urnet::SidecarGoAppActRefused),
      Did("a1", 26, "mail.send", "sam@example.com", urnet::SidecarGoAppActUncertain)};
  return sample;
}

urnet::SidecarGoAppSnapshot SampleNewGoApp() {
  urnet::SidecarGoAppSnapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.key = "repo:notes-api";
  sample.name = "notes-api";
  sample.folder = kFolder;
  sample.state_id = urnet::SidecarGoAppStateNotBuilt;
  sample.primary_id = sample.build_primary_id = urnet::SidecarGoAppDoBuild;
  sample.can_build = true;
  sample.sources = urnet::SidecarGoAppSourceList{Source("go.mod", 48), Source("main.go", 310)};
  sample.source_count = 2;
  return sample;
}

urnet::SidecarGoAppSnapshot SampleFirstGoApp() {
  auto sample = SampleNewGoApp();
  urnet::SidecarGoAppBuild build;
  build.tools_byte_count = 179'000'000;
  sample.build = std::move(build);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppNoCompiler() {
  auto sample = SampleNewGoApp();
  sample.can_build = false;
  sample.primary_id = sample.build_primary_id = "";
  urnet::SidecarGoAppBuild build;
  build.cannot_build_id = urnet::SidecarGoAppCannotBuildTools;
  sample.build = std::move(build);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppPreparing() {
  auto sample = SampleNewGoApp();
  sample.can_cancel_build = true;
  urnet::SidecarGoAppBuild build;
  build.phase_id = urnet::SidecarGoAppPhasePrepare;
  build.preparing = true;
  build.done_count = 380;
  build.total_count = 1000;
  sample.build = std::move(build);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppAsks() {
  auto sample = SampleGoApp();
  sample.state_id = urnet::SidecarGoAppStateWaiting;
  sample.runs = urnet::SidecarGoAppRunList{RunHere(urnet::SidecarGoAppStateWaiting)};
  sample.primary_id = urnet::SidecarGoAppDoStop;
  sample.addresses.reset();
  sample.permissions.reset();
  sample.acts.reset();
  urnet::SidecarGoAppQuestion folder;
  folder.key = "q1";
  folder.digest = "d1";
  folder.kind_id = urnet::SidecarGoAppAskUse;
  folder.area = Area(urnet::SidecarGoAppAreaEvs);
  folder.thing = "notes";
  folder.access_ids = urnet::StringList{urnet::SidecarGoAppAccessReadWrite, urnet::SidecarGoAppAccessRead,
                                        urnet::SidecarGoAppAccessDeny};
  folder.can_answer = true;
  urnet::SidecarGoAppQuestion publish;
  publish.key = kSamplePublishKey;
  publish.digest = "d2";
  publish.kind_id = urnet::SidecarGoAppAskPublish;
  publish.area = Area(urnet::SidecarGoAppAreaTls);
  publish.host = kHost;
  publish.access_ids = urnet::StringList{urnet::SidecarGoAppAccessAllow, urnet::SidecarGoAppAccessDeny};
  publish.can_answer = true;
  publish.audience_ids = urnet::StringList{urnet::SidecarBridgeAudienceMembers, urnet::SidecarBridgeAudienceDevices,
                                           urnet::SidecarBridgeAudienceAccounts, urnet::SidecarBridgeAudienceInvited,
                                           urnet::SidecarBridgeAudienceLink, urnet::SidecarBridgeAudiencePublic};
  publish.audience_id = urnet::SidecarBridgeAudiencePublic;
  publish.durations_millis = urnet::Int64List{kHour, kDay, 7 * kDay};
  publish.duration_millis = kDay;
  publish.strangers = true;
  publish.ends_with_app = true;
  publish.can_run_on = true;
  sample.questions = urnet::SidecarGoAppQuestionList{folder, publish};
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppElsewhere() {
  auto sample = SampleGoApp();
  auto nas = RunHere(urnet::SidecarGoAppStateRunning);
  nas.device_id = "nas";
  nas.device_name = "nas";
  nas.this_device = false;
  nas.idle = true;
  sample.runs = urnet::SidecarGoAppRunList{RunHere(urnet::SidecarGoAppStateRunning), nas};
  sample.log_device_id = sample.log_device_name = "nas";
  sample.goes_on_without = sample.data_here = true;
  sample.other_names = urnet::StringList{"nas"};
  sample.file->has_hole = true;
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppReview() {
  auto sample = SampleGoApp();
  sample.state_id = urnet::SidecarGoAppStateStopped;
  sample.runs.reset();
  sample.primary_id = urnet::SidecarGoAppDoRun;
  urnet::SidecarGoAppReview review;
  review.digest = "r1";
  review.areas = urnet::SidecarGoAppAreaList{Area(urnet::SidecarGoAppAreaTls), Area(urnet::SidecarGoAppAreaEvs),
                                             Area(urnet::SidecarGoAppAreaModels)};
  review.needs_budget = true;
  review.agent_name = "build-helper";
  review.rebuilt = true;
  urnet::SidecarGoAppChange main;
  main.path = "main.go";
  main.kind_id = urnet::SidecarGoAppChangeChanged;
  main.added_count = main.removed_count = 1;
  urnet::SidecarDiffLineList lines(3);
  lines[0].kind = urnet::SidecarDiffSame;
  lines[0].text = "\tmux := http.NewServeMux()";
  lines[1].kind = urnet::SidecarDiffRemoved;
  lines[1].text = "\tln, err := ur.Listen(\"tcp/8080/api\")";
  lines[2].kind = urnet::SidecarDiffAdded;
  lines[2].text = "\tln, err := ur.ListenTls(\"tls/443/api\")";
  main.lines = std::move(lines);
  urnet::SidecarGoAppChange index;
  index.path = "store/index.go";
  index.kind_id = urnet::SidecarGoAppChangeAdded;
  index.added_count = 40;
  review.changes = urnet::SidecarGoAppChangeList{main, index};
  auto notes = Permission("p2", urnet::SidecarGoAppAreaEvs, "notes", urnet::SidecarGoAppAccessReadWrite);
  notes.kept = true;
  review.permissions = urnet::SidecarGoAppPermissionList{notes};
  sample.review = std::move(review);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppPlaces() {
  auto sample = SampleGoApp();
  const auto place = [](const char* id, const char* kind) {
    urnet::SidecarGoAppPlace made;
    made.device_id = made.device_name = id;
    made.place_id = kind;
    made.online = true;
    return made;
  };
  auto nas = place("nas", urnet::SidecarGoAppPlaceDevice);
  nas.can_pick = nas.picked = true;
  auto laptop = place("laptop", urnet::SidecarGoAppPlaceDevice);
  laptop.online = false;
  auto indexer = place("indexer", urnet::SidecarGoAppPlaceEnclave);
  indexer.running = true;
  urnet::SidecarGoAppPlaces places;
  places.read = SampleRead(urnet::SidecarReadContent);
  places.digest = "l1";
  places.places = urnet::SidecarGoAppPlaceList{nas, laptop, indexer};
  places.hosts = urnet::StringList{kHost};
  places.can_run_on = places.data_here = places.can_move_data = true;
  sample.places = std::move(places);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppState(const char* state) {
  urnet::SidecarGoAppSnapshot sample;
  sample.read = SampleRead(state, "none", state == std::string(urnet::SidecarReadFailed));
  return sample;
}

// ---- its build ----

urnet::SidecarGoAppSnapshot SampleGoAppBuilding() {
  auto sample = SampleNewGoApp();
  sample.can_build = false;
  sample.can_cancel_build = true;
  urnet::SidecarGoAppBuild build;
  build.phase_id = urnet::SidecarGoAppPhaseModules;
  build.done_count = 1;
  build.total_count = 3;
  sample.build = build;
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppErrors(SampleCount count) {
  auto sample = SampleGoApp();
  sample.state_id = urnet::SidecarGoAppStateStopped;
  sample.runs.reset();
  sample.build_primary_id = urnet::SidecarGoAppDoBuild;
  sample.file->source_moved = true;
  urnet::SidecarGoAppBuild build;
  build.faulty = true;
  urnet::SidecarGoAppFaults faults;
  urnet::SidecarGoAppFaultList rows;
  if (count == SampleCount::Few) {
    faults.size = urnet::SidecarSizeSmall;
    rows = {Fault(1, "main.go", 14, "undefined: ur.ListenTSL"),
            Fault(2, "main.go", 22, "no required module provides package mod.example/router"),
            Fault(3, "store/store.go", 7, "\"os\" imported and not used")};
    rows[1].missing_import = "mod.example/router";
    build.missing_imports = urnet::StringList{"mod.example/router"};
  } else {
    faults.size = urnet::SidecarSizeLarge;
    faults.can_search = true;
    urnet::SidecarGoAppFaultGroupList groups;
    for (const char* path : {"main.go", "store/index.go", "store/store.go"}) {
      urnet::SidecarGoAppFaultGroup group;
      group.path = path;
      group.count = path == std::string("main.go") ? 60 : 40;
      for (int i = 1; i <= group.count; ++i) rows.push_back(Fault(i, path, i, "undefined: value" + std::to_string(i)));
      groups.push_back(std::move(group));
    }
    faults.groups = std::move(groups);
  }
  faults.count = faults.found = static_cast<int64_t>(rows.size());
  SampleRows(faults.list, faults.rows, std::move(rows));
  sample.build = std::move(build);
  sample.faults = std::move(faults);
  return sample;
}

urnet::SidecarGoAppSnapshot SampleGoAppNoModules() {
  auto sample = SampleNewGoApp();
  urnet::SidecarGoAppBuild build;
  build.missing_modules = urnet::StringList{"mod.example/router", "mod.example/router/middleware/compression"};
  build.error_text = "The network is unreachable.";
  sample.build = std::move(build);
  return sample;
}

// ---- its log ----

urnet::SidecarGoAppLogSnapshot SampleGoAppLog(int lines) {
  urnet::SidecarGoAppLogSnapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.device_id = "here";
  sample.tail_count = std::min(lines, 12);
  sample.has_more = sample.can_search = 12 < lines;
  urnet::SidecarGoAppLogRowList rows;
  for (int i = 0; i < lines; ++i) {
    urnet::SidecarGoAppLogRow row;
    row.key = "l" + std::to_string(i);
    row.number = i;
    row.stream_id = i == 0 ? urnet::SidecarGoAppLogApp : urnet::SidecarGoAppLogOut;
    row.text = i == 0   ? "It was started here."
               : i == 1 ? "notes-api listening"
                        : "GET /notes/" + std::to_string(i) + " 200 " + std::to_string(2 + i % 9) + "ms";
    rows.push_back(std::move(row));
  }
  SampleRows(sample.list, sample.rows, std::move(rows));
  return sample;
}

urnet::SidecarGoAppLogSnapshot SampleGoAppLogState(const char* state) {
  urnet::SidecarGoAppLogSnapshot sample;
  sample.read = SampleRead(state, "none", state == std::string(urnet::SidecarReadFailed));
  return sample;
}

}  // namespace urnw::sidecar::bot
