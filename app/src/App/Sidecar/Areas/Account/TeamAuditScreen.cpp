// The Team's audit log, newest first under the day it was on, and an Owner's webhooks,
// which it is sent to. A webhook's signing key is given once.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <map>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamAuditViewController;
using Snapshot = urnet::SidecarTeamAuditSnapshot;
using Event = urnet::SidecarTeamAuditRow;
using Webhook = urnet::SidecarTeamWebhookRow;
using Change = urnet::SidecarTeamWebhookChange;
using kit::hstring;
using pages::Loc;

// What an event was, by the sdk's word for it (sidecar_team_audit_words.go).
struct EventWord {
  const char* id;
  const char* key;
};
constexpr EventWord kEventWords[] = {
    {urnet::SidecarTeamAuditTeamCreated, "team_audit_team_created"},
    {urnet::SidecarTeamAuditNetworkRenamed, "team_audit_network_renamed"},
    {urnet::SidecarTeamAuditNetworkNameReturned, "team_audit_network_name_returned"},
    {urnet::SidecarTeamAuditNetworkAliasChanged, "team_audit_network_alias_changed"},
    {urnet::SidecarTeamAuditNameClaimed, "team_audit_name_claimed"},
    {urnet::SidecarTeamAuditNameClaimWithdrawn, "team_audit_name_claim_withdrawn"},
    {urnet::SidecarTeamAuditNameClaimObjected, "team_audit_name_claim_objected"},
    {urnet::SidecarTeamAuditNameMoved, "team_audit_name_moved"},
    {urnet::SidecarTeamAuditNameCaseAnswered, "team_audit_name_case_answered"},
    {urnet::SidecarTeamAuditNameCaseAppealed, "team_audit_name_case_appealed"},
    {urnet::SidecarTeamAuditPersonInvited, "team_audit_person_invited"},
    {urnet::SidecarTeamAuditInviteRevoked, "team_audit_invite_revoked"},
    {urnet::SidecarTeamAuditDeviceRefused, "team_audit_device_refused"},
    {urnet::SidecarTeamAuditPersonAdded, "team_audit_person_added"},
    {urnet::SidecarTeamAuditPersonApproved, "team_audit_person_approved"},
    {urnet::SidecarTeamAuditPersonLeft, "team_audit_person_left"},
    {urnet::SidecarTeamAuditPersonRemoved, "team_audit_person_removed"},
    {urnet::SidecarTeamAuditPersonSuspended, "team_audit_person_suspended"},
    {urnet::SidecarTeamAuditPersonRestored, "team_audit_person_restored"},
    {urnet::SidecarTeamAuditPersonDeadlineCleared, "team_audit_person_deadline_cleared"},
    {urnet::SidecarTeamAuditPersonAsked, "team_audit_person_asked"},
    {urnet::SidecarTeamAuditPersonWithdrawn, "team_audit_person_withdrawn"},
    {urnet::SidecarTeamAuditGroupChanged, "team_audit_group_changed"},
    {urnet::SidecarTeamAuditRolesChanged, "team_audit_roles_changed"},
    {urnet::SidecarTeamAuditRoleFollow, "team_audit_role_follow"},
    {urnet::SidecarTeamAuditRoleLeave, "team_audit_role_leave"},
    {urnet::SidecarTeamAuditRemovalSigned, "team_audit_removal_signed"},
    {urnet::SidecarTeamAuditPersonAccessEnded, "team_audit_person_access_ended"},
    {urnet::SidecarTeamAuditDeviceAccessEnded, "team_audit_device_access_ended"},
    {urnet::SidecarTeamAuditAccessSuspended, "team_audit_access_suspended"},
    {urnet::SidecarTeamAuditDeviceOwnerChanged, "team_audit_device_owner_changed"},
    {urnet::SidecarTeamAuditPreapprovalAdded, "team_audit_preapproval_added"},
    {urnet::SidecarTeamAuditPreapprovalRemoved, "team_audit_preapproval_removed"},
    {urnet::SidecarTeamAuditChangeProposed, "team_audit_change_proposed"},
    {urnet::SidecarTeamAuditChangeSigned, "team_audit_change_signed"},
    {urnet::SidecarTeamAuditChangeDue, "team_audit_change_due"},
    {urnet::SidecarTeamAuditCheckoutOpened, "team_audit_checkout_opened"},
    {urnet::SidecarTeamAuditSeatsAdded, "team_audit_seats_added"},
    {urnet::SidecarTeamAuditSeatsRemoved, "team_audit_seats_removed"},
    {urnet::SidecarTeamAuditChargesOn, "team_audit_charges_on"},
    {urnet::SidecarTeamAuditChargesOff, "team_audit_charges_off"},
    {urnet::SidecarTeamAuditAppDisconnected, "team_audit_app_disconnected"},
    {urnet::SidecarTeamAuditAuthKeyCreated, "team_audit_auth_key_created"},
    {urnet::SidecarTeamAuditAuthKeyRevoked, "team_audit_auth_key_revoked"},
    {urnet::SidecarTeamAuditApiKeyCreated, "team_audit_api_key_created"},
    {urnet::SidecarTeamAuditApiKeyDeleted, "team_audit_api_key_deleted"},
    {urnet::SidecarTeamAuditOauthClientCreated, "team_audit_oauth_client_created"},
    {urnet::SidecarTeamAuditOauthClientRevoked, "team_audit_oauth_client_revoked"},
    {urnet::SidecarTeamAuditProviderAdded, "team_audit_provider_added"},
    {urnet::SidecarTeamAuditProviderSecretChanged, "team_audit_provider_secret_changed"},
    {urnet::SidecarTeamAuditProviderRemoved, "team_audit_provider_removed"},
    {urnet::SidecarTeamAuditProviderKeyMade, "team_audit_provider_key_made"},
    {urnet::SidecarTeamAuditProviderKeyUsed, "team_audit_provider_key_used"},
    {urnet::SidecarTeamAuditSignInRequired, "team_audit_sign_in_required"},
    {urnet::SidecarTeamAuditSignInNotRequired, "team_audit_sign_in_not_required"},
    {urnet::SidecarTeamAuditSignInRepaired, "team_audit_sign_in_repaired"},
    {urnet::SidecarTeamAuditPersonLetBackIn, "team_audit_person_let_back_in"},
    {urnet::SidecarTeamAuditSyncTokenCreated, "team_audit_sync_token_created"},
    {urnet::SidecarTeamAuditSyncTurnedOff, "team_audit_sync_turned_off"},
    {urnet::SidecarTeamAuditWebhookAdded, "team_audit_webhook_added"},
    {urnet::SidecarTeamAuditWebhookRemoved, "team_audit_webhook_removed"},
    {urnet::SidecarTeamAuditWebhookSkipped, "team_audit_webhook_skipped"},
    {urnet::SidecarTeamAuditDomainAdded, "team_audit_domain_added"},
    {urnet::SidecarTeamAuditDomainVerified, "team_audit_domain_verified"},
    {urnet::SidecarTeamAuditDomainRemoved, "team_audit_domain_removed"},
    {urnet::SidecarTeamAuditDomainDropped, "team_audit_domain_dropped"},
    {urnet::SidecarTeamAuditWebNameAdded, "team_audit_web_name_added"},
    {urnet::SidecarTeamAuditWebNameRemoved, "team_audit_web_name_removed"},
    {urnet::SidecarTeamAuditWebNameChecked, "team_audit_web_name_checked"},
    {urnet::SidecarTeamAuditRecordsChanged, "team_audit_records_changed"},
    {urnet::SidecarTeamAuditRecordsPaused, "team_audit_records_paused"},
    {urnet::SidecarTeamAuditRecordsResumed, "team_audit_records_resumed"},
    {urnet::SidecarTeamAuditRecordsRestored, "team_audit_records_restored"},
    {urnet::SidecarTeamAuditCertificateChanged, "team_audit_certificate_changed"},
    {urnet::SidecarTeamAuditCertificateDue, "team_audit_certificate_due"},
    {urnet::SidecarTeamAuditMailOff, "team_audit_mail_off"},
    {urnet::SidecarTeamAuditMailOn, "team_audit_mail_on"},
    {urnet::SidecarTeamAuditMailRecordsChanged, "team_audit_mail_records_changed"},
    {urnet::SidecarTeamAuditMailRecordsFault, "team_audit_mail_records_fault"},
    {urnet::SidecarTeamAuditMailRecordsFixed, "team_audit_mail_records_fixed"},
    {urnet::SidecarTeamAuditMailRecordsAsked, "team_audit_mail_records_asked"},
    {urnet::SidecarTeamAuditProjectNotRestored, "team_audit_project_not_restored"},
    {urnet::SidecarTeamAuditProjectPartlyRestored, "team_audit_project_partly_restored"},
    {urnet::SidecarTeamAuditRestrictionAdded, "team_audit_restriction_added"},
    {urnet::SidecarTeamAuditRestrictionLifted, "team_audit_restriction_lifted"},
    {urnet::SidecarTeamAuditIndexerRestarted, "team_audit_indexer_restarted"},
};

// What it was in words, else the server's own word.
hstring EventTitle(const Event& event) {
  for (const EventWord& word : kEventWords) {
    if (event.word_id == word.id) return Loc(word.key);
  }
  return NameText(event.action_id);
}

// An address, else the start of the id.
hstring Party(const std::string& email, const std::string& id) { return email.empty() ? ShortId(id) : NameText(email); }

// A person by their address, and what is no person by what it is.
hstring Actor(const Event& event) {
  if (event.actor_kind_id == urnet::SidecarTeamAuditActorSystem) return Loc("app_name");
  if (event.actor_kind_id == urnet::SidecarTeamAuditActorDirectory) return Loc("team_sync");
  if (event.actor_kind_id == urnet::SidecarTeamAuditActorApiKey) return Loc("sessions_kind_api_key_client");
  if (event.actor_kind_id == urnet::SidecarTeamAuditActorClient ||
      event.actor_kind_id == urnet::SidecarTeamAuditActorSidecar) {
    return Loc("device");
  }
  return Party(event.actor_name, event.actor_id);
}

// The address, the kind and the whole id, each where there is one.
hstring WholeParty(const std::string& email, const std::string& kind, const std::string& id) {
  hstring whole;
  for (const std::string& part : {email, kind, id}) {
    if (part.empty()) continue;
    whole = whole.empty() ? NameText(part) : whole + L"\n" + NameText(part);
  }
  return whole;
}

// As much of an event's time as the day over it doesn't say.
hstring TimeUnder(const std::string& day, int64_t atMillis) {
  if (day == urnet::SidecarDayToday || day == urnet::SidecarDayYesterday) return FactsLine({bot::HourText(atMillis)});
  // the day's name, and the time
  if (day == urnet::SidecarDayWeek) return FactsLine({burner::MailTime(atMillis, day), bot::HourText(atMillis)});
  return FactsLine({DateTimeText(atMillis)});
}

// ---- what a shortened log decided ----

using Decided = urnet::SidecarTeamAuditDecidedRow;

// A name, or where this device holds none the start of the id.
hstring Named(const std::string& name, const std::string& id) { return name.empty() ? ShortId(id) : NameText(name); }

// The person where it names one, else the device.
hstring Signer(const std::string& personName, const std::string& deviceName, const std::string& personId,
               const std::string& deviceId) {
  if (!personName.empty()) return NameText(personName);
  if (!deviceName.empty()) return NameText(deviceName);
  return ShortId(personId.empty() ? deviceId : personId);
}

hstring DecidedTitle(const Decided& row) {
  const std::string& kind = row.kind_id;
  const std::wstring device = InSentence(Named(row.device_name, row.device_id));
  if (kind == urnet::SidecarTeamDecidedAddDevice) return Say("team_audit_decided_add_device", device);
  if (kind == urnet::SidecarTeamDecidedConfirmDevice) return Say("team_audit_decided_confirm_device", device);
  if (kind == urnet::SidecarTeamDecidedRemoveDevice) return Say("team_audit_decided_remove_device", device);
  if (kind == urnet::SidecarTeamDecidedRemovePerson) {
    return Say("team_audit_decided_remove_person", InSentence(Named(row.person_name, row.person_id)));
  }
  return Loc("team_audit_decided_other");
}

kit::Row DecidedRowOf(const Decided& row) {
  const bool recovery = row.signer_person_id.empty() && row.signer_device_id.empty();
  const hstring signedBy =
      recovery ? Loc("team_audit_decided_recovery")
               : Say("team_audit_decided_signed",
                     InSentence(Signer(row.signer_person_name, row.signer_device_name, row.signer_person_id,
                                       row.signer_device_id)));
  const hstring listed = Say("team_audit_decided_list",
                             InSentence(Signer(row.list_person_name, row.list_device_name, row.list_person_id,
                                               row.list_device_id)),
                             InSentence(DateTimeText(row.list_millis)));
  const hstring took = row.took ? Loc("team_audit_decided_took") : Loc("team_audit_decided_not");
  return {.key = "decided-" + row.key,
          .title = DecidedTitle(row),
          .whole = true,
          .supporting = took + L"\n" + signedBy + L"\n" + listed};
}

class TeamAuditScreen final : public ListScreen<Controller, Snapshot, Event> {
 public:
  explicit TeamAuditScreen(const ScreenContext& context)
      : ListScreen(context, Loc("team_audit_log"), Loc("team_failed"),
                   {.row = [this](const Event& event) { return RowOf(event); },
                    .group = [this](const Event& event) { return DayOf(event.key); },
                    .title = [this](const Event& event) { return burner::MailDayText(DayOf(event.key)); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAuditViewController(api); },
         [](const Controller& c) {
           // the events' days are this machine's
           const Zone zone = LocalZone();
           c.setTimeZone(zone.name, zone.offsetSeconds);
         });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot) counts_ = ValuesOf(snapshot->days);
    counted_ = false;
    std::vector<kit::Item> head;
    head.push_back(
        ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt, Loc("compute_breakdown_empty"))));
    ShowDecided(snapshot);
    ShowList(snapshot, std::move(head));
    // each time says what its day doesn't
    if (drawnDays_ != days_) {
      drawnDays_ = days_;
      list().Redraw();
    }
    if (snapshot && snapshot->show_webhooks) {
      page().SetMenu({{.label = Loc("team_webhooks"), .run = [this] { this->context().open({kTeamWebhooks}); }}});
    } else {
      page().SetMenu({});
    }
  }

 private:
  // The days are counted over the rows the list holds, which it takes in before it asks
  // for a row's day.
  std::string DayOf(const std::string& key) {
    if (!counted_) {
      counted_ = true;
      days_.clear();
      size_t at = 0;
      for (const urnet::SidecarTeamAuditDay& day : counts_) {
        for (int64_t i = 0; i < day.count && at < list().count(); ++i) days_[list().At(at++).key] = day.day;
      }
    }
    const auto day = days_.find(key);
    return day == days_.end() ? std::string() : day->second;
  }

  // After the log, for an Owner: the signed changes that the log's own list decides, since
  // this device joined a log that had been shortened. It is no alarm.
  void ShowDecided(const Snapshot* snapshot) {
    std::vector<kit::Row> rows;
    if (snapshot && snapshot->show_decided) {
      const ReadView view = ViewOf(snapshot->decided_read, TeamReadWords(snapshot->decided_read, {}));
      if (view.body == ReadBody::Loading) {
        rows.push_back({.key = "decided-read",
                        .title = Loc("loading"),
                        .end = kit::End::Status(kit::Dot::Working, {})});
      } else if (view.body == ReadBody::Message && !view.message.empty()) {
        kit::Row failed{.key = "decided-read", .title = hstring{view.message}, .whole = true};
        if (view.canRetry) failed.end = kit::End::Act({.label = Loc("retry"), .run = [this] { Refresh(); }});
        rows.push_back(std::move(failed));
      } else if (!ValuesOf(snapshot->decided).empty()) {
        rows.push_back({.key = "decided-line", .title = Loc("team_audit_decided_line"), .whole = true});
        for (const Decided& row : ValuesOf(snapshot->decided)) rows.push_back(DecidedRowOf(row));
      }
    }
    list().SetTail(Loc("team_audit_decided_title"), std::move(rows));
  }

  kit::Row RowOf(const Event& event) {
    return {.key = event.key,
            .title = EventTitle(event),
            .supporting =
                FactsLine({Actor(event), event.target_shown ? Party(event.target_name, event.target_id) : hstring{},
                           event.result_told ? hstring{} : NameText(event.result_id)}),
            .end = kit::End::Go(TimeUnder(DayOf(event.key), event.event_millis)),
            .press = [this, event] { ShowEvent(event); }};
  }

  // All that the log holds of an event: whole ids, and the server's own words, which an
  // export has too.
  void ShowEvent(const Event& event) {
    SheetParts parts = ActParts(EventTitle(event), {});
    parts.items.push_back({.key = "when", .part = kit::Note{DateTimeText(event.event_millis)}});
    kit::Facts facts{{{Loc("team_audit_event"), NameText(event.action_id)}}};
    const auto add = [&facts](const char* name, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({Loc(name), value});
    };
    add("team_audit_by", WholeParty(event.actor_name, event.actor_kind_id, event.actor_id));
    add("team_audit_target", WholeParty(event.target_name, event.target_kind_id, event.target_id));
    add("team_audit_result", NameText(event.result_id));
    parts.items.push_back({.key = "facts", .part = std::move(facts)});
    event_.Show(root(), context(), std::move(parts), {});
  }

  std::vector<urnet::SidecarTeamAuditDay> counts_;
  bool counted_ = false;
  // the day of each row that is held, and as they were drawn
  std::map<std::string, std::string> days_;
  std::map<std::string, std::string> drawnDays_;
  // last, so it closes while what it draws still stands
  SheetSlot event_;
};

// Where the log is sent, for an Owner.
class TeamWebhooksScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamWebhooksScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_webhooks")) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAuditViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const bool own = snapshot && snapshot->show_webhooks && snapshot->webhooks_read;
    const bool shown = own && snapshot->webhooks_read->state == urnet::SidecarReadContent;
    std::vector<kit::Item> items;
    if (own) {
      items.push_back(PartReadItem("read", snapshot->webhooks_read,
                                   TeamReadWords(snapshot->webhooks_read, Loc("compute_breakdown_empty"))));
    } else if (snapshot && HasContent(*snapshot)) {
      // the Team was read, and what this person may see of it is not here yet, or is none of these
      const std::string& reason = snapshot->webhooks_reason_id;
      const bool reading = reason.empty() || reason == urnet::SidecarTeamNotUnread;
      items.push_back(reading ? kit::Item{.key = "read", .part = kit::Read{}} : MessageItem("read", TeamReason(reason)));
    } else {
      // the Team's own read says why there are none for this person
      items.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt)));
    }
    const bool may = snapshot && snapshot->webhooks_reason_id.empty();
    std::vector<kit::Row> rows;
    if (shown) {
      for (const Webhook& webhook : ValuesOf(snapshot->webhooks)) rows.push_back(RowOf(webhook, may));
    }
    if (!rows.empty()) items.push_back({.key = "webhooks", .part = kit::Group{std::move(rows)}});
    column_.Show(std::move(items));
    if (snapshot && snapshot->show_webhooks) {
      column_.SetWords(TeamReason(snapshot->webhooks_reason_id));
      page().SetFoot({{.label = Loc("team_webhook_add"),
                       .run = [this] { Act([](const Controller& c) { c.openAddWebhook(); }); },
                       .enabled = may && !snapshot->webhooks_full}});
    } else {
      column_.SetWords({});
      page().SetFoot({});
    }
    ShowChange(snapshot && snapshot->change ? &*snapshot->change : nullptr);
  }

 private:
  kit::Row RowOf(const Webhook& webhook, bool may) {
    kit::Row row{.key = webhook.id, .title = NameText(webhook.url), .whole = true};
    if (0 < webhook.fail_millis) {
      row.supporting = Say("team_webhook_failing", InSentence(DateTimeText(webhook.fail_millis)));
    }
    if (may) {
      row.end = kit::End::Act({.label = Loc("remove"),
                               .run =
                                   [this, id = webhook.id] {
                                     Act([id](const Controller& c) { c.openRemoveWebhook(id); });
                                   },
                               .danger = true});
    }
    return row;
  }

  void ShowChange(const Change* change) {
    const bool done = change && change->state_id == urnet::SidecarTeamStepDone;
    const bool removes = change && change->act_id == urnet::SidecarTeamWebhookRemove;
    if (!change || (removes && done)) {
      change_.Close();
      return;
    }
    const int64_t id = change->id;
    const bool failed = change->state_id == urnet::SidecarTeamStepFailed;
    const bool sending = change->state_id == urnet::SidecarTeamStepSending;
    // one that was refused is corrected in place, and one that isn't known is not
    const bool over = done || (failed && (removes || change->error_id == urnet::SidecarTeamErrorUnknown));
    kit::Action act;
    if (!over) {
      act = {.label = removes ? Loc("remove") : Loc("add"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmChange(id); }); },
             .danger = removes,
             .enabled = removes || change->can_send,
             .busy = sending};
    }
    SheetParts parts = ActParts(
        removes ? Say("models_remove_title", InSentence(change->url)) : Loc("team_webhook_add"), std::move(act));
    const hstring refused = RefusalText(change->error_id, change->error_message);
    if (done) {
      parts.givesOnce = true;
      parts.items.push_back(WordsItem("once", Loc("team_secret_once")));
      parts.items.push_back(
          {.key = "made", .part = kit::Group{{CopyRow("secret", Loc("private_extender_secret"), {}, [this, text = change->secret] {
                            if (Copy(winrt::to_hstring(text), true)) change_.Taken();
                          })}}});
    } else if (over) {
      AddSaid(parts.items, "over", refused, removes ? kit::Tone::Danger : kit::Tone::Caution);
    } else if (removes) {
      parts.items.push_back(WordsItem("effect", Loc("team_webhook_remove_effect")));
    } else {
      parts.items.push_back(
          {.key = "address",
           .part = kit::Field{.label = Loc("burner_address_label"),
                              .text = winrt::to_hstring(change->url),
                              .fill = id,
                              .enabled = !sending,
                              .wrong = !change->url_error_id.empty(),
                              .edited =
                                  [this, id](std::string text) {
                                    Act([id, text = std::move(text)](const Controller& c) { c.setWebhookUrl(id, text); });
                                  },
                              // an address is judged once the person has left the field
                              .left = [this, id] { Act([id](const Controller& c) { c.leaveWebhookUrl(id); }); }}});
      AddSaid(parts.foot, "why", TeamReason(change->send_reason_id), kit::Tone::Neutral);
      AddSaid(parts.foot, "refused", refused, kit::Tone::Danger);
    }
    change_.Show(root(), context(), std::move(parts),
                 [this, id] { Act([id](const Controller& c) { c.closeChange(id); }); });
  }

  FootedColumn column_;
  // last, so it closes while what it draws still stands
  SheetSlot change_;
};

// ---- to look at with no account ------------------------------------------------

Event SampleEvent(const char* id, const char* word, const char* action, const char* kind, const char* actor,
                  const char* target, int64_t hoursAgo) {
  constexpr int64_t kHour = 60 * 60 * 1000;
  Event event;
  event.key = id;
  event.event_millis =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() -
      hoursAgo * kHour;
  event.word_id = word;
  event.action_id = action;
  event.actor_kind_id = kind;
  event.actor_id = "0190a1f2-88f1-7a4f-9d10-2f6c1b7e0001";
  event.actor_name = actor;
  event.target_kind_id = "member";
  event.target_id = "4be81c70-88f1-7a4f-9d10-2f6c1b7e0004";
  event.target_name = target;
  event.target_shown = !event.target_name.empty();
  event.result_id = "ok";
  event.result_told = true;
  return event;
}

urnet::SidecarTeamAuditDay SampleDay(const char* name, int64_t count) {
  urnet::SidecarTeamAuditDay day;
  day.day = name;
  day.count = count;
  return day;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.show_webhooks = true;
  snapshot.webhooks_read = snapshot.read;
  urnet::SidecarTeamAuditRowList events = {
      SampleEvent("1", urnet::SidecarTeamAuditPersonInvited, "member.invite", urnet::SidecarTeamAuditActorUser,
                  "sam@northwind.example", "somebody.with-a-very-long-address@design.northwind.example", 0),
      SampleEvent("2", urnet::SidecarTeamAuditPersonAdded, "member.add", urnet::SidecarTeamAuditActorDirectory, "",
                  "dana@northwind.example", 0),
      SampleEvent("3", "", "policy.simulate", urnet::SidecarTeamAuditActorApiKey, "", "", 30),
      SampleEvent("4", urnet::SidecarTeamAuditDomainVerified, "domain.verify", urnet::SidecarTeamAuditActorSystem, "",
                  "northwind.example", 75),
      SampleEvent("5", urnet::SidecarTeamAuditTeamCreated, "network.create", urnet::SidecarTeamAuditActorUser,
                  "sam@northwind.example", "", 1100)};
  events[2].result_id = "refused";
  events[2].result_told = false;
  Webhook webhook;
  webhook.id = "1";
  webhook.url = "https://hooks.northwind.example/urnetwork/audit";
  Webhook fails = webhook;
  fails.id = "2";
  fails.url = "https://siem.northwind.example/in";
  fails.fail_millis = events[2].event_millis;
  snapshot.webhooks = urnet::SidecarTeamWebhookRowList{webhook, fails};
  SampleRows(snapshot.list, snapshot.rows, std::move(events));
  snapshot.days = urnet::SidecarTeamAuditDayList{SampleDay(urnet::SidecarDayToday, 2),
                                                 SampleDay(urnet::SidecarDayYesterday, 1),
                                                 SampleDay(urnet::SidecarDayWeek, 1), SampleDay("2025-11", 1)};
  return snapshot;
}

Snapshot SampleChange(const char* act, const char* step) {
  Snapshot snapshot = Sample();
  Change change;
  change.id = 1;
  change.act_id = act;
  change.state_id = step;
  if (change.act_id == urnet::SidecarTeamWebhookRemove) change.url = snapshot.webhooks->front().url;
  if (change.state_id == urnet::SidecarTeamStepDone) change.secret = "a-sample-that-opens-nothing";
  snapshot.change = std::move(change);
  return snapshot;
}

}  // namespace

void AddTeamAudit(Areas& areas) {
  areas.AddScreen(kTeamAudit, MakesScreen<TeamAuditScreen>());
  areas.AddScreen(kTeamWebhooks, MakesScreen<TeamWebhooksScreen>());
  areas.AddPreview("team-audit", {.section = Section::Account,
                                  .detail = MakesSample<TeamAuditScreen>(Sample()),
                                  .at = {{kTeam, ""}, {kTeamAudit, ""}}});
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamWebhooksScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamAudit, ""}, {kTeamWebhooks, ""}}});
  };
  Snapshot shortened = Sample();
  shortened.show_decided = true;
  shortened.decided_read = SampleRead("content");
  Decided added;
  added.key = "7-aa";
  added.kind_id = urnet::SidecarTeamDecidedAddDevice;
  added.took = true;
  added.device_id = "d3";
  added.device_name = "Workstation";
  added.signer_person_id = "m1";
  added.signer_person_name = "sam@northwind.example";
  added.list_person_id = "m1";
  added.list_person_name = "sam@northwind.example";
  added.list_millis = 1'797'000'000'000;
  Decided removed = added;
  removed.key = "8-bb";
  removed.kind_id = urnet::SidecarTeamDecidedRemovePerson;
  removed.took = false;
  removed.person_id = "4be81c70-88f1-7a4f-9d10-2f6c1b7e0004";
  removed.signer_person_id = removed.signer_person_name = "";
  shortened.decided = urnet::SidecarTeamAuditDecidedRowList{added, removed};
  areas.AddPreview("team-audit-shortened", {.section = Section::Account,
                                            .detail = MakesSample<TeamAuditScreen>(std::move(shortened)),
                                            .at = {{kTeam, ""}, {kTeamAudit, ""}}});
  add("team-webhooks", Sample());
  add("team-webhook-add", SampleChange(urnet::SidecarTeamWebhookAdd, urnet::SidecarTeamStepEdit));
  add("team-webhook-made", SampleChange(urnet::SidecarTeamWebhookAdd, urnet::SidecarTeamStepDone));
  add("team-webhook-remove", SampleChange(urnet::SidecarTeamWebhookRemove, urnet::SidecarTeamStepConfirm));
}

}  // namespace urnw::sidecar::account
