// Burner settings (B21): whether the network's mail is on, which an Owner or Admin turns off
// for all of it and on again, whether this device receives it, its indexer and mail tools,
// and its domains with what each needs; one domain's records with its set up and its policy;
// and Fix (B22), which says what it changes and changes it a step at a time.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/AllowedDomains.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/PasskeyPlugin.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using RecordsMail = urnet::SidecarMailRecordsViewController;
using RecordsSnapshot = urnet::SidecarMailRecordsSnapshot;
using Record = urnet::SidecarMailDnsRecord;
using Domain = urnet::SidecarMailDomainRow;

// ---- words ---------------------------------------------------------------------

hstring ActText(const RecordsSnapshot& now) {
  return TaskText(
      now.task, [&now](std::string_view errorId) { return RecordsRefusalKey(errorId, now.others); },
      "burner_group_write_unknown");
}

hstring PromptText(const Domain& row) {
  const char* key = DomainPromptKey(row.prompt_id);
  if (row.prompt_id == urnet::SidecarMailDomainFix) return Say(key, std::wstring{CountText(row.fix_count)});
  if (row.prompt_id == urnet::SidecarMailDomainOnDevice) {
    return Say(key, row.device.empty() ? std::wstring{Loc("burner_provider_other_device")} : InSentence(row.device));
  }
  return Loc(key);
}

hstring CheckedText(const Domain& row) {
  return 0 < row.checked_millis ? Say("burner_records_checked", InSentence(MailTime(row.checked_millis, {})))
                                : hstring{};
}

// A record's short name, and what it does.
std::pair<hstring, hstring> PurposeText(const std::string& purposeId) {
  const auto [name, line] = PurposeParts(winrt::to_string(Loc(RecordPurposeKey(purposeId))));
  return {winrt::to_hstring(name), winrt::to_hstring(line)};
}

hstring EventText(const urnet::SidecarMailDnsEvent& event) {
  const char* key = RecordEventKey(event.action_id);
  const bool staged = event.action_id == urnet::SidecarMailRecordEventManaged ||
                      event.action_id == urnet::SidecarMailRecordEventHeld;
  return staged ? Say(key, std::wstring{AddressText(event.stage)}) : Loc(key);
}

hstring HoldText(const urnet::SidecarMailPolicy& policy) {
  const char* key = PolicyHoldKey(policy.hold_id);
  if (policy.hold_id != urnet::SidecarMailPolicyHoldUnsigned) return WordsOf(key);
  return Say(key, std::wstring{CountText(policy.hold_count)}, std::wstring{AddressText(policy.hold_network)});
}

class RecordsScreen final : public ControllerScreen<RecordsMail, RecordsSnapshot> {
 public:
  explicit RecordsScreen(const ScreenContext& context)
      : ControllerScreen(context, context.route.argument.empty() ? Loc("burner_settings")
                                                                 : AddressText(context.route.argument)),
        domain_(route().argument) {}

  void Connect() {
    Open([domain = domain_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      RecordsMail mail = sidecar.openMailRecordsViewController(api);
      if (mail && !domain.empty()) mail.showDomain(domain);
      return mail;
    });
    if (!domain_.empty()) return;
    allowedMail_ = &Hold<AllowedMail, AllowedSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailAllowedViewController(api); },
        [this](const AllowedSnapshot* snapshot) { ShowAllowed(snapshot); });
    Hold<urnet::SidecarBrowsersViewController, urnet::SidecarBrowsersSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openBrowsersViewController(api); },
        [this](const urnet::SidecarBrowsersSnapshot* snapshot) {
          fillsBrowsers_ = snapshot && snapshot->blocked != urnet::SidecarBrowsersBlockedApp;
          if (drawn_) Redraw();
        });
  }

  void ShowAllowed(const AllowedSnapshot* snapshot) {
    allowed_ = snapshot ? std::optional<AllowedSnapshot>(*snapshot) : std::nullopt;
    if (drawn_) Redraw();
  }

  void Draw(const RecordsSnapshot* snapshot) override {
    drawn_ = snapshot != nullptr;
    if (!snapshot) {
      held_.can_turn_off = false;
      CloseTurnOffAsk();
      page().SetFoot({});
      record_.reset();
      sheet_.Close();
      std::vector<kit::Item> items;
      if (domain_.empty()) AddMailRows(items, {});
      items.push_back(ReadItem(nullptr, {}));
      Show(std::move(items));
      return;
    }
    // every snapshot is taken, for its lists are only what changed
    held_ = *snapshot;
    CloseTurnOffAsk();
    domains_.Take(snapshot->domain_list, snapshot->domains);
    if (snapshot->page) records_.Take(snapshot->page->record_list, snapshot->page->records);
    CopyStep();
    Redraw();
  }

 private:
  bool IsBusy() const { return IsRunning(held_.task); }
  // for the network, also in the place of what another device left
  bool IsTurningOn() const {
    return IsBusy() && (held_.act == urnet::SidecarMailRecordsActTurnOn ||
                        held_.act == urnet::SidecarMailRecordsActStartAgain);
  }

  void Redraw() {
    ReadWords words;
    words.empty = Localized("burner_records_empty");
    words.failed = Localized("load_failed");
    std::vector<kit::Item> items;
    // what Fix came to is said where it was pressed
    if (!held_.fix) AddSaid(items, "said", ActText(held_), kit::Tone::Caution);
    if (domain_.empty()) {
      AddMailRows(items, held_);
      if (!HasContent(held_) || held_.can_search || !domains_.rows().empty()) {
        items.push_back({.key = "domains-title", .part = kit::SectionTitle{.text = Loc("burner_records_title")}});
      }
      items.push_back(ReadItem(&held_, words));
      if (HasContent(held_)) AddDomains(items);
      AddAllowed(items);
    } else {
      items.push_back(ReadItem(&held_, words));
      if (held_.page) {
        AddDomain(items, *held_.page);
      } else if (HasContent(held_)) {
        items.push_back(MessageItem("gone", Loc("burner_records_empty")));
      }
    }
    DrawFoot();
    Show(std::move(items));
    DrawSheet();
  }

  // The domains that this device sends to all the same, by a read of their own. Where the
  // person may not see them or the store is locked, the page above says so.
  void AddAllowed(std::vector<kit::Item>& items) {
    if (!allowed_ || !HasContent(held_)) return;
    const auto act = [this](std::function<void(const AllowedMail&)> action) {
      if (allowedMail_) allowedMail_->Act(std::move(action));
    };
    AddAllowedDomains(items, *allowed_,
                      {.key = "allowed-read",
                       .part = kit::Read{.view = ViewOf(allowed_->read, AllowedWords()),
                                         .retry = [act] { act([](const AllowedMail& mail) { mail.refresh(); }); },
                                         .inCard = true}},
                      [act](const std::string& domain) { act([domain](const AllowedMail& mail) { mail.end(domain); }); });
  }

  // ---- B21: whether the mail is on, and each domain with what it needs ----

  void AddMailRows(std::vector<kit::Item>& items, const RecordsSnapshot& now) {
    std::vector<kit::Row> rows;
    if (now.turned_off) {
      // everybody hears who did it, and who can't undo it hears who can
      const char* ask = TurnedOffAskKey(now.can_turn_on || IsTurningOn());
      rows.push_back({.key = "mail-on",
                      .title = Loc("burner_mail_turned_off"),
                      .supporting = ask ? Loc(ask) : hstring{}});
    } else {
      rows.push_back({.key = "mail-on",
                      .title = Loc(NetworkMailKey(now.mail_state)),
                      .supporting = now.unfinished ? LeftText(*now.unfinished) : hstring{}});
    }
    if (now.here_state == urnet::SidecarMailHereOn || now.here_state == urnet::SidecarMailHereOff) {
      rows.push_back(HereRow(now));
    }
    rows.push_back({.key = place::kIndexer,
                    .title = Loc("burner_indexer"),
                    .end = kit::End::Go(now.receiver ? NameText(now.receiver->name) : hstring{}),
                    .press = [this] { context().open({place::kIndexer}); }});
    rows.push_back({.key = place::kMailTools,
                    .title = Loc("burner_mail_tools"),
                    .end = kit::End::Go(),
                    .press = [this] { context().open({place::kMailTools}); }});
    items.push_back({.key = "mail", .part = kit::Group{std::move(rows)}});
    AddLoginRows(items);
    const bool turningOff = IsBusy() && now.act == urnet::SidecarMailRecordsActTurnOff;
    if (now.can_turn_off || turningOff) {
      items.push_back({.key = "turn-off-network",
                       .part = kit::Actions{{{.label = Loc("burner_mail_turn_off_network"),
                                              .run = [this] { AskToTurnOffNetwork(); },
                                              .danger = true,
                                              .busy = turningOff}}}});
    }
  }

  // Where the logins are used outside of the app: in any program, in Windows' own passkey
  // window, and in web browsers.
  void AddLoginRows(std::vector<kit::Item>& items) {
    std::vector<kit::Row> rows{{.key = place::kQuickLogin,
                                .title = Loc("quick_login_title"),
                                .supporting = Loc("quick_login_line"),
                                .end = kit::End::Go(),
                                .press = [this] { context().open({place::kQuickLogin}); }}};
    if (PasskeyPlugin::Current()) {
      rows.push_back({.key = place::kPasskeysInWindows,
                      .title = Loc("passkey_system_title"),
                      .supporting = Loc("passkey_system_line"),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({place::kPasskeysInWindows}); }});
    }
    if (fillsBrowsers_) {
      rows.push_back({.key = place::kBrowsers,
                      .title = Loc("browsers_title"),
                      .supporting = Loc("browsers_line"),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({place::kBrowsers}); }});
    }
    items.push_back({.key = "logins", .part = kit::Group{std::move(rows)}});
  }

  // What the question says of the network's own domains, whose MX records the person keeps.
  hstring WithDomains(hstring note, const char* domains) const {
    const std::string named = OwnDomainsText(ValuesOf(held_.own_domains));
    if (named.empty()) return note;
    return note + L"\n\n" + Say(domains, InSentence(named));
  }

  void AskToTurnOffNetwork() {
    asksTurnOff_ = Ask({.title = Loc("burner_mail_turn_off_network_ask"),
                       .text = WithDomains(Loc("burner_mail_turn_off_network_note") + L"\n\n" +
                                               Loc("burner_mail_turn_off_network_waiting"),
                                           "burner_mail_turn_off_network_domains"),
                       .action = {.label = Loc("turn_off"),
                                  .run = [this] { Act([](const RecordsMail& mail) { mail.turnOffMail(); }); },
                                  .danger = true}});
  }

  // Another device turned it off, or the person may no more: there is nothing to answer.
  void CloseTurnOffAsk() {
    if (held_.can_turn_off || !asksTurnOff_) return;
    if (const auto open = std::exchange(asksTurnOff_, nullptr).get()) open.Hide();
  }

  void AskToTurnOnAgain() {
    Ask({.title = Loc("burner_mail_turn_on_again"),
         .text = WithDomains(Loc("burner_mail_turn_on_again_note"), "burner_mail_turn_on_again_domains"),
         .action = {.label = Loc("burner_mail_turn_on_again"),
                    .run = [this] { Act([](const RecordsMail& mail) { mail.turnOnMail(); }); }}});
  }

  // Mail on this device alone, where it is on or the person turned it off.
  kit::Row HereRow(const RecordsSnapshot& now) {
    const bool on = now.here_state == urnet::SidecarMailHereOn;
    const bool taking = IsBusy() && now.act == urnet::SidecarMailRecordsActReceiveHere;
    if (now.can_receive_here || taking) return ReceiveRow(now, taking);
    const bool turning = IsBusy() && (now.act == urnet::SidecarMailRecordsActHereOff ||
                                      now.act == urnet::SidecarMailRecordsActHereOn);
    const hstring title = Loc("storage_on_this_device");
    return {.key = "here",
            .title = title,
            .supporting = on ? StartsAtText(now.starts_at_millis) : Loc(OffHereKey(now.others)),
            .end = turning ? kit::End::Busy(title)
                           : kit::End::Switch(on,
                                              [this](bool turnOn) {
                                                if (turnOn) {
                                                  Act([](const RecordsMail& mail) { mail.turnOnHere(); });
                                                } else {
                                                  AskToTurnOffHere();
                                                }
                                              }),
            .enabled = turning || now.can_turn_on_here || now.can_turn_off_here};
  }

  // In the place of the switch, where the device that has the mail can't be reached: this
  // one can take over from one that is gone for good.
  kit::Row ReceiveRow(const RecordsSnapshot& now, bool taking) {
    const hstring label = Loc("burner_mail_receive_here");
    return {.key = "here",
            .title = Loc("storage_on_this_device"),
            .supporting = Loc(OffHereKey(now.others)),
            .end = taking ? kit::End::Busy(label)
                          : kit::End::Act({.label = label, .run = [this] { AskToReceiveHere(); }, .enabled = !IsBusy()})};
  }

  // The mail and the addresses of the other device don't come along.
  void AskToReceiveHere() {
    const hstring title = Loc("burner_mail_receive_here");
    Ask({.title = title,
         .text = Loc("burner_mail_receive_here_ask"),
         .action = {.label = title, .run = [this] { Act([](const RecordsMail& mail) { mail.receiveHere(); }); }}});
  }

  void AskToTurnOffHere() {
    const char* means = TurnOffHereKey(held_.others);
    Ask({.title = Loc("burner_mail_turn_off_here"),
         .text = means ? Loc(means) : hstring{},
         .action = {.label = Loc("turn_off"),
                    .run = [this] { Act([](const RecordsMail& mail) { mail.turnOffHere(); }); },
                    .danger = true}});
  }

  // What another device began of turning the mail on, and who can go on with it.
  static hstring BegunText(const urnet::SidecarMailUnfinished& left) {
    return left.device.empty() ? Loc("burner_records_unfinished_unnamed")
                               : Say("burner_records_unfinished", InSentence(left.device));
  }

  hstring LeftText(const urnet::SidecarMailUnfinished& left) const {
    if (left.can_start_again || IsTurningOn()) return BegunText(left);
    return BegunText(left) + L"\n" + Loc("burner_records_unfinished_elsewhere");
  }

  // In the place of a device that is gone: the person hears that nothing is lost by it.
  void AskToStartAgain(const urnet::SidecarMailUnfinished& left) {
    Ask({.title = Loc("burner_records_start_again"),
         .text = BegunText(left) + L"\n\n" + Loc("burner_records_start_again_note"),
         .action = {.label = Loc("burner_records_start_again"), .run = [this, id = left.id] {
                      Act([id](const RecordsMail& mail) { mail.startAgain(id); });
                    }}});
  }

  void AddSearch(std::vector<kit::Item>& items, const std::string& query,
                 void (RecordsMail::*search)(const std::string&) const) {
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("burner_search_title"),
                                         .query = winrt::to_hstring(query),
                                         .changed = [this, search](std::string typed) {
                                           Act([search, typed](const RecordsMail& mail) { (mail.*search)(typed); });
                                         }}});
  }

  void AddDomains(std::vector<kit::Item>& items) {
    if (held_.can_search) AddSearch(items, held_.domain_query, &RecordsMail::searchDomains);
    std::vector<kit::Row> rows;
    for (const auto& domain : domains_.rows()) {
      rows.push_back({.key = domain->key,
                      .title = AddressText(domain->key),
                      .supporting = FactsLine({PromptText(*domain), CheckedText(*domain)}),
                      .end = kit::End::Go(),
                      .press = [this, key = domain->key] { context().open({place::kRecords, key}); }});
    }
    if (!rows.empty()) items.push_back({.key = "domains", .part = kit::Group{std::move(rows)}});
    AddMore(items, "more", domains_.end(), [this] { Act([](const RecordsMail& mail) { mail.loadMoreDomains(); }); });
  }

  void AskToTurnOn() {
    Ask({.title = Loc("burner_records_enable"),
         .text = Loc("burner_records_enable_note"),
         .action = {.label = Loc("burner_records_enable"),
                    .run = [this] { Act([](const RecordsMail& mail) { mail.turnOnMail(); }); }}});
  }

  // ---- one domain ----

  void AddDomain(std::vector<kit::Item>& items, const urnet::SidecarMailDomainPage& page) {
    if (page.domain) {
      items.push_back(
          {.key = "prompt", .part = kit::Note{FactsLine({PromptText(*page.domain), CheckedText(*page.domain)})}});
    }
    if (page.host) AddHost(items, *page.host);
    if (NeedsSetUp()) {
      AddSetUp(items, page);
    } else if (page.can_change && page.can_add_delivery) {
      const auto [name, line] = PurposeText(urnet::SidecarMailRecordDelivery);
      items.push_back({.key = "add-delivery",
                       .part = kit::Group{{{.key = "add-delivery",
                                            .title = name,
                                            .supporting = line,
                                            .end = kit::End::Act({.label = Loc("copy"),
                                                                  .run =
                                                                      [this] {
                                                                        Act([domain = domain_](const RecordsMail& mail) {
                                                                          mail.addDelivery(domain);
                                                                        });
                                                                      },
                                                                  .enabled = !IsBusy()})}}}});
    }
    if (page.policy) AddPolicy(items, page, *page.policy);
    AddRecords(items, page);
  }

  bool NeedsSetUp() const { return held_.page && held_.page->can_change && held_.page->needs_set_up; }

  // What stands over the foot's Set up mail.
  void AddSetUp(std::vector<kit::Item>& items, const urnet::SidecarMailDomainPage& page) {
    items.push_back({.key = "delegate", .part = kit::Note{Loc("burner_records_delegate")}});
    if (page.can_add_delivery) {
      items.push_back({.key = "delivery",
                       .part = kit::Group{{{.key = "delivery",
                                            .title = Loc("burner_consent_mx"),
                                            .end = kit::End::Switch(withDelivery_, [this](bool on) {
                                              withDelivery_ = on;
                                              Redraw();
                                            })}}}});
    }
  }

  void SetUp() {
    if (!held_.page) return;
    const bool with = withDelivery_ && held_.page->can_add_delivery;
    Act([domain = domain_, with](const RecordsMail& mail) { mail.setUpDomain(domain, with); });
  }

  void AddRecords(std::vector<kit::Item>& items, const urnet::SidecarMailDomainPage& page) {
    items.push_back({.key = "records-title", .part = kit::SectionTitle{.text = Loc("burner_records_title")}});
    if (page.can_search) AddSearch(items, page.query, &RecordsMail::searchRecords);
    std::vector<kit::Row> rows;
    for (const auto& record : records_.rows()) {
      const auto [name, line] = PurposeText(record->purpose_id);
      const Line state = RecordState(record->state_id);
      const bool quiet =
          record->state_id == urnet::SidecarMailRecordSet || record->state_id == urnet::SidecarMailRecordNote;
      rows.push_back({.key = "record:" + record->key,
                      .title = name,
                      .supporting = line,
                      .end = quiet ? kit::End::Go(WordsOf(state.key))
                                   : kit::End::Chip(WordsOf(state.key), ToneOf(state.shade)),
                      .press = [this, record] {
                        record_ = *record;
                        DrawSheet();
                      }});
    }
    if (!rows.empty()) items.push_back({.key = "records", .part = kit::Group{std::move(rows)}});
    AddMore(items, "more", records_.end(), [this] { Act([](const RecordsMail& mail) { mail.loadMoreRecords(); }); });

    std::vector<kit::Row> events;
    for (const auto& event : ValuesOf(page.events)) {
      events.push_back({.key = "event:" + std::to_string(events.size()),
                        .title = PurposeText(event.purpose_id).first,
                        .supporting = EventText(event),
                        .end = kit::End::Value(MailTime(event.time_millis, {}))});
    }
    if (events.empty()) return;
    items.push_back({.key = "events-title", .part = kit::SectionTitle{.text = Loc("burner_records_history")}});
    items.push_back({.key = "events", .part = kit::Group{std::move(events)}});
  }

  // The mail host of the person's domain, to allow only after what that gives is read.
  void AddHost(std::vector<kit::Item>& items, const urnet::SidecarMailHost& host) {
    if (host.state == urnet::SidecarMailHostLoading) {
      items.push_back({.key = "host", .part = kit::Read{.skeletonRowCount = 1, .inCard = true}});
    } else if (host.state == urnet::SidecarMailHostFailed) {
      items.push_back(MessageItem("host", Loc("load_failed"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    } else if (host.state == urnet::SidecarMailHostReview) {
      const bool known = host.disclosure_id == urnet::SidecarMailHostDisclosureWeak;
      kit::Attention part{.title = Loc("burner_records_policy_allow"),
                          // words this app doesn't have are never agreed to
                          .text = Loc(known ? "burner_records_policy_disclosure" : "burner_unavailable"),
                          .command = winrt::to_hstring(JoinParts({host.host, host.owner}))};
      if (known) {
        part.actions.push_back({.label = Loc("hotspot_proxy_allow"),
                                .run =
                                    [this, id = host.review_id] {
                                      Act([id](const RecordsMail& mail) { mail.allowHost(id); });
                                    },
                                .enabled = !IsBusy()});
      }
      items.push_back({.key = "host-review", .part = std::move(part)});
    } else if (host.state == urnet::SidecarMailHostApproved) {
      items.push_back({.key = "host-allowed", .part = kit::Note{Loc("burner_records_policy_allowed")}});
    }
  }

  // ---- how the domain is protected from mail that fakes it ----

  void AddPolicy(std::vector<kit::Item>& items, const urnet::SidecarMailDomainPage& page,
                 const urnet::SidecarMailPolicy& policy) {
    items.push_back({.key = "policy-line", .part = kit::Note{Loc("burner_records_policy")}});
    if (policy.managed || policy.leaving) {
      std::vector<kit::Row> rows;
      rows.push_back(
          {.key = "managed",
           .title = Say("burner_records_managed", std::wstring{AddressText(policy.stage)}),
           .supporting = FactsLine(
               {0 < policy.since_millis ? MailTime(policy.since_millis, {}) : hstring{}, HoldText(policy)})});
      items.push_back({.key = "managed", .part = kit::Group{std::move(rows)}});
      if (page.can_stop_managing) {
        items.push_back({.key = "stop-managing",
                         .part = kit::Actions{{{.label = Loc("burner_records_stop"),
                                                .run = [this] { AskToStop(); },
                                                .danger = true,
                                                .enabled = !IsBusy()}}}});
      }
      return;
    }
    if (!page.can_change) return;
    items.push_back(
        {.key = "ways",
         .part = kit::Choice{.name = Loc("burner_records_policy"),
                             .options = {{"approve", Loc("burner_records_approve"), Loc("burner_records_policy_note")},
                                         {"manage", Loc("burner_records_manage"), Loc("burner_records_manage_note")}},
                             .chosenKey = byUs_ ? "manage" : "approve",
                             .chosen = [this](const std::string& key) {
                               byUs_ = key == "manage";
                               Redraw();
                             }}});
    items.push_back({.key = "go-on",
                     .part = kit::Actions{{{.label = Loc("continue_txt"),
                                            .run =
                                                [this, us = byUs_] {
                                                  Act([domain = domain_, us](const RecordsMail& mail) {
                                                    us ? mail.manageDomain(domain) : mail.protectDomain(domain);
                                                  });
                                                },
                                            .enabled = !IsBusy()}}}});
    if (!byUs_ && page.step) AddStep(items, *page.step);
  }

  void AskToStop() {
    Ask({.title = Loc("burner_records_stop"),
         .text = Loc("burner_records_replace_cname"),
         .action = {.label = Loc("burner_records_stop"),
                    .run =
                        [this] {
                          Act([domain = domain_](const RecordsMail& mail) { mail.stopManaging(domain); });
                        },
                    .danger = true}});
  }

  // One step up of the policy, which comes by itself: exactly what changes, approved
  // once, and its record. Nothing where there is none.
  void AddStep(std::vector<kit::Item>& items, const urnet::SidecarMailPolicyStep& step) {
    if (step.none) return;
    if (step.loading) {
      items.push_back({.key = "step-read", .part = kit::Read{.skeletonRowCount = 1, .inCard = true}});
    } else if (!step.record.empty()) {
      items.push_back({.key = "step-done",
                       .part = kit::Attention{
                           .title = copiedStep_ == step.record ? Loc("burner_records_guided_done") : StepText(step),
                           .command = winrt::to_hstring(JoinParts({step.owner, step.record})),
                           .actions = {{.label = Loc("copy"), .run = [this, record = step.record] {
                                          CopyRecord(record);
                                          Redraw();
                                        }}}}});
    } else {
      const bool copying = held_.act == urnet::SidecarMailRecordsActStep;
      items.push_back(
          {.key = "step",
           .part = kit::Attention{
               .title = StepText(step),
               .text = Loc(step.next == "quarantine" ? "burner_records_guided_quarantine"
                                                      : "burner_records_guided_reject"),
               .command = winrt::to_hstring(step.owner),
               .actions = {{.label = Loc("burner_records_guided_approve"),
                            .run =
                                [this, id = step.id] {
                                  copiesStep_ = true;
                                  Act([id](const RecordsMail& mail) { mail.copyStep(id); });
                                },
                            .enabled = !IsBusy() && !copying},
                           {.label = Loc("not_now"),
                            .run = [this] { Act([](const RecordsMail& mail) { mail.closeStep(); }); }}}}});
    }
  }

  static hstring StepText(const urnet::SidecarMailPolicyStep& step) {
    return AddressText(step.current) + L" \u2192 " + AddressText(step.next);
  }

  // "Approve and copy TXT value" copies it once it comes, and only after that press.
  void CopyStep() {
    const bool steps = held_.page && held_.page->step;
    if (!steps) copiesStep_ = false;
    if (!copiesStep_ || held_.page->step->record.empty()) return;
    copiesStep_ = false;
    CopyRecord(held_.page->step->record);
  }

  // The card says that it was copied only once the clipboard has it.
  void CopyRecord(const std::string& record) {
    if (Copy(winrt::to_hstring(record), true)) copiedStep_ = record;
  }

  // ---- the one thing to do, and the sheets ----

  void DrawFoot() {
    std::vector<kit::Action> foot;
    const auto add = [&](const char* label, std::string_view act, std::function<void()> run) {
      const bool running = IsBusy() && held_.act == act;
      foot.push_back(
          {.label = Loc(label), .run = std::move(run), .enabled = running || !IsBusy(), .busy = running});
    };
    const bool sets = !domain_.empty() && NeedsSetUp();
    if (domain_.empty() && (held_.can_turn_on || IsTurningOn())) {
      add(held_.turned_off ? "burner_mail_turn_on_again" : "burner_records_enable",
          IsTurningOn() ? held_.act : urnet::SidecarMailRecordsActTurnOn,
          [this, again = held_.turned_off] { again ? AskToTurnOnAgain() : AskToTurnOn(); });
    } else if (domain_.empty() && held_.unfinished && held_.unfinished->can_start_again) {
      add("burner_records_start_again", urnet::SidecarMailRecordsActStartAgain,
          [this, left = *held_.unfinished] { AskToStartAgain(left); });
    } else if (sets) {
      add("burner_records_setup", urnet::SidecarMailRecordsActSetUp, [this] { SetUp(); });
    } else if (held_.page && held_.page->can_fix) {
      add("burner_records_fix", {}, [this] { Act([](const RecordsMail& mail) { mail.openFix(); }); });
    }
    // beside the set-up too, whose change is made at the domain's DNS host
    if ((foot.empty() || sets) && held_.can_check) {
      foot.push_back({.label = Loc("burner_records_check"),
                      .run = [this] { Act([](const RecordsMail& mail) { mail.checkNow(); }); },
                      .enabled = held_.checking || !IsBusy(),
                      .busy = held_.checking});
    }
    page().SetFoot(std::move(foot));
  }

  void DrawSheet() {
    const int open = held_.fix ? 1 : held_.copy ? 2 : record_ ? 3 : 0;
    if (std::exchange(open_, open) != open) sheet_.Close();
    if (open == 1) DrawFix(*held_.fix);
    if (open == 2) DrawCopy(*held_.copy);
    if (open == 3) DrawRecord(*record_);
  }

  // A record whole: its name, its type and each of its values, exactly as they are set.
  void AddRecord(std::vector<kit::Item>& items, const Record& record) {
    const std::string key = "record:" + record.key;
    std::vector<std::string> values{record.owner};
    for (const std::string& line : LinesOf(record.want)) values.push_back(line);
    std::vector<kit::Row> rows;
    rows.push_back({.key = key + ":state",
                    .title = winrt::to_hstring(record.type),
                    .end = kit::End::Value(WordsOf(RecordState(record.state_id).key))});
    for (const std::string& value : values) {
      if (value.empty()) continue;
      const hstring text = winrt::to_hstring(value);
      rows.push_back({.key = key + ":" + std::to_string(rows.size()),
                      .title = text,
                      .code = true,
                      .end = record.can_copy
                                 ? kit::End::Act({.label = Loc("copy"), .run = [this, text] { Copy(text); }})
                                 : kit::End{}});
    }
    items.push_back({.key = key, .part = kit::Group{std::move(rows)}});
    if (record.have.empty()) return;
    items.push_back({.key = key + ":have",
                     .part = kit::Note{Say("burner_records_current", std::wstring{NameText(record.have)})}});
  }

  void DrawRecord(const Record& record) {
    std::vector<kit::Item> items;
    AddRecord(items, record);
    sheet_.Show(root(), context(), PurposeText(record.purpose_id).first, std::move(items), {},
                [this] { record_.reset(); });
  }

  // Fix (B22), one step at a time: each key that DNS has another of is put back by
  // itself, or left as it is, and then the other changes together.
  void DrawFix(const urnet::SidecarMailFix& fix) {
    std::vector<kit::Item> items;
    AddSaid(items, "said", ActText(held_), kit::Tone::Caution);
    ReadWords words;
    words.empty = Localized("burner_records_ready");
    words.failed = Localized("load_failed");
    kit::Item read = PartReadItem("read", fix.read, words);
    auto& part = std::get<kit::Read>(read.part);
    part.inCard = true;
    part.retry = [this] { Act([](const RecordsMail& mail) { mail.openFix(); }); };
    const bool shown = part.view.body == ReadBody::Content;
    items.push_back(std::move(read));
    kit::Action action;
    // each step's button agrees to that step's own records
    std::string asked;
    if (shown && fix.step == urnet::SidecarMailFixStepKey && fix.key) {
      action = AddKeyStep(items, fix, *fix.key);
      asked = AskedBy(*fix.key);
    } else if (shown) {
      action = AddChanges(items, fix);
      asked = AskedBy(ValuesOf(fix.changes));
    }
    sheet_.Show(root(), context(), Loc("burner_records_fix"), std::move(items), std::move(action),
                [this] { Act([](const RecordsMail& mail) { mail.closeFix(); }); }, std::move(asked));
  }

  kit::Action AddKeyStep(std::vector<kit::Item>& items, const urnet::SidecarMailFix& fix, const Record& key) {
    if (1 < fix.key_count) {
      items.push_back({.key = "key-step",
                       .part = kit::Note{Say("burner_records_key_step", std::wstring{CountText(fix.key_number)},
                                             std::wstring{CountText(fix.key_count)})}});
    }
    items.push_back({.key = "key",
                     .part = kit::Attention{.title = PurposeText(key.purpose_id).first,
                                            .text = Loc("burner_records_replace"),
                                            .command = winrt::to_hstring(JoinParts({key.owner, key.want})),
                                            .actions = {{.label = Loc("not_now"),
                                                         .run =
                                                             [this, fixId = fix.id, id = key.key] {
                                                               Act([fixId, id](const RecordsMail& mail) {
                                                                 mail.skipKey(fixId, id);
                                                               });
                                                             },
                                                         .enabled = !IsBusy()}}}});
    const bool running = IsBusy() && held_.act == urnet::SidecarMailRecordsActReplace;
    return {.label = Loc("burner_records_replace_button"),
            .run =
                [this, fixId = fix.id, id = key.key] {
                  Act([fixId, id](const RecordsMail& mail) { mail.replaceKey(fixId, id); });
                },
            .enabled = running || (fix.can_replace && !IsBusy()),
            .busy = running,
            .agrees = true};
  }

  kit::Action AddChanges(std::vector<kit::Item>& items, const urnet::SidecarMailFix& fix) {
    const auto& changes = ValuesOf(fix.changes);
    items.push_back({.key = "only", .part = kit::Note{Loc(changes.empty() ? "burner_records_ready"
                                                                          : "burner_records_only")}});
    for (const Record& record : changes) AddRecord(items, record);
    if (!fix.can_apply) return {};
    const bool running = IsBusy() && held_.act == urnet::SidecarMailRecordsActFix;
    return {.label = Loc("burner_records_fix"),
            .run = [this, id = fix.id] { Act([id](const RecordsMail& mail) { mail.applyFix(id); }); },
            .enabled = running || !IsBusy(),
            .busy = running,
            .agrees = true};
  }

  // The records to set where the domain's DNS is.
  void DrawCopy(const urnet::SidecarMailCopy& copy) {
    std::vector<kit::Item> items;
    if (copy.loading) {
      items.push_back({.key = "read", .part = kit::Read{.skeletonRowCount = 2, .inCard = true}});
    } else {
      if (!copy.provider.empty()) {
        items.push_back({.key = "dns", .part = kit::Note{Say("burner_consent_dns", InSentence(copy.provider))}});
      }
      if (copy.act == urnet::SidecarMailRecordsActStop) {
        items.push_back({.key = "cname", .part = kit::Note{Loc("burner_records_replace_cname")}});
      }
      for (const Record& record : ValuesOf(copy.rows)) AddRecord(items, record);
      items.push_back({.key = "wait", .part = kit::Note{Loc("burner_records_wait")}});
    }
    kit::Action action{.label = Loc("burner_records_check"),
                       .run = [this] { Act([](const RecordsMail& mail) { mail.checkNow(); }); },
                       .busy = held_.checking};
    if (!copy.apply_url.empty() && !copy.loading) {
      // the host's own page opens on the person's press alone
      action = {.label = Say("burner_records_provider", copy.provider.empty()
                                                            ? std::wstring{AddressText(copy.apply_host)}
                                                            : InSentence(copy.provider)),
                .run = [this, url = copy.apply_url] {
                  OpenLink(url);
                  Act([](const RecordsMail& mail) { mail.openedProvider(); });
                }};
    }
    sheet_.Show(root(), context(), Loc("burner_consent_copy"), std::move(items), std::move(action),
                [this] { Act([](const RecordsMail& mail) { mail.closeCopy(); }); });
  }

  // "" for the list
  const std::string domain_;
  RecordsSnapshot held_;
  // whether held_ is what the page shows
  bool drawn_ = false;
  // a browser on this computer can ask Burner to fill in
  bool fillsBrowsers_ = false;
  // what this device sends to all the same; the mail settings alone have it
  ControllerHolder<AllowedMail, AllowedSnapshot>* allowedMail_ = nullptr;
  std::optional<AllowedSnapshot> allowed_;
  HeldList<Domain> domains_;
  HeldList<Record> records_;
  // the person's choices on the page, until they ask for the change
  bool withDelivery_ = false;
  bool byUs_ = false;
  // the approved value of the policy's step goes to the clipboard when it comes
  bool copiesStep_ = false;
  std::string copiedStep_;
  // the record whose sheet is open
  std::optional<Record> record_;
  int open_ = 0;
  SheetSlot sheet_;
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::ContentDialog> asksTurnOff_;
};

}  // namespace

ScreenPtr MakeRecords(const ScreenContext& context) {
  auto screen = std::make_shared<RecordsScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewRecords(const ScreenContext& context, const std::string& records) {
  auto screen = std::make_shared<RecordsScreen>(context);
  screen->ShowSample(SnapshotOf<RecordsSnapshot>(records).value_or(RecordsSnapshot{}));
  return screen;
}

ScreenPtr PreviewAllowedDomains(const ScreenContext& context, const std::string& records, const std::string& allowed) {
  auto screen = std::make_shared<RecordsScreen>(context);
  screen->ShowSample(SnapshotOf<RecordsSnapshot>(records).value_or(RecordsSnapshot{}));
  const std::optional<AllowedSnapshot> sample = SnapshotOf<AllowedSnapshot>(allowed);
  screen->ShowAllowed(sample ? &*sample : nullptr);
  return screen;
}

}  // namespace urnw::sidecar::burner
