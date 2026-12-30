// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/SkillsScreen.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/SkillParts.h"
#include "Sidecar/Areas/Programs/SkillSamples.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Areas/Settings/SkillLibrary.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

// the ids that say what T56 is opened on
constexpr char kLink[] = "link";
constexpr char kFile[] = "file";
constexpr char kCopy[] = "copy";
constexpr char kFeatured[] = "featured";
// values that have a line for each of several
constexpr int kManyLines = 3;

// One of the release's five categories; another keeps the release's own word.
hstring CategoryWords(const std::string& name) {
  if (name == "Engineering") return Loc("skills_category_engineering");
  if (name == "Apps and media") return Loc("skills_category_media");
  if (name == "Documents and data") return Loc("skills_category_data");
  if (name == "Business and writing") return Loc("skills_category_writing");
  if (name == "Infrastructure and security") return Loc("skills_category_security");
  return NameText(name);
}

// ---- T54 ----

class SkillsScreen final : public ControllerScreen<urnet::SidecarSkillsViewController, urnet::SidecarSkillsSnapshot> {
 public:
  using Controller = urnet::SidecarSkillsViewController;
  using Snapshot = urnet::SidecarSkillsSnapshot;

  explicit SkillsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("skills_featured")) {}

  void OpenController() {
    Open([search = search_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openSkillsViewController(api);
      if (const std::string words = search->Get(); controller && !words.empty()) controller.setSearch(words);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    // where there are no skills, or none can be got yet, none can be added either; until
    // that is known there is no button that would go again
    const std::string read = snapshot && snapshot->read ? snapshot->read->state : urnet::SidecarReadLoading;
    const bool adds = read != urnet::SidecarReadLoading && read != urnet::SidecarReadUnavailable && !NotYet(*snapshot);
    page().SetAction(adds ? std::optional(kit::Action{.label = Loc("skills_link"),
                                                      .run = [this] { context().open({"T56", ""}); },
                                                      .glyph = L"\xE710"})
                          : std::nullopt);
    std::vector<kit::Item> items;
    if (snapshot) AddImports(items, *snapshot);
    const std::wstring failed{Loc("load_failed")};
    items.push_back(ReadItem(snapshot, {.empty = std::wstring{Loc("skills_none")},
                                        .failed = failed,
                                        .unavailable = {},
                                        .notAllowed = std::wstring{Loc("models_not_allowed")}}));
    if (snapshot && HasContent(*snapshot)) {
      AddRelease(items, *snapshot);
      AddLibrary(items, *snapshot);
    }
    Show(std::move(items));
  }

 private:
  static bool NotYet(const Snapshot& now) { return now.install_state == urnet::SidecarInstallNotYet; }
  // The person's own stand first, whatever became of the release's read.
  void AddImports(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& imports = ValuesOf(now.imports);
    const bool failed = now.imports_read && now.imports_read->state == urnet::SidecarReadFailed;
    if (imports.empty() && !failed) return;
    items.push_back({.key = "mine-title", .part = kit::SectionTitle{Loc("skills_mine")}});
    const std::wstring words{Loc("skills_imports_failed")};
    items.push_back(PartReadItem("imports-read", now.imports_read,
                                 {.empty = {}, .failed = words, .unavailable = {}, .notAllowed = words}));
    if (imports.empty()) return;
    kit::Group group;
    for (const auto& import : imports) {
      group.rows.push_back(ImportRow(import, [this, name = import.name] { context().open({"T57", name}); }));
    }
    items.push_back({.key = "imports", .part = std::move(group)});
  }
  void AddRelease(std::vector<kit::Item>& items, const Snapshot& now) {
    // who has some already knows what they are
    if (NotYet(now)) {
      items.push_back({.key = "intro", .part = kit::Note{Loc("not_available_yet")}});
    } else if (ValuesOf(now.imports).empty()) {
      items.push_back({.key = "intro", .part = kit::Note{Loc("skills_intro")}});
    }
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("skills_search"),
                                         .query = winrt::to_hstring(now.search),
                                         .changed = [this](std::string query) {
                                           search_->Set(query);
                                           Act([query](const Controller& c) { c.setSearch(query); });
                                         }}});
    if (now.match_count == 0) {
      // where SkillHub's stand under it, it speaks of the release's alone
      const char* none = ShowsLibrary(now) ? "skills_none_found" : "search_none_found";
      items.push_back({.key = "none", .part = kit::Note{Say(none, InSentence(now.search))}});
    }
    kit::Sections sections{.totalCount = now.skill_count};
    for (const auto& category : ValuesOf(now.categories)) {
      kit::SectionRows rows{.key = category.name, .title = CategoryWords(category.name)};
      for (const auto& skill : ValuesOf(category.skills)) rows.rows.push_back(RowOf(skill, NotYet(now)));
      if (!rows.rows.empty()) sections.groups.push_back(std::move(rows));
    }
    if (!sections.groups.empty()) items.push_back({.key = "skills", .part = std::move(sections)});
    items.push_back({.key = "release", .part = kit::Note{Loc("skills_folder")}});
  }
  kit::Row RowOf(const urnet::SidecarSkill& skill, bool notYet) {
    return {.key = skill.key,
            .title = NameText(skill.name),
            .supporting = NameText(skill.summary),
            .end = skill.has_update    ? kit::End::Chip(Loc("skills_update_available"), kit::Tone::Info)
                   : skill.is_imported ? kit::End::Go(Loc("programs_imported"))
                   : notYet || skill.price_per_hour_nano_usd == 0
                       // 0 is no price to tell, not one of nothing
                       ? kit::End::Go()
                       : kit::End::Go(PerHourText(skill.price_per_hour_nano_usd)),
            .press = [this, key = skill.key] { context().open({"T55", key}); }};
  }

  // Not without a search, nor where the library isn't on this device.
  static bool ShowsLibrary(const Snapshot& now) {
    return now.library_read && now.library_read->state != urnet::SidecarReadUnavailable;
  }
  // What the search finds in SkillHub's library. Every word of a skill is its author's.
  void AddLibrary(std::vector<kit::Item>& items, const Snapshot& now) {
    if (!ShowsLibrary(now)) return;
    items.push_back({.key = "library-title", .part = kit::SectionTitle{Loc("skill_library_from")}});
    kit::Item read = PartReadItem("library-read", now.library_read,
                                  {.empty = std::wstring{Say("search_none_found", InSentence(now.search))},
                                   .failed = std::wstring{Loc("skill_library_alone_unread")}});
    std::get<kit::Read>(read.part).inCard = true;
    items.push_back(std::move(read));
    kit::Group group;
    for (const auto& skill : ValuesOf(now.library_skills)) group.rows.push_back(RowOf(skill));
    if (!group.rows.empty()) items.push_back({.key = "library", .part = std::move(group)});
  }
  kit::Row RowOf(const urnet::SidecarLibrarySkill& skill) {
    const hstring problem = settings::SkillLibraryProblem(skill.error_id, skill.error_text);
    kit::End end = kit::End::Act({.label = Loc("skills_get"), .run = [this, key = skill.key] {
                                    Act([key](const Controller& c) { c.copyLibrarySkill(key); });
                                  }});
    if (skill.getting) end = kit::End::Busy(Loc("skills_get"));
    if (skill.is_owned) end = kit::End::Value(Loc("skill_library_owned"));
    return {.key = "library-" + skill.key,
            .title = NameText(skill.name),
            .supporting = RowLines({NameText(skill.description),
                                    FactsLine({PathText(skill.repository), NameText(skill.license)}), problem}),
            .end = std::move(end),
            .says = skill.is_owned ? Loc("skill_library_owned") : problem};
  }

  const std::shared_ptr<KeptText> search_ = std::make_shared<KeptText>();
};

// ---- T55 and T56 ----

class SkillGetScreen final
    : public ControllerScreen<urnet::SidecarSkillGetViewController, urnet::SidecarSkillGetSnapshot> {
 public:
  using Controller = urnet::SidecarSkillGetViewController;
  using Snapshot = urnet::SidecarSkillGetSnapshot;

  // `ofRelease`: a skill of the release, by its key.
  SkillGetScreen(const ScreenContext& context, bool ofRelease)
      : ControllerScreen(context, ofRelease ? Loc("skills_featured") : Loc("skills_link")), ofRelease_(ofRelease) {
    SetBody(body_.root());
  }

  void OpenController() {
    if (ofRelease_) {
      Open([key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
        return sidecar.openSkillGetViewController(api, key);
      });
      return;
    }
    std::vector<std::string> ids = route().argument.empty() ? std::vector<std::string>{} : IdsOf(route().argument);
    ids.resize(3);
    Open([ids](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      if (ids[0] == kFile) return sidecar.openSkillFileViewController(api, ids[1], ids[2]);
      if (ids[0] == kCopy) return sidecar.openSkillCopyViewController(api, ids[1], ids[2] == kFeatured);
      return sidecar.openSkillLinkViewController(api, ids[1]);
    });
  }
  // Its values stand as fields.
  void Edit() {
    editing_ = true;
    Redraw();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::wstring failed{Loc("load_failed")};
    std::vector<kit::Item> items{ReadItem(
        snapshot,
        {.empty = failed, .failed = failed, .unavailable = {}, .notAllowed = std::wstring{Loc("models_not_allowed")}})};
    page().SetMenu({});
    if (!shown_ || (shown_->read && !HasContent(*shown_))) {
      page().SetFoot({});
      body_.Show(std::move(items), {});
      return;
    }
    const Snapshot& now = *shown_;
    if (now.skill) {
      SetTitle(NameText(now.skill->name));
    } else if (!now.copy_of.empty()) {
      SetTitle(Loc("copy"));
    }
    if (now.receipt) {
      AddReceipt(items, *now.receipt);
      body_.Show(std::move(items), {});
      return;
    }
    const urnet::SidecarReview review = ReviewNow();
    if (NotYet()) {
      // what the release says of a skill, and no price of what nobody can get. With nothing
      // to read there the sentence is the page
      if (now.skill) {
        AddSkill(items, *now.skill, false);
      } else {
        items.push_back({.key = "not-yet", .part = kit::Note{ReviewProblemWords(review)}});
      }
      body_.Show(std::move(items), now.skill ? ReviewProblem(review) : ReviewProblem());
      page().SetFoot({});
      return;
    }
    if (now.can_link) AddLink(items, now, review);
    if (!now.copy_of.empty()) items.push_back({.key = "copy", .part = kit::Words{Loc("skills_copy")}});
    if (now.skill) AddSkill(items, *now.skill, true);
    AddReviewAsks(items, review, Acts());
    if (now.preview) {
      AddPreview(items, *now.preview, review);
    } else if (IsReviewing(now.review)) {
      items.push_back(ReviewOutline());
    }
    body_.Show(std::move(items), review, AskedOf(now.preview));
    ShowFoot();
  }

 private:
  bool NotYet() const { return shown_->install_state == urnet::SidecarInstallNotYet; }
  urnet::SidecarReview ReviewNow() const { return ReviewOf(shown_->review, shown_->install_state); }
  // Another wrote it: the end of what it holds and reaches is read before it is taken.
  void ShowFoot() {
    if (!shown_ || shown_->receipt || (shown_->read && !HasContent(*shown_))) return;
    kit::Action act = ReviewButton(ReviewNow(), shown_->skill ? Loc("skills_get") : Loc("skills_import"), Acts());
    act.agrees = IsReviewed(ReviewNow());
    std::vector<kit::Action> foot;
    if (!act.label.empty()) foot.push_back(std::move(act));
    body_.Hold(foot);
    page().SetFoot(std::move(foot));
  }
  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.get(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.accept(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  void AddLink(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarReview& review) {
    items.push_back({.key = "link",
                     .part = kit::Field{.label = Loc("skills_paste"),
                                        .text = winrt::to_hstring(now.link),
                                        .enabled = !review.acting,
                                        .line = now.link.empty() || now.link_fits ? hstring{} : Loc("skills_field_unfit"),
                                        .tone = kit::Tone::Danger,
                                        .edited =
                                            [this](std::string link) {
                                              Act([link](const Controller& c) { c.setLink(link); });
                                            },
                                        .entered = [this] { Act([](const Controller& c) { c.review(); }); }}});
  }
  // The release's own card: what it does, at which version, and what it costs where it
  // can be got (`gets`), before anything is read of its source.
  void AddSkill(std::vector<kit::Item>& items, const urnet::SidecarSkill& skill, bool gets) {
    kit::Group group{{{.key = "summary", .title = NameText(skill.summary), .whole = true, .supporting = NameText(skill.detail)},
                      {.key = "repository",
                       .title = PathText(skill.repository),
                       .code = true,
                       .whole = true,
                       .supporting = FactsLine({winrt::to_hstring(skill.commit), DateWords(skill.date)})}}};
    // 0 is no price to tell, not one of nothing: a review tells it, or says what is wrong
    if (gets && skill.price_per_hour_nano_usd != 0) {
      group.rows.push_back({.key = "price",
                            .title = PerHourText(skill.price_per_hour_nano_usd),
                            .whole = true,
                            .supporting = Loc("skills_hour")});
    }
    if (const hstring sites = ListedNames(skill.sites); !sites.empty()) {
      group.rows.push_back({.key = "skill-sites", .title = Loc("skills_runtime"), .supporting = sites});
    }
    items.push_back({.key = "skill", .part = std::move(group)});
    AddSkillFacts(items, "commands", Loc("skills_commands"), skill.commands);
    AddLicences(items, skill.licences);
    if (!gets) return;
    // its values are the release's: with others it is a copy, which says so first
    page().SetMenu({{.label = Loc("change"), .run = [this, key = skill.key] {
                       context().open({"T56", ArgumentOf({kCopy, key, kFeatured})});
                     }}});
  }
  static hstring ListedNames(const std::optional<urnet::StringList>& names) {
    std::vector<hstring> texts;
    for (const std::string& name : ValuesOf(names)) texts.push_back(PathText(name));
    return FactsLine(texts);
  }
  void AddPreview(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview, const urnet::SidecarReview& review) {
    const bool open = !review.acting && !review.reviewing;
    if (preview.values) items.push_back({.key = "source", .part = kit::Group{{SourceRow(*preview.values)}}});
    // one without commands of its own says here what it is
    const bool plain = !shown_->skill || ValuesOf(shown_->skill->commands).empty();
    items.push_back({.key = "values-title", .part = kit::SectionTitle{Loc(plain ? "skills_what" : "programs_how")}});
    kit::Group values = ValuesOfPreview(preview);
    const auto& fields = ValuesOf(shown_->fields);
    const bool edits = !fields.empty() && (editing_ || shown_->changed);
    if (!fields.empty() && !edits) {
      values.rows.push_back(
          {.key = "change", .title = Loc("change"), .end = kit::End::Go(), .enabled = open, .press = [this] { Edit(); }});
    }
    items.push_back({.key = "values", .part = std::move(values)});
    if (edits) {
      for (const auto& field : fields) items.push_back(FieldOf(field, open));
    }
    AddItems(items, preview, open && !fields.empty());
    AddOffer(items, preview);
    AddSetup(items, preview);
    AddReach(items, preview.reach);
  }
  kit::Item FieldOf(const urnet::SidecarSkillField& typed, bool open) {
    const bool many = typed.key == urnet::SidecarSkillFieldSetupHosts || typed.key == urnet::SidecarSkillFieldRuntimeHosts ||
                      typed.key == urnet::SidecarSkillFieldEnv;
    return {.key = "field:" + typed.key,
            .part = kit::Field{.label = SkillFieldWords(typed.key),
                               .text = winrt::to_hstring(typed.text),
                               .lines = many ? kManyLines : 1,
                               .enabled = open,
                               .line = typed.fits ? hstring{} : Loc("skills_field_unfit"),
                               .tone = kit::Tone::Danger,
                               .edited = [this, key = typed.key](std::string text) {
                                 Act([=](const Controller& c) { c.setField(key, text); });
                               }}};
  }
  // What is in the source, by kind. One that can't be imported says why, and has no
  // switch.
  void AddItems(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview, bool open) {
    kit::Sections sections{.totalCount = preview.item_count};
    for (const auto& group : ValuesOf(preview.groups)) {
      kit::SectionRows rows{.key = "kind:" + group.kind, .title = ItemKindWords(group.kind)};
      for (const auto& item : ValuesOf(group.items)) {
        rows.urgent = rows.urgent || item.blocked;
        rows.rows.push_back(
            {.key = "item:" + item.key,
             .title = NameText(item.name),
             .whole = true,
             .supporting = FactsLine({PathText(item.folder), NameText(item.reason),
                                      item.swap_key.empty() ? hstring{} : Loc("skills_swaps")}),
             .end = item.blocked ? kit::End::Value(Loc("templates_unavailable"))
                                 : kit::End::Switch(item.enabled,
                                                    [this, key = item.key](bool on) {
                                                      Act([=](const Controller& c) { c.setItem(key, on); });
                                                    }),
             .enabled = item.blocked || open});
      }
      if (!rows.rows.empty()) sections.groups.push_back(std::move(rows));
    }
    if (!sections.groups.empty()) items.push_back({.key = "items", .part = std::move(sections)});
  }
  void AddReceipt(std::vector<kit::Item>& items, const urnet::SidecarSkillReceipt& receipt) {
    const bool waits = receipt.phase == urnet::SidecarSkillPhaseApproval;
    items.push_back({.key = "receipt",
                     .part = kit::Group{{{.key = "receipt",
                                          .title = PhaseWords(receipt.phase),
                                          .whole = true,
                                          .supporting = waits ? Loc("bot_run_approval_elsewhere") : hstring{}}}}});
    page().SetFoot({{.label = Loc("skills_open"), .run = [go = context(), name = receipt.name] {
                       go.back();
                       go.open({"T57", name});
                     }}});
  }
  void Redraw() {
    if (!shown_) return;
    const Snapshot now = *shown_;
    Draw(&now);
  }

  const bool ofRelease_;
  std::optional<Snapshot> shown_;
  bool editing_ = false;
  ReviewBody body_{[this] { ShowFoot(); }};
};

}  // namespace

void AddSkills(Areas& areas) {
  areas.AddScreen("T54", [](const ScreenContext& context) {
    auto screen = std::make_shared<SkillsScreen>(context);
    screen->OpenController();
    return screen;
  });
  for (const bool ofRelease : {false, true}) {
    areas.AddScreen(ofRelease ? "T55" : "T56", [ofRelease](const ScreenContext& context) {
      auto screen = std::make_shared<SkillGetScreen>(context, ofRelease);
      screen->OpenController();
      return screen;
    });
  }
  AddBotPreview(areas, "programs.skills", {}, MakesSample<SkillsScreen>(SampleSkills()));
  AddBotPreview(areas, "programs.skills-failed", {}, MakesSample<SkillsScreen>(SampleFailedSkills()));
  AddBotPreview(areas, "programs.skills-not-yet", {}, MakesSample<SkillsScreen>(SampleSkillsNotYet()));
  const auto addSearch = [&areas](const char* name, const char* state) {
    AddBotPreview(areas, name, {}, MakesSample<SkillsScreen>(SampleSkillSearch(state)));
  };
  addSearch("programs.skills-library", urnet::SidecarReadContent);
  addSearch("programs.skills-library-loading", urnet::SidecarReadLoading);
  addSearch("programs.skills-library-none", urnet::SidecarReadEmpty);
  addSearch("programs.skills-library-failed", urnet::SidecarReadFailed);
  addSearch("programs.skills-library-away", urnet::SidecarReadUnavailable);
  const auto add = [&areas](const char* name, urnet::SidecarSkillGetSnapshot sample, bool edits = false) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), edits](const ScreenContext& context) {
      auto screen = std::make_shared<SkillGetScreen>(context, sample.skill.has_value());
      screen->ShowSample(sample);
      if (edits) screen->Edit();
      return screen;
    });
  };
  add("programs.skill", SampleSkillGet());
  add("programs.skill-review", SampleSkillReview());
  add("programs.skill-link", SampleSkillLink());
  add("programs.skill-found", SampleSkillFound());
  add("programs.skill-fields", SampleSkillFound(), true);
  add("programs.skill-done", SampleSkillReceipt());
  add("programs.skill-not-yet", SampleSkillNotYet());
  add("programs.skill-link-not-yet", SampleSkillLinkNotYet());
}

}  // namespace urnw::sidecar::bot
