// Devices and services shared with another network, and those that another network shares
// with this one (owner decision 1434): the two lists, a share's own page, and the sheets
// that make a code, enter one and ask before each act. Bridge leads here from under its
// devices.
//
// The controller decides what may be done and what an act means; this page draws it. Every
// yes is the person's own press, given to the text that they saw (its revision). The names
// of a network and of what is shared are other people's words.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/NetworkShareWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarNetworkSharesViewController;
using Snapshot = urnet::SidecarNetworkSharesSnapshot;
using Share = urnet::SidecarNetworkShare;
using Target = urnet::SidecarNetworkShareTarget;
using Targets = urnet::SidecarNetworkShareTargetList;

std::wstring DateIn(int64_t millis) { return InSentence(DateTimeText(millis)); }

std::wstring NetworkIn(const std::string& name) {
  return name.empty() ? InSentence(Loc("netshare_other_network")) : InSentence(name);
}

hstring NetworkIdWords(const std::string& id) {
  return id.empty() ? hstring{} : Say("netshare_network_id", InSentence(id));
}

// The other network, its id under its name: the name is only what the server says.
void AddNetwork(std::vector<kit::Item>& items, const std::string& name, const std::string& id) {
  if (name.empty() && id.empty()) return;
  items.push_back({.key = "network",
                   .part = kit::Group{{{.key = "network",
                                        .title = name.empty() ? Loc("netshare_other_network") : NameText(name),
                                        .whole = true,
                                        .supporting = NetworkIdWords(id)}}}});
}

hstring WordsOr(const char* key) { return key ? Loc(key) : hstring{}; }

hstring ReasonWords(const Share& share) {
  if (share.reason_id == "renewal") {
    return share.key_device_name.empty() ? hstring{} : Say("netshare_reason_renewal", InSentence(share.key_device_name));
  }
  if (share.reason_id == urnet::SidecarNetworkShareReasonEndedHere) {
    // over for everybody, and in the list until the device that holds the storage is back
    return share.storage_device_name.empty() ? Loc("netshare_reason_ended_here_unnamed")
                                             : Say("netshare_reason_ended_here", InSentence(share.storage_device_name));
  }
  return WordsOr(NetworkShareReasonKey(share.reason_id, share.state_id, share.side_id));
}

// Where a share stands. A state this app doesn't know says nothing.
hstring StateWords(const Share& share) {
  const std::string& state = share.state_id;
  if (state == "invited") return Say("netshare_state_invited", DateIn(share.invite_ends_at_millis));
  if (state == "invited_elsewhere") return Loc("netshare_state_invited_elsewhere");
  if (state == "accepted") return Say("netshare_state_accepted", NetworkIn(share.network_name));
  if (state == "waiting") return Say("netshare_state_waiting", NetworkIn(share.network_name));
  if (state == "ready") return Loc("netshare_state_ready");
  if (state == "unfinished") return Loc("netshare_state_unfinished");
  if (state == "on") {
    return Say(share.side_id == urnet::SidecarNetworkShareSideTaken ? "netshare_state_on_here" : "netshare_state_on",
               DateIn(share.ends_at_millis));
  }
  if (state == "refused") return FactsLine({Loc("netshare_state_refused"), ReasonWords(share)});
  if (state == "paused") return FactsLine({Loc("netshare_state_paused"), ReasonWords(share)});
  if (state == "ended") return FactsLine({Loc("netshare_state_ended"), ReasonWords(share)});
  return {};
}

// A target without a name is told by its device and its address.
std::string NameOf(const Target& target) {
  if (!target.name.empty()) return target.name;
  return target.device_name.empty() ? target.address : target.device_name;
}

// "sam-laptop, nas"
hstring TargetNames(const std::optional<Targets>& targets) {
  std::vector<hstring> names;
  for (const Target& target : ValuesOf(targets)) {
    if (names.size() < 3) names.push_back(NameText(NameOf(target)));
  }
  return FactsLine(names);
}

hstring TargetFacts(const Target& target) {
  const std::string at = target.ports.empty()      ? target.protocol
                         : target.protocol.empty() ? target.ports
                                                   : target.protocol + " " + target.ports;
  return FactsLine({target.is_gone ? Loc("netshare_target_gone") : hstring{}, WordsOr(NetworkShareKindKey(target.kind_id)),
                    target.device_name == NameOf(target) ? hstring{} : NameText(target.device_name), NameText(target.address),
                    NameText(at)});
}

// Each whole: what is agreed to is never cut.
kit::Group TargetRows(const std::optional<Targets>& targets) {
  kit::Group group;
  for (const Target& target : ValuesOf(targets)) {
    group.rows.push_back(
        {.key = "target-" + target.key, .title = NameText(NameOf(target)), .whole = true, .supporting = TargetFacts(target)});
  }
  return group;
}

void AddTargets(std::vector<kit::Item>& items, const std::optional<Targets>& targets) {
  kit::Group group = TargetRows(targets);
  if (!group.rows.empty()) items.push_back({.key = "targets", .part = std::move(group)});
}

// What a yes agrees to: another text has to be seen to its end again.
std::string AskedOf(const char* what, int64_t revision, const std::string& name, const std::string& id,
                    const std::optional<Targets>& targets) {
  std::string asked = std::string(what) + " " + std::to_string(revision) + "\n" + name + " " + id;
  for (const Target& target : ValuesOf(targets)) {
    asked += "\n" + target.key + " " + target.name + " " + target.device_name + " " + target.address + " " +
             target.protocol + " " + target.ports;
  }
  return asked;
}

class NetworkSharesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit NetworkSharesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("netshare_title")),
        code_({.changed = [this] { DrawLook(); }, .entered = [this] { Look(); }, .canShow = true}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openNetworkSharesViewController(api);
    });
    // from a device's or a service's own page: with that one picked
    if (const std::string target = route().argument; !target.empty()) {
      Act([target](const Controller& c) { c.startShareOf(target); });
    }
  }

  // also for a preview
  void EnterCode() {
    entering_ = true;
    DrawLook();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    // the other network's code was taken, or the controller let go of it
    if (std::exchange(looked_, snapshot && snapshot->look) && !looked_) CloseLook();
    // its page closes, and the list says why until the next one is opened
    if (snapshot && snapshot->selected_gone) {
      gone_ = true;
    } else if (snapshot && snapshot->selected) {
      gone_ = false;
    }
    Show(Items());
    const Share* selected = snapshot && snapshot->selected ? &*snapshot->selected : nullptr;
    if (selected && !snapshot->selected_gone) {
      ShowShare(*selected);
    } else {
      CloseInner();
      if (snapshot && snapshot->selected_gone) Act([](const Controller& c) { c.select(""); });
    }
    DrawDraft();
    // before the code of the invite: it says whether one is there to read
    DrawLook();
    DrawInvite();
    DrawReview();
  }

 private:
  // ---- the two lists ----

  std::vector<kit::Item> Items() {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    if (now) {
      if (gone_) items.push_back(NoteItem("gone", Loc("netshare_selected_gone")));
      AddNotice(items, *now, nullptr);
      if (now->may_share) {
        items.push_back({.key = "acts",
                         .part = kit::Group{{{.key = "netshare-share",
                                              .title = Loc("netshare_share"),
                                              .end = kit::End::Go(),
                                              .press = [this] { Act([](const Controller& c) { c.startShare(); }); }},
                                             {.key = "netshare-enter-code",
                                              .title = Loc("netshare_enter_code"),
                                              .end = kit::End::Go(),
                                              .press = [this] { EnterCode(); }}}}});
      } else if (const char* why = NetworkShareBlockedKey(now->blocked_id)) {
        items.push_back(NoteItem("blocked", Loc(why)));
      }
    }
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("netshare_empty")), .failed = std::wstring(Loc("load_failed"))}));
    if (!now || !HasContent(*now)) return items;
    AddShares(items, "given", Loc("netshare_given"), now->given);
    AddShares(items, "taken", Loc("netshare_taken"), now->taken);
    if (now->is_cut) items.push_back(NoteItem("cut", Loc("netshare_cut")));
    return items;
  }

  // What came of the last act, and one that waits to be approved: all of it on the list, and on
  // a share's page, which covers the list, what is about `share`.
  void AddNotice(std::vector<kit::Item>& items, const Snapshot& now, const Share* share) {
    if (now.waiting && (!share || now.waiting->key == share->key)) {
      items.push_back(MessageItem("waiting", Loc("netshare_waiting_approval"),
                                  kit::Action{.label = Loc("bot_thr_review"), .run = [this] {
                                                context().follow(Section::Account, {{"settings"}, {"pending_approvals"}});
                                              }}));
    }
    const bool told = now.notice && (!share || (now.notice->share && now.notice->share->key == share->key));
    const char* outcome = told ? NetworkShareNoticeKey(now.notice->outcome_id) : nullptr;
    if (!outcome) return;
    items.push_back(MessageItem("notice", Loc(outcome), kit::Action{.label = Loc("got_it"), .run = [this] {
                                                                      Act([](const Controller& c) { c.dismissNotice(); });
                                                                    }}));
  }

  // The sheet of a code stays open over the list when its press came to nothing. What it was
  // about has no share yet; an outcome with one is of an act before it.
  void AddRefused(SheetParts& parts) const {
    if (!now_->notice || now_->notice->share) return;
    if (const char* outcome = NetworkShareNoticeKey(now_->notice->outcome_id)) {
      AddSaid(parts.foot, "refused", Loc(outcome), kit::Tone::Caution);
    }
  }

  void AddShares(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                 const std::optional<urnet::SidecarNetworkShareList>& shares) {
    kit::Group group;
    for (const Share& share : ValuesOf(shares)) {
      const hstring names = TargetNames(share.targets);
      const bool named = !share.network_name.empty();
      group.rows.push_back({.key = "share-" + share.key,
                            .title = named ? NameText(share.network_name) : names,
                            .supporting = FactsLine({StateWords(share), named ? names : hstring{}, NetworkIdWords(share.network_id)}),
                            .end = share.is_acting ? kit::End::Busy(StateWords(share)) : kit::End::Go(),
                            .press = [this, key = share.key] { Act([key](const Controller& c) { c.select(key); }); }});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "title-" + key, .part = kit::SectionTitle{title}});
    items.push_back({.key = "group-" + key, .part = std::move(group)});
  }

  // ---- one share ----

  void ShowShare(const Share& share) {
    OpenInner("share-" + share.key,
              share.network_name.empty() ? Loc("netshare_other_network") : NameText(share.network_name),
              [this] { Act([](const Controller& c) { c.select(""); }); });
    inner().SetMenu(share.network_name.empty()
                        ? std::vector<kit::Action>{}
                        : std::vector<kit::Action>{ReportNameAction(context(), share.network_name,
                                                                    urnet::SidecarNameReportPlaceShare)});
    std::vector<kit::Item> items;
    AddNotice(items, *now_, &share);
    AddNetwork(items, share.network_name, share.network_id);
    if (const hstring state = StateWords(share); !state.empty()) AddSaid(items, "state", state, kit::Tone::Neutral);
    if (0 < share.due_at_millis) {
      AddSaid(items, "due", Say("netshare_due", DateIn(share.due_at_millis), InSentence(share.key_device_name)),
              kit::Tone::Caution);
    }
    if (!share.check_number.empty()) AddCheckNumber(items, share.check_number);
    items.push_back({.key = "targets-title", .part = kit::SectionTitle{Loc("netshare_targets")}});
    kit::Group targets = TargetRows(share.targets);
    // where the other network's things are for this device
    for (const Target& target : ValuesOf(share.targets)) {
      if (target.here_address.empty() || target.is_gone) continue;
      targets.rows.push_back(CopyRow("here-" + target.key, Loc("netshare_here"), NameText(target.here_address),
                                     [this, text = target.here_address] { Copy(winrt::to_hstring(text)); }));
    }
    if (!targets.rows.empty()) items.push_back({.key = "targets", .part = std::move(targets)});
    std::vector<kit::Action> acts;
    for (const std::string& id : ValuesOf(share.act_ids)) {
      const NetworkShareAct act = NetworkShareActOf(id);
      // one that this app can't explain isn't offered
      if (!act.label) continue;
      acts.push_back({.label = Loc(act.label),
                      .run = [this, key = share.key, id] { Act([key, id](const Controller& c) { c.ask(key, id); }); },
                      .danger = act.danger,
                      .enabled = !share.is_acting});
    }
    // it was cut off while it was accepted
    if (share.state_id == urnet::SidecarNetworkShareStateUnfinished && now_->may_share) {
      acts.insert(acts.begin(), {.label = Loc("netshare_enter_code"), .run = [this] { EnterCode(); }});
    }
    if (!acts.empty()) items.push_back({.key = "acts", .part = kit::Actions{.actions = std::move(acts)}});
    ShowInner(std::move(items));
  }

  static void AddCheckNumber(std::vector<kit::Item>& items, const std::string& number) {
    items.push_back({.key = "check",
                     .part = kit::Group{{{.key = "check-number",
                                          .title = winrt::to_hstring(number),
                                          .code = true,
                                          .whole = true,
                                          .supporting = Loc("netshare_check_number")}}}});
    items.push_back(WordsItem("check-line", Loc("netshare_check_line")));
  }

  // ---- what is shared, and its code ----

  void DrawDraft() {
    if (!now_ || !now_->draft) {
      draft_.Close();
      return;
    }
    const auto& draft = *now_->draft;
    SheetParts parts{.title = Loc("netshare_pick")};
    if (draft.size_id != urnet::SidecarSizeSmall) {
      parts.items.push_back({.key = "search",
                             .part = kit::Search{.name = Loc("netshare_search"),
                                                 .query = winrt::to_hstring(draft.query),
                                                 .changed = [this](std::string query) {
                                                   Act([query = std::move(query)](const Controller& c) {
                                                     c.setTargetQuery(query);
                                                   });
                                                 }}});
    }
    kit::Group rows;
    for (const Target& target : ValuesOf(draft.candidates)) {
      rows.rows.push_back({.key = "pick-" + target.key,
                           .title = NameText(NameOf(target)),
                           .supporting = TargetFacts(target),
                           .end = kit::End::Switch(target.is_on, [this, key = target.key](bool on) {
                             Act([key, on](const Controller& c) { c.setTarget(key, on); });
                           })});
    }
    if (draft.is_reading) {
      parts.items.push_back(NoteItem("reading", Loc("loading")));
    } else if (rows.rows.empty()) {
      parts.items.push_back(NoteItem("none", draft.query.empty()
                                                 ? Loc("netshare_none")
                                                 : Say("search_none_found", InSentence(draft.query))));
    }
    if (!rows.rows.empty()) parts.items.push_back({.key = "picks", .part = std::move(rows)});
    parts.action = {.label = Loc("netshare_make_code"),
                    .run = [this, revision = draft.revision] {
                      Act([revision](const Controller& c) { c.makeInvite(revision); });
                    },
                    .enabled = draft.can_make,
                    .busy = draft.is_making};
    AddRefused(parts);
    draft_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.cancelShare(); }); });
  }

  // The code is here once, and nowhere later.
  void DrawInvite() {
    if (!now_ || !now_->invite) {
      invite_.Close();
      return;
    }
    const auto& invite = *now_->invite;
    SheetParts parts{.title = Loc("netshare_code")};
    parts.givesOnce = true;
    parts.items.push_back({.key = "code",
                           .part = kit::Group{{{.key = "invite-code",
                                                .title = winrt::to_hstring(invite.code),
                                                .code = true,
                                                .whole = true,
                                                .supporting = 0 < invite.ends_at_millis
                                                                  ? Say("bot_thr_until", DateIn(invite.ends_at_millis))
                                                                  : hstring{}}}}});
    parts.items.push_back(WordsItem("line", Loc("netshare_code_line")));
    parts.items.push_back({.key = "code-acts",
                           .part = kit::Actions{.actions = {{.label = Loc("copy"),
                                                             .run = [this, code = invite.code] {
                                                               if (Copy(winrt::to_hstring(code), true)) invite_.Taken();
                                                             }},
                                                            {.label = Loc("share"), .run = [code = invite.code] {
                                                               SendText(std::wstring{Loc("netshare_code")},
                                                                        std::wstring{winrt::to_hstring(code)});
                                                             }}}}});
    AddTargets(parts.items, invite.targets);
    parts.leave = Loc("done");
    invite_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeInvite(); }); });
  }

  // ---- the other network's code ----

  void Look() {
    if (!entering_ || code_.empty()) return;
    Act([code = code_.Read()](const Controller& c) {
      std::string text(reinterpret_cast<const char*>(code->data()), static_cast<size_t>(code->size()));
      // also where the call throws
      const std::shared_ptr<void> cleared(nullptr, [&text](void*) { ::SecureZeroMemory(text.data(), text.size()); });
      c.look(text);
    });
  }

  void DrawLook() {
    // a code is there to read: this network's own, or the one that was typed
    ShowsSecret((now_ && now_->invite) || (entering_ && code_.isShown()));
    if (!entering_ && !(now_ && now_->look)) {
      look_.Close();
      return;
    }
    const auto* look = now_ && now_->look ? &*now_->look : nullptr;
    const std::string state = look ? look->state_id : std::string();
    SheetParts parts{.title = Loc("netshare_enter_code")};
    if (state == "ready") {
      parts.items.push_back(WordsItem("from", Say("netshare_look_from", NetworkIn(look->network_name))));
      AddNetwork(parts.items, look->network_name, look->network_id);
      AddTargets(parts.items, look->targets);
      if (0 < look->ends_at_millis) {
        parts.items.push_back(NoteItem("until", Say("bot_thr_until", DateIn(look->ends_at_millis))));
      }
      parts.items.push_back(WordsItem("line", Say("netshare_accept_line", NetworkIn(look->network_name))));
      kit::Action report = ReportNameAction(context(), look->network_name, urnet::SidecarNameReportPlaceShare);
      // the report is a page, and the sheet stands over every page
      report.run = [this, open = report.run] {
        CloseLook();
        Act([](const Controller& c) { c.cancelLook(); });
        look_.Close(open);
      };
      parts.items.push_back({.key = "report", .part = kit::Actions{{std::move(report)}}});
      parts.asked = AskedOf("accept", look->revision, look->network_name, look->network_id, look->targets);
      parts.action = {.label = Loc("netshare_accept"),
                      .run = [this, revision = look->revision] {
                        Act([revision](const Controller& c) { c.accept(revision); });
                      },
                      .busy = look->is_accepting,
                      .agrees = true};
    } else {
      const char* why = NetworkShareLookErrorKey(state);
      const bool reads = state == "reading";
      parts.items.push_back(code_.Of("code", Loc("netshare_code_field"), WordsOr(why),
                                     why ? kit::Tone::Danger : kit::Tone::Neutral, !reads));
      if (reads) parts.items.push_back(NoteItem("reading", Loc("netshare_look_reading")));
      parts.action = {.label = Loc("next"), .run = [this] { Look(); }, .enabled = !code_.empty(), .busy = reads};
    }
    if (look) AddRefused(parts);
    look_.Show(root(), context(), std::move(parts), [this] {
      CloseLook();
      Act([](const Controller& c) { c.cancelLook(); });
    });
  }

  void CloseLook() {
    entering_ = false;
    if (now_) now_->look.reset();
    looked_ = false;
    look_.Close();
    code_.Clear();
  }

  // ---- the question before each act ----

  void DrawReview() {
    if (!now_ || !now_->review || !now_->review->share) {
      review_.Close();
      return;
    }
    const auto& review = *now_->review;
    const Share& share = *review.share;
    const NetworkShareAct act = NetworkShareActOf(review.act_id);
    if (!act.label) {
      review_.Close();
      return;
    }
    const bool turnsOn = review.act_id == "turn_on";
    SheetParts parts{.title = Loc(act.label)};
    AddNetwork(parts.items, share.network_name, share.network_id);
    if (turnsOn) {
      parts.items.push_back(WordsItem("line", Say("netshare_turn_on_line", NetworkIn(share.network_name))));
    }
    if (act.line) parts.items.push_back(WordsItem("line", Loc(act.line)));
    AddTargets(parts.items, share.targets);
    if (const char* learn = NetworkShareServersLearnKey(review.servers_learn_id)) {
      parts.items.push_back(NoteItem("servers", Loc(learn)));
    }
    if (turnsOn) {
      kit::Choice lives{.name = Loc("filelink_ends"), .chosenKey = review.lifetime_id};
      for (const std::string& id : ValuesOf(review.lifetimes)) {
        if (const char* words = NetworkShareLifetimeKey(id)) lives.options.push_back({.key = id, .label = Loc(words)});
      }
      lives.chosen = [this](const std::string& id) { Act([id](const Controller& c) { c.setLifetime(id); }); };
      parts.items.push_back(NoteItem("lives-name", lives.name));
      parts.items.push_back({.key = "lives", .part = std::move(lives)});
      if (!share.check_number.empty()) AddCheckNumber(parts.items, share.check_number);
      parts.asked = AskedOf("turn_on", review.revision, share.network_name, share.network_id, share.targets) + "\n" +
                    share.check_number + "\n" + review.servers_learn_id;
    }
    parts.action = {.label = Loc(act.label),
                    .run = [this, revision = review.revision] {
                      Act([revision](const Controller& c) { c.confirm(revision); });
                    },
                    .danger = act.danger,
                    // its terms are read first
                    .enabled = !review.is_reading,
                    .busy = share.is_acting,
                    .agrees = turnsOn};
    review_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.cancelReview(); }); });
  }

  std::optional<Snapshot> now_;
  // the person enters a code; and the controller had one to show
  bool entering_ = false;
  bool looked_ = false;
  // the share whose page was open isn't there any more
  bool gone_ = false;
  settings::SecretField code_;
  // last, so they close while what they draw still stands
  SheetSlot draft_;
  SheetSlot invite_;
  SheetSlot look_;
  SheetSlot review_;
};

// ---- to look at with no account ------------------------------------------------------

int64_t InDays(int days) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
             .count() +
         int64_t{days} * 24 * 60 * 60 * 1000;
}

Target SampleTarget(const char* key, const char* name, const char* kind, const char* address, const char* ports = "") {
  Target target;
  target.key = key;
  target.name = name;
  target.kind_id = kind;
  target.address = address;
  if (*ports) {
    target.protocol = "tcp";
    target.ports = ports;
    target.device_name = "build-01";
  }
  return target;
}

Share SampleShare(const char* key, const char* side, const char* state, const char* network,
                  std::initializer_list<const char*> acts) {
  Share share;
  share.key = key;
  share.side_id = side;
  share.state_id = state;
  share.network_name = network;
  if (*network) share.network_id = "019b2f4e-6c1a-7d30-8a51-3f0c9e27b614";
  share.targets = Targets{SampleTarget("1", "nas", "device", "100.64.12.12"),
                          SampleTarget("2", "Postgres for the reporting team", "service", "100.64.12.9", "5432")};
  share.ends_at_millis = share.invite_ends_at_millis = InDays(6);
  share.act_ids.emplace();
  for (const char* act : acts) share.act_ids->push_back(act);
  return share;
}

Snapshot SampleShares() {
  constexpr const char* kGiven = urnet::SidecarNetworkShareSideGiven;
  constexpr const char* kTaken = urnet::SidecarNetworkShareSideTaken;
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.may_share = true;
  Share ended = SampleShare("4", kGiven, "ended", "contoso", {"remove"});
  ended.reason_id = "ended_there";
  Share here = SampleShare("7", kGiven, "ended", "adatum", {});
  here.reason_id = urnet::SidecarNetworkShareReasonEndedHere;
  here.storage_device_name = "sam-laptop";
  Share due = SampleShare("5", kTaken, "on", "fabrikam", {"end"});
  due.due_at_millis = InDays(2);
  due.key_device_name = "sam-laptop";
  due.targets->at(0).here_address = "100.64.12.77";
  snapshot.given = urnet::SidecarNetworkShareList{SampleShare("1", kGiven, "invited", "", {"withdraw"}),
                                                  SampleShare("2", kGiven, "accepted", "northwind", {"turn_on", "withdraw"}),
                                                  SampleShare("3", kGiven, "on", "a-network-with-quite-a-long-name", {"end"}),
                                                  ended, here};
  snapshot.given->at(1).check_number = "482 913";
  snapshot.taken = urnet::SidecarNetworkShareList{due, SampleShare("6", kTaken, "ready", "tailspin", {"use", "end"})};
  return snapshot;
}

}  // namespace

void AddNetworkShares(Areas& areas) {
  areas.AddScreen(kNetworkShares, MakesScreen<NetworkSharesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, bool enters = false) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), enters](const ScreenContext& context) {
                                  auto screen = std::make_shared<NetworkSharesScreen>(context);
                                  if (enters) screen->EnterCode();
                                  screen->ShowSample(sample);
                                  return screen;
                                },
                            .at = {{kNetworkShares, ""}}});
  };
  const Snapshot shares = SampleShares();
  add("network-shares", shares);
  Snapshot none = shares;
  none.read = SampleRead("empty");
  none.given.reset();
  none.taken.reset();
  add("network-shares-none", none);
  Snapshot blocked = none;
  blocked.may_share = false;
  blocked.blocked_id = "not_admin";
  add("network-shares-blocked", blocked);
  Snapshot one = shares;
  one.selected = shares.given->at(1);
  add("network-share-accepted", one);
  one.selected = shares.taken->at(0);
  add("network-share-on", one);
  Snapshot waits = one;
  waits.waiting = urnet::SidecarNetworkShareWaiting{.key = one.selected->key};
  add("network-share-waits", std::move(waits));
  Snapshot draft = none;
  draft.draft.emplace();
  draft.draft->size_id = urnet::SidecarSizeSmall;
  draft.draft->candidates = shares.given->at(0).targets;
  draft.draft->candidates->at(0).is_on = true;
  draft.draft->can_make = true;
  add("network-shares-pick", draft);
  draft.notice = urnet::SidecarNetworkShareNotice{.outcome_id = "offline"};
  add("network-shares-pick-refused", std::move(draft));
  Snapshot invite = shares;
  invite.invite.emplace();
  invite.invite->code = "URN-7Q2M-K9XD-4TVB-83HP";
  invite.invite->ends_at_millis = InDays(1);
  invite.invite->targets = shares.given->at(0).targets;
  add("network-shares-code", invite);
  add("network-shares-enter", none, true);
  Snapshot look = none;
  look.look.emplace();
  look.look->state_id = "no_code";
  add("network-shares-no-code", look, true);
  look.look->state_id = "ready";
  look.look->network_name = "northwind";
  look.look->network_id = "019b2f4e-6c1a-7d30-8a51-3f0c9e27b614";
  look.look->targets = shares.given->at(0).targets;
  add("network-shares-accept", look, true);
  Snapshot asks = one;
  asks.review.emplace();
  asks.review->act_id = "turn_on";
  asks.review->share = shares.given->at(1);
  asks.review->lifetimes = urnet::StringList{"hour", "day", "week", "month"};
  asks.review->lifetime_id = "week";
  asks.review->servers_learn_id = urnet::SidecarNetworkShareServersLearnTurnOn;
  add("network-share-turn-on", asks);
  asks.review->servers_learn_id.clear();
  asks.review->act_id = "end";
  asks.review->share = shares.given->at(2);
  add("network-share-end", asks);
  asks.review->servers_learn_id = urnet::SidecarNetworkShareServersLearnUse;
  asks.review->act_id = "use";
  asks.review->share = shares.taken->at(1);
  add("network-share-use", std::move(asks));
}

}  // namespace urnw::sidecar::account
