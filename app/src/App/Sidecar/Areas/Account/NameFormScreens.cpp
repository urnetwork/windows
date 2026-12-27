// The two forms about a network's name that go to the names team (Names.h): claiming one by
// right, and reporting one. What is typed goes to the controller at each change, which says
// what is wrong and whether it can be sent.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <set>
#include <utility>

#include "Localization.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Core/NameWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using kit::hstring;
using pages::Loc;

// How few characters are left before their number shows.
constexpr int64_t kFewLeft = 200;

// ---- a claim by right ----

using Rights = urnet::SidecarNameRightsViewController;
using RightsSnapshot = urnet::SidecarNameRightsSnapshot;
using Fields = urnet::SidecarNameRightsFields;

class NameRightsScreen final : public ControllerScreen<Rights, RightsSnapshot> {
 public:
  explicit NameRightsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("name_rights_title")) {
    OpenWithoutSidecar(
        [locale = urnw::PrimaryLanguage()](const urnet::Api& api) { return api.openSidecarNameRightsViewController(locale); });
  }

 protected:
  void Draw(const RightsSnapshot* snapshot) override {
    now_ = snapshot ? std::optional<RightsSnapshot>(*snapshot) : std::nullopt;
    Redraw();
  }

 private:
  void Edited() {
    fields_.accepted = box_.accepted;
    Act([fields = fields_](const Rights& c) { c.setFields(fields); });
  }

  // One of the form's fields. What is wrong with it is said once the person has left it.
  kit::Item Typed(const char* id, const char* labelKey, std::string Fields::* value, const hstring& hint = {},
                  int lines = 1) {
    const bool wrong = now_->field_id == id && left_.contains(id) && !now_->field_error_id.empty();
    return {.key = id,
            .part = kit::Field{.label = Loc(labelKey),
                               .text = winrt::to_hstring(fields_.*value),
                               .fill = 1,
                               .lines = lines,
                               .enabled = now_->state_id != "sending",
                               .line = wrong ? NameErrorWords(now_->field_error_id) : hint,
                               .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                               .edited =
                                   [this, value](std::string text) {
                                     fields_.*value = std::move(text);
                                     Edited();
                                   },
                               .left =
                                   [this, id] {
                                     // the window's own coming and going says it again
                                     if (left_.insert(id).second) Redraw();
                                   }}};
  }

  void Redraw() {
    std::vector<kit::Item> items;
    if (!now_) {
      items.push_back({.key = "read", .part = kit::Read{.view = ViewOfRead(std::optional<urnet::SidecarReadState>{}, {})}});
      Show(std::move(items));
      page().SetFoot({});
      return;
    }
    if (now_->state_id == "sent") {
      items.push_back({.key = "sent", .part = kit::Words{Loc("name_rights_sent"), kit::WordsUse::Heading}});
      items.push_back(WordsItem("sent-line", Loc("name_rights_sent_line")));
      Show(std::move(items));
      if (now_->case_id.empty()) {
        page().SetFoot({});
      } else {
        page().SetFoot({{.label = Loc("name_open_case"),
                         .run = [open = context().open, id = now_->case_id] { open({kNameCase, id}); }}});
      }
      return;
    }
    items.push_back(WordsItem("line", Loc("name_rights_line")));
    items.push_back(Typed("name", "name_rights_name", &Fields::name));
    kit::Choice ground{.name = Loc("name_rights_ground"), .chosenKey = fields_.ground_id};
    for (const char* id : {"registered", "unregistered", "likeness"}) {
      ground.options.push_back({id, Loc(NameGroundKey(id)), Loc(NameGroundLineKey(id))});
    }
    ground.chosen = [this](const std::string& key) {
      fields_.ground_id = key;
      Edited();
    };
    items.push_back({.key = "ground-title", .part = kit::SectionTitle{Loc("name_rights_ground")}});
    items.push_back({.key = "ground", .part = std::move(ground)});
    if (now_->shows_mark) items.push_back(Typed("mark", "name_rights_mark", &Fields::mark));
    if (now_->shows_number) {
      items.push_back(Typed("mark_office", "name_rights_office", &Fields::mark_office));
      items.push_back(Typed("mark_number", "name_rights_number", &Fields::mark_number));
    }
    items.push_back(Typed("text", "name_rights_text", &Fields::text, {}, 4));
    items.push_back(Typed("links", "name_links", &Fields::links, Loc("name_links_line"), 2));
    items.push_back(NoteItem("no-domain", Loc("name_rights_no_domain")));
    items.push_back(Typed("claimant_name", "name_rights_claimant", &Fields::claimant_name));
    items.push_back(Typed("represents", "name_rights_represents", &Fields::represents));
    items.push_back(Typed("contact_email", "name_rights_email", &Fields::contact_email, Loc("name_rights_email_line")));
    items.push_back(NoteItem("leave-out", Loc("name_rights_leave_out")));
    const bool sending = now_->state_id == "sending";
    AddNameBox(items, box_, !sending, [this] { Edited(); }, [this] { Redraw(); });
    AddSaid(items, "error", NameErrorWords(now_->error_id, now_->retry_at_millis), kit::Tone::Danger);
    Show(std::move(items));
    page().SetFoot({{.label = Loc("name_rights_send"),
                     .run = [this] { Act([](const Rights& c) { c.send(); }); },
                     .enabled = now_->can_send && !sending,
                     .busy = sending}});
  }

  std::optional<RightsSnapshot> now_;
  Fields fields_;
  NameBox box_;
  std::set<std::string> left_;
};

// ---- "Report this name" ----

using Report = urnet::SidecarNameReportViewController;
using ReportSnapshot = urnet::SidecarNameReportSnapshot;

class NameReportScreen final : public ControllerScreen<Report, ReportSnapshot> {
 public:
  explicit NameReportScreen(const ScreenContext& context) : ControllerScreen(context, Loc("name_report")) {
    const std::string& argument = route().argument;
    const size_t end = argument.find(' ');
    OpenWithoutSidecar([place = argument.substr(0, end),
                        name = end == std::string::npos ? std::string{} : argument.substr(end + 1),
                        locale = urnw::PrimaryLanguage()](const urnet::Api& api) {
      return api.openSidecarNameReportViewController(name, place, locale);
    });
  }

 protected:
  void Draw(const ReportSnapshot* snapshot) override {
    now_ = snapshot ? std::optional<ReportSnapshot>(*snapshot) : std::nullopt;
    Redraw();
  }

 private:
  void Edited() {
    Act([text = text_, links = links_, email = email_, accepted = box_.accepted](const Report& c) {
      c.setText(text, links, email, accepted);
    });
  }
  hstring Wrong(const char* id) const {
    return now_->field_id == id && left_.contains(id) ? NameErrorWords(now_->field_error_id) : hstring{};
  }
  std::function<void()> Left(const char* id) {
    return [this, id] {
      if (left_.insert(id).second) Redraw();
    };
  }

  void Redraw() {
    std::vector<kit::Item> items;
    if (!now_) {
      items.push_back({.key = "read", .part = kit::Read{.view = ViewOfRead(std::optional<urnet::SidecarReadState>{}, {})}});
      Show(std::move(items));
      page().SetFoot({});
      return;
    }
    if (now_->state_id == "sent") {
      Show({WordsItem("sent", Loc("name_report_sent"))});
      page().SetFoot({});
      return;
    }
    const bool sending = now_->state_id == "sending";
    if (now_->name_fixed) {
      items.push_back({.key = "name", .part = kit::Words{NameText(now_->name), kit::WordsUse::Heading}});
    } else {
      const hstring wrong = Wrong("name");
      items.push_back({.key = "name",
                       .part = kit::Field{.label = Loc("name_report_name"),
                                          .text = winrt::to_hstring(now_->name),
                                          .fill = 1,
                                          .enabled = !sending,
                                          .line = wrong,
                                          .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                          .exact = true,
                                          .edited =
                                              [this](std::string text) {
                                                Act([text = std::move(text)](const Report& c) { c.setName(text); });
                                              },
                                          .left = Left("name")}});
    }
    kit::Choice what{.name = Loc("name_report_what"), .chosenKey = now_->category_id};
    for (const std::string& id : ValuesOf(now_->category_ids)) {
      if (const char* key = NameReportKey(id)) what.options.push_back({id, Loc(key)});
    }
    what.chosen = [this](const std::string& id) { Act([id](const Report& c) { c.setCategory(id); }); };
    items.push_back({.key = "what-title", .part = kit::SectionTitle{Loc("name_report_what")}});
    items.push_back({.key = "what", .part = std::move(what)});
    items.push_back({.key = "text",
                     .part = kit::Field{.label = Loc("name_report_text"),
                                        .fill = 1,
                                        .lines = 4,
                                        .enabled = !sending,
                                        .line = now_->left_over < kFewLeft ? CountText(now_->left_over) : hstring{},
                                        .edited = [this](std::string text) {
                                          text_ = std::move(text);
                                          Edited();
                                        }}});
    items.push_back(NameLinksField({}, 1, !sending, now_->field_id == "links" && left_.contains("links") ? now_->field_error_id : std::string{},
                                   [this](std::string links) {
                                     links_ = std::move(links);
                                     Edited();
                                   },
                                   Left("links")));
    const hstring wrongEmail = Wrong("contact_email");
    items.push_back({.key = "email",
                     .part = kit::Field{.label = Loc("name_report_email"),
                                        .fill = 1,
                                        .enabled = !sending,
                                        .line = wrongEmail,
                                        .tone = wrongEmail.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .exact = true,
                                        .edited =
                                            [this](std::string email) {
                                              email_ = std::move(email);
                                              Edited();
                                            },
                                        .left = Left("contact_email")}});
    AddNameBox(items, box_, !sending, [this] { Edited(); }, [this] { Redraw(); });
    items.push_back(NoteItem("line", Loc("name_report_line")));
    AddSaid(items, "error", NameErrorWords(now_->error_id), kit::Tone::Danger);
    Show(std::move(items));
    page().SetFoot({{.label = Loc("name_report_send"),
                     .run = [this] { Act([](const Report& c) { c.send(); }); },
                     .enabled = now_->can_send && !sending,
                     .busy = sending}});
  }

  std::optional<ReportSnapshot> now_;
  std::string text_;
  std::string links_;
  std::string email_;
  NameBox box_;
  std::set<std::string> left_;
};

}  // namespace

void AddNameForms(Areas& areas) {
  areas.AddScreen(kNameRights, MakesScreen<NameRightsScreen>());
  areas.AddScreen(kNameReport, MakesScreen<NameReportScreen>());

  RightsSnapshot rights;
  rights.shows_mark = rights.shows_number = true;
  areas.AddPreview("name-rights", {.section = Section::Account, .detail = MakesSample<NameRightsScreen>(rights)});
  rights.state_id = "sent";
  rights.case_id = "c1";
  areas.AddPreview("name-rights-sent", {.section = Section::Account, .detail = MakesSample<NameRightsScreen>(rights)});
  ReportSnapshot report;
  report.name = "northwind";
  report.name_fixed = true;
  report.category_ids = urnet::StringList{"impersonation", "phishing", "hate", "other"};
  report.category_id = "phishing";
  report.left_over = 2'000;
  areas.AddPreview("name-report", {.section = Section::Account, .detail = MakesSample<NameReportScreen>(report)});
}

}  // namespace urnw::sidecar::account
