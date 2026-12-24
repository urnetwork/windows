// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/SkillImportScreen.h"

#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Areas/Programs/SkillParts.h"
#include "Sidecar/Areas/Programs/SkillSamples.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarSkillImportViewController;
using Snapshot = urnet::SidecarSkillImportSnapshot;
using Import = urnet::SidecarSkillImport;
using Terms = urnet::SidecarSkillTerms;

// the sheets; an act's is named by the act
constexpr char kLog[] = "log";
constexpr char kFile[] = "file";
// of a commit's id, what tells one from another in a list
constexpr size_t kShortCommit = 12;

hstring ExactText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Exact); }

hstring ActWords(const std::string& act) {
  if (act == urnet::SidecarSkillActStop) return Loc("bot_run_stop");
  if (act == urnet::SidecarSkillActRetry) return Loc("retry");
  if (act == urnet::SidecarSkillActPull) return Loc("skills_pull");
  if (act == urnet::SidecarSkillActRaise) return Loc("skills_raise");
  if (act == urnet::SidecarSkillActKeep) return Loc("skills_keep");
  if (act == urnet::SidecarSkillActUpdate) return Loc("update");
  return Loc("remove");
}
// What a stop, a retry or a removal does. "" for an act whose terms say it.
hstring ActLine(const std::string& act) {
  if (act == urnet::SidecarSkillActStop) return Loc("skills_snapshot");
  if (act == urnet::SidecarSkillActRetry) return Loc("skills_retry");
  if (act == urnet::SidecarSkillActRemove) return Loc("skills_remove");
  return {};
}

// Why a skill was taken out of the release, what to do about it, and when.
hstring WarningWords(const urnet::SidecarSkillWarning& warning) {
  return Paragraphs({NameText(warning.reason), NameText(warning.advice),
                     FactsLine({DateWords(warning.date), winrt::to_hstring(warning.commit)})});
}

// A price comes as a number of nano-dollars, all else as its own text.
hstring ChangeText(const std::string& key, const std::string& value) {
  if (key == urnet::SidecarSkillChangePrice) {
    int64_t nanoUsd = 0;
    const char* const end = value.data() + value.size();
    if (const auto read = std::from_chars(value.data(), end, nanoUsd); read.ec == std::errc{} && read.ptr == end) {
      return PerHourText(nanoUsd);
    }
  }
  return NameText(value);
}

class ImportScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ImportScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)
      : ControllerScreen(context, Loc("skills_import")),
        link_(std::move(link)),
        sheet_([this](const std::string& sheet) { return SheetOf(sheet); }, [this](const std::string& sheet) { Left(sheet); }) {}

  void OpenController() {
    Open([name = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openSkillImportViewController(api, name);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_ && shown_->is_removed) {
      if (!std::exchange(left_, true)) context().back();
      return;
    }
    if (shown_ && !shown_->talk_agent_id.empty()) {
      const std::string agent = shown_->talk_agent_id;
      Act([](const Controller& c) { c.closeTalk(); });
      GoToSession(context(), *link_, agent);
      return;
    }
    const std::wstring failed{Loc("load_failed")};
    std::vector<kit::Item> items{ReadItem(
        snapshot,
        {.empty = failed, .failed = failed, .unavailable = {}, .notAllowed = std::wstring{Loc("models_not_allowed")}})};
    if (const Import* import = ImportNow()) {
      SetTitle(NameText(import->name));
      page().SetMenu(MenuOf(*import));
      page().SetFoot(FootOf(*import));
      AddImport(items, *import);
    } else {
      page().SetMenu({});
      page().SetFoot({});
    }
    Show(std::move(items));
    ShowUpdate();
    DrawSheet();
  }

 private:
  const Import* ImportNow() const { return shown_ && shown_->import ? &*shown_->import : nullptr; }
  urnet::SidecarReview ReviewNow() const { return shown_->review.value_or(urnet::SidecarReview{}); }
  // Every act but a raise is reviewed at once: this only opens it.
  std::function<void()> Asks(const char* act, const std::string& key = {}) {
    return [this, act, key] { Act([=](const Controller& c) { c.ask(act, key); }); };
  }
  void CloseAct() {
    Act([](const Controller& c) { c.closeAct(); });
  }

  // ---- the import ----

  std::vector<kit::Action> MenuOf(const Import& import) {
    std::vector<kit::Action> menu{{.label = Loc("update"), .run = Asks(urnet::SidecarSkillActUpdate)},
                                  {.label = Loc("change"), .run = [this, name = import.name] {
                                     context().open({"T56", ArgumentOf({"copy", name})});
                                   }}};
    if (import.can_stop) menu.push_back({.label = Loc("bot_run_stop"), .run = Asks(urnet::SidecarSkillActStop)});
    menu.push_back({.label = Loc("remove"), .run = Asks(urnet::SidecarSkillActRemove), .danger = true});
    return menu;
  }
  std::vector<kit::Action> FootOf(const Import& import) {
    if (import.can_talk) {
      return {{.label = Loc("skills_talk"), .run = [this] { Act([](const Controller& c) { c.talk(); }); }, .busy = shown_->talking}};
    }
    if (import.can_retry) return {{.label = Loc("retry"), .run = Asks(urnet::SidecarSkillActRetry)}};
    return {};
  }
  void AddImport(std::vector<kit::Item>& items, const Import& import) {
    if (import.warning) {
      items.push_back({.key = "warning",
                       .part = kit::Attention{.title = Loc("skills_withdrawn"),
                                              .text = WarningWords(*import.warning),
                                              .actions = {{.label = Loc("update"), .run = Asks(urnet::SidecarSkillActUpdate)},
                                                          {.label = Loc("skills_keep"), .run = Asks(urnet::SidecarSkillActKeep)},
                                                          {.label = Loc("remove"),
                                                           .run = Asks(urnet::SidecarSkillActRemove),
                                                           .danger = true}}}});
    }
    if (shown_->talk_failed) AddSaid(items, "talk-failed", Loc("connected_apps_unconfirmed"), kit::Tone::Danger);
    kit::Group state{{{.key = "phase",
                       .title = PhaseWords(import.phase),
                       .whole = true,
                       .supporting = FactsLine({NameText(import.setup_step),
                                                import.has_update ? Loc("skills_update_available") : hstring{}})}}};
    if (!import.log.empty()) {
      state.rows.push_back({.key = kLog, .title = Loc("skills_log"), .end = kit::End::Go(), .press = [this] {
                              log_ = true;
                              DrawSheet();
                            }});
    }
    items.push_back({.key = "state", .part = std::move(state)});
    AddMonth(items, import);
    AddSkillFacts(items, "commands", Loc("skills_commands"), import.commands);
    AddBranches(items, import);
    if (import.values) {
      items.push_back({.key = "source-title", .part = kit::SectionTitle{Loc("programs_how")}});
      items.push_back({.key = "source",
                       .part = kit::Group{{SourceRow(*import.values),
                                           {.key = "model",
                                            .title = Loc("bot_run_models_title"),
                                            .supporting = NameText(import.values->harness),
                                            .end = kit::End::Value(NameText(import.values->model))},
                                           SitesRow(*import.values)}}});
      AddLicences(items, import.values->licences);
    }
    AddUsage(items, import);
    AddReach(items, shown_->reach);
  }
  // What it spent of this month's limit, and what an hour costs. A limit that is reached
  // can be raised here.
  void AddMonth(std::vector<kit::Item>& items, const Import& import) {
    const hstring spent = ExactText(import.spent_nano_usd);
    kit::Group group{
        {{.key = "spent",
          .title = Loc("skills_spent"),
          .end = kit::End::Value(import.limit_nano_usd == 0 ? spent
                                                            : Say("program_status_progress_count", InSentence(spent),
                                                                  InSentence(ExactText(import.limit_nano_usd))))}}};
    if (import.can_raise) {
      group.rows.push_back({.key = "raise",
                            .title = Loc("skills_raise"),
                            .end = kit::End::Go(),
                            .press = Asks(urnet::SidecarSkillActRaise)});
    }
    if (import.price_per_hour_nano_usd != 0) {
      group.rows.push_back({.key = "price",
                            .title = PerHourText(import.price_per_hour_nano_usd),
                            .whole = true,
                            .supporting = Loc("skills_hour")});
    }
    items.push_back({.key = "month-title", .part = kit::SectionTitle{Loc("programs_budget")}});
    items.push_back({.key = "month", .part = std::move(group)});
  }
  void AddBranches(std::vector<kit::Item>& items, const Import& import) {
    kit::Group group;
    for (const auto& branch : ValuesOf(import.branches)) {
      kit::Row row{.key = "branch:" + branch.key, .title = PathText(branch.branch), .code = true, .whole = true};
      if (branch.pull) {
        row.supporting = FactsLine({PathText(branch.pull->repository), NameText(branch.pull->title)});
        row.end = kit::End::Act({.label = Loc("skills_pull"), .run = Asks(urnet::SidecarSkillActPull, branch.key)});
      }
      group.rows.push_back(std::move(row));
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "branches-title", .part = kit::SectionTitle{Loc("skills_branches")}});
    items.push_back({.key = "branches", .part = std::move(group)});
  }
  static void AddUsage(std::vector<kit::Item>& items, const Import& import) {
    kit::Group group;
    for (const auto& use : ValuesOf(import.usage)) {
      group.rows.push_back({.key = "use-" + std::to_string(group.rows.size()),
                            .title = PathText(use.host),
                            .whole = true,
                            .end = kit::End::Value(use.denied ? Loc("skills_held_back") : SizeText(use.byte_count))});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "sent-title", .part = kit::SectionTitle{Loc("skills_sent")}});
    items.push_back({.key = "sent", .part = std::move(group)});
  }

  // ---- its update ----

  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.confirm(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.accept(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  // The one button of an act: its review's, or Done once it was made.
  kit::Action ActButton() {
    if (shown_->result) return {.label = Loc("done"), .run = [this] { CloseAct(); }};
    kit::Action act =
        ReviewButton(shown_->review, ActWords(shown_->act), Acts(), shown_->act == urnet::SidecarSkillActRemove);
    // another wrote the update and the pull request, and why the version was withdrawn
    act.agrees = IsReviewed(shown_->review) &&
                 (shown_->act == urnet::SidecarSkillActUpdate || shown_->act == urnet::SidecarSkillActPull ||
                  shown_->act == urnet::SidecarSkillActKeep);
    return act;
  }
  void ShowUpdate() {
    if (!ImportNow() || shown_->act != urnet::SidecarSkillActUpdate) {
      CloseInner();
      return;
    }
    OpenInner("update", Loc("update"), [this] { CloseAct(); }, update_.root());
    std::vector<kit::Item> items;
    const urnet::SidecarReview review = ReviewNow();
    if (shown_->result) {
      items.push_back(MessageItem("updated", shown_->result->is_pending ? Loc("bot_run_approval_elsewhere") : Loc("skills_updated")));
    } else if (shown_->terms && shown_->terms->update) {
      AddReviewPending(items, review);
      AddUpdate(items, *shown_->terms->update, review);
    } else if (review.problem.empty()) {
      items.push_back(ReviewOutline());
    }
    const bool asks = !shown_->result && shown_->terms && shown_->terms->update;
    update_.Show(std::move(items), shown_->result ? hstring{} : ReviewProblemWords(review.problem),
                 asks ? AskedOf(shown_->terms->update->after) : std::string());
    ShowUpdateFoot();
  }
  void ShowUpdateFoot() {
    if (!ImportNow() || shown_->act != urnet::SidecarSkillActUpdate) return;
    kit::Action act = ActButton();
    std::vector<kit::Action> foot;
    if (!act.label.empty()) foot.push_back(std::move(act));
    update_.Hold(foot);
    inner().SetFoot(std::move(foot));
  }
  // What it asks by itself first, then what can run by itself, then the rest.
  void AddUpdate(std::vector<kit::Item>& items, const urnet::SidecarSkillUpdate& update, const urnet::SidecarReview& review) {
    AddReviewAsks(items, review, Acts());
    AddLicences(items, update.licences);
    kit::Group changes;
    for (const auto& change : ValuesOf(update.changes)) {
      changes.rows.push_back(
          {.key = "change:" + change.key,
           .title = ChangeText(change.key, change.after),
           .whole = true,
           .supporting = FactsLine({SkillFieldWords(change.key),
                                    change.before.empty()
                                        ? hstring{}
                                        : Say("skills_before", InSentence(ChangeText(change.key, change.before)))})});
    }
    if (const hstring on = NamesText(update.items_on); !on.empty()) {
      changes.rows.push_back({.key = "on", .title = Loc("skills_items_on"), .supporting = on});
    }
    if (const hstring off = NamesText(update.items_off); !off.empty()) {
      changes.rows.push_back({.key = "off", .title = Loc("skills_items_off"), .supporting = off});
    }
    if (!changes.rows.empty()) {
      items.push_back({.key = "changes-title", .part = kit::SectionTitle{Loc("templates_changed")}});
      items.push_back({.key = "changes", .part = std::move(changes)});
    }
    if (update.after) {
      items.push_back({.key = "values-title", .part = kit::SectionTitle{Loc("programs_how")}});
      items.push_back({.key = "values", .part = ValuesOfPreview(*update.after)});
      AddOffer(items, *update.after);
      AddSetup(items, *update.after);
    }
    AddFiles(items, update, review.version);
    AddCommits(items, update);
  }
  void AddFiles(std::vector<kit::Item>& items, const urnet::SidecarSkillUpdate& update, int64_t version) {
    kit::Sections sections{.totalCount = update.file_count};
    for (const auto& area : ValuesOf(update.files)) {
      kit::SectionRows rows{.key = "area:" + area.area, .title = ItemKindWords(area.area)};
      for (const auto& file : ValuesOf(area.files)) {
        rows.rows.push_back({.key = "file:" + file.key,
                             .title = PathText(file.key),
                             .whole = true,
                             .end = kit::End::Go(file.is_new       ? Loc("programs_diff_added")
                                                 : file.is_removed ? Loc("programs_diff_removed")
                                                                   : hstring{}),
                             .press = [this, version, key = file.key] {
                               Act([=](const Controller& c) { c.openFile(version, key); });
                             }});
      }
      if (!rows.rows.empty()) sections.groups.push_back(std::move(rows));
    }
    if (!sections.groups.empty()) items.push_back({.key = "files", .part = std::move(sections)});
  }
  static void AddCommits(std::vector<kit::Item>& items, const urnet::SidecarSkillUpdate& update) {
    kit::Group group;
    for (const auto& commit : ValuesOf(update.commits)) {
      group.rows.push_back({.key = "commit:" + commit.commit,
                            .title = NameText(commit.message),
                            .whole = true,
                            .supporting = FactsLine({winrt::to_hstring(commit.commit.substr(0, kShortCommit)),
                                                     DateWords(commit.date), NameText(commit.author)})});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "commits-title", .part = kit::SectionTitle{Loc("skills_commits")}});
    items.push_back({.key = "commits", .part = std::move(group)});
  }

  // ---- the sheets ----

  std::string SheetNow() const {
    if (!ImportNow()) return {};
    if (shown_->file) return kFile;
    if (!shown_->act.empty()) return shown_->act == urnet::SidecarSkillActUpdate ? std::string() : shown_->act;
    return log_ && !shown_->import->log.empty() ? kLog : std::string();
  }
  void DrawSheet() { sheet_.Show(root(), context(), SheetNow()); }
  void Left(const std::string& sheet) {
    if (sheet == kFile) {
      Act([](const Controller& c) { c.closeFile(); });
    } else if (sheet == kLog) {
      log_ = false;
    } else {
      CloseAct();
    }
  }
  SheetParts SheetOf(const std::string& sheet) {
    if (sheet == kFile) return FileSheet(*shown_->file);
    if (sheet == kLog) {
      SheetParts parts{.title = Loc("skills_log")};
      parts.items.push_back(CodeItem("log", shown_->import->log));
      return parts;
    }
    return ActSheet(sheet);
  }
  // What the act does whole, then one button.
  SheetParts ActSheet(const std::string& act) {
    SheetParts parts{.title = ActWords(act), .action = ActButton()};
    const urnet::SidecarReview review = ReviewNow();
    if (shown_->result) {
      parts.items.push_back(
          {.key = "result", .part = kit::Words{shown_->result->is_pending ? Loc("bot_run_approval_elsewhere") : Loc("done")}});
      return parts;
    }
    if (shown_->terms) {
      if (const hstring line = ActLine(act); !line.empty()) parts.items.push_back({.key = "line", .part = kit::Words{line}});
      AddTerms(parts.items, *shown_->terms);
      parts.asked = AskedOfTerms(*shown_->terms);
      AddReviewAsks(parts.items, review, Acts());
    } else if (act == urnet::SidecarSkillActRaise) {
      parts.items.push_back({.key = "limit",
                             .part = kit::Field{.label = Loc("skills_limit"),
                                                .text = winrt::to_hstring(shown_->limit_text),
                                                .enabled = !review.reviewing,
                                                .line = shown_->limit_text.empty() || shown_->limit_fits
                                                            ? hstring{}
                                                            : Loc("skills_limit_unfit"),
                                                .tone = kit::Tone::Danger,
                                                .edited = [this](std::string limit) {
                                                  Act([limit](const Controller& c) { c.setLimit(limit); });
                                                }}});
    } else if (review.reviewing) {
      parts.items.push_back(ReviewOutline());
    }
    AddReviewState(parts.items, shown_->review);
    return parts;
  }
  // What the skill wrote for the repository, or why its version was withdrawn.
  static std::string AskedOfTerms(const Terms& terms) {
    std::string asked;
    if (const auto& pull = terms.pull) {
      asked = pull->repository + "\n" + pull->target + "\n" + pull->branch + "\n" + pull->base + "\n" + pull->head + "\n" +
              pull->title + "\n" + pull->body;
    }
    if (const auto& warning = terms.warning) {
      asked += "\n" + warning->code + "\n" + warning->reason + "\n" + warning->advice + "\n" + warning->commit;
    }
    return asked;
  }
  static void AddTerms(std::vector<kit::Item>& items, const Terms& terms) {
    if (terms.pull) AddPull(items, *terms.pull);
    if (terms.act == urnet::SidecarSkillActRaise) {
      items.push_back(
          {.key = "raise",
           .part = kit::Group{
               {{.key = "spent", .title = Loc("skills_spent"), .end = kit::End::Value(ExactText(terms.spent_nano_usd))},
                {.key = "limit",
                 .title = Loc("skills_limit"),
                 .supporting = Say("skills_before", InSentence(ExactText(terms.limit_nano_usd))),
                 .end = kit::End::Value(ExactText(terms.new_limit_nano_usd))}}}});
    }
    if (terms.warning) items.push_back({.key = "warning", .part = kit::Words{WarningWords(*terms.warning)}});
  }
  // All that the repository will show, in the words the skill wrote.
  static void AddPull(std::vector<kit::Item>& items, const urnet::SidecarSkillPull& pull) {
    items.push_back({.key = "where",
                     .part = kit::Group{{{.key = "where",
                                          .title = PathText(pull.repository),
                                          .whole = true,
                                          .supporting = LeftToRight(std::wstring{NameText(pull.branch)} + L" \x2192 " +
                                                                    std::wstring{NameText(pull.target)})}}}});
    items.push_back({.key = "untrusted", .part = kit::Note{Loc("bot_run_untrusted_text")}});
    items.push_back({.key = "pull-title", .part = kit::Words{NameText(pull.title)}});
    if (!pull.body.empty()) items.push_back({.key = "body", .part = kit::Words{NameText(pull.body)}});
    kit::Group commits{{{.key = "range",
                         .title = Loc("skills_commits"),
                         .supporting = FactsLine({winrt::to_hstring(pull.base), winrt::to_hstring(pull.head)})}}};
    for (const auto& commit : ValuesOf(pull.commits)) {
      commits.rows.push_back({.key = "commit:" + commit.name,
                              .title = NameText(commit.text),
                              .whole = true,
                              .supporting = winrt::to_hstring(commit.name)});
    }
    items.push_back({.key = "pull-commits", .part = std::move(commits)});
    kit::Group files;
    for (const std::string& file : ValuesOf(pull.files)) {
      files.rows.push_back({.key = "file:" + file, .title = PathText(file), .whole = true});
    }
    if (!files.rows.empty()) items.push_back({.key = "pull-files", .part = std::move(files)});
  }
  static SheetParts FileSheet(const urnet::SidecarSkillFileText& file) {
    SheetParts parts{.title = file.file ? PathText(file.file->key) : hstring{}};
    if (file.loading) {
      parts.items.push_back({.key = "loading", .part = kit::Read{.skeletonRowCount = 4}});
    } else if (file.failed) {
      AddSaid(parts.items, "failed", Loc("load_failed"), kit::Tone::Danger);
    } else if (file.binary) {
      parts.items.push_back({.key = "binary", .part = kit::Note{Loc("skills_binary")}});
    } else {
      parts.items.push_back(CountsItem("counts", file.added_count, file.removed_count));
      parts.items.push_back(DiffItem("lines", ValuesOf(file.lines)));
    }
    return parts;
  }

  const std::shared_ptr<RunLink> link_;
  std::optional<Snapshot> shown_;
  bool left_ = false;
  // its setup log is open
  bool log_ = false;
  ReviewBody update_{[this] { ShowUpdateFoot(); }};
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddSkillImport(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T57", [link](const ScreenContext& context) {
    auto screen = std::make_shared<ImportScreen>(context, link);
    screen->OpenController();
    return screen;
  });
  const auto add = [&](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), link](const ScreenContext& context) {
      auto screen = std::make_shared<ImportScreen>(context, link);
      screen->ShowSample(sample);
      return screen;
    });
  };
  add("programs.skill-import", SampleSkillImport());
  add("programs.skill-warned", SampleWarnedImport());
  add("programs.skill-pull", SampleImportPull());
  add("programs.skill-raise", SampleImportRaise());
  add("programs.skill-remove", SampleImportRemoval());
  add("programs.skill-update", SampleImportUpdate());
}

}  // namespace urnw::sidecar::bot
