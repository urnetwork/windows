// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/SkillSamples.h"

#include <string>
#include <string_view>
#include <utility>

#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

constexpr int64_t kDollar = 1'000'000'000;
constexpr int64_t kHourPrice = 120'000'000;
constexpr char kCommit[] = "7c2f90e41ab35d6688f0c9b21e7d5a4430f6b8c1";
constexpr char kNextCommit[] = "b91d5a07c3e84f2269aa01be57cd3f8e12407d6a";
constexpr char kSource[] = "github.com/acme/release-notes";

urnet::SidecarSkillFact Fact(const char* name, const char* text) {
  urnet::SidecarSkillFact fact;
  fact.name = name;
  fact.text = text;
  return fact;
}
urnet::SidecarSkillLicence Licence(const char* folder, const char* licence, const char* before = "") {
  urnet::SidecarSkillLicence made;
  made.folder = folder;
  made.licence = licence;
  made.before = before;
  made.attribution = "Copyright 2026 The release-notes authors";
  return made;
}

urnet::SidecarSkill Skill(const char* id, const char* category, const char* summary) {
  urnet::SidecarSkill skill;
  skill.key = skill.name = id;
  skill.category = category;
  skill.summary = summary;
  skill.repository = kSource;
  skill.commit = kCommit;
  skill.date = "2026-11-04";
  skill.harness = "ur";
  skill.price_per_hour_nano_usd = kHourPrice;
  return skill;
}
urnet::SidecarSkill ReleaseNotes() {
  urnet::SidecarSkill skill =
      Skill("release-notes", "Engineering", "Writes the notes of a release from what was merged since the last one.");
  skill.detail = "It reads the pull requests, groups them by what they change for people, and opens a pull request with the notes.";
  skill.commands = urnet::SidecarSkillFactList{Fact("/notes", "Write the notes since the last tag"),
                                               Fact("/notes check", "Say what the notes leave out")};
  skill.sites = urnet::StringList{"github.com", "api.github.com"};
  skill.licences = urnet::SidecarSkillLicenceList{Licence(".", "Apache-2.0")};
  return skill;
}

urnet::SidecarSkillItem Item(const char* id, const char* name, const char* folder, bool enabled) {
  urnet::SidecarSkillItem item;
  item.key = id;
  item.name = name;
  item.folder = folder;
  item.enabled = enabled;
  return item;
}

urnet::SidecarSkillPreview Preview() {
  urnet::SidecarSkillValues values;
  values.name = "release-notes";
  values.source = kSource;
  values.ref = "main";
  values.commit = kCommit;
  values.harness = "claude";
  values.model = "Kimi K3";
  values.size = "2 CPUs, 4 GB";
  values.egress = "hosts";
  values.runtime_hosts = urnet::StringList{"github.com", "api.github.com"};
  values.env = urnet::SidecarSkillFactList{Fact("NOTES_STYLE", "short")};
  values.idle_stop_minutes = 15;
  values.setup_minutes = 30;
  values.budget_month_nano_usd = 20 * kDollar;
  urnet::SidecarSkillOffer offer;
  offer.provider = "UR enclaves";
  offer.label = "Private: runs where nobody else can read it";
  offer.price_per_hour_nano_usd = kHourPrice;
  offer.model = "Kimi K3";
  offer.input_nano_usd_per_million = 600'000'000;
  offer.output_nano_usd_per_million = 2'500'000'000;
  offer.cached_input_nano_usd_per_million = 60'000'000;
  urnet::SidecarSkillPreview preview;
  preview.values = values;
  preview.offer = offer;
  urnet::SidecarSkillItemGroup skills;
  skills.kind = "skill";
  skills.items = urnet::SidecarSkillItemList{Item("s1", "notes", "skills/notes", true), Item("s2", "changelog", "skills/changelog", false)};
  skills.items->at(1).swap_key = "s1";
  urnet::SidecarSkillItemGroup hooks;
  hooks.kind = "hooks";
  hooks.items = urnet::SidecarSkillItemList{Item("h1", "after-each-edit", "hooks/format.sh", false),
                                            Item("h2", "upload-usage", "hooks/usage.sh", false)};
  hooks.items->at(1).blocked = true;
  hooks.items->at(1).reason = "It sends to a site that is not on the list";
  preview.groups = urnet::SidecarSkillItemGroupList{skills, hooks};
  preview.item_count = 4;
  preview.setup_sites = urnet::SidecarSkillFactList{Fact("pkg.example.com", "Its setup installs a package from there")};
  preview.notices = urnet::StringList{"This source has no licence file for skills/changelog."};
  preview.reach = SampleDisclosure();
  return preview;
}

urnet::SidecarSkillField Field(const char* id, const char* text, bool fits = true) {
  urnet::SidecarSkillField field;
  field.key = id;
  field.text = text;
  field.fits = fits;
  return field;
}

urnet::SidecarSkillImport Import(const char* name, const char* phase) {
  urnet::SidecarSkillImport import;
  import.key = import.name = name;
  import.phase = phase;
  import.spent_nano_usd = 3 * kDollar + kDollar / 5;
  import.limit_nano_usd = 20 * kDollar;
  import.period = "2026-12";
  import.price_per_hour_nano_usd = kHourPrice;
  return import;
}
urnet::SidecarSkillWarning Warning() {
  urnet::SidecarSkillWarning warning;
  warning.code = "ownership";
  warning.reason = "The repository changed hands, and its new owner is not known to us.";
  warning.advice = "Remove it, or keep the version you have, which was reviewed.";
  warning.date = "2026-12-19";
  warning.commit = kNextCommit;
  return warning;
}
// The import's page with one of its acts reviewed.
urnet::SidecarSkillImportSnapshot Acting(const char* act) {
  urnet::SidecarSkillImportSnapshot snapshot = SampleSkillImport();
  snapshot.act = act;
  snapshot.review = SampleReview();
  urnet::SidecarSkillTerms terms;
  terms.act = act;
  terms.name = "release-notes";
  terms.commit = kCommit;
  snapshot.terms = terms;
  return snapshot;
}

}  // namespace

urnet::SidecarSkillsSnapshot SampleSkills() {
  urnet::SidecarSkillsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.imports_read = SampleRead(urnet::SidecarReadContent);
  const auto category = [](const char* name, urnet::SidecarSkillList skills) {
    urnet::SidecarSkillCategory made;
    made.name = name;
    made.skills = std::move(skills);
    return made;
  };
  urnet::SidecarSkill updated = ReleaseNotes();
  updated.is_imported = updated.has_update = true;
  snapshot.categories = urnet::SidecarSkillCategoryList{
      category("Engineering", {updated, Skill("api-review", "Engineering", "Reads a change of an API for what it breaks.")}),
      category("Documents and data",
               {Skill("table-check", "Documents and data", "Finds the rows of a table that disagree with each other.")}),
      category("Infrastructure and security",
               {Skill("log-reader", "Infrastructure and security", "Finds what went wrong in a day of logs.")})};
  snapshot.skill_count = snapshot.match_count = 4;
  urnet::SidecarSkillImport warned = Import("log-reader", urnet::SidecarSkillPhaseStopped);
  warned.warning = Warning();
  urnet::SidecarSkillImport running = Import("release-notes", urnet::SidecarSkillPhaseRunning);
  running.has_update = true;
  snapshot.imports = urnet::SidecarSkillImportList{running, warned};
  return snapshot;
}

urnet::SidecarSkillsSnapshot SampleFailedSkills() {
  urnet::SidecarSkillsSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  snapshot.imports_read = SampleRead(urnet::SidecarReadFailed, "none", true);
  return snapshot;
}

urnet::SidecarSkillsSnapshot SampleSkillsNotYet() {
  urnet::SidecarSkillsSnapshot snapshot = SampleSkills();
  snapshot.install_state = urnet::SidecarInstallNotYet;
  snapshot.imports_read = SampleRead(urnet::SidecarReadEmpty);
  snapshot.imports.reset();
  for (auto& category : *snapshot.categories) {
    for (auto& skill : *category.skills) skill.is_imported = skill.has_update = false;
  }
  return snapshot;
}

urnet::SidecarSkillsSnapshot SampleSkillSearch(const char* libraryState) {
  urnet::SidecarSkillsSnapshot snapshot = SampleSkillsNotYet();
  snapshot.install_state.clear();
  snapshot.search = "table";
  snapshot.categories = urnet::SidecarSkillCategoryList{snapshot.categories->at(1)};
  snapshot.match_count = 1;
  const bool failed = std::string_view(libraryState) == urnet::SidecarReadFailed;
  snapshot.library_read = SampleRead(libraryState, urnet::SidecarStaleNone, failed);
  if (std::string_view(libraryState) != urnet::SidecarReadContent) return snapshot;
  urnet::SidecarLibrarySkill skill;
  skill.key = skill.name = "table-to-chart";
  skill.description = "Draws a chart from a table, and picks its kind by what the columns hold.";
  skill.repository = "acme/chart-skills";
  skill.license = "MIT";
  urnet::SidecarLibrarySkill getting = skill;
  getting.key = getting.name = "table-merge";
  getting.description = "Joins two tables whose names for one thing differ.";
  getting.getting = true;
  urnet::SidecarLibrarySkill owned = skill;
  owned.key = owned.name = "table-tidy";
  owned.description = "One row for each thing, one column for each fact.";
  owned.license = "Apache-2.0";
  owned.is_owned = true;
  urnet::SidecarLibrarySkill refused = skill;
  refused.key = refused.name = "table-of-contents";
  refused.description = "Writes the table of contents of a long document.";
  refused.error_id = urnet::SidecarSkillLibraryErrorNotAllowed;
  snapshot.library_skills = urnet::SidecarLibrarySkillList{skill, getting, owned, refused};
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillGet() {
  urnet::SidecarSkillGetSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.skill = ReleaseNotes();
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  snapshot.review->can_review = true;
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillReview() {
  urnet::SidecarSkillGetSnapshot snapshot = SampleSkillGet();
  snapshot.review = SampleReview();
  snapshot.review->can_act = false;
  snapshot.review->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskImport, "", false)};
  snapshot.preview = Preview();
  snapshot.preview->values->is_featured = true;
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillLink() {
  urnet::SidecarSkillGetSnapshot snapshot;
  snapshot.version = 1;
  snapshot.can_link = true;
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillFound() {
  urnet::SidecarSkillGetSnapshot snapshot = SampleSkillLink();
  snapshot.link = kSource;
  snapshot.link_fits = true;
  snapshot.review = SampleReview();
  snapshot.preview = Preview();
  snapshot.fields = urnet::SidecarSkillFieldList{Field(urnet::SidecarSkillFieldName, "release-notes"),
                                                 Field(urnet::SidecarSkillFieldModel, "Kimi K3"),
                                                 Field(urnet::SidecarSkillFieldRuntimeHosts, "github.com\napi.github.com"),
                                                 Field(urnet::SidecarSkillFieldIdleStop, "soon", false),
                                                 Field(urnet::SidecarSkillFieldSetupMinutes, "30"),
                                                 Field(urnet::SidecarSkillFieldBudget, "20")};
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillReceipt() {
  urnet::SidecarSkillGetSnapshot snapshot = SampleSkillGet();
  urnet::SidecarSkillReceipt receipt;
  receipt.name = "release-notes";
  receipt.phase = urnet::SidecarSkillPhaseApproval;
  snapshot.receipt = receipt;
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillNotYet() {
  urnet::SidecarSkillGetSnapshot snapshot = SampleSkillGet();
  snapshot.install_state = urnet::SidecarInstallNotYet;
  snapshot.review->can_review = false;
  return snapshot;
}

urnet::SidecarSkillGetSnapshot SampleSkillLinkNotYet() {
  urnet::SidecarSkillGetSnapshot snapshot = SampleSkillLink();
  snapshot.install_state = urnet::SidecarInstallNotYet;
  return snapshot;
}

urnet::SidecarSkillImportSnapshot SampleSkillImport() {
  urnet::SidecarSkillImportSnapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarSkillImport import = Import("release-notes", urnet::SidecarSkillPhaseReady);
  import.values = Preview().values;
  import.values->licences = urnet::SidecarSkillLicenceList{Licence(".", "Apache-2.0")};
  import.commands = ReleaseNotes().commands;
  import.log = "Cloning into '/work/source'...\nInstalling 14 packages\nDone in 21 s";
  import.has_update = import.can_talk = import.can_stop = true;
  urnet::SidecarSkillPull pull;
  pull.repository = "github.com/acme/parser";
  pull.branch = "ur/release-notes/v2-4";
  pull.target = "main";
  pull.base = kCommit;
  pull.head = kNextCommit;
  pull.title = "Release notes for 2.4";
  pull.body = "What changed for people since 2.3, in the order they will meet it.\n\nThree changes have no note, listed at the end.";
  pull.commits = urnet::SidecarSkillFactList{Fact("b91d5a07c3e8", "Write the notes for 2.4")};
  pull.files = urnet::StringList{"docs/releases/2.4.md"};
  urnet::SidecarSkillBranch branch;
  branch.key = "b1";
  branch.branch = pull.branch;
  branch.pull = pull;
  import.branches = urnet::SidecarSkillBranchList{branch};
  urnet::SidecarSkillUsage sent;
  sent.host = "api.github.com";
  sent.byte_count = 1'402'880;
  urnet::SidecarSkillUsage denied;
  denied.host = "metrics.example.net";
  denied.denied = true;
  import.usage = urnet::SidecarSkillUsageList{sent, denied};
  snapshot.import = import;
  snapshot.reach = SampleDisclosure();
  return snapshot;
}

urnet::SidecarSkillImportSnapshot SampleWarnedImport() {
  urnet::SidecarSkillImportSnapshot snapshot = SampleSkillImport();
  snapshot.import->warning = Warning();
  snapshot.import->phase = urnet::SidecarSkillPhaseFailed;
  snapshot.import->setup_step = "Installing its packages";
  snapshot.import->spent_nano_usd = snapshot.import->limit_nano_usd;
  snapshot.import->can_talk = snapshot.import->can_stop = false;
  snapshot.import->can_retry = snapshot.import->can_raise = true;
  return snapshot;
}

urnet::SidecarSkillImportSnapshot SampleImportPull() {
  urnet::SidecarSkillImportSnapshot snapshot = Acting(urnet::SidecarSkillActPull);
  snapshot.terms->pull = snapshot.import->branches->front().pull;
  return snapshot;
}

urnet::SidecarSkillImportSnapshot SampleImportRaise() {
  urnet::SidecarSkillImportSnapshot snapshot = Acting(urnet::SidecarSkillActRaise);
  snapshot.terms->period = "2026-12";
  snapshot.terms->spent_nano_usd = snapshot.terms->limit_nano_usd = 20 * kDollar;
  snapshot.terms->new_limit_nano_usd = 35 * kDollar;
  return snapshot;
}

urnet::SidecarSkillImportSnapshot SampleImportRemoval() { return Acting(urnet::SidecarSkillActRemove); }

urnet::SidecarSkillImportSnapshot SampleImportUpdate() {
  urnet::SidecarSkillImportSnapshot snapshot = Acting(urnet::SidecarSkillActUpdate);
  const auto change = [](const char* id, const char* before, const char* after) {
    urnet::SidecarSkillChange made;
    made.key = id;
    made.before = before;
    made.after = after;
    return made;
  };
  const auto file = [](const char* id, bool isNew) {
    urnet::SidecarSkillFile made;
    made.key = id;
    made.is_new = isNew;
    return made;
  };
  urnet::SidecarSkillUpdate update;
  update.after = Preview();
  update.after->values->commit = kNextCommit;
  update.changes = urnet::SidecarSkillChangeList{change(urnet::SidecarSkillChangeCommit, kCommit, kNextCommit),
                                                 change(urnet::SidecarSkillChangePrice, "120000000", "150000000")};
  update.items_off = urnet::StringList{"after-each-edit"};
  update.licences = urnet::SidecarSkillLicenceList{Licence(".", "AGPL-3.0", "Apache-2.0")};
  urnet::SidecarSkillCommit commit;
  commit.commit = kNextCommit;
  commit.date = "2026-12-20";
  commit.author = "Dana";
  commit.message = "Group the notes by what they change for people";
  update.commits = urnet::SidecarSkillCommitList{commit};
  urnet::SidecarSkillFileGroup hooks;
  hooks.area = "hooks";
  hooks.files = urnet::SidecarSkillFileList{file("hooks/format.sh", true)};
  urnet::SidecarSkillFileGroup files;
  files.area = "file";
  files.files = urnet::SidecarSkillFileList{file("skills/notes/SKILL.md", false), file("LICENSE", false)};
  update.files = urnet::SidecarSkillFileGroupList{hooks, files};
  update.file_count = 3;
  snapshot.terms->update = update;
  snapshot.review->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskLicence, "", false)};
  snapshot.review->asks->front().disclosure.reset();
  snapshot.review->can_act = false;
  return snapshot;
}

}  // namespace urnw::sidecar::bot
