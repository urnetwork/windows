// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/TemplatesScreen.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Areas/Programs/TemplateParts.h"
#include "Sidecar/Areas/Programs/TemplateSamples.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/TemplateRepositoryWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarTemplatesViewController;
using Snapshot = urnet::SidecarTemplatesSnapshot;
using Form = urnet::SidecarTemplateForm;

// the sheets; a check's is named by its key
constexpr char kHours[] = "hours";
constexpr char kOwn[] = "own-repositories";
constexpr char kInstructions[] = "instructions";
constexpr char kFile[] = "file";
// the pages after the form
constexpr char kPlan[] = "plan";
constexpr char kReceipt[] = "receipt";
// what the eval suite can do
constexpr char kMeasure[] = "measure";
constexpr char kTeach[] = "teach";

std::string RowKeyOf(const std::string& templateKey) { return "template:" + templateKey; }

class TemplatesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  // `offered`: it is about one program's template, with no list before it.
  TemplatesScreen(const ScreenContext& context, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers,
                  bool offered)
      : ControllerScreen(context, offered ? Loc("programs_template_name") : Loc("programs_new_template")),
        link_(std::move(link)),
        reviewers_(std::move(reviewers)),
        offered_(offered),
        sheet_([this](const std::string& sheet) { return SheetOf(sheet); },
               [this](const std::string& sheet) {
                 if (sheet == kFile) Act([](const Controller& c) { c.closeFile(); });
                 OpenSheet({});
               }) {
    SetBody(first_.root());
  }

  void OpenController() {
    const std::vector<std::string> ids = IdsOf(route().argument);
    const std::string offer = offered_ && !ids.empty() ? ids[0] : std::string();
    const std::string program = ids.size() < 2 ? std::string() : ids[1];
    Open(
        [offer, program](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          if (offer == urnet::SidecarTemplateDrafts) return sidecar.openTemplateDraftsViewController(api, program);
          if (offer == urnet::SidecarTemplateUpdate) return sidecar.openTemplateUpdateViewController(api, program);
          return sidecar.openTemplatesViewController(api);
        },
        [](const Controller& c) { c.setZone(LocalZone().name); });
  }
  void OpenSheet(const std::string& sheet) {
    open_ = sheet;
    DrawSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::wstring failed{Loc("load_failed")};
    std::vector<kit::Item> items{ReadItem(snapshot, {.empty = std::wstring{Loc("programs_no_templates")},
                                                     .failed = failed,
                                                     .unavailable = {},
                                                     .notAllowed = std::wstring{Loc("models_not_allowed")}})};
    const Form* form = FormNow();
    if (offered_) {
      const bool open = form && !shown_->plan && !shown_->receipt;
      if (form) {
        SetTitle(TitleOf(*form));
        AddForm(items, *form);
      }
      first_.Show(std::move(items), open ? ReviewProblem(ReviewNow()) : ReviewProblem());
      ShowFoot(page(), open);
    } else {
      if (snapshot && HasContent(*snapshot)) AddTemplates(items);
      first_.Show(std::move(items), {});
    }
    ShowStep(form);
    DrawSheet();
  }
  void Mark(const std::string& rowKey) override { first_.Mark(rowKey); }

 private:
  const Form* FormNow() const { return shown_ && shown_->form ? &*shown_->form : nullptr; }
  urnet::SidecarReview ReviewNow() const { return ReviewOf(shown_->review, shown_->install_state); }
  bool NotYet() const { return shown_->install_state == urnet::SidecarInstallNotYet; }
  static hstring TitleOf(const Form& form) { return NameText(form.template_ ? form.template_->name : form.program_name); }

  // ---- the list ----

  void AddTemplates(std::vector<kit::Item>& items) {
    items.push_back({.key = "signed", .part = kit::Note{Loc("templates_signed")}});
    kit::Group group;
    for (const auto& one : ValuesOf(shown_->templates)) {
      group.rows.push_back({.key = RowKeyOf(one.key),
                            .title = NameText(one.name),
                            .supporting = NameText(one.summary),
                            .end = kit::End::Go(NameText(one.version)),
                            .press = [this, key = one.key] { Act([key](const Controller& c) { c.choose(key); }); }});
    }
    items.push_back({.key = "templates", .part = std::move(group)});
  }

  // ---- the steps ----

  void ShowStep(const Form* form) {
    if (!form || (offered_ && !shown_->plan && !shown_->receipt)) {
      CloseInner();
      return;
    }
    const hstring title = TitleOf(*form);
    std::vector<kit::Item> items;
    if (shown_->receipt) {
      OpenInner(kReceipt, title, [this] { context().back(); }, plan_.root());
      AddTemplateReceipt(items, *shown_->receipt);
      plan_.Show(std::move(items), {});
      inner().SetFoot({ReceiptAction(shown_->receipt->program_id)});
    } else if (shown_->plan) {
      OpenInner(kPlan, title, [this] { Act([](const Controller& c) { c.back(); }); }, plan_.root());
      AddTemplatePlan(items, *shown_->plan, form->change, ReviewNow(), Acts(), PlanActsOf(*form));
      plan_.Show(std::move(items), ReviewNow());
      // nothing is agreed to where it can only be read, or can't run
      ShowFoot(inner(), shown_->plan->blocked.empty());
    } else {
      OpenInner(RowKeyOf(form->template_ ? form->template_->key : std::string()), title,
                [this] { Act([](const Controller& c) { c.choose(""); }); }, form_.root());
      AddForm(items, *form);
      // what is wrong with the repository is said under its field
      form_.Show(std::move(items), HasRepositoryProblem(*form) ? ReviewProblem{} : ReviewProblem(ReviewNow()));
      ShowFoot(inner(), true);
    }
    // the list says whose steps they are
    if (!offered_ && form->template_) Mark(RowKeyOf(form->template_->key));
  }
  kit::Action ReceiptAction(const std::string& programId) {
    if (programId.empty()) return {.label = Loc("done"), .run = [this] { context().back(); }};
    // an update was opened from the program's own page
    return {.label = Loc("programs_open"), .run = [go = context(), programId, opens = !offered_] {
              go.back();
              if (opens) go.open({"T14", programId});
            }};
  }
  void ShowFoot(kit::Page& on, bool shows) {
    kit::Action act;
    if (shows) {
      const std::string& change = shown_->form->change;
      act = ReviewButton(ReviewNow(),
                         change == urnet::SidecarTemplateUpdate   ? Loc("update")
                         : change == urnet::SidecarTemplateDrafts ? Loc("save")
                                                                  : Loc("templates_install"),
                         Acts());
    }
    on.SetFoot(act.label.empty() ? std::vector<kit::Action>{} : std::vector<kit::Action>{std::move(act)});
  }
  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.install(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.accept(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  PlanActs PlanActsOf(const Form& form) {
    PlanActs acts{.openCheck = [this](const std::string& check) { OpenSheet(check); },
                  .openFile =
                      [this, version = ReviewNow().version](const std::string& file) {
                        Act([=](const Controller& c) { c.openFile(version, file); });
                      },
                  .openInstructions = [this] { OpenSheet(kInstructions); },
                  .draftModel = [this] { PickDraftModel(); }};
    // no skill is written without one
    if (!form.teach) {
      acts.drafts = [this, version = ReviewNow().version](bool on) {
        if (on) {
          PickDraftModel();
        } else {
          Act([version](const Controller& c) { c.setDraftModel(version, ""); });
        }
      };
    }
    if (form.change != urnet::SidecarTemplateDrafts) acts.reviewer = [this] { PickReviewer(); };
    return acts;
  }
  void PickDraftModel() {
    const std::string now = shown_->plan ? shown_->plan->draft_model : shown_->form->draft_model;
    context().open({"T4", link_->models()->Ask(
                              "",
                              [this, version = ReviewNow().version](const std::string& model) {
                                Act([=](const Controller& c) { c.setDraftModel(version, model); });
                              },
                              weak_from_this(), now)});
  }
  void PickReviewer() {
    context().open({"T69", reviewers_->Ask(
                               [this, version = ReviewNow().version](const std::string& model, const std::string& quote) {
                                 Act([=](const Controller& c) { c.setReviewer(version, model, quote); });
                               },
                               weak_from_this())});
  }

  // ---- the choices ----

  void AddForm(std::vector<kit::Item>& items, const Form& form) {
    const urnet::SidecarReview review = ReviewNow();
    const bool open = !review.acting && !review.reviewing;
    const bool installs = form.change == urnet::SidecarTemplateInstall;
    if (form.template_) {
      items.push_back({.key = "summary", .part = kit::Words{NameText(form.template_->summary)}});
      kit::Group needs;
      if (const hstring languages = NamesText(form.template_->languages); installs && !languages.empty()) {
        needs.rows.push_back({.key = "languages", .title = Loc("templates_languages"), .supporting = languages});
      }
      if (const hstring tools = NamesText(form.template_->installs); installs && !tools.empty()) {
        needs.rows.push_back({.key = "installs", .title = Loc("templates_checks"), .supporting = tools});
      }
      if (!needs.rows.empty()) items.push_back({.key = "needs", .part = std::move(needs)});
    }
    // there is nothing to choose for what nobody can install yet
    if (NotYet()) return;
    if (installs && form.template_ && form.template_->can_teach) {
      items.push_back({.key = "teach",
                       .part = kit::Choice{.name = NameText(form.template_->name),
                                           .options = {{kMeasure, Loc("templates_measure")}, {kTeach, Loc("templates_teach")}},
                                           .chosenKey = form.teach ? kTeach : kMeasure,
                                           .chosen = [this](const std::string& use) {
                                             Act([on = use == kTeach](const Controller& c) { c.setTeach(on); });
                                           }}});
      if (form.teach) items.push_back({.key = "teach-line", .part = kit::Note{Loc("templates_teach_line")}});
    }
    if (installs) {
      items.push_back({.key = "repository",
                       .part = kit::Field{.label = Loc("programs_repository"),
                                          .text = winrt::to_hstring(form.repository),
                                          .enabled = open,
                                          .edited = [this](std::string repository) {
                                            Act([repository](const Controller& c) { c.setRepository(repository); });
                                          }}});
      // one of the person's own is known by its name here, and by its key to the sdk alone
      const bool picked = !form.repository_name.empty();
      items.push_back({.key = "own",
                       .part = kit::Group{{{.key = kOwn,
                                            .title = picked ? NameText(form.repository_name) : Loc("templates_repository_pick"),
                                            .whole = true,
                                            .supporting = picked ? Loc("templates_repository_pick") : hstring{},
                                            .end = kit::End::Go(),
                                            .enabled = open,
                                            .press = [this] { OpenSheet(kOwn); }}}}});
      if (HasRepositoryProblem(form)) AddRepositoryProblem(items, *form.repository_problem);
      if (form.teach) {
        items.push_back({.key = "library",
                         .part = kit::Field{.label = Loc("templates_teach_library"),
                                            .text = winrt::to_hstring(form.library),
                                            .enabled = open,
                                            .edited = [this](std::string library) {
                                              Act([library](const Controller& c) { c.setLibrary(library); });
                                            }}});
      }
    } else {
      kit::Group fixed{{{.key = "repository",
                         .title = form.repository_name.empty() ? PathText(form.repository) : NameText(form.repository_name),
                         .whole = true,
                         .supporting = Loc("programs_repository")}}};
      // the program keeps its library
      if (form.teach) {
        fixed.rows.push_back({.key = "library",
                              .title = NameText(form.library),
                              .whole = true,
                              .supporting = Loc("templates_teach_library")});
      }
      items.push_back({.key = "repository", .part = std::move(fixed)});
    }
    if (form.when && form.change != urnet::SidecarTemplateDrafts) AddTimes(items, *form.when, open);
    if (HasDrafts(form)) {
      kit::Group drafts;
      AddDraftRows(drafts, form.draft_model, {}, open, PlanActsOf(form));
      items.push_back({.key = "drafts", .part = std::move(drafts)});
    }
    if (form.change == urnet::SidecarTemplateDrafts) {
      items.push_back({.key = "draft-only", .part = kit::Note{Loc("templates_draft_settings")}});
    }
    if (form.whole) return;
    // why the button waits
    const hstring need = NeedOf(form);
    if (!need.empty()) items.push_back({.key = "still", .part = kit::Note{Say("programs_still_needs", InSentence(need))}});
  }
  static bool HasRepositoryProblem(const Form& form) {
    return form.repository_problem && RepositoryProblemWordsOf(form.repository_problem->id).key;
  }
  // Why the repository gets no plan, and the page where that is put right. The form stays as it
  // is filled in.
  void AddRepositoryProblem(std::vector<kit::Item>& items, const urnet::SidecarTemplateRepositoryProblem& problem) {
    const RepositoryProblemWords words = RepositoryProblemWordsOf(problem.id);
    const std::wstring name = InSentence(NameText(problem.name));
    AddSaid(items, "repository-problem",
            words.names == 2   ? Say(words.key, name, InSentence(NameText(problem.other)))
            : words.names == 1 ? Say(words.key, name)
                               : Loc(words.key),
            kit::Tone::Danger);
    kit::Action way;
    if (problem.way_id == urnet::SidecarTemplateRepositoryWayConnections) {
      way = {.label = Loc("templates_repository_connections"), .run = [this] { context().open({"connected_services", ""}); }};
    } else if (problem.way_id == urnet::SidecarTemplateRepositoryWayAccess) {
      way = {.label = Loc("templates_repository_access"), .run = [this, argument = storage::RepositoryArgument(problem.repository_key)] {
               context().open({"ST3", argument});
             }};
    } else {
      return;
    }
    way.plain = true;
    items.push_back({.key = "repository-way", .part = kit::Actions{{std::move(way)}}});
  }
  // The first thing that isn't there.
  static hstring NeedOf(const Form& form) {
    if (!form.when_problem.empty()) return NeedWords(form.when_problem);
    if (form.teach && !(form.repository.empty() && form.repository_name.empty())) {
      if (form.library.empty()) return Loc("templates_teach_library");
      if (form.needs_draft_model) return Loc("templates_drafts");
    }
    return Loc("programs_repository");
  }
  void AddTimes(std::vector<kit::Item>& items, const urnet::SidecarProgramScheduleForm& when, bool open) {
    items.push_back({.key = "when-title", .part = kit::SectionTitle{Loc("programs_when")}});
    items.push_back({.key = "every",
                     .part = kit::Choice{.name = Loc("programs_when"),
                                         .options = {{urnet::SidecarScheduleDaily, Loc("programs_daily")},
                                                     {urnet::SidecarScheduleWeekly, Loc("programs_weekly")},
                                                     {urnet::SidecarScheduleHourly, Loc("programs_hourly")}},
                                         .chosenKey = when.every,
                                         .chosen = [this](const std::string& every) {
                                           Act([every](const Controller& c) { c.setEvery(every); });
                                         }}});
    AddWhen(items, when, open,
            {.time = [this](int64_t hour, int64_t minute) { Act([=](const Controller& c) { c.setTime(hour, minute); }); },
             .day = [this](const std::string& day, bool on) { Act([=](const Controller& c) { c.setDay(day, on); }); },
             .pickHours = [this] { OpenSheet(kHours); }});
    items.push_back({.key = "zone",
                     .part = kit::Group{{{.key = "zone",
                                          .title = Loc("settings_calendar_zone"),
                                          .end = kit::End::Value(when.zone.empty() ? Loc("programs_place_enclave")
                                                                                   : winrt::to_hstring(when.zone))}}}});
  }

  // ---- the sheets ----

  // What is open over the page, where it still has it.
  std::string SheetNow() const {
    if (!shown_) return {};
    if (shown_->file) return kFile;
    if (open_ == kHours) return FormNow() && !shown_->plan ? open_ : std::string();
    if (open_ == kOwn) return FormNow() && FormNow()->change == urnet::SidecarTemplateInstall && !shown_->plan ? open_ : std::string();
    if (open_ == kInstructions) return shown_->plan ? open_ : std::string();
    return CheckNow() ? open_ : std::string();
  }
  const urnet::SidecarTemplateCheck* CheckNow() const {
    if (open_.empty() || !shown_->plan) return nullptr;
    for (const auto& check : ValuesOf(shown_->plan->checks)) {
      if (KeyOf(check) == open_) return &check;
    }
    return nullptr;
  }
  void DrawSheet() { sheet_.Show(root(), context(), SheetNow()); }
  // The person's own repositories by name, in the order of the sdk. The field for one on a git
  // host stands whatever this list's read came to.
  SheetParts OwnSheet(const Form& form) {
    SheetParts parts{.title = Loc("templates_repository_pick"), .leave = Loc("close")};
    parts.items.push_back(PartReadItem("own", form.repositories_read,
                                       {.empty = std::wstring(Loc("templates_repository_pick_none")),
                                        .failed = std::wstring(Loc("storage_repositories_failed"))}));
    kit::Group rows;
    for (const auto& one : ValuesOf(form.repositories)) {
      rows.rows.push_back({.key = "own-" + one.key, .title = NameText(one.name), .whole = true, .press = [this, key = one.key] {
                             Act([key](const Controller& c) { c.setRepository(key); });
                             OpenSheet({});
                           }});
    }
    if (!rows.rows.empty()) parts.items.push_back({.key = "own-rows", .part = std::move(rows)});
    return parts;
  }
  SheetParts SheetOf(const std::string& sheet) {
    if (sheet == kFile) return TemplateFileSheet(*shown_->file);
    if (sheet == kInstructions) {
      SheetParts parts{.title = Loc("agent_prefs_instructions")};
      parts.items.push_back(CodeItem("text", shown_->plan->instructions));
      return parts;
    }
    if (sheet == kHours) {
      const auto& when = *shown_->form->when;
      SheetParts parts{.title = Loc("programs_hourly")};
      parts.items.push_back(PickItem("choices", ValuesOf(when.hour_choices), when.hours, HoursWords, [this](int64_t hours) {
        Act([hours](const Controller& c) { c.setHours(hours); });
        OpenSheet({});
      }));
      return parts;
    }
    if (sheet == kOwn) return OwnSheet(*shown_->form);
    return CheckSheet(*CheckNow());
  }

  const std::shared_ptr<RunLink> link_;
  const std::shared_ptr<ReviewerLink> reviewers_;
  const bool offered_;
  std::optional<Snapshot> shown_;
  // the sheet the person opened, "" for none
  std::string open_;
  ReviewBody first_;
  ReviewBody form_;
  ReviewBody plan_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddTemplates(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers) {
  for (const bool offered : {false, true}) {
    areas.AddScreen(offered ? "T51" : "T50", [link, reviewers, offered](const ScreenContext& context) {
      auto screen = std::make_shared<TemplatesScreen>(context, link, reviewers, offered);
      screen->OpenController();
      return screen;
    });
  }
  const auto add = [&](const char* name, Snapshot sample, const std::string& sheet = {}) {
    const bool offered = sample.form && sample.form->change != urnet::SidecarTemplateInstall;
    AddBotPreview(areas, name, {}, [=](const ScreenContext& context) {
      auto screen = std::make_shared<TemplatesScreen>(context, link, reviewers, offered);
      screen->ShowSample(sample);
      if (!sheet.empty()) screen->OpenSheet(sheet);
      return screen;
    });
  };
  add("programs.templates", SampleTemplates());
  add("programs.template", SampleTemplateForm());
  const auto refused = [&add](const char* name, const char* id, const char* way) {
    Snapshot sample = SampleTemplateForm();
    sample.form->repository = "acme/api";
    sample.form->whole = true;
    urnet::SidecarTemplateRepositoryProblem problem;
    problem.id = id;
    problem.way_id = way;
    problem.name = "GitHub of the northwind team, read and write";
    problem.other = "GitHub";
    sample.form->repository_problem = problem;
    add(name, sample);
  };
  Snapshot own = SampleTemplateForm();
  for (const char* name : {"parser", "The website that two of us write\nand nobody else"}) {
    urnet::SidecarStorageRepository one;
    one.key = "0193f0a2-0000-7000-8000-00000000000" + std::to_string(own.form->repositories ? own.form->repositories->size() : 0);
    one.name = name;
    if (!own.form->repositories) own.form->repositories.emplace();
    own.form->repositories->push_back(std::move(one));
  }
  own.form->repositories_read = SampleRead("content");
  add("programs.template-own", own, kOwn);
  own.form->repository_name = "parser";
  own.form->whole = true;
  add("programs.template-own-picked", own);
  Snapshot none = SampleTemplateForm();
  none.form->repositories_read = SampleRead("empty");
  add("programs.template-own-none", none, kOwn);
  refused("programs.template-connections", urnet::SidecarTemplateRepositoryTwoConnections, urnet::SidecarTemplateRepositoryWayConnections);
  refused("programs.template-access", urnet::SidecarTemplateRepositoryEnclave, urnet::SidecarTemplateRepositoryWayAccess);
  refused("programs.template-host", urnet::SidecarTemplateRepositoryHost, "");
  add("programs.template-plan", SampleTemplatePlan());
  add("programs.template-check", SampleTemplatePlan(), "check:go:staticcheck");
  add("programs.template-file", SampleTemplateFile());
  add("programs.template-blocked", SampleBlockedPlan());
  add("programs.template-installed", SampleTemplateReceipt());
  add("programs.template-update", SampleTemplateUpdate());
  add("programs.template-drafts", SampleTemplateDrafts());
  add("programs.template-teach", SampleTeachForm());
  add("programs.template-teach-plan", SampleTeachPlan());
  add("programs.template-teach-few", SampleTeachTooFew());
  add("programs.template-not-yet", SampleTemplateNotYet());
}

}  // namespace urnw::sidecar::bot
