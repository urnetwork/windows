// Skills (T87): the library that agents on this device search, the person's own skills, and the
// report of the commands that scripts were missing. What may be done is the sdk's to say
// (sidecar_skill_library_view_controller.go).
//
// The names of skills and commands and the core's own words are others' text: they stand as they
// are, never as a link.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/SkillLibrary.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Core/SkillLibraryWords.h"

namespace urnw::sidecar::settings {

using kit::hstring;

hstring SkillLibraryProblem(const std::string& errorId, const std::string& errorText, const char* failed) {
  if (errorId.empty()) return {};
  if (const hstring storage = StorageWords(errorId); !storage.empty()) return storage;
  const char* key = SkillLibraryErrorKey(errorId);
  return key ? Loc(key) : FactsLine({Loc(failed), NameText(errorText)});
}

namespace {

using Controller = urnet::SidecarSkillLibraryViewController;
using Snapshot = urnet::SidecarSkillLibrarySnapshot;
using Report = urnet::SidecarMissingCommandsReport;

constexpr const char* kSkills = "skills";
// the rows of each card's outline
constexpr int kLibraryRowCount = 2;
constexpr int kOwnRowCount = 1;
constexpr int kReportRowCount = 1;

class SkillLibraryScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit SkillLibraryScreen(const ScreenContext& context) : ControllerScreen(context, Loc("skills_kind_skills")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openSkillLibraryViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    if (!snapshot || SaysOneThing(*snapshot)) {
      items.push_back(ReadItem(snapshot, {}));
    } else {
      items.push_back(CardRead("read", snapshot->read, Loc("skill_library_alone_unread"), kLibraryRowCount));
      if (HasContent(*snapshot)) AddLibrary(items, *snapshot);
      AddOwn(items, *snapshot);
      items.push_back(CardRead("report-read", snapshot->report_read, Loc("missing_commands_failed"), kReportRowCount));
      if (StateOf(snapshot->report_read) == urnet::SidecarReadContent) AddMissing(items, *snapshot);
    }
    Show(std::move(items));
  }

 private:
  static std::string StateOf(const std::optional<urnet::SidecarReadState>& read) {
    return read ? read->state : std::string(urnet::SidecarReadLoading);
  }

  // Both reads have the one reason that is of the whole page, as that ur is older than the app: it
  // is said once. What couldn't be read is said by each card.
  static bool SaysOneThing(const Snapshot& now) {
    const std::string state = StateOf(now.read);
    if (state == urnet::SidecarReadLoading || state == urnet::SidecarReadContent || state == urnet::SidecarReadFailed) {
      return false;
    }
    return ViewOf(now.read, {}) == ViewOf(now.report_read, {});
  }

  // One of the reads, on the card that its rows stand on.
  kit::Item CardRead(std::string key, const std::optional<urnet::SidecarReadState>& read, const hstring& failed,
                     int rowCount) {
    kit::Item item = PartReadItem(std::move(key), read, {.failed = std::wstring(failed)});
    auto& part = std::get<kit::Read>(item.part);
    part.skeletonRowCount = rowCount;
    part.inCard = true;
    return item;
  }

  void AddProblem(std::vector<kit::Item>& items, std::string key, const Snapshot& now) {
    items.push_back(bot::NoticeItem(std::move(key), SkillLibraryProblem(now.error_id, now.error_text),
                                    kit::Tone::Danger, [this] { Act([](const Controller& c) { c.clearError(); }); }));
  }

  // ---- the library ----

  void AddLibrary(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::string& state = now.library_state_id;
    if (state.empty() || state == urnet::SidecarSkillLibraryNone) return;
    kit::Group card{{{.key = "library",
                      .title = Loc("skill_library_title"),
                      .supporting = now.skill_count == 0
                                        ? Loc("skill_library_line_unknown")
                                        : SayCount("skill_library_line", now.skill_count, now.skill_count),
                      .end = kit::End::Switch(
                          now.library_on, [this](bool on) { Act([on](const Controller& c) { c.setLibraryOn(on); }); }),
                      .enabled = now.can_set_library_on}}};
    // of a download that failed. It is no news while the next try is under way
    const hstring problem = now.updating ? hstring{} : NameText(now.problem_text);
    if (const hstring where = WhereWords(now, !problem.empty()); !where.empty()) {
      card.rows.push_back({.key = "library-state",
                           .title = where,
                           .supporting = problem,
                           .supportingTone = kit::Tone::Danger,
                           .says = where});
    }
    items.push_back({.key = "library", .part = std::move(card)});
    AddLibraryActs(items, now);
    if (!now.error_act_id.empty() && now.error_act_id != urnet::SidecarSkillLibraryActRemoveSkill &&
        now.error_act_id != urnet::SidecarSkillLibraryActSetReport) {
      AddProblem(items, "library-problem", now);
    }
  }

  static hstring WhereWords(const Snapshot& now, bool failed) {
    if (now.library_state_id == urnet::SidecarSkillLibraryHere) {
      return FactsLine({DayText(now.made_at_millis), SizeText(now.byte_count)});
    }
    const char* key = SkillLibraryStateKey(now.library_state_id, failed);
    return key ? Loc(key) : hstring{};
  }

  void AddLibraryActs(std::vector<kit::Item>& items, const Snapshot& now) {
    std::vector<kit::Action> acts;
    if (now.can_bring_back || now.bringing_back) {
      acts.push_back({.label = Loc("models_pull"),
                      .run = [this] { Act([](const Controller& c) { c.bringLibraryBack(); }); },
                      .busy = now.bringing_back});
    }
    if (now.can_update || now.updating) {
      acts.push_back({.label = Loc("auto_approvals_check_get"),
                      .run = [this] { Act([](const Controller& c) { c.updateLibrary(); }); },
                      .busy = now.updating});
    }
    if (now.can_delete || now.deleting) {
      acts.push_back(
          {.label = Loc("delete"), .run = [this] { AskDelete(); }, .danger = true, .busy = now.deleting});
    }
    if (!acts.empty()) items.push_back({.key = "library-acts", .part = kit::Actions{std::move(acts)}});
  }

  void AskDelete() {
    Ask({.title = Loc("skill_library_delete_title"),
         .text = Loc("skill_library_delete_body"),
         .action = {.label = Loc("delete"),
                    .run = [this] { Act([](const Controller& c) { c.deleteLibrary(); }); },
                    .danger = true}});
  }

  // ---- the person's own ----

  void AddOwn(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "own-title", .part = kit::SectionTitle{Loc("skills_own")}});
    if (!HasContent(now)) {
      items.push_back(CardRead("own-read", now.read, Loc("skills_own_failed"), kOwnRowCount));
      return;
    }
    const auto& skills = ValuesOf(now.own_skills);
    if (!now.own_problem_text.empty()) {
      // it is read again by itself, and what stands under it is from before
      items.push_back(
          MessageItem("own-problem", FactsLine({Loc("skills_own_failed"), NameText(now.own_problem_text)})));
    } else if (skills.empty()) {
      items.push_back(MessageItem("own-none", Loc("skills_own_none")));
    }
    kit::Group card;
    for (const auto& skill : skills) card.rows.push_back(RowOf(skill, now));
    if (!card.rows.empty()) items.push_back({.key = "own", .part = std::move(card)});
  }

  kit::Row RowOf(const urnet::SidecarOwnSkill& skill, const Snapshot& now) {
    const bool failed =
        now.error_act_id == urnet::SidecarSkillLibraryActRemoveSkill && now.error_key == skill.key;
    const hstring problem =
        failed ? SkillLibraryProblem(now.error_id, now.error_text, "skills_own_remove_failed") : hstring{};
    return {.key = "own-" + skill.key,
            .title = NameText(skill.name),
            .supporting = problem,
            .supportingTone = kit::Tone::Danger,
            .end = skill.removing ? kit::End::Busy(Loc("remove"))
                                  : kit::End::Act({.label = Loc("remove"),
                                                   .run = [this, key = skill.key,
                                                           name = skill.name] { AskRemove(key, name); },
                                                   .danger = true}),
            .says = problem};
  }

  void AskRemove(const std::string& key, const std::string& name) {
    Ask({.title = Say("models_remove_title", InSentence(name)),
         .text = Loc("skills_own_remove_body"),
         .action = {.label = Loc("remove"),
                    .run = [this, key] { Act([key](const Controller& c) { c.removeOwnSkill(key); }); },
                    .danger = true}});
  }

  // ---- the commands that were missing ----

  void AddMissing(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group card{{{.key = "missing",
                      .title = Loc("missing_commands"),
                      .supporting = Loc("missing_commands_line"),
                      .end = kit::End::Switch(
                          now.report_on, [this](bool on) { Act([on](const Controller& c) { c.setReportOn(on); }); }),
                      .enabled = now.can_set_report_on}}};
    if (now.report_waiting) {
      card.rows.push_back(ReportRow("missing-waiting", Loc("missing_commands_waiting"), *now.report_waiting));
    }
    for (const Report& report : ValuesOf(now.reports_sent)) {
      card.rows.push_back(ReportRow("missing-" + std::to_string(report.sent_at_millis),
                                    Say("missing_commands_sent", InSentence(DayText(report.sent_at_millis))), report));
    }
    items.push_back({.key = "missing", .part = std::move(card)});
    if (now.error_act_id == urnet::SidecarSkillLibraryActSetReport) AddProblem(items, "missing-problem", now);
  }

  // All that one report says: each name with how often, and how often one was missing whose name
  // stays here.
  static kit::Row ReportRow(std::string key, const hstring& title, const Report& report) {
    std::vector<hstring> facts;
    const auto add = [&facts](const hstring& name, int64_t count) {
      facts.push_back(Say("bot_sessions_group_count", InSentence(name), count));
    };
    for (const auto& command : ValuesOf(report.commands)) add(bot::PathText(command.name), command.count);
    if (0 < report.other_count) add(Loc("missing_commands_other"), report.other_count);
    return {.key = std::move(key), .title = title, .supporting = FactsLine(facts)};
  }
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleTime = 1'766'000'000'000;
constexpr int64_t kDayMillis = 86'400'000;

Snapshot SampleIn(const char* state) {
  Snapshot now;
  now.read = now.report_read = SampleRead(urnet::SidecarReadContent);
  now.library_state_id = state;
  now.can_set_library_on = now.can_set_report_on = true;
  return now;
}

// It is here, with two skills of the person's own.
Snapshot SampleHere() {
  Snapshot now = SampleIn(urnet::SidecarSkillLibraryHere);
  now.library_on = now.can_delete = true;
  now.skill_count = 2'233;
  now.made_at_millis = kSampleTime;
  now.byte_count = 52'400'000;
  now.own_skills = urnet::SidecarOwnSkillList{{.key = "release-notes", .name = "release-notes"},
                                              {.key = "quarterly-report", .name = "quarterly-report"}};
  return now;
}

Report SampleReport(int64_t sentAtMillis, int64_t otherCount) {
  Report report;
  report.sent_at_millis = sentAtMillis;
  report.commands = urnet::SidecarMissingCommandList{{.name = "pandoc", .count = 3}, {.name = "ffmpeg", .count = 1}};
  report.other_count = otherCount;
  return report;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<SkillLibraryScreen>(sample),
                            .at = {{"settings"}, {kSkills}}});
  };
  Snapshot loading;
  loading.read = loading.report_read = SampleRead(urnet::SidecarReadLoading);
  add("skills-loading", loading);
  // as it first is
  Snapshot off = SampleIn(urnet::SidecarSkillLibraryDeleted);
  off.can_bring_back = true;
  add("skills-off", off);
  Snapshot bringing = off;
  bringing.can_bring_back = false;
  bringing.bringing_back = true;
  add("skills-bringing", bringing);
  Snapshot coming = SampleIn(urnet::SidecarSkillLibraryComing);
  coming.library_on = coming.can_delete = true;
  add("skills-coming", coming);
  Snapshot held = coming;
  held.can_update = true;
  held.problem_text = "no space left on device";
  add("skills-failed-download", held);
  held.can_update = false;
  held.updating = true;
  add("skills-trying-again", held);
  Snapshot waiting = coming;
  waiting.library_state_id = urnet::SidecarSkillLibraryWaiting;
  waiting.can_update = true;
  add("skills-waiting", waiting);
  waiting.can_update = false;
  waiting.updating = true;
  add("skills-updating", waiting);

  const Snapshot here = SampleHere();
  add("skills", here);
  Snapshot removing = here;
  removing.own_skills->front().removing = true;
  add("skills-removing", removing);
  Snapshot stays = here;
  stays.error_act_id = urnet::SidecarSkillLibraryActRemoveSkill;
  stays.error_key = "release-notes";
  stays.error_id = urnet::SidecarStaleOffline;
  add("skills-not-removed", stays);
  Snapshot unsaved = here;
  unsaved.error_act_id = urnet::SidecarSkillLibraryActSetOn;
  unsaved.error_id = urnet::SidecarSkillLibraryErrorNotAllowed;
  add("skills-not-saved", unsaved);
  Snapshot unreadOwn = here;
  unreadOwn.own_problem_text = "the repository skills is locked";
  add("skills-own-unread", unreadOwn);
  add("skills-no-library", SampleIn(urnet::SidecarSkillLibraryNone));

  Snapshot reports = here;
  reports.report_on = true;
  reports.report_waiting = SampleReport(0, 2);
  reports.reports_sent = urnet::SidecarMissingCommandsReportList{SampleReport(kSampleTime, 0),
                                                                 SampleReport(kSampleTime - kDayMillis, 4)};
  add("skills-reports", reports);
  Snapshot many = reports;
  for (int day = 2; day < 30; ++day) {
    many.reports_sent->push_back(SampleReport(kSampleTime - day * kDayMillis, day % 3));
  }
  add("skills-reports-many", many);
  Snapshot unsent = here;
  unsent.error_act_id = urnet::SidecarSkillLibraryActSetReport;
  unsent.error_id = urnet::SidecarSkillLibraryErrorFailed;
  unsent.error_text = "the file is read-only";
  add("skills-report-not-saved", unsent);

  // each part apart, and the one reason that is of both
  Snapshot unread = reports;
  unread.read = SampleRead(urnet::SidecarReadFailed, urnet::SidecarStaleNone, true);
  add("skills-unread", unread);
  Snapshot unreadReport = here;
  unreadReport.report_read = unread.read;
  add("skills-report-unread", unreadReport);
  Snapshot older;
  older.read = SampleRead(urnet::SidecarReadUnavailable);
  older.read->error_id = urnet::SidecarViewUpdateRequired;
  older.report_read = older.read;
  add("skills-older-ur", older);
}

}  // namespace

void AddSkillLibrary(Areas& areas) {
  areas.AddScreen(kSkills, MakesScreen<SkillLibraryScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
