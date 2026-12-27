// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppPage.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

namespace {

constexpr char kReview[] = "review";
constexpr char kPlaces[] = "places";
constexpr char kPublish[] = "publish";
constexpr char kBudget[] = "budget";

const urnet::SidecarGoAppPlace* PickedOf(const urnet::SidecarGoAppPlaces& places) {
  const auto& all = ValuesOf(places.places);
  const auto picked = std::ranges::find(all, true, &urnet::SidecarGoAppPlace::picked);
  return picked == all.end() ? nullptr : &*picked;
}

hstring ChangeWords(const urnet::SidecarGoAppChange& change) {
  const hstring kind = change.kind_id == urnet::SidecarGoAppChangeAdded     ? Loc("programs_diff_added")
                       : change.kind_id == urnet::SidecarGoAppChangeRemoved ? Loc("programs_diff_removed")
                                                                            : Loc("go_app_changed");
  return FactsLine({kind, change.added_count == 0 ? hstring{} : Signed(L'+', hstring{CountIn(change.added_count)}),
                    change.removed_count == 0 ? hstring{} : Signed(L'\x2212', hstring{CountIn(change.removed_count)})});
}

}  // namespace

GoAppPage::GoAppPage(const ScreenContext& context, const hstring& title)
    : ControllerScreen(context, title),
      act_(page()),
      sheet_([this](const std::string& sheet) { return SheetOf(sheet); },
             [this](const std::string& sheet) { LeftSheet(sheet); }) {}

void GoAppPage::OpenController() {
  Open([key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
    return sidecar.openGoAppViewController(api, key);
  });
}

void GoAppPage::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  if (shown_) Take(*shown_);
  EndBudget();
  Redraw();
}

void GoAppPage::Redraw() {
  const hstring none = Loc("go_app_not_found");
  const auto read = shown_ ? shown_->read : std::optional<urnet::SidecarReadState>{};
  std::vector<kit::Item> items{ReadItem(shown_ ? &*shown_ : nullptr, GoAppReadWords(read, none, Loc("go_apps_failed"), none))};
  const Snapshot* page = now();
  if (page) {
    if (!page->name.empty()) SetTitle(NameText(page->name));
    AddSaid(items, "problem", GoAppProblemWords(*page), kit::Tone::Danger);
    AddParts(items, *page);
  }
  Show(std::move(items));
  this->page().SetMenu(page ? MenuOf(*page) : std::vector<kit::Action>{});
  act_.Show(page ? ActOf(*page) : kit::Action{});
  DrawSheet();
}

// ---- what both pages do ----

kit::Action GoAppPage::RunAction(const Snapshot& now) {
  return {.label = Loc("programs_run"),
          .run = [this] { Act([](const Controller& c) { c.run(); }); },
          .enabled = now.can_run,
          .busy = Makes(urnet::SidecarGoAppDoRun)};
}

kit::Action GoAppPage::BuildAction(const Snapshot& now) {
  hstring label = Loc("go_app_build");
  if (now.file) {
    // nothing of the source changed: only its Go is older than this app's
    const bool same = !now.file->source_moved && (now.file->has_hole || now.file->is_older_go);
    label = same ? Loc("go_app_rebuild") : Loc("go_app_build_again");
  }
  return {.label = label,
          .run = [this] { Act([](const Controller& c) { c.build(); }); },
          .enabled = now.can_build,
          .busy = Makes(urnet::SidecarGoAppDoBuild)};
}

kit::Action GoAppPage::BuildAgain() {
  return {.label = Loc("go_app_build_again"), .run = [this] { Act([](const Controller& c) { c.build(); }); }};
}

kit::Item GoAppPage::HoleItem(const Snapshot& now) {
  kit::Attention card{.title = Loc("go_app_hole")};
  // the page says already why nothing can be built here
  if (!now.build || now.build->cannot_build_id.empty()) {
    card.actions.push_back({.label = Loc("go_app_rebuild"),
                            .run = [this] { Act([](const Controller& c) { c.build(); }); },
                            .enabled = now.can_build});
  }
  return {.key = "hole", .part = std::move(card)};
}

void GoAppPage::AddPhase(std::vector<kit::Item>& items, const Snapshot& now) {
  const urnet::SidecarGoAppBuild& build = *now.build;
  items.push_back({.key = "building",
                   .part = kit::ProgressLines{.progress = kit::ProgressOfCount(build.done_count, 0, build.total_count),
                                              .activity = GoAppPhaseWords(build)}});
  if (!build.preparing) return;
  items.push_back({.key = "preparing-stop",
                   .part = kit::Actions{.actions = {{.label = Loc("bot_run_stop"),
                                                     .run = [this] { Act([](const Controller& c) { c.cancelBuild(); }); },
                                                     .enabled = now.can_cancel_build,
                                                     .busy = Makes(urnet::SidecarGoAppDoCancelBuild),
                                                     .plain = true}}}});
}

// A computer needs no engine of a browser, so what is missing here is the compiler.
void GoAppPage::AddCannotBuild(std::vector<kit::Item>& items, const Snapshot& now) {
  if (!now.build || now.build->cannot_build_id.empty()) return;
  items.push_back({.key = "cannot-build", .part = kit::Note{Loc("go_app_cannot_build_tools")}});
}

void GoAppPage::OpenFile(const std::string& address, int64_t line) {
  context().open({"T44", ArgumentOf({"", address, "", 0 < line ? std::to_string(line) : std::string()})});
}

void GoAppPage::OpenPublish(const std::string& questionKey) {
  publishing_ = questionKey;
  DrawSheet();
}

void GoAppPage::OpenBudget() {
  budgeting_ = true;
  budget_ = shown_ ? shown_->day_budget_usd : std::string();
  DrawSheet();
}

void GoAppPage::OpenPlaces(bool open) {
  Act([open](const Controller& c) { c.openPlaces(open); });
}

// It works at once, and asks nothing first.
void GoAppPage::Stop(const std::string& deviceId) {
  Act([deviceId](const Controller& c) { c.stopGoApp(deviceId); });
}

// ---- the sheets ----

const urnet::SidecarGoAppQuestion* GoAppPage::PublishNow() const {
  if (publishing_.empty() || !now()) return nullptr;
  for (const auto& question : ValuesOf(shown_->questions)) {
    // one that waits for its approval is told on the page
    if (question.key == publishing_ && question.kind_id == urnet::SidecarGoAppAskPublish && question.approval_id.empty()) {
      return &question;
    }
  }
  return nullptr;
}

std::string GoAppPage::SheetNow() const {
  if (!now()) return {};
  if (shown_->review) return kReview;
  if (shown_->places) return kPlaces;
  if (PublishNow()) return kPublish;
  return budgeting_ ? kBudget : "";
}

void GoAppPage::DrawSheet() { sheet_.Show(root(), context(), SheetNow()); }

SheetParts GoAppPage::SheetOf(const std::string& sheet) {
  if (sheet == kReview) return ReviewSheet(*shown_->review);
  if (sheet == kPlaces) return PlacesSheet(*shown_->places);
  if (sheet == kPublish) return PublishSheet(*PublishNow());
  return BudgetSheet();
}

void GoAppPage::LeftSheet(const std::string& sheet) {
  if (sheet == kReview) Act([](const Controller& c) { c.cancelRun(); });
  if (sheet == kPlaces) OpenPlaces(false);
  if (sheet == kPublish) publishing_.clear();
  if (sheet == kBudget) {
    budgeting_ = false;
    budgetSentAt_.reset();
  }
  DrawSheet();
}

void GoAppPage::AddProblem(SheetParts& sheet, const char* act) const {
  if (shown_->failed_id == act) AddSaid(sheet.foot, "problem", GoAppProblemWords(*shown_), kit::Tone::Danger);
}

// What the file is able to use at all, and after a rebuild what changed and what of the
// permissions before it may stay.
SheetParts GoAppPage::ReviewSheet(const urnet::SidecarGoAppReview& review) {
  SheetParts sheet{.title = Say("go_app_run_title", InSentence(shown_->name))};
  AddReview(sheet.items, review);
  AddProblem(sheet, urnet::SidecarGoAppDoRun);
  sheet.action = RunAction(*shown_);
  sheet.action.run = [this, digest = review.digest] { Act([digest](const Controller& c) { c.confirmRun(digest); }); };
  sheet.action.enabled = true;
  sheet.action.agrees = true;
  sheet.asked = review.digest;
  sheet.canLeave = !sheet.action.busy;
  return sheet;
}

void GoAppPage::AddReview(std::vector<kit::Item>& items, const urnet::SidecarGoAppReview& review) {
  if (!review.agent_name.empty()) {
    AddSaid(items, "agent", Say("go_app_agent_built", InSentence(review.agent_name)), kit::Tone::Caution);
  }
  items.push_back({.key = "may-title", .part = kit::SectionTitle{Loc("go_app_may")}});
  const auto& areas = ValuesOf(review.areas);
  if (areas.empty()) items.push_back({.key = "may-nothing", .part = kit::Words{Loc("go_app_may_nothing")}});
  for (const auto& area : areas) {
    items.push_back({.key = "may-" + area.id + ":" + area.name, .part = kit::Words{GoAppAreaWords(area)}});
  }
  if (review.needs_budget) items.push_back({.key = "needs-budget", .part = kit::Note{Loc("go_app_needs_budget")}});
  AddChanges(items, ValuesOf(review.changes));
  if (const auto& before = ValuesOf(review.permissions); !before.empty()) {
    items.push_back({.key = "before-title", .part = kit::SectionTitle{Loc("go_app_allowed_before")}});
    items.push_back({.key = "before-note", .part = kit::Note{Loc("go_app_allowed_before_body")}});
    kit::Group group;
    for (const auto& permission : before) {
      group.rows.push_back({.key = "keep:" + permission.key,
                            .title = GoAppPermissionTitle(permission),
                            .supporting = GoAppPermissionFacts(permission),
                            .end = kit::End::Switch(permission.kept,
                                                    [this, key = permission.key](bool on) {
                                                      Act([key, on](const Controller& c) { c.keepPermission(key, on); });
                                                    }),
                            .enabled = idle()});
    }
    items.push_back({.key = "before", .part = std::move(group)});
  }
}

// A file of the source that changed: how much of it, and its lines under it once it is
// opened. The files that follow stand on a card of their own.
void GoAppPage::AddChanges(std::vector<kit::Item>& items, const std::vector<urnet::SidecarGoAppChange>& changes) {
  if (changes.empty()) return;
  items.push_back({.key = "changes-title", .part = kit::SectionTitle{Loc("go_app_changes")}});
  kit::Group group;
  int cards = 0;
  const auto flush = [&] {
    if (!group.rows.empty()) items.push_back({.key = "changes-" + std::to_string(++cards), .part = std::exchange(group, {})});
  };
  for (const auto& change : changes) {
    group.rows.push_back({.key = "change:" + change.path,
                          .title = PathText(change.path),
                          .titleLines = 2,
                          .supporting = ChangeWords(change),
                          .end = kit::End::Go(),
                          .press = [this, path = change.path, open = !change.lines] {
                            Act([path, open](const Controller& c) { c.openChange(path, open); });
                          }});
    if (!change.lines) continue;
    flush();
    items.push_back(DiffItem("lines:" + change.path, *change.lines));
  }
  flush();
}

// Who may open the address and for how long, and what follows from it.
SheetParts GoAppPage::PublishSheet(const urnet::SidecarGoAppQuestion& question) {
  const bool busy = Makes(urnet::SidecarGoAppDoAnswer) && shown_->making_key == question.key;
  SheetParts sheet{.title = Say("go_app_publish_title", InSentence(PathText(question.host)))};
  auto& items = sheet.items;
  if (!question.device_name.empty()) {
    items.push_back({.key = "device", .part = kit::Note{Say("go_app_asks_on", InSentence(question.device_name))}});
  }
  const auto set = [this, key = question.key, digest = question.digest](const std::string& audience, int64_t millis) {
    Act([=](const Controller& c) { c.setPublish(key, digest, audience, millis); });
  };
  kit::Choice who{.name = Loc("go_app_publish_who"), .chosenKey = question.audience_id};
  for (const std::string& id : ValuesOf(question.audience_ids)) who.options.push_back({id, GoAppAudienceWords(id)});
  kit::Choice howLong{.name = Loc("go_app_publish_long"), .chosenKey = std::to_string(question.duration_millis)};
  for (const int64_t millis : ValuesOf(question.durations_millis)) {
    howLong.options.push_back({std::to_string(millis), DurationText(millis / 1000)});
  }
  who.chosen = [set, busy, millis = question.duration_millis](const std::string& id) {
    if (!busy) set(id, millis);
  };
  howLong.chosen = [set, busy, audience = question.audience_id](const std::string& millis) {
    if (!busy) set(audience, std::stoll(millis));
  };
  items.push_back({.key = "who-title", .part = kit::SectionTitle{who.name}});
  items.push_back({.key = "who", .part = std::move(who)});
  items.push_back({.key = "long-title", .part = kit::SectionTitle{howLong.name}});
  items.push_back({.key = "long", .part = std::move(howLong)});
  if (question.ends_with_app) items.push_back({.key = "ends", .part = kit::Note{Loc("go_app_ends_with_app")}});
  if (question.can_run_on) {
    items.push_back({.key = "run-on",
                     .part = kit::Group{{{.key = "run-on",
                                          .title = Loc("go_app_run_on"),
                                          .end = kit::End::Go(),
                                          .press = [this] {
                                            publishing_.clear();
                                            OpenPlaces(true);
                                            DrawSheet();
                                          }}}}});
  }
  if (question.strangers) AddSaid(items, "strangers", Loc("go_app_strangers"), kit::Tone::Caution);
  AddProblem(sheet, urnet::SidecarGoAppDoAnswer);
  const bool canAnswer = question.can_answer && !busy;
  sheet.foot.push_back(
      {.key = "refuse",
       .part = kit::Actions{.actions = {{.label = Loc("go_app_dont_publish"),
                                         .run =
                                             [this, key = question.key, digest = question.digest] {
                                               publishing_.clear();
                                               Act([key, digest](const Controller& c) {
                                                 c.answer(key, digest, urnet::SidecarGoAppAccessDeny);
                                               });
                                               DrawSheet();
                                             },
                                         .enabled = canAnswer,
                                         .plain = true}}}});
  sheet.action = {.label = Loc("go_app_publish"),
                  .run = [this, question] {
                    Act([question](const Controller& c) {
                      c.publish(question.key, question.digest, question.audience_id, question.duration_millis);
                    });
                  },
                  .enabled = question.can_answer,
                  .busy = busy,
                  .agrees = true};
  sheet.asked = AskedBy(question);
  return sheet;
}

// The person's computers that run ur, and their enclaves. One yes covers the run there and
// its addresses.
SheetParts GoAppPage::PlacesSheet(const urnet::SidecarGoAppPlaces& places) {
  const urnet::SidecarGoAppPlace* picked = PickedOf(places);
  const bool starting = !shown_->starting_device_id.empty();
  SheetParts sheet{.title = GoAppRunOnWords(places.runs_here)};
  const std::wstring none{Loc("go_app_run_on_none")};
  const std::wstring failed{Loc("go_app_run_on_failed")};
  sheet.items.push_back(
      PartReadItem("places-read", places.read, {.empty = none, .failed = failed, .unavailable = failed, .notAllowed = failed}));
  AddPlaces(sheet, places, picked);
  if (ValuesOf(places.places).empty()) return sheet;
  // a file that never ran: the yes to the device is the yes to what it may do too
  if (places.review) AddReview(sheet.items, *places.review);
  AddProblem(sheet, urnet::SidecarGoAppDoRunOn);
  const std::string deviceId = picked ? picked->device_id : std::string();
  sheet.action = {.label = picked ? Say("go_app_run_on_start", InSentence(picked->device_name)) : sheet.title,
                  .run = [this, deviceId, digest = places.digest] {
                    Act([deviceId, digest](const Controller& c) { c.runOn(deviceId, digest); });
                  },
                  .enabled = picked && places.can_run_on,
                  .busy = starting,
                  .agrees = true};
  sheet.asked = places.digest + "\n" + deviceId + "\n" + (places.review ? places.review->digest : std::string());
  return sheet;
}

void GoAppPage::AddPlaces(SheetParts& sheet, const urnet::SidecarGoAppPlaces& places,
                          const urnet::SidecarGoAppPlace* picked) {
  const auto& all = ValuesOf(places.places);
  if (all.empty()) return;
  auto& items = sheet.items;
  kit::Group group;
  for (const auto& place : all) {
    kit::Row row{.key = "place:" + place.device_id,
                 .title = NameText(place.device_name),
                 .whole = true,
                 .supporting = FactsLine(
                     {place.place_id == urnet::SidecarGoAppPlaceEnclave ? Loc("programs_place_enclave") : hstring{},
                      place.running ? Loc("go_app_runs_there") : hstring{}}),
                 .enabled = place.can_pick && shown_->starting_device_id.empty()};
    if (!place.online) {
      row.end = kit::End::Status(kit::Dot::Offline, Loc("program_status_offline"));
    } else if (!place.running) {
      row.end = kit::End::Choice(place.picked);
    }
    if (place.can_pick) {
      row.press = [this, id = place.device_id] { Act([id](const Controller& c) { c.pickPlace(id); }); };
    }
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "places", .part = std::move(group)});
  if (const auto& hosts = ValuesOf(places.hosts); !hosts.empty()) {
    items.push_back({.key = "hosts", .part = kit::Note{Say("go_app_run_on_hosts", NamesInSentence(places.hosts))}});
  }
  if (!places.data_here || !picked) return;
  items.push_back({.key = "data", .part = kit::Note{Say("go_app_data_here", InSentence(picked->device_name))}});
  if (!places.can_move_data) return;
  items.push_back({.key = "move",
                   .part = kit::Actions{.actions = {{.label = Loc("storage_move_title"), .run = [this] {
                                                       OpenPlaces(false);
                                                       context().follow(Section::Account, {{"ST3", ""}, {"ST7", ""}});
                                                     }}}}});
}

// What it may spend in a day. An empty field is nothing.
SheetParts GoAppPage::BudgetSheet() {
  const bool busy = Makes(urnet::SidecarGoAppDoBudget);
  const bool bad = shown_->failed_id == urnet::SidecarGoAppDoBudget && shown_->error_id == urnet::SidecarGoAppErrorAmount;
  SheetParts sheet{.title = Loc("overrun_daily")};
  sheet.items.push_back({.key = "body", .part = kit::Note{Say("go_app_budget_body", InSentence(shown_->name))}});
  sheet.items.push_back({.key = "budget-amount",
                         .part = kit::Field{.label = Loc("go_app_budget_field"),
                                            .text = winrt::to_hstring(budget_),
                                            .enabled = !busy,
                                            .line = bad ? Loc("go_app_budget_bad") : hstring{},
                                            .tone = bad ? kit::Tone::Danger : kit::Tone::Neutral,
                                            .edited = [this](std::string text) { budget_ = std::move(text); },
                                            .entered = [this] { SaveBudget(); }}});
  AddProblem(sheet, urnet::SidecarGoAppDoBudget);
  sheet.action = {.label = Loc("save"), .run = [this] { SaveBudget(); }, .enabled = idle(), .busy = busy};
  return sheet;
}

void GoAppPage::SaveBudget() {
  if (!idle() || budgetSentAt_) return;
  // a snapshot can be on its way that is older than this
  budgetSentAt_ = std::numeric_limits<int64_t>::max();
  Query<int64_t>(
      [usd = budget_](const Controller& c) {
        c.setDayBudget(usd);
        const auto since = c.getSnapshot();
        return since ? since->version : 0;
      },
      [this](const int64_t& version) {
        if (!budgetSentAt_) return;
        budgetSentAt_ = version;
        EndBudget();
        DrawSheet();
      });
}

// It closes once the amount is the core's, and stays with the reason where it isn't.
void GoAppPage::EndBudget() {
  if (!budgetSentAt_ || !shown_ || shown_->version < *budgetSentAt_ || Makes(urnet::SidecarGoAppDoBudget)) return;
  budgetSentAt_.reset();
  if (shown_->failed_id != urnet::SidecarGoAppDoBudget) budgeting_ = false;
}

}  // namespace urnw::sidecar::bot
