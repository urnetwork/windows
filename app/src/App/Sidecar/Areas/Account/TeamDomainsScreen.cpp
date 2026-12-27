// The Team's own domains (TM9): each with whether the network holds it, and on its page
// the records to copy to where it was bought. A domain's mail records are Burner's page.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Burner/BurnerRules.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamDomainsViewController;
using Snapshot = urnet::SidecarTeamDomainsSnapshot;
using Domain = urnet::SidecarTeamDomainRow;
using Record = urnet::SidecarTeamDomainRecord;
using Form = urnet::SidecarTeamDomainForm;
using DomainAct = urnet::SidecarTeamDomainAct;
using kit::hstring;
using pages::Loc;

hstring StateWords(const Domain& domain) {
  if (domain.state_id == urnet::SidecarTeamDomainVerified) return Loc("burner_cleanup_verified");
  if (domain.state_id == urnet::SidecarTeamDomainFailing) {
    return Say("team_domain_failing", InSentence(DayText(domain.drop_millis)));
  }
  if (domain.state_id == urnet::SidecarTeamDomainMissing) return Loc("team_domain_missing");
  return Loc("team_people_pending");
}

// Segoe Fluent's CheckMark
constexpr const wchar_t* kGlyphCheck = L"\xE73E";

hstring UseWords(const std::string& id) {
  if (id == urnet::SidecarTeamRecordOwnership) return Loc("team_record_ownership");
  if (id == urnet::SidecarTeamRecordCertificate) return Loc("team_record_certificate");
  return Loc("team_record_mail");
}

class TeamDomainsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamDomainsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_custom_domain")), open_(route().argument) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamDomainsViewController(api); });
  }

  bool FocusRow(const Route& closed) override { return column_.FocusRow(closed); }

 protected:
  void Mark(const std::string& rowKey) override { column_.Mark(rowKey); }

  void Draw(const Snapshot* snapshot) override {
    const bool shown = snapshot && HasContent(*snapshot);
    domains_ = shown ? ValuesOf(snapshot->domains) : std::vector<Domain>{};
    check_ = snapshot ? snapshot->check : std::nullopt;
    mayChange_ = snapshot && snapshot->change_reason_id.empty();

    std::vector<kit::Item> items;
    ReadWords words = TeamReadWords(snapshot ? snapshot->read : std::nullopt, Loc("compute_breakdown_empty"));
    // the network may be no Team
    words.failed = std::wstring(Loc("something_went_wrong"));
    items.push_back(ReadItem(snapshot, std::move(words)));
    std::vector<kit::Row> rows;
    for (const Domain& domain : domains_) {
      rows.push_back({.key = domain.domain,
                      .title = NameText(domain.domain),
                      .supporting = StateWords(domain),
                      .end = kit::End::Go(),
                      .press = [this, name = domain.domain] {
                        open_ = name;
                        DrawOpen();
                      }});
    }
    if (!rows.empty()) items.push_back({.key = "domains", .part = kit::Group{std::move(rows)}});
    if (shown && !snapshot->whole) items.push_back(NoteItem("verified-only", Loc("team_domains_verified_only")));
    column_.Show(std::move(items));

    // what a plan allows is said once the plan was read
    const std::string reason = snapshot ? snapshot->change_reason_id : urnet::SidecarTeamNotUnread;
    if (reason != urnet::SidecarTeamNotRole && reason != urnet::SidecarTeamNotUnread) {
      column_.SetWords(TeamReason(reason));
      page().SetFoot({{.label = Loc("team_domain_add"),
                       .run = [this] { Act([](const Controller& c) { c.openAdd(); }); },
                       .enabled = mayChange_ && !snapshot->full}});
    } else {
      column_.SetWords({});
      page().SetFoot({});
    }
    // one whose list isn't read yet stays the one to open
    if (shown) DrawOpen();
    ShowForm(snapshot && snapshot->form ? &*snapshot->form : nullptr);
    ShowRemoval(snapshot && snapshot->removal ? &*snapshot->removal : nullptr);
  }

 private:
  void DrawOpen() {
    for (const Domain& domain : domains_) {
      if (domain.domain != open_) continue;
      ShowDomain(domain);
      return;
    }
    // a list that no longer has it: removed here, or by someone else
    open_.clear();
    CloseInner();
  }

  void ShowDomain(const Domain& domain) {
    const std::string name = domain.domain;
    OpenInner(name, NameText(name), [this] {
      open_.clear();
      CloseInner();
    });
    std::vector<kit::Item> items;
    items.push_back({.key = "ownership", .part = kit::Group{{OwnershipRow(domain)}}});
    AddMailWay(items, domain);
    std::vector<kit::Row> records;
    for (const Record& record : ValuesOf(domain.records)) {
      records.push_back(CopyRow(record.type + " " + record.name + " " + record.value, UseWords(record.use_id),
                                NameText(record.type + " " + record.name),
                                [this, value = record.value] { Copy(winrt::to_hstring(value)); }));
    }
    if (!records.empty()) items.push_back({.key = "records", .part = kit::Group{std::move(records)}});
    if (domain.records_unread) items.push_back(NoteItem("unread", Loc("team_domain_records_unread")));
    if (mayChange_) {
      if (domain.state_id == urnet::SidecarTeamDomainVerified) {
        items.push_back({.key = "mail",
                         .part = kit::Group{{{.key = "mail",
                                              .title = Loc("burner_records_title"),
                                              .end = kit::End::Go(),
                                              .press = [this, name] { context().open({burner::place::kRecords, name}); }}}}});
      }
      items.push_back({.key = "remove",
                       .part = kit::Group{{{.key = "remove",
                                            .title = Loc("remove"),
                                            .end = kit::End::Go(),
                                            .press = [this, name] {
                                              Act([name](const Controller& c) { c.openRemoval(name); });
                                            }}}}});
    }
    ShowInner(std::move(items));
  }

  // How the domain's mail is signed: one delegated zone that we keep up to date, or a record
  // for each key. The records under it are the chosen way's.
  void AddMailWay(std::vector<kit::Item>& items, const Domain& domain) {
    const auto& ways = ValuesOf(domain.mail_way_ids);
    if (ways.empty()) return;
    const bool zone = domain.mail_way_id == urnet::SidecarTeamMailZone;
    items.push_back({.key = "mail-way-title", .part = kit::SectionTitle{Loc("team_mail_way")}});
    kit::Choice choice{.name = Loc("team_mail_way"),
                       .chosenKey = domain.mail_way_id,
                       .chosen = [this, name = domain.domain](const std::string& way) {
                         Act([name, way](const Controller& c) { c.setMailWay(name, way); });
                       }};
    for (const std::string& way : ways) {
      if (way == urnet::SidecarTeamMailZone) choice.options.push_back({way, Loc("team_mail_way_zone")});
      if (way == urnet::SidecarTeamMailNames) choice.options.push_back({way, Loc("team_mail_way_names")});
    }
    items.push_back({.key = "mail-way", .part = std::move(choice)});
    items.push_back(NoteItem("mail-way-note", Loc(zone ? "team_mail_way_zone_note" : "team_mail_way_names_note")));
    if (domain.zone_set) {
      items.push_back({.key = "zone-set",
                       .part = kit::Group{{{.key = "zone-set",
                                            .title = Loc("team_mail_zone_set"),
                                            .whole = true,
                                            .glyph = kGlyphCheck}}}});
    }
  }

  // Whether the network holds the domain, and when that was last looked at.
  kit::Row OwnershipRow(const Domain& domain) {
    const bool checked = check_ && check_->domain == domain.domain;
    const bool checking = checked && check_->state_id == urnet::SidecarTeamStepSending;
    kit::Row row{.key = "ownership", .title = StateWords(domain), .whole = true};
    if (checked) row.supporting = RefusalText(check_->error_id, check_->error_message);
    if (row.supporting.empty() && 0 < domain.check_millis) {
      row.supporting = Say("burner_records_checked", InSentence(AgoText(domain.check_millis)));
    }
    if (checking) {
      row.supporting = Loc("burner_check_checking");
      row.end = kit::End::Busy(row.supporting);
    } else if (mayChange_) {
      row.end = kit::End::Act({.label = Loc("burner_records_check"), .run = [this, name = domain.domain] {
                                 Act([name](const Controller& c) { c.checkNow(name); });
                               }});
    }
    return row;
  }

  void ShowForm(const Form* form) {
    if (!form || form->state_id == urnet::SidecarTeamStepDone) {
      form_.Close();
      return;
    }
    const int64_t id = form->id;
    const bool sending = form->state_id == urnet::SidecarTeamStepSending;
    SheetParts parts = ActParts(Loc("team_domain_add"),
                                {.label = Loc("add"),
                                 .run = [this, id] { Act([id](const Controller& c) { c.add(id); }); },
                                 .enabled = form->can_send,
                                 .busy = sending});
    parts.items.push_back(
        {.key = "domain",
         .part = kit::Field{.label = Loc("team_custom_domain"),
                            .text = winrt::to_hstring(form->domain),
                            .fill = id,
                            .enabled = !sending,
                            .wrong = !form->domain_error_id.empty(),
                            .edited =
                                [this, id](std::string text) {
                                  Act([id, text = std::move(text)](const Controller& c) { c.setDomain(id, text); });
                                },
                            // an address is judged once the person has left the field
                            .left = [this, id] { Act([id](const Controller& c) { c.leaveDomain(id); }); }}});
    parts.items.push_back(NoteItem("next", Loc("team_domain_add_note")));
    AddSaid(parts.foot, "why", TeamReason(form->send_reason_id), kit::Tone::Neutral);
    AddSaid(parts.foot, "refused", RefusalText(form->error_id, form->error_message), kit::Tone::Danger);
    form_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.closeAdd(id); }); });
  }

  // Asked once before a domain goes; what is lost with it is said in full.
  void ShowRemoval(const DomainAct* removal) {
    if (!removal || removal->state_id == urnet::SidecarTeamStepDone) {
      removal_.Close();
      return;
    }
    const int64_t id = removal->id;
    const bool failed = removal->state_id == urnet::SidecarTeamStepFailed;
    kit::Action act;
    if (!failed) {
      act = {.label = Loc("remove"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmRemoval(id); }); },
             .danger = true,
             .busy = removal->state_id == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(Say("models_remove_title", InSentence(removal->domain)), std::move(act));
    if (failed) {
      AddSaid(parts.items, "failed", RefusalText(removal->error_id, removal->error_message), kit::Tone::Danger);
    } else {
      parts.items.push_back(WordsItem("effect", Loc("team_domain_remove_effect")));
    }
    removal_.Show(root(), context(), std::move(parts),
                  [this, id] { Act([id](const Controller& c) { c.cancelRemoval(id); }); });
  }

  FootedColumn column_;
  std::vector<Domain> domains_;
  std::optional<DomainAct> check_;
  bool mayChange_ = false;
  // the domain whose page is open, "" for none
  std::string open_;
  // last, so they close while what they draw still stands
  SheetSlot form_;
  SheetSlot removal_;
};

// ---- to look at with no account ------------------------------------------------

Domain SampleDomain(const std::string& name, const char* state) {
  Domain domain;
  domain.domain = name;
  domain.state_id = state;
  domain.check_millis = 1'766'000'000'000;
  domain.drop_millis = 1'766'900'000'000;
  Record ownership;
  ownership.use_id = urnet::SidecarTeamRecordOwnership;
  ownership.type = "TXT";
  ownership.name = "_urnetwork." + name;
  ownership.value = "ur-verify=2f6c1b7e88f17a4f";
  Record certificate;
  certificate.use_id = urnet::SidecarTeamRecordCertificate;
  certificate.type = "CNAME";
  certificate.name = "_acme-challenge." + name;
  certificate.value = "2f6c1b7e.example.com";
  domain.records = urnet::SidecarTeamDomainRecordList{ownership, certificate};
  return domain;
}

Domain SampleZone() {
  Domain domain = SampleDomain("northwind.example", urnet::SidecarTeamDomainVerified);
  domain.mail_way_ids = urnet::StringList{urnet::SidecarTeamMailZone, urnet::SidecarTeamMailNames};
  domain.mail_way_id = urnet::SidecarTeamMailZone;
  domain.zone_set = true;
  Record zone;
  zone.use_id = urnet::SidecarTeamRecordMailZone;
  zone.type = "NS";
  zone.name = "_domainkey.northwind.example";
  zone.value = "ns1.example.com";
  domain.records->push_back(zone);
  return domain;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.whole = true;
  snapshot.domains = urnet::SidecarTeamDomainRowList{
      SampleDomain("northwind.example", urnet::SidecarTeamDomainVerified),
      SampleDomain("mail.a-longer-name-for-the-second-domain.northwind.example", urnet::SidecarTeamDomainFailing),
      SampleDomain("new.example", urnet::SidecarTeamDomainMissing)};
  return snapshot;
}

}  // namespace

void AddTeamDomains(Areas& areas) {
  areas.AddScreen(kTeamDomains, MakesScreen<TeamDomainsScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, const std::string& open = {}) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamDomainsScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamDomains, open}}});
  };
  add("team-domains", Sample());
  add("team-domain", Sample(), "northwind.example");
  Snapshot zone = Sample();
  zone.domains->front() = SampleZone();
  add("team-domain-mail-zone", std::move(zone), "northwind.example");
  Snapshot adds = Sample();
  adds.form = Form{};
  adds.form->id = 1;
  adds.form->state_id = urnet::SidecarTeamStepEdit;
  add("team-domain-add", std::move(adds));
  Snapshot removes = Sample();
  removes.removal = DomainAct{};
  removes.removal->id = 1;
  removes.removal->domain = "northwind.example";
  removes.removal->state_id = urnet::SidecarTeamStepConfirm;
  add("team-domain-remove", std::move(removes));
  // a network that is no Team, from the page Account
  Snapshot own = Sample();
  own.whole = false;
  own.domains = urnet::SidecarTeamDomainRowList{SampleDomain("northwind.example", urnet::SidecarTeamDomainVerified),
                                                SampleDomain("new.example", urnet::SidecarTeamDomainMissing)};
  for (const auto& [name, open] : {std::pair{"own-domains", ""}, std::pair{"own-domain", "northwind.example"}}) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamDomainsScreen>(own),
                            .at = {{"account", ""}, {kTeamDomains, open}}});
  }
}

}  // namespace urnw::sidecar::account
