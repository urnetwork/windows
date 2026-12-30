// The Team's access rules (TM7): every rule of the policy that this device last checked,
// whether one thing can reach another, the switch for people's own Bot sessions, and the
// changes that wait for another admin. An admin adds, changes, moves and removes rules
// here: that stays in a draft, which one sheet reviews and saves (TeamReview.h).
//
// An answer that can't be given is never shown as a no. Names, notes and selectors come
// from whoever wrote the policy: they stand as they are, never as the app's own words.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamGroupWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamReview.h"
#include "Sidecar/Areas/Account/TeamRuleEditor.h"
#include "Sidecar/Areas/Account/TeamRuleParts.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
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
using Editor = urnet::SidecarTeamRuleEditor;
using Waiting = urnet::SidecarTeamAccessChange;
using OwnSessions = urnet::SidecarTeamOwnSessions;
using ComputerUnlock = urnet::SidecarTeamComputerUnlock;
using Sign = std::decay_t<decltype(*std::declval<Snapshot>().sign)>;
using kit::hstring;
using pages::Loc;

// How many rows stand without a search over them.
constexpr size_t kSmallListRowCount = 100;
// A rule in the list takes this many lines; its page has all of it.
constexpr int kRuleLineCount = 4;

constexpr const char* kCheckRow = "check";
constexpr const char* kChangeRow = "change-";
constexpr const char* kEditRow = "edit-";
// the approvals' page, by its place in Settings
constexpr const char* kApprovals = "pending_approvals";
// Segoe Fluent's Add
constexpr const wchar_t* kGlyphAdd = L"\xE710";

// ---- words ----

bool IsDevice(const Choice& choice) { return choice.kind_id == urnet::SidecarTeamAccessDevice; }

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

// Why a switch over the rules can't be changed, "" where it can.
hstring SwitchReason(const std::string& id) {
  if (id == urnet::SidecarTeamOwnSessionsEnclavesOff) return Loc("team_rules_enclaves_off");
  if (id == urnet::SidecarTeamRulesNoPolicy) return Loc("team_rules_no_policy");
  return TeamReason(id);
}

hstring AsOf(int64_t atMillis) {
  return atMillis == 0 ? hstring{} : Say("go_app_last_seen", InSentence(DateTimeText(atMillis)));
}

// 0 for what is no port.
int64_t PortOf(const std::string& typed) {
  const int64_t port = WholeNumber(typed);
  return urnet::SidecarPortMax < port ? 0 : port;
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
    SetBody(draft_.root());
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

  // For a preview: the sheet of a field of the rule being written.
  void OpenField(const std::string& field) {
    editor_.OpenField(field);
    DrawOver();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    if (shown_) list_.Show(shown_->list, shown_->rows);
    list_.ShowHead(Head());
    DrawDraft();
    DrawOver();
    DrawChoosing();
    DrawNew();
    DrawReview();
    DrawSign();
  }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }
  // The next sidecar's controller has no port yet, and counts its editors from 1 again.
  void OnLeavingSidecar() override {
    port_.clear();
    ++portFill_;
    portLeft_ = false;
    editorId_ = 0;
  }
  // a rule being written takes the whole width
  bool InnerBeside() const override { return !shown_ || !shown_->editor; }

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
    if (snapshot->taken) AddTaken(items, *snapshot->taken);
    AddStart(items, *snapshot);
    AddWaiting(items, *snapshot);
    items.push_back({.key = "check-card",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = kCheckRow,
                          .title = Loc("team_rules_check"),
                          .end = kit::End::Go(),
                          .press = [this] { OpenOver(Over::Check, {}); }}}}});
    if (snapshot->own_sessions) AddOwnSessions(items, *snapshot->own_sessions);
    if (snapshot->computer_unlock) AddComputerUnlock(items, *snapshot->computer_unlock);
    AddPolicy(items, *snapshot);
    items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("team_rules_rules")}});
    items.push_back({.key = "of-card",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = "of",
                          .title = Loc("team_rules_of"),
                          .end = kit::End::Go(snapshot->role ? AccessChoiceName(*snapshot->role) : Loc("team_rules_of_all")),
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
            // what the draft does with it comes first
            .supporting = FactsLine({MarkWords(rule.mark_id), RuleLine(rule)}),
            .supportingLines = kRuleLineCount,
            .end = kit::End::Go(),
            .press = [this, key = rule.key] { OpenOver(Over::Rule, key); }};
  }

  // Rules that this device took over without having checked every change before them: what
  // they allow more is said before the button that says they were seen, which changes none.
  void AddTaken(std::vector<kit::Item>& items, const urnet::SidecarTeamRulesTaken& taken) {
    items.push_back({.key = "taken-title", .part = kit::SectionTitle{Loc("team_rules_taken_title")}});
    items.push_back(NoteItem("taken-body", taken.before_millis == 0
                                               ? Loc("team_rules_taken_body_unknown")
                                               : Say("team_rules_taken_body", InSentence(DayText(taken.before_millis)))));
    if (taken.signed_by) {
      const hstring name = taken.signed_by->recovery ? Loc("team_change_recovery") : SubjectName(*taken.signed_by);
      items.push_back(NoteItem("taken-signed", Say("team_rules_taken_signed", InSentence(name),
                                                   InSentence(DayText(taken.taken_millis)))));
    }
    kit::Group gains;
    for (const auto& effect : ValuesOf(taken.gains)) {
      gains.rows.push_back({.key = "taken-gain-" + std::to_string(gains.rows.size()),
                            .title = SubjectNames(effect.who, effect.who_count),
                            .whole = true,
                            .supporting = EffectWords(effect)});
    }
    if (!taken.compared) {
      items.push_back(NoteItem("taken-unknown", Loc("team_rules_taken_unknown")));
    } else if (gains.rows.empty()) {
      items.push_back(NoteItem("taken-same", Loc("team_rules_taken_same")));
    } else {
      items.push_back(NoteItem("taken-more", Loc("team_rules_taken_more")));
      items.push_back({.key = "taken-gains", .part = std::move(gains)});
      if (0 < taken.more_gain_count) {
        items.push_back(NoteItem("taken-more-count", Say("team_rules_effects_more", taken.more_gain_count)));
      }
    }
    if (taken.step_id == urnet::SidecarTeamRulesTakenFailed) {
      items.push_back(NoteItem("taken-failed", Loc("team_rules_taken_failed")));
    }
    items.push_back(
        {.key = "taken-seen",
         .part = kit::Actions{{{.label = Loc("team_rules_taken_seen"),
                                .run = [this, key = taken.key] { Act([key](const Controller& c) { c.seeRulesTaken(key); }); },
                                .busy = taken.step_id == urnet::SidecarTeamRulesTakenWorking}}}});
  }

  // A Team follows the policy that every Team has until it takes one of its own, and only
  // that can be changed.
  void AddStart(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    if (snapshot.edit_reason_id != urnet::SidecarTeamRulesNoPolicy) return;
    items.push_back({.key = "start-card",
                     .part = kit::Group{std::vector<kit::Row>{
                         {.key = "start",
                          .title = Loc("team_rules_start"),
                          .whole = true,
                          .supporting = Loc("team_rules_start_about"),
                          .end = kit::End::Go(),
                          .press = [this] { Act([](const Controller& c) { c.startPolicy(); }); }}}}});
  }

  // What the policy is besides its rules, and why they can't be changed here.
  static void AddPolicy(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    if (const hstring why = PolicyEditReason(snapshot.edit_reason_id); !why.empty()) {
      items.push_back(NoteItem("edit-why", why));
    }
    if (snapshot.saved_by && snapshot.as_of_millis != 0) {
      items.push_back(NoteItem("saved-by", Say("team_rules_saved_by", std::wstring(SubjectName(*snapshot.saved_by)),
                                               InSentence(DateTimeText(snapshot.as_of_millis)))));
    }
    if (0 < snapshot.test_count) items.push_back(NoteItem("tests", Say("team_rules_tests", snapshot.test_count)));
    if (const hstring kept = Selectors(snapshot.kept_keys); !kept.empty()) {
      items.push_back(NoteItem("kept", Say("team_rules_kept", std::wstring(kept))));
    }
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
                 .supporting = SwitchReason(own.edit_reason_id),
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

  // Whether a person may approve what an agent on their own computer asks for with its unlock.
  void AddComputerUnlock(std::vector<kit::Item>& items, const ComputerUnlock& unlock) {
    // not known: nothing is said to be on or off
    if (unlock.state_id.empty()) return;
    const bool on = unlock.state_id == urnet::SidecarTeamUnlockOn;
    kit::Row row{.key = "unlock",
                 .title = Loc("team_rules_unlock"),
                 .whole = true,
                 .supporting = SwitchReason(unlock.edit_reason_id),
                 .end = kit::End::Switch(
                     on, [this](bool wanted) { Act([wanted](const Controller& c) { c.openComputerUnlock(wanted); }); }),
                 .enabled = unlock.edit_reason_id.empty()};
    items.push_back({.key = "unlock-card", .part = kit::Group{std::vector<kit::Row>{std::move(row)}}});
    if (unlock.state_id == urnet::SidecarTeamUnlockSome) {
      items.push_back(NoteItem("unlock-some", Loc("team_rules_unlock_some")));
    } else if (on && 0 < unlock.rule_count) {
      items.push_back(NoteItem("unlock-except", Loc("team_rules_unlock_on_except")));
    }
    items.push_back(NoteItem("unlock-note", Loc("team_rules_unlock_note")));
  }

  // ---- the draft ----

  bool CanEdit() const { return shown_ && HasContent(*shown_) && shown_->edit_reason_id.empty(); }

  // The plus in the bar, and the foot while something waits to be saved.
  void DrawDraft() {
    page().SetAction(CanEdit() ? std::optional<kit::Action>(kit::Action{.label = Loc("team_rules_new"),
                                                                        .run = [this] { ChooseNew(true); },
                                                                        .glyph = kGlyphAdd})
                               : std::nullopt);
    page().SetFoot(draft_.Show(
        shown_ ? shown_->draft : std::nullopt,
        {.discard = [this] {
           Ask(DiscardQuestion([this] { Act([](const Controller& c) { c.discardDraft(); }); }));
         },
         .review = [this] { Act([](const Controller& c) { c.review(); }); }}));
  }

  // A new rule gives access, or lets people ask for it: a sheet asks which.
  void ChooseNew(bool open) {
    choosesNew_ = open;
    DrawNew();
  }
  void DrawNew() {
    if (!CanEdit()) choosesNew_ = false;
    if (!choosesNew_) {
      new_.Close();
      return;
    }
    const auto row = [this](const char* kind, const hstring& title, const hstring& about) {
      return kit::Row{.key = kind,
                      .title = title,
                      .whole = true,
                      .supporting = about,
                      .end = kit::End::Go(),
                      .press = [this, kind] {
                        ChooseNew(false);
                        Act([kind](const Controller& c) { c.addRule(kind); });
                      }};
    };
    SheetParts parts{.title = Loc("team_rules_new")};
    parts.items.push_back(
        {.key = "kinds",
         .part = kit::Group{std::vector<kit::Row>{
             row(urnet::SidecarTeamAccessRuleGrant, Loc("team_rules_new_access"), {}),
             row(urnet::SidecarTeamAccessRuleRequest, Loc("team_rules_new_request"), Loc("team_role_rule_request"))}}});
    parts.leave = Loc("cancel");
    new_.Show(root(), context(), std::move(parts), [this] { choosesNew_ = false; });
  }

  void DrawReview() {
    if (!shown_ || !shown_->change) {
      review_.Close();
      return;
    }
    const RulesChange& change = *shown_->change;
    review_.Show(root(), context(), ReviewSheet(change, reviews_),
                 [this, id = change.id] { Act([id](const Controller& c) { c.closeChange(id); }); });
  }

  // ---- the page over it ----

  // The rule being written, over whatever was open: the same page is there after it.
  void DrawEditor(const Editor& editor) {
    const std::vector<Rule>& rows = ValuesOf(shown_->rows);
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const Rule& r) { return r.key == editor.row_key; });
    // it keeps its name while a search or somebody else's save takes its row away
    if (editorId_ != editor.id) editorName_ = {};
    editorId_ = editor.id;
    if (row != rows.end()) {
      editorName_ = RuleTitle(*row);
    } else if (editorName_.empty()) {
      editorName_ = editor.row_key.empty() ? Loc("team_rules_new")
                    : rule_                ? RuleTitle(*rule_)
                                           : Loc("team_rules_rules");
    }
    OpenInner(kEditRow + std::to_string(editor.id), editorName_, [this] { LeaveEditor(); }, editor_.root());
    inner().SetFoot(editor_.Show(root(), context(), editor));
  }
  void LeaveEditor() {
    const auto close = [this] { Act([](const Controller& c) { c.closeRule(); }); };
    if (shown_ && shown_->editor && TeamRuleEditor::LosesWork(*shown_->editor)) {
      Ask(DiscardQuestion(close));
    } else {
      close();
    }
  }

  void DrawOver() {
    if (shown_ && shown_->editor) {
      DrawEditor(*shown_->editor);
      return;
    }
    editor_.Close();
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
      change_.SetWords(change ? CantSign(*change) : hstring{});
      inner().SetFoot(change && HasContent(*shown_) ? SignFoot(*change) : std::vector<kit::Action>{});
      return;
    } else {
      FindRule();
      OpenInner(overKey_, rule_ ? RuleTitle(*rule_) : Loc("team_rules_rules"), back);
      std::vector<kit::Action> menu;
      if (Reads(items)) foot = AddRule(items, menu);
      inner().SetMenu(std::move(menu));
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

  // The answer is the page's foot, and `menu` what else can be done with the rule.
  std::vector<kit::Action> AddRule(std::vector<kit::Item>& items, std::vector<kit::Action>& menu) {
    if (!rule_ || ruleGone_) {
      items.push_back(MessageItem("gone", Loc("team_role_gone")));
      return {};
    }
    const Rule& rule = *rule_;
    const bool conflict = rule.mark_id == urnet::SidecarTeamRulesMarkConflict;
    const bool removed = rule.mark_id == urnet::SidecarTeamRulesMarkRemoved;
    if (!rule.mark_id.empty()) items.push_back({.key = "mark", .part = MarkOf(rule)});
    items.push_back({.key = "rule", .part = RuleFacts(rule)});
    if (rule.kind_id == urnet::SidecarTeamAccessRuleRequest) {
      items.push_back(NoteItem("request", Loc("team_role_rule_request")));
    }
    if (!rule.note.empty()) items.push_back(NoteItem("note", NameText(rule.note)));
    if (!rule.comment.empty()) {
      items.push_back({.key = "comment-title", .part = kit::SectionTitle{Loc("team_rule_comment")}});
      items.push_back({.key = "comment", .part = kit::Words{PolicyText(rule.comment), kit::WordsUse::Code}});
    }
    if (const hstring kept = Selectors(rule.kept_keys); !kept.empty()) {
      items.push_back(NoteItem("kept", Say("team_rule_kept", std::wstring(kept))));
    }
    if (!CanEdit() || conflict || removed) return {};
    const auto move = [this, key = rule.key](bool up) {
      Act([key, up](const Controller& c) { up ? c.moveRuleUp(key) : c.moveRuleDown(key); });
    };
    if (rule.can_move) {
      menu.push_back(
          {.label = Loc("bot_deadline_move_up"), .run = [move] { move(true); }, .enabled = rule.can_move_up});
      menu.push_back(
          {.label = Loc("team_rule_move_down"), .run = [move] { move(false); }, .enabled = rule.can_move_down});
    }
    // it can be undone until the draft is saved, so nothing is asked
    menu.push_back({.label = Loc("remove"),
                    .run = [this, key = rule.key, added = IsAdded(rule)] {
                      if (added) OpenOver(Over::None, {});
                      Act([key](const Controller& c) { c.removeRule(key); });
                    },
                    .danger = true});
    return {{.label = Loc("programs_edit"),
             .run = [this, key = rule.key] { Act([key](const Controller& c) { c.editRule(key); }); }}};
  }

  // A rule that is only in the draft is gone with what is undone.
  static bool IsAdded(const Rule& rule) { return rule.mark_id == urnet::SidecarTeamRulesMarkAdded; }

  // What the draft does with the open rule, and the way back.
  kit::Attention MarkOf(const Rule& rule) {
    const bool conflict = rule.mark_id == urnet::SidecarTeamRulesMarkConflict;
    const bool wasRemoved = rule.wanted_id == urnet::SidecarTeamRulesMarkRemoved;
    kit::Attention mark{.title = MarkWords(rule.mark_id), .text = Loc("team_rule_unsaved")};
    if (rule.mark_id == urnet::SidecarTeamRulesMarkMoved) mark.text = mark.text + L" " + Loc("team_rule_order");
    if (conflict) mark.text = wasRemoved ? Loc("team_rule_conflict_removed") : Loc("team_rule_conflict_changed");
    mark.actions.push_back({.label = Loc("burner_undo"), .run = [this, key = rule.key, added = IsAdded(rule)] {
                              if (added) OpenOver(Over::None, {});
                              Act([key](const Controller& c) { c.undoRule(key); });
                            }});
    if (conflict && !wasRemoved) {
      // the person's version becomes a rule of its own, with a row of its own
      mark.actions.push_back({.label = Loc("team_rule_keep"), .run = [this, key = rule.key] {
                                OpenOver(Over::None, {});
                                Act([key](const Controller& c) { c.keepConflict(key); });
                              }});
    }
    return mark;
  }

  // ---- this person's signature on another admin's change ----

  // Whether this app has the words for all of the change: nobody signs what the page leaves
  // out. That it can be signed at all is the sdk's to say.
  static bool Shows(const Waiting& change) {
    return SaysChange(change) && (change.change_id != "role_rights" || SaysRightsChange(change));
  }

  static hstring CantSign(const Waiting& change) {
    return change.reason_id.empty() && !Shows(change) ? Loc("team_change_not_shown") : ChangeReason(change);
  }

  std::vector<kit::Action> SignFoot(const Waiting& change) {
    // a device that waits is looked at where the rest of it stands
    if (change.reason_id == "on_approvals") {
      return {{.label = Loc("other_device_review"), .run = [this] { context().open({kApprovals, ""}); }}};
    }
    if (!change.reason_id.empty() || !Shows(change)) return {};
    return {{.label = Loc("team_sign"),
             .run = [this, key = change.key] { Act([key](const Controller& c) { c.openSign(key); }); }}};
  }

  // All of the change once more with what the signature does. What is signed is what the
  // row said when this opened.
  void DrawSign() {
    if (!shown_ || !shown_->sign) {
      sign_.Close();
      return;
    }
    const Sign& sign = *shown_->sign;
    const std::string& step = sign.state_id;
    const int64_t id = sign.id;
    const Waiting* change = WaitingAt(sign.key);
    const bool done = step == urnet::SidecarTeamStepDone;
    const bool failed = step == urnet::SidecarTeamStepFailed;
    // the provider's groups are being read: until then nobody knows what is signed
    const bool reads = step == urnet::SidecarTeamStepChecking;
    kit::Action act;
    if (!done && !failed && !reads) {
      act = {.label = Loc("team_sign"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmSign(id); }); },
             .enabled = step == urnet::SidecarTeamStepConfirm && change && Shows(*change),
             .busy = step == urnet::SidecarTeamStepSending,
             .agrees = true};
    }
    SheetParts parts = ActParts(change ? ChangeTitle(*change) : Loc("team_sign"), std::move(act));
    if (done) {
      // when it ends is said by its row, while it still waits
      AddSigned(parts.items, sign.signature_id, Loc("team_sign_done"), change ? change->ends_millis : 0);
    } else if (failed) {
      AddSaid(parts.items, "failed", SigningRefusal(sign.error_id, sign.presence_id), kit::Tone::Danger);
    } else {
      AddChange(parts.items, change);
      if (reads) parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 2}});
      if (change && !reads) {
        AddGroupLosses(parts.items, sign.losing, sign.by_sign_in);
        if (sign.completes) {
          parts.items.push_back(WordsItem("completes", Loc("team_sign_completes")));
        } else if (0 < sign.missing_after) {
          parts.items.push_back(WordsItem("missing", Say("team_sign_missing", sign.missing_after)));
        }
        parts.asked = AskedBy(*change);
        // who loses the role is asked too
        for (const auto& person : ValuesOf(sign.losing)) parts.asked += person.key + "\n";
      }
    }
    sign_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.cancelSign(id); }); });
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
    // the rights of a role, and then person by person
    if (kit::Group role = RoleRightsRows(change->role_name, *change); !role.rows.empty()) {
      items.push_back({.key = "role-rights", .part = std::move(role)});
    }
    if (kit::Group rights = RightsRows(change->people); !rights.rows.empty()) {
      items.push_back({.key = "rights", .part = std::move(rights)});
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
                      .end = kit::End::Go(chosen ? AccessChoiceName(*chosen) : Loc("cloud_choose")),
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
      items.push_back({.key = "device", .part = kit::Facts{{kit::Fact{AccessChoiceName(*device), state}}}});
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
      group.rows.push_back(row(choice.key, AccessChoiceName(choice), ChoiceFacts(choice)));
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

  std::optional<Snapshot> shown_;
  RowList<Rule> list_;
  DraftBody draft_{list_.root()};
  const ReviewActs reviews_ = ReviewActsOf<Controller>(
      [this](std::function<void(const Controller&)> act) { Act(std::move(act)); });
  Over over_ = Over::None;
  std::string overKey_;
  // the open rule as it was last seen, in which list, and whether that lost it
  std::optional<Rule> rule_;
  std::string ruleOf_;
  bool ruleGone_ = false;
  // the page of a change that waits; one that waits no more keeps the name it had
  FootedColumn change_;
  hstring changeName_;
  // the rule being written, and its page's name
  TeamRuleEditor editor_{[this](std::function<void(const Controller&)> act) { Act(std::move(act)); }};
  int64_t editorId_ = 0;
  hstring editorName_;
  bool choosesNew_ = false;
  // whose rules alone were asked for, "" for all
  std::string roleKey_;
  std::string port_;
  int64_t portFill_ = 0;
  bool portLeft_ = false;
  Choosing choosing_ = Choosing::None;
  // last, so they close while what they draw still stands
  SheetSlot choice_;
  SheetSlot new_;
  SheetSlot review_;
  SheetSlot sign_;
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
  urnet::SidecarTeamAccessSubject device;
  device.device_id = "2";
  device.device_name = "Laptop";
  role.devices = urnet::SidecarTeamAccessSubjectList{std::move(device)};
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

// A new device that a recovery lets in after its time. An Owner's takes no other signature.
Waiting SampleRecovery(bool owner) {
  Waiting change;
  change.key = "waits";
  change.change_id = urnet::SidecarTeamChangeDeviceAdmit;
  change.subject = SamplePerson("sam@northwind.example");
  change.subject->device_id = "3";
  change.subject->device_name = "New laptop";
  urnet::SidecarTeamAccessSubject signer = SamplePerson("sam@northwind.example");
  signer.recovery = true;
  change.signers = std::vector<urnet::SidecarTeamAccessSubject>{std::move(signer)};
  change.signed_count = 1;
  change.needed_count = owner ? 1 : 2;
  change.ends_millis = 1'798'000'000'000;
  change.recovery_wait = true;
  change.recovery_owner = owner;
  change.reason_id = "on_approvals";
  return change;
}

// The first recovery code of somebody who has rights by one of the Team's own roles, or one
// in the place of a code that somebody else may have.
Waiting SampleCode(bool replaces) {
  Waiting change;
  change.key = "waits";
  change.change_id = urnet::SidecarTeamChangeRecoveryCode;
  change.subject = SamplePerson("ana@northwind.example");
  change.replaces = change.compromised = replaces;
  change.needed_count = 1;
  change.ends_millis = 1'798'000'000'000;
  return change;
}

// A member's cloud computer, which has no name yet.
Waiting SampleEnclave() {
  Waiting change;
  change.key = "waits";
  change.change_id = urnet::SidecarTeamChangeEnclaveAdmit;
  change.subject = SamplePerson("ana@northwind.example");
  change.subject->device_id = "a81f27c0-88f1-4a4f-9c5e-4a1f0c6bb0e4";
  change.needed_count = 1;
  change.ends_millis = 1'798'000'000'000;
  change.enclave_ends_millis = 1'798'400'000'000;
  for (int i = 0; i < 8; ++i) change.enclave_key_sha256 += "3f9a07c1";
  return change;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.has_policy = true;
  snapshot.as_of_millis = 1'797'000'000'000;
  snapshot.needed_count = 2;
  snapshot.admin_count = 3;
  snapshot.draft = urnet::SidecarTeamRulesDraftState{};
  snapshot.own_sessions = OwnSessions{};
  snapshot.own_sessions->state_id = urnet::SidecarTeamOwnSessionsOn;
  snapshot.computer_unlock = ComputerUnlock{};
  snapshot.computer_unlock->state_id = urnet::SidecarTeamUnlockOn;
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
  change.can_confirm = change.state_id == urnet::SidecarTeamRulesStepConfirm;
  change.removed = std::vector<std::string>{
      R"({"action":"accept","src":["autogroup:member"],"dst":["autogroup:self"],"app":["bot"]})"};
  snapshot.change = std::move(change);
  return snapshot;
}

// The question before the switch for a computer's unlock is turned off, or why it can't be.
Snapshot SampleUnlock(const char* step, const char* error = "") {
  Snapshot snapshot = SampleSave(step, error);
  snapshot.change->change_id = urnet::SidecarTeamRulesUnlockOff;
  snapshot.change->removed.reset();
  return snapshot;
}

// Three of the rules changed, and one that somebody else changed too.
Snapshot SampleDraft() {
  Snapshot snapshot = Sample();
  snapshot.draft->edit_count = 4;
  snapshot.draft->conflict_count = 1;
  snapshot.draft->review_reason_id = urnet::SidecarTeamRulesMarkConflict;
  urnet::SidecarTeamAccessRuleRowList rules = *snapshot.rows;
  rules[0].mark_id = urnet::SidecarTeamRulesMarkMoved;
  rules[0].can_move = rules[0].can_move_down = true;
  rules[1].mark_id = urnet::SidecarTeamRulesMarkConflict;
  rules[1].wanted_id = urnet::SidecarTeamRulesMarkChanged;
  rules[2].mark_id = urnet::SidecarTeamRulesMarkRemoved;
  Rule added = SampleRule("r4", 3, "Preview", {"autogroup:member"}, {"tag:web"}, {});
  added.mark_id = urnet::SidecarTeamRulesMarkAdded;
  rules.insert(rules.begin() + 2, std::move(added));
  SampleRows(snapshot.list, snapshot.rows, std::move(rules));
  return snapshot;
}

urnet::SidecarTeamRulePart SamplePart(const char* text, const char* kind, const char* name) {
  urnet::SidecarTeamRulePart part;
  part.text = text;
  part.kind_id = kind;
  part.name = name;
  return part;
}

// A rule being written: one that is there, or a new one that asks.
Snapshot SampleEdit(bool request) {
  Snapshot snapshot = Sample();
  Editor editor;
  editor.id = 1;
  editor.kind_id = request ? urnet::SidecarTeamAccessRuleRequest : urnet::SidecarTeamAccessRuleGrant;
  editor.from =
      urnet::SidecarTeamRulePartList{SamplePart("group:design", urnet::SidecarTeamAccessGroup, "group:design")};
  editor.to = urnet::SidecarTeamRulePartList{SamplePart("tag:db", urnet::SidecarTeamAccessTag, "tag:db")};
  urnet::SidecarTeamRuleWayList ways(3);
  ways[0].way_id = "dial";
  ways[0].on = true;
  ways[1].way_id = "listen";
  ways[2].way_id = "ssh";
  editor.ways = std::move(ways);
  if (request) {
    editor.approvers =
        urnet::SidecarTeamRulePartList{SamplePart("autogroup:admin", urnet::SidecarTeamRulePartEveryone, "admin")};
    editor.approver_count = 1;
    editor.max_duration_millis = 8 * 3'600'000;
    editor.max_duration_choices =
        urnet::Int64List{4 * 3'600'000, 8 * 3'600'000, 24 * 3'600'000, urnet::SidecarTeamRuleNoEnd};
    // nothing says whom it is for
    editor.from.reset();
    editor.problem = urnet::SidecarTeamRuleProblem{};
    editor.problem->field_id = urnet::SidecarTeamRuleFieldFrom;
    editor.problem->reason_id = urnet::SidecarTeamRuleProblemEmpty;
  } else {
    editor.row_key = "r2";
    editor.name = "Databases";
    editor.note = "Until the move is done.";
    editor.ports = urnet::SidecarTeamRulePartList{SamplePart("8443", urnet::SidecarTeamRulePartOther, "8443")};
    editor.expires_millis = 1'798'000'000'000;
    editor.comment = "// asked for by the design team";
    editor.changed = editor.can_keep = true;
  }
  editor.choice_field_id = urnet::SidecarTeamRuleFieldFrom;
  editor.choices = urnet::SidecarTeamRulePartList{
      SamplePart("autogroup:member", urnet::SidecarTeamRulePartEveryone, "member"),
      SamplePart("autogroup:network", urnet::SidecarTeamRulePartEveryone, "network"),
      SamplePart("user:ana@northwind.example", urnet::SidecarTeamRulePartPerson, "ana@northwind.example")};
  snapshot.editor = std::move(editor);
  return snapshot;
}

// What a save of the draft would do, or what keeps it back.
Snapshot SampleReview(const char* step) {
  Snapshot snapshot = SampleDraft();
  RulesChange change;
  change.id = 1;
  change.change_id = urnet::SidecarTeamRulesEdits;
  change.state_id = step;
  if (change.state_id == urnet::SidecarTeamRulesStepBlocked) {
    urnet::SidecarTeamRuleProblem problem;
    problem.reason_id = urnet::SidecarTeamRuleProblemGroup;
    problem.value = "group:ops";
    change.problems = urnet::SidecarTeamRuleProblemList{std::move(problem)};
    urnet::SidecarTeamRulesFailedCheck test;
    test.key = "1";
    test.asker = SamplePart("group:design", urnet::SidecarTeamAccessGroup, "group:design");
    test.check = "tag:db:8443#dial";
    test.wants_allowed = true;
    change.failed = urnet::SidecarTeamRulesFailedCheckList{std::move(test)};
    change.departed = urnet::StringList{"kim@northwind.example"};
    snapshot.change = std::move(change);
    return snapshot;
  }
  urnet::SidecarTeamRulesWarning warning;
  warning.warning_id = urnet::SidecarTeamRulesWarnYou;
  warning.hard = true;
  change.warnings = urnet::SidecarTeamRulesWarningList{std::move(warning)};
  change.needs_understood = true;
  urnet::SidecarTeamRulesEffect gain;
  gain.kind_id = urnet::SidecarTeamRulesEffectReach;
  gain.who = urnet::SidecarTeamAccessSubjectList{SamplePerson("ana@northwind.example")};
  gain.who_count = 6;
  urnet::SidecarTeamAccessSubject device;
  device.device_id = "2";
  device.device_name = "db-1";
  gain.to = urnet::SidecarTeamAccessSubjectList{std::move(device)};
  gain.to_count = 1;
  gain.ports = urnet::StringList{"8443"};
  urnet::SidecarTeamRulesEffect loss = gain;
  loss.who = urnet::SidecarTeamAccessSubjectList{SamplePerson("sam@northwind.example")};
  loss.who_count = 1;
  change.gains = urnet::SidecarTeamRulesEffectList{std::move(gain)};
  change.loses = urnet::SidecarTeamRulesEffectList{std::move(loss)};
  urnet::SidecarTeamRulesChangeItem item;
  item.mark_id = urnet::SidecarTeamRulesMarkChanged;
  item.kind_id = urnet::SidecarTeamAccessRuleGrant;
  item.before = R"({"src":["group:design"],"dst":["tag:db"],"ports":["443"]})";
  item.after = R"({"src":["group:design"],"dst":["tag:db"],"ports":["8443"]})";
  change.items = urnet::SidecarTeamRulesChangeItemList{std::move(item)};
  urnet::SidecarTeamRulesRepo repo;
  repo.repo_id = "northwind-sessions";
  repo.added_count = 3;
  repo.removed_count = 1;
  change.repos = urnet::SidecarTeamRulesRepoList{std::move(repo)};
  urnet::SidecarTeamRulePart closed;
  closed.text = "tag:build";
  change.closed_enclaves = urnet::SidecarTeamRulePartList{std::move(closed)};
  snapshot.change = std::move(change);
  return snapshot;
}

// One rule goes. With it comes in force what somebody else changed and nobody published yet,
// and one record isn't saved again.
Snapshot SamplePending() {
  Snapshot snapshot = Sample();
  snapshot.draft->edit_count = 1;
  RulesChange change;
  change.id = 1;
  change.change_id = urnet::SidecarTeamRulesEdits;
  change.state_id = urnet::SidecarTeamRulesStepConfirm;
  change.can_confirm = true;
  urnet::SidecarTeamRulesChangeItem item;
  item.mark_id = urnet::SidecarTeamRulesMarkRemoved;
  item.kind_id = urnet::SidecarTeamAccessRuleGrant;
  item.before = R"({"src":["group:design"],"dst":["tag:db"],"ports":["8443"]})";
  change.items = urnet::SidecarTeamRulesChangeItemList{std::move(item)};
  const auto record = [](const char* id, const char* signer) {
    urnet::SidecarTeamLeftOut settings;
    settings.record_id = id;
    settings.signer = SamplePerson(signer);
    return settings;
  };
  change.pending = urnet::SidecarTeamLeftOutList{};
  change.pending->push_back(record(urnet::SidecarTeamRecordVersions, "sam@example.test"));
  change.pending->push_back(record(urnet::SidecarTeamRecordBridge, "sam@example.test"));
  change.left_out = urnet::SidecarTeamLeftOutList{};
  change.left_out->push_back(record(urnet::SidecarTeamRecordServices, "kim@example.test"));
  snapshot.change = std::move(change);
  return snapshot;
}

}  // namespace

void AddTeamRules(Areas& areas) {
  using Over = TeamRulesScreen::Over;
  areas.AddScreen(kTeamRules, MakesScreen<TeamRulesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, Over over = Over::None, const char* key = "",
                            const char* field = "") {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), over, key, field](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamRulesScreen>(context);
                                  screen->ShowSample(sample);
                                  if (over != Over::None) screen->OpenOver(over, key);
                                  if (*field != 0) screen->OpenField(field);
                                  return screen;
                                },
                            .at = {{kTeam, ""}, {kTeamRules, ""}}});
  };
  add("team-rules", Sample());
  Snapshot taken = Sample();
  taken.taken = urnet::SidecarTeamRulesTaken{};
  taken.taken->key = "7";
  taken.taken->before_millis = 1'790'000'000'000;
  taken.taken->taken_millis = 1'796'000'000'000;
  taken.taken->signed_by = urnet::SidecarTeamAccessSubject{};
  taken.taken->signed_by->device_id = "d3";
  taken.taken->signed_by->device_name = "Workstation";
  taken.taken->compared = true;
  urnet::SidecarTeamRulesEffect gain;
  gain.kind_id = urnet::SidecarTeamRulesEffectOwn;
  gain.who = urnet::SidecarTeamAccessSubjectList{*taken.taken->signed_by};
  gain.who_count = 1;
  taken.taken->gains = urnet::SidecarTeamRulesEffectList{gain};
  add("team-rules-taken", taken);
  taken.taken->compared = false;
  taken.taken->before_millis = 0;
  taken.taken->signed_by.reset();
  taken.taken->gains.reset();
  taken.taken->step_id = urnet::SidecarTeamRulesTakenFailed;
  add("team-rules-taken-unknown", std::move(taken));
  Snapshot waits = Sample();
  waits.waiting = std::vector<Waiting>{SampleWaiting()};
  waits.own_sessions->state_id = urnet::SidecarTeamOwnSessionsSome;
  waits.computer_unlock->state_id = urnet::SidecarTeamUnlockSome;
  waits.computer_unlock->rule_count = 1;
  add("team-rules-waiting", waits);
  add("team-rules-waiting-one", waits, Over::Change, "waits");
  Snapshot recovery = waits;
  recovery.waiting = std::vector<Waiting>{SampleRecovery(false)};
  add("team-rules-recovery", recovery, Over::Change, "waits");
  recovery.waiting = std::vector<Waiting>{SampleRecovery(true)};
  add("team-rules-recovery-owner", std::move(recovery), Over::Change, "waits");
  Snapshot code = waits;
  code.waiting = std::vector<Waiting>{SampleCode(false)};
  add("team-rules-code", code, Over::Change, "waits");
  code.waiting = std::vector<Waiting>{SampleCode(true)};
  add("team-rules-code-replaces", std::move(code), Over::Change, "waits");
  Snapshot enclave = waits;
  enclave.waiting = std::vector<Waiting>{SampleEnclave()};
  add("team-rules-enclave", enclave, Over::Change, "waits");
  enclave.waiting->front().change_id = "a_newer_one";
  add("team-rules-unknown", std::move(enclave), Over::Change, "waits");
  Snapshot signs = waits;
  Sign sign;
  sign.id = 1;
  sign.key = "waits";
  sign.state_id = urnet::SidecarTeamStepConfirm;
  sign.completes = true;
  signs.sign = std::move(sign);
  add("team-rules-sign", signs, Over::Change, "waits");
  signs.sign->state_id = urnet::SidecarTeamStepDone;
  add("team-rules-signed", std::move(signs), Over::Change, "waits");
  Snapshot rights = std::move(waits);
  Waiting& change = rights.waiting->front();
  change.change_id = "role_rights";
  change.roles.reset();
  std::decay_t<decltype(*change.people)> people(1);
  people[0].member_id = "2";
  people[0].email = "lee@northwind.example";
  people[0].gains = std::vector<std::string>{"read", "devices"};
  change.people = std::move(people);
  change.role_name = "Support";
  change.rights_before = std::vector<std::string>{"read"};
  change.rights_after = std::vector<std::string>{"read", "devices"};
  add("team-rules-waiting-rights", std::move(rights), Over::Change, "waits");
  Snapshot plain = Sample();
  plain.has_policy = false;
  plain.own_sessions->edit_reason_id = urnet::SidecarTeamRulesNoPolicy;
  plain.computer_unlock->edit_reason_id = urnet::SidecarTeamRulesNoPolicy;
  plain.rows->resize(1);
  SampleRows(plain.list, plain.rows, *plain.rows);
  add("team-rules-default", std::move(plain));
  Snapshot forked;
  forked.read = SampleRead("unavailable");
  forked.read->error_id = urnet::SidecarTeamAccessForked;
  add("team-rules-forked", std::move(forked));
  Snapshot start = Sample();
  start.edit_reason_id = urnet::SidecarTeamRulesNoPolicy;
  start.has_policy = false;
  add("team-rules-start", std::move(start));
  Snapshot older = Sample();
  older.edit_reason_id = urnet::SidecarViewUpdateRequired;
  add("team-rules-older", std::move(older));
  add("team-rules-draft", SampleDraft());
  add("team-rules-moved", SampleDraft(), Over::Rule, "r1");
  add("team-rules-conflict", SampleDraft(), Over::Rule, "r2");
  add("team-rules-edit", SampleEdit(false));
  add("team-rules-new", SampleEdit(true));
  add("team-rules-edit-from", SampleEdit(true), Over::None, "", urnet::SidecarTeamRuleFieldFrom);
  add("team-rules-edit-allows", SampleEdit(false), Over::None, "", urnet::SidecarTeamRuleFieldAllow);
  add("team-rules-edit-ends", SampleEdit(false), Over::None, "", urnet::SidecarTeamRuleFieldExpires);
  add("team-rules-review", SampleReview(urnet::SidecarTeamRulesStepConfirm));
  add("team-rules-review-pending", SamplePending());
  add("team-rules-blocked", SampleReview(urnet::SidecarTeamRulesStepBlocked));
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
  add("team-rules-unsure", SampleSave(urnet::SidecarTeamRulesStepFailed, urnet::SidecarTeamErrorUnknown));
  Snapshot except = Sample();
  except.computer_unlock->rule_count = 2;
  add("team-rules-unlock-except", std::move(except));
  add("team-rules-unlock-off", SampleUnlock(urnet::SidecarTeamRulesStepConfirm));
  add("team-rules-tests-fail",
      SampleUnlock(urnet::SidecarTeamRulesStepFailed, urnet::SidecarTeamRulesErrorTests));
  add("team-rules-not-here", SampleSave(urnet::SidecarTeamRulesStepFailed, urnet::SidecarTeamRulesErrorDevice));
}

}  // namespace urnw::sidecar::account
