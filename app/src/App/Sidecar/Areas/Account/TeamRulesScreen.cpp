// The Team's access rules (TM7): every rule of the policy that this device last checked,
// whether one thing can reach another, the switch for people's own Bot sessions, and the
// changes that wait for another admin. A change of the rules is confirmed on one sheet,
// which says what it adds and takes out, as the policy writes it.
//
// An answer that can't be given is never shown as a no. Names, notes and selectors come
// from whoever wrote the policy: they stand as they are, never as the app's own words.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamRulesViewController;
using Snapshot = urnet::SidecarTeamRulesSnapshot;
using Rule = urnet::SidecarTeamAccessRuleRow;
using Choice = urnet::SidecarTeamAccessChoice;
using Check = urnet::SidecarTeamAccessCheck;
using RulesChange = urnet::SidecarTeamRulesChange;
using Waiting = urnet::SidecarTeamAccessChange;
using OwnSessions = urnet::SidecarTeamOwnSessions;
using kit::hstring;
using pages::Loc;

// How many rows stand without a search over them.
constexpr size_t kSmallListRowCount = 100;
constexpr int64_t kMostPort = 65'535;
// A rule in the list takes this many lines; its page has all of it.
constexpr int kRuleLineCount = 4;

constexpr const char* kCheckRow = "check";
constexpr const char* kChangeRow = "change-";

// ---- words ----

bool IsDevice(const Choice& choice) { return choice.kind_id == urnet::SidecarTeamAccessDevice; }

hstring ChoiceName(const Choice& choice) {
  if (choice.kind_id == urnet::SidecarTeamAccessBuiltIn) return TeamRole(choice.role_id);
  if (IsDevice(choice) && choice.name.empty()) return Loc("approval_field_device");
  return NameText(choice.name);
}

// What it is, which tells two of one name apart.
hstring ChoiceFacts(const Choice& choice) {
  if (choice.kind_id == urnet::SidecarTeamAccessGroup) return Loc("approval_field_group");
  if (choice.kind_id == urnet::SidecarTeamAccessTag) return Loc("team_role_tag");
  if (!IsDevice(choice)) return {};
  return FactsLine({NameText(choice.email), NameText(choice.address),
                    choice.name.empty() ? ShortId(choice.key) : hstring{}});
}

hstring AnswerWords(const Check& check) {
  if (check.answer_id == urnet::SidecarTeamAccessAllowed) return Loc("team_rules_allowed");
  if (check.answer_id == urnet::SidecarTeamAccessDenied) return Loc("team_rules_denied");
  return Loc("team_rules_unknown");
}

// What keeps one of the two devices out, "" for another reason.
hstring DeviceReason(const std::string& id) {
  if (id == urnet::SidecarTeamAccessReasonUnadmitted) return Loc("team_rules_not_let_in");
  if (id == urnet::SidecarTeamAccessReasonRevoked) return Loc("other_device_revoked");
  if (id == urnet::SidecarTeamAccessReasonExpired) return Loc("claim_expired");
  if (id == urnet::SidecarTeamAccessReasonParked) return Loc("waiting_for_approval");
  if (id == urnet::SidecarTeamAccessReasonSuspended) return Loc("bridge_device_suspended");
  return {};
}

// Why; "" where the answer stands alone, as with a reason of a newer sdk.
hstring AnswerReason(const Check& check) {
  const std::string& id = check.reason_id;
  if (id == urnet::SidecarTeamAccessReasonRule) {
    return check.granted ? Loc("team_rules_why_approved") : Loc("team_rules_why_rule");
  }
  if (id == urnet::SidecarTeamAccessReasonNoRule) return Loc("team_rules_why_none");
  if (id == urnet::SidecarTeamAccessReasonOwnDevices) return Loc("team_rules_why_own_devices");
  if (id == urnet::SidecarTeamAccessReasonShared) return Loc("team_rules_why_shared");
  if (id == urnet::SidecarTeamAccessReasonSealed) return Loc("team_rules_why_sealed");
  return DeviceReason(id).empty() ? PolicyWords(id) : Loc("team_rules_why_device");
}

// Why the switch for own sessions can't be changed, "" where it can.
hstring OwnSessionsReason(const std::string& id) {
  if (id == urnet::SidecarTeamOwnSessionsEnclavesOff) return Loc("team_rules_enclaves_off");
  if (id == urnet::SidecarTeamRulesNoPolicy) return Loc("team_rules_no_policy");
  return TeamReason(id);
}

// What a change of the rules does; "" for one that this app has no words for, which
// nobody can confirm here.
hstring ChangeEffect(const std::string& id) {
  if (id == urnet::SidecarTeamRulesOwnSessionsOn) return Loc("team_rules_own_sessions");
  if (id == urnet::SidecarTeamRulesOwnSessionsOff) return Loc("team_rules_own_sessions_off");
  return {};
}

// Why nothing was saved.
hstring ChangeRefusal(const std::string& id) {
  if (id == urnet::SidecarTeamRulesErrorDevice) return Loc("team_rules_not_here");
  if (id == urnet::SidecarTeamErrorRole) return Loc("team_reason_role");
  if (id == urnet::SidecarTeamOwnSessionsEnclavesOff) return Loc("team_rules_enclaves_off");
  if (id == urnet::SidecarTeamRulesNoPolicy) return Loc("team_rules_no_policy");
  if (id == urnet::SidecarViewNotBuilt) return Loc("coming_soon");
  return Loc("storage_act_refused");
}

hstring LeftOutName(const std::string& id) {
  if (id == "service_settings") return Loc("team_rules_left_services");
  if (id == "versioning_rules") return Loc("team_rules_left_versions");
  return Loc("team_rules_left_other");
}

hstring AsOf(int64_t atMillis) {
  return atMillis == 0 ? hstring{} : Say("go_app_last_seen", InSentence(DateTimeText(atMillis)));
}

// 0 for what is no port.
int64_t PortOf(const std::string& typed) {
  const int64_t port = WholeNumber(typed);
  return kMostPort < port ? 0 : port;
}

class TeamRulesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  // The page over the list that is open: a rule's, a waiting change's, or the check.
  enum class Over { None, Rule, Change, Check };

  explicit TeamRulesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_scope_policy")),
        list_(Loc("team_scope_policy"), Loc("team_failed"),
              {.row = [this](const Rule& rule) { return RowOf(rule); },
               .group = [](const Rule& rule) { return rule.kind_id; },
               .title = [](const Rule& rule) {
                 return rule.kind_id == urnet::SidecarTeamAccessRuleRequest ? Loc("team_role_rule_request")
                                                                            : hstring{};
               }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}) {
    SetBody(list_.root());
    // opened from a role's page: that one's rules
    roleKey_ = route().argument;
    Open([role = roleKey_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openTeamRulesViewController(api);
      if (!role.empty()) controller.setRole(role);
      return controller;
    });
  }

  // `key`: the rule's or the change's.
  void OpenOver(Over over, const std::string& key) {
    over_ = over;
    overKey_ = key;
    rule_.reset();
    if (over == Over::Check) {
      const int64_t port = shown_ && shown_->check ? shown_->check->port : 0;
      port_ = port == 0 ? std::string() : std::to_string(port);
      ++portFill_;
      portLeft_ = false;
    }
    DrawOver();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    if (shown_) list_.Show(shown_->list, shown_->rows);
    list_.ShowHead(Head());
    DrawOver();
    DrawChoosing();
    ShowChange(shown_ && shown_->change ? &*shown_->change : nullptr);
  }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

 private:
  // Whom a sheet chooses, if one is open.
  enum class Choosing { None, Role, Asker, Host };

  // ---- the list ----

  std::vector<kit::Item> Head() {
    std::vector<kit::Item> items;
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    items.push_back(ReadItem(snapshot, PolicyReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!snapshot || !HasContent(*snapshot)) return items;
    if (snapshot->read->stale != "none") {
      if (const hstring asOf = AsOf(snapshot->as_of_millis); !asOf.empty()) items.push_back(NoteItem("as-of", asOf));
    }
    if (!snapshot->has_policy) items.push_back(NoteItem("default", Loc("team_roles_default_policy")));
    AddWaiting(items, *snapshot);
    items.push_back({.key = "check-card",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = kCheckRow,
                          .title = Loc("team_rules_check"),
                          .end = kit::End::Go(),
                          .press = [this] { OpenOver(Over::Check, {}); }}}}});
    if (snapshot->own_sessions) AddOwnSessions(items, *snapshot->own_sessions);
    items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("team_rules_rules")}});
    items.push_back({.key = "of-card",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = "of",
                          .title = Loc("team_rules_of"),
                          .end = kit::End::Go(snapshot->role ? ChoiceName(*snapshot->role) : Loc("team_rules_of_all")),
                          .press = [this] { Choose(Choosing::Role); }}}}});
    if (!snapshot->query.empty() || kSmallListRowCount < list_.count()) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("team_rules_search"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string words) {
                                             Act([words = std::move(words)](const Controller& c) {
                                               c.setQuery(words);
                                             });
                                           }}});
    }
    if (list_.count() == 0) items.push_back(MessageItem("none", NoRules(*snapshot)));
    return items;
  }

  hstring NoRules(const Snapshot& snapshot) const {
    // the policy has the role no more whose rules were asked for
    if (!roleKey_.empty() && !snapshot.role) return Loc("team_role_gone");
    if (!snapshot.query.empty()) return Loc("bot_agents_no_match");
    return snapshot.role ? Loc("team_role_no_rules") : Loc("team_rules_empty");
  }

  kit::Row RowOf(const Rule& rule) {
    return {.key = rule.key,
            .title = RuleTitle(rule),
            .supporting = RuleLine(rule),
            .supportingLines = kRuleLineCount,
            .end = kit::End::Go(),
            .press = [this, key = rule.key] { OpenOver(Over::Rule, key); }};
  }

  void AddWaiting(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    kit::Group group;
    for (const Waiting& change : ValuesOf(snapshot.waiting)) {
      group.rows.push_back({.key = kChangeRow + change.key,
                            .title = ChangeTitle(change),
                            .supporting = ChangeLine(change),
                            .end = kit::End::Go(),
                            .press = [this, key = change.key] { OpenOver(Over::Change, key); }});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "waiting-title", .part = kit::SectionTitle{Loc("other_device_pending")}});
    items.push_back({.key = "waiting", .part = std::move(group)});
    // one signature is the admin's own, so nothing would wait
    if (2 <= snapshot.needed_count) {
      items.push_back(NoteItem("waiting-takes", Say("team_change_takes", snapshot.needed_count, snapshot.admin_count)));
    }
  }

  void AddOwnSessions(std::vector<kit::Item>& items, const OwnSessions& own) {
    // not known: nothing is said to be on or off
    if (own.state_id.empty()) return;
    const bool some = own.state_id == urnet::SidecarTeamOwnSessionsSome;
    const bool enabled = own.edit_reason_id.empty();
    const auto ask = [this](bool on) { Act([on](const Controller& c) { c.openOwnSessions(on); }); };
    kit::Row row{.key = "own-sessions",
                 .title = Loc("team_rules_own_sessions"),
                 .whole = true,
                 .supporting = OwnSessionsReason(own.edit_reason_id),
                 .enabled = enabled};
    if (some) {
      // rules let some people alone: it is neither on nor off, and each way is offered
      row.end = kit::End::Menu(std::vector<kit::Action>{
          {.label = Loc("team_rules_own_sessions_everyone"), .run = [ask] { ask(true); }, .enabled = enabled},
          {.label = Loc("team_rules_own_sessions_nobody"), .run = [ask] { ask(false); }, .enabled = enabled}});
    } else {
      row.end = kit::End::Switch(own.state_id == urnet::SidecarTeamOwnSessionsOn, ask);
    }
    items.push_back({.key = "own-sessions-card", .part = kit::Group{std::vector<kit::Row>{std::move(row)}}});
    if (some) items.push_back(NoteItem("own-sessions-some", Loc("team_rules_own_sessions_some")));
    items.push_back(NoteItem("own-sessions-off", Loc("team_rules_own_sessions_off")));
  }

  // ---- the page over it ----

  void DrawOver() {
    if (!shown_) over_ = Over::None;
    if (over_ == Over::None) {
      CloseInner();
      return;
    }
    const auto back = [this] { OpenOver(Over::None, {}); };
    std::vector<kit::Item> items;
    std::vector<kit::Action> foot;
    if (over_ == Over::Check) {
      OpenInner(kCheckRow, Loc("team_rules_check"), back);
      if (Reads(items)) foot = AddCheck(items, shown_->check.value_or(Check{}));
    } else if (over_ == Over::Change) {
      const Waiting* change = WaitingAt(overKey_);
      if (change) changeName_ = ChangeTitle(*change);
      OpenInner(kChangeRow + overKey_, changeName_, back, change_.root());
      if (Reads(items)) AddChange(items, change);
      change_.Show(std::move(items));
      change_.SetWords(change ? ChangeReason(*change) : hstring{});
      inner().SetFoot({});
      return;
    } else {
      FindRule();
      OpenInner(overKey_, rule_ ? RuleTitle(*rule_) : Loc("team_rules_rules"), back);
      if (Reads(items)) AddRule(items);
    }
    ShowInner(std::move(items));
    inner().SetFoot(std::move(foot));
  }

  // Whether the policy is there to draw from; else why it isn't.
  bool Reads(std::vector<kit::Item>& items) {
    if (HasContent(*shown_)) return true;
    items.push_back(ReadItem(&*shown_, PolicyReadWords(shown_->read)));
    return false;
  }

  // The open rule as it is now. One that a search or another role hides keeps its page: it
  // is gone only from the list that had it.
  void FindRule() {
    const std::string of = (shown_->role ? shown_->role->key : std::string()) + "\n" + shown_->query;
    if (const Rule* rule = list_.Find(overKey_)) {
      rule_ = *rule;
      ruleOf_ = of;
      ruleGone_ = false;
    } else {
      ruleGone_ = !rule_ || ruleOf_ == of;
    }
  }

  void AddRule(std::vector<kit::Item>& items) const {
    if (!rule_ || ruleGone_) {
      items.push_back(MessageItem("gone", Loc("team_role_gone")));
      return;
    }
    items.push_back({.key = "rule", .part = RuleFacts(*rule_)});
    if (rule_->kind_id == urnet::SidecarTeamAccessRuleRequest) {
      items.push_back(NoteItem("request", Loc("team_role_rule_request")));
    }
    if (!rule_->note.empty()) items.push_back(NoteItem("note", NameText(rule_->note)));
  }

  const Waiting* WaitingAt(const std::string& key) const {
    if (!shown_->waiting) return nullptr;
    for (const Waiting& change : *shown_->waiting) {
      if (change.key == key) return &change;
    }
    return nullptr;
  }

  static void AddChange(std::vector<kit::Item>& items, const Waiting* change) {
    if (!change) {
      items.push_back(MessageItem("gone", Loc("team_change_gone")));
      return;
    }
    if (kit::Facts facts = ChangeFacts(*change); !facts.facts.empty()) {
      items.push_back({.key = "facts", .part = std::move(facts)});
    }
    int number = 0;
    for (const hstring& note : ChangeNotes(*change)) {
      items.push_back(NoteItem("note-" + std::to_string(++number), note));
    }
    items.push_back({.key = "signers-title", .part = kit::SectionTitle{SignaturesLine(*change)}});
    if (kit::Group signers = SignerRows(*change); !signers.rows.empty()) {
      items.push_back({.key = "signers", .part = std::move(signers)});
    }
    if (const hstring ends = ChangeEnds(*change); !ends.empty()) items.push_back(NoteItem("ends", ends));
  }

  // ---- the check ----

  // Draws the question and its answer; the page's foot is what comes back.
  std::vector<kit::Action> AddCheck(std::vector<kit::Item>& items, const Check& check) {
    items.push_back(NoteItem("about", Loc("team_rules_check_about")));
    const auto row = [this](const char* key, const hstring& title, const std::optional<Choice>& chosen, Choosing what) {
      return kit::Row{.key = key,
                      .title = title,
                      .end = kit::End::Go(chosen ? ChoiceName(*chosen) : Loc("cloud_choose")),
                      .press = [this, what] { Choose(what); }};
    };
    items.push_back({.key = "between",
                     .part = kit::Group{std::vector<kit::Row>{
                         row("who", Loc("team_rules_check_who"), check.asker, Choosing::Asker),
                         row("host", Loc("team_rules_check_host"), check.host, Choosing::Host)}}});
    if (check.asker && check.host && check.asker->key == check.host->key) {
      items.push_back(NoteItem("same", Loc("team_rules_check_same")));
    }
    items.push_back({.key = "protocol-title", .part = kit::SectionTitle{Loc("team_rules_protocol")}});
    items.push_back({.key = "protocol",
                     .part = kit::Choice{.name = Loc("team_rules_protocol"),
                                         // names of protocols, the same in every language
                                         .options =
                                             std::vector<kit::Option>{
                                                 {.key = urnet::SidecarTeamAccessTcp, .label = L"TCP"},
                                                 {.key = urnet::SidecarTeamAccessUdp, .label = L"UDP"}},
                                         .chosenKey = check.protocol_id,
                                         .chosen = [this](const std::string& id) {
                                           Act([id](const Controller& c) { c.setProtocol(id); });
                                         }}});
    const bool wrong = portLeft_ && !port_.empty() && PortOf(port_) == 0;
    items.push_back({.key = "port",
                     .part = kit::Field{.label = Loc("approval_field_port"),
                                        .text = winrt::to_hstring(port_),
                                        .fill = portFill_,
                                        .line = wrong ? Loc("vless_error_port_invalid") : hstring{},
                                        .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited = [this](std::string text) { SetPort(std::move(text)); },
                                        .entered = [this] { RunCheck(); },
                                        .left = [this] { LeavePort(); }}});
    if (check.state_id == urnet::SidecarTeamAccessCheckDone) AddAnswer(items, check);
    if (check.state_id == urnet::SidecarTeamAccessCheckFailed) {
      AddSaid(items, "failed", Loc("team_rules_check_failed"), kit::Tone::Danger);
    }
    return {{.label = Loc("team_rules_check_run"),
             .run = [this] { RunCheck(); },
             .enabled = check.can_check,
             .busy = check.state_id == urnet::SidecarTeamAccessCheckChecking}};
  }

  void SetPort(std::string typed) {
    const int64_t before = PortOf(port_);
    port_ = std::move(typed);
    const int64_t port = PortOf(port_);
    if (port != before) Act([port](const Controller& c) { c.setPort(port); });
    DrawOver();
  }
  // What is wrong with a port shows once the person left the field.
  void LeavePort() {
    if (portLeft_ || over_ != Over::Check) return;
    portLeft_ = true;
    DrawOver();
  }
  void RunCheck() {
    LeavePort();
    if (shown_ && shown_->check && shown_->check->can_check) Act([](const Controller& c) { c.check(); });
  }

  static void AddAnswer(std::vector<kit::Item>& items, const Check& check) {
    const hstring answer = AnswerWords(check);
    items.push_back({.key = "answer",
                     .part = kit::Group{std::vector<kit::Row>{{.key = "answer-is",
                                                               .title = answer,
                                                               .whole = true,
                                                               .supporting = AnswerReason(check),
                                                               .says = answer}}}});
    const std::optional<Choice>& device = check.of_host ? check.host : check.asker;
    if (const hstring state = DeviceReason(check.reason_id); device && !state.empty()) {
      items.push_back({.key = "device", .part = kit::Facts{{kit::Fact{ChoiceName(*device), state}}}});
    }
    if (check.rule) {
      items.push_back({.key = "rule-title", .part = kit::SectionTitle{RuleTitle(*check.rule)}});
      items.push_back({.key = "rule", .part = RuleFacts(*check.rule)});
    }
    // an answer for a role is about somebody who has that alone
    if (check.asker && !IsDevice(*check.asker)) items.push_back(NoteItem("role", Loc("team_rules_about_role")));
    if (const hstring asOf = AsOf(check.as_of_millis); !asOf.empty()) items.push_back(NoteItem("answer-as-of", asOf));
  }

  // ---- whom to choose ----

  void Choose(Choosing what) {
    choosing_ = what;
    DrawChoosing();
  }

  void Search(const std::string& query) {
    Act([query, hosts = choosing_ == Choosing::Host](const Controller& c) {
      if (hosts) {
        c.setHostQuery(query);
      } else {
        c.setAskerQuery(query);
      }
    });
  }

  // The next choice starts from all of them.
  void EndChoosing() {
    if (choosing_ == Choosing::None) return;
    Search({});
    choosing_ = Choosing::None;
  }

  // `key` is "" for the row that chooses none of them.
  void Chosen(const std::string& key) {
    Act([key, what = choosing_](const Controller& c) {
      if (what == Choosing::Role) {
        c.setRole(key);
      } else if (what == Choosing::Asker) {
        c.setAsker(key);
      } else if (what == Choosing::Host) {
        c.setHost(key);
      }
    });
    if (choosing_ == Choosing::Role) roleKey_ = key;
    EndChoosing();
    choice_.Close();
  }

  void DrawChoosing() {
    if (!shown_ || !shown_->check) choosing_ = Choosing::None;
    if (choosing_ == Choosing::None) {
      choice_.Close();
      return;
    }
    const Check& check = *shown_->check;
    const bool ofRole = choosing_ == Choosing::Role;
    const bool ofHost = choosing_ == Choosing::Host;
    const std::optional<Choice>& chosen = ofRole ? shown_->role : ofHost ? check.host : check.asker;
    const std::string& query = ofHost ? check.host_query : check.asker_query;
    const auto& choices = ValuesOf(ofHost ? check.hosts : check.askers);
    // the devices come last, so with one of them there every role is
    const bool more = ofHost   ? check.more_hosts
                      : ofRole ? check.more_askers && (choices.empty() || !IsDevice(choices.back()))
                               : check.more_askers;
    const std::string chosenKey = chosen ? chosen->key : std::string();
    const auto row = [this, &chosenKey](const std::string& key, const hstring& title, const hstring& facts) {
      return kit::Row{.key = "choice-" + key,
                      .title = title,
                      .whole = true,
                      .supporting = facts,
                      .end = kit::End::Choice(key == chosenKey),
                      .press = [this, key] { Chosen(key); }};
    };
    SheetParts parts{.title = ofRole   ? Loc("team_rules_of")
                              : ofHost ? Loc("team_rules_check_host")
                                       : Loc("team_rules_check_who")};
    // what is found needs no field while all of it is on the screen
    if (more || !query.empty()) {
      parts.items.push_back(
          {.key = "search",
           .part = kit::Search{.name = ofHost ? Loc("bridge_search_devices") : Loc("team_rules_check_search"),
                               .query = winrt::to_hstring(query),
                               .changed = [this](std::string words) { Search(words); }}});
    }
    if (ofRole && query.empty()) {
      parts.items.push_back(
          {.key = "all", .part = kit::Group{std::vector<kit::Row>{row({}, Loc("team_rules_of_all"), {})}}});
    }
    kit::Group group;
    for (const Choice& choice : choices) {
      // rules are listed for a role, a group or a tag
      if (ofRole && IsDevice(choice)) continue;
      group.rows.push_back(row(choice.key, ChoiceName(choice), ChoiceFacts(choice)));
    }
    if (group.rows.empty()) {
      parts.items.push_back(NoteItem("no-match", Loc("bot_agents_no_match")));
    } else {
      parts.items.push_back({.key = "choices", .part = std::move(group)});
    }
    if (more) parts.items.push_back(NoteItem("more", Loc("team_rules_more")));
    parts.leave = Loc("cancel");
    choice_.Show(root(), context(), std::move(parts), [this] { EndChoosing(); });
  }

  // ---- a change of the rules ----

  void ShowChange(const RulesChange* change) {
    if (!change) {
      save_.Close();
      return;
    }
    const std::string& step = change->state_id;
    const int64_t id = change->id;
    const bool saving = step == urnet::SidecarTeamRulesStepSaving;
    const bool asked = saving || step == urnet::SidecarTeamRulesStepConfirm;
    const bool reading = step == urnet::SidecarTeamRulesStepReading;
    const hstring effect = ChangeEffect(change->change_id);
    kit::Action save;
    if (asked || reading) {
      save = {.label = Loc("save"),
              .run = [this, id] { Act([id](const Controller& c) { c.confirmChange(id); }); },
              // nobody agrees to what this app can't say
              .enabled = step == urnet::SidecarTeamRulesStepConfirm && !effect.empty(),
              .busy = saving,
              .agrees = true};
    }
    SheetParts parts = ActParts(Loc("team_rules_change"), std::move(save));
    if (reading) {
      parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 2}});
    } else if (asked) {
      parts.items.push_back(WordsItem("effect", effect.empty() ? Loc("team_change_not_shown") : effect));
      AddRules(parts.items, "added", Loc("team_rules_added"), change->added);
      AddRules(parts.items, "removed", Loc("team_rules_removed"), change->removed);
      AddLeftOut(parts.items, *change);
      parts.asked = AskedBy(*change, {"state_id", "error_id"});
    } else {
      const bool done = step == urnet::SidecarTeamRulesStepDone;
      const bool changed = step == urnet::SidecarTeamRulesStepChanged;
      AddSaid(parts.items, "told",
              done      ? Loc("team_rules_saved")
              : changed ? Loc("team_rules_changed")
                        : ChangeRefusal(change->error_id),
              done || changed ? kit::Tone::Neutral : kit::Tone::Danger);
    }
    save_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.closeChange(id); }); });
  }

  // Rules as the policy writes them, each whole.
  static void AddRules(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                       const std::optional<urnet::StringList>& rules) {
    kit::Group group;
    for (const std::string& rule : ValuesOf(rules)) {
      group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                            .title = hstring{LeftToRightText(std::wstring(NameText(rule)))},
                            .code = true,
                            .whole = true});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
    items.push_back({.key = key, .part = std::move(group)});
  }

  // Settings that the save leaves out, with who signed them.
  static void AddLeftOut(std::vector<kit::Item>& items, const RulesChange& change) {
    kit::Facts facts;
    for (const auto& record : ValuesOf(change.left_out)) {
      facts.facts.push_back({LeftOutName(record.record_id), record.signer ? SubjectName(*record.signer) : hstring{}});
    }
    if (facts.facts.empty()) return;
    items.push_back({.key = "left-title", .part = kit::SectionTitle{Loc("approval_field_left_out")}});
    items.push_back({.key = "left", .part = std::move(facts)});
    items.push_back(NoteItem("left-why", Loc("team_rules_left_out")));
  }

  std::optional<Snapshot> shown_;
  RowList<Rule> list_;
  Over over_ = Over::None;
  std::string overKey_;
  // the open rule as it was last seen, in which list, and whether that lost it
  std::optional<Rule> rule_;
  std::string ruleOf_;
  bool ruleGone_ = false;
  // the page of a change that waits; one that waits no more keeps the name it had
  FootedColumn change_;
  hstring changeName_;
  // whose rules alone were asked for, "" for all
  std::string roleKey_;
  std::string port_;
  int64_t portFill_ = 0;
  bool portLeft_ = false;
  Choosing choosing_ = Choosing::None;
  // last, so they close while what they draw still stands
  SheetSlot choice_;
  SheetSlot save_;
};

// ---- to look at with no account ------------------------------------------------

Rule SampleRule(const char* key, int64_t number, const char* name, urnet::StringList from, urnet::StringList to,
                urnet::StringList ports) {
  Rule rule;
  rule.key = key;
  rule.kind_id = urnet::SidecarTeamAccessRuleGrant;
  rule.number = number;
  rule.name = name;
  rule.from = std::move(from);
  rule.to = std::move(to);
  rule.ports = std::move(ports);
  return rule;
}

Choice SampleChoice(const char* key, const char* kind, const char* name) {
  Choice choice;
  choice.key = key;
  choice.kind_id = kind;
  (choice.kind_id == urnet::SidecarTeamAccessBuiltIn ? choice.role_id : choice.name) = name;
  return choice;
}

urnet::SidecarTeamAccessSubject SamplePerson(const char* email) {
  urnet::SidecarTeamAccessSubject person;
  person.email = email;
  return person;
}

// ana@northwind.example is to be an admin, and one of two signed that.
Waiting SampleWaiting() {
  Waiting change;
  change.key = "waits";
  change.change_id = urnet::SidecarTeamChangeRoles;
  urnet::SidecarTeamAccessRoleChange role;
  role.person = SamplePerson("ana@northwind.example");
  role.before_role_id = urnet::SidecarTeamRoleMember;
  role.after_role_id = urnet::SidecarTeamRoleAdmin;
  change.roles = std::vector<urnet::SidecarTeamAccessRoleChange>{std::move(role)};
  urnet::SidecarTeamAccessSubject signer = SamplePerson("sam@northwind.example");
  signer.device_id = "1";
  signer.device_name = "Studio";
  change.signers = std::vector<urnet::SidecarTeamAccessSubject>{std::move(signer)};
  change.signed_count = 1;
  change.needed_count = 2;
  change.ends_millis = 1'798'000'000'000;
  return change;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.has_policy = true;
  snapshot.as_of_millis = 1'797'000'000'000;
  snapshot.needed_count = 2;
  snapshot.admin_count = 3;
  snapshot.own_sessions = OwnSessions{};
  snapshot.own_sessions->state_id = urnet::SidecarTeamOwnSessionsOn;
  Check check;
  check.protocol_id = urnet::SidecarTeamAccessTcp;
  check.state_id = urnet::SidecarTeamAccessCheckEdit;
  check.askers = std::vector<Choice>{
      SampleChoice("admin", urnet::SidecarTeamAccessBuiltIn, urnet::SidecarTeamRoleAdmin),
      SampleChoice("group:design", urnet::SidecarTeamAccessGroup, "group:design"),
      SampleChoice("tag:web", urnet::SidecarTeamAccessTag, "tag:web")};
  check.hosts = std::vector<Choice>{SampleChoice("device-1", urnet::SidecarTeamAccessDevice, "db-1"),
                                    SampleChoice("device-2", urnet::SidecarTeamAccessDevice, "db-2")};
  snapshot.check = std::move(check);
  urnet::SidecarTeamAccessRuleRowList rules = {
      SampleRule("r1", 1, "", {"group:admin"}, {"*"}, {"*"}),
      SampleRule("r2", 2, "Databases", {"group:design", "tag:web"}, {"tag:db"}, {"8443"}),
      SampleRule("r3", 3, "", {"group:design"}, {"tag:web"}, {"80", "443"})};
  rules[1].note = "Until the move is done.";
  rules[1].expires_millis = 1'798'000'000'000;
  rules[2].kind_id = urnet::SidecarTeamAccessRuleRequest;
  rules[2].approvers = urnet::StringList{"group:admin"};
  rules[2].approver_count = 2;
  rules[2].max_duration_millis = 4 * 3'600'000;
  SampleRows(snapshot.list, snapshot.rows, std::move(rules));
  return snapshot;
}

// The check, answered.
Snapshot SampleAnswer(const char* answer, const char* reason) {
  Snapshot snapshot = Sample();
  Check& check = *snapshot.check;
  check.asker = (*check.askers)[1];
  check.host = (*check.hosts)[0];
  check.port = 8443;
  check.can_check = true;
  check.state_id = urnet::SidecarTeamAccessCheckDone;
  check.answer_id = answer;
  check.reason_id = reason;
  check.as_of_millis = snapshot.as_of_millis;
  if (check.reason_id == urnet::SidecarTeamAccessReasonRule) check.rule = (*snapshot.rows)[1];
  return snapshot;
}

Snapshot SampleSave(const char* step, const char* error = "") {
  Snapshot snapshot = Sample();
  RulesChange change;
  change.id = 1;
  change.change_id = urnet::SidecarTeamRulesOwnSessionsOff;
  change.state_id = step;
  change.error_id = error;
  change.removed = std::vector<std::string>{
      R"({"action":"accept","src":["autogroup:member"],"dst":["autogroup:self"],"app":["bot"]})"};
  snapshot.change = std::move(change);
  return snapshot;
}

}  // namespace

void AddTeamRules(Areas& areas) {
  using Over = TeamRulesScreen::Over;
  areas.AddScreen(kTeamRules, MakesScreen<TeamRulesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, Over over = Over::None, const char* key = "") {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), over, key](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamRulesScreen>(context);
                                  screen->ShowSample(sample);
                                  if (over != Over::None) screen->OpenOver(over, key);
                                  return screen;
                                },
                            .at = {{kTeam, ""}, {kTeamRules, ""}}});
  };
  add("team-rules", Sample());
  Snapshot waits = Sample();
  waits.waiting = std::vector<Waiting>{SampleWaiting()};
  waits.own_sessions->state_id = urnet::SidecarTeamOwnSessionsSome;
  add("team-rules-waiting", waits);
  add("team-rules-waiting-one", std::move(waits), Over::Change, "waits");
  Snapshot plain = Sample();
  plain.has_policy = false;
  plain.own_sessions->edit_reason_id = urnet::SidecarTeamRulesNoPolicy;
  plain.rows->resize(1);
  SampleRows(plain.list, plain.rows, *plain.rows);
  add("team-rules-default", std::move(plain));
  Snapshot forked;
  forked.read = SampleRead("unavailable");
  forked.read->error_id = urnet::SidecarTeamAccessForked;
  add("team-rules-forked", std::move(forked));
  add("team-rules-one", Sample(), Over::Rule, "r2");
  add("team-rules-request", Sample(), Over::Rule, "r3");
  add("team-rules-gone", Sample(), Over::Rule, "r9");
  add("team-rules-check", Sample(), Over::Check);
  add("team-rules-allowed", SampleAnswer(urnet::SidecarTeamAccessAllowed, urnet::SidecarTeamAccessReasonRule),
      Over::Check);
  add("team-rules-denied", SampleAnswer(urnet::SidecarTeamAccessDenied, urnet::SidecarTeamAccessReasonNoRule),
      Over::Check);
  add("team-rules-unknown", SampleAnswer(urnet::SidecarTeamAccessUnknown, urnet::SidecarTeamAccessReasonSealed),
      Over::Check);
  add("team-rules-change", SampleSave(urnet::SidecarTeamRulesStepConfirm));
  add("team-rules-saved", SampleSave(urnet::SidecarTeamRulesStepDone));
  add("team-rules-not-here", SampleSave(urnet::SidecarTeamRulesStepFailed, urnet::SidecarTeamRulesErrorDevice));
}

}  // namespace urnw::sidecar::account
