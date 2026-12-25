// A public name's sign-in (BR5): who gets in, which paths ask, who is invited, and who
// pays for the data. What the person changes collects until Save, which asks once and
// tells what became of each part.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <cstdlib>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarBridgeSignInViewController;
using Snapshot = urnet::SidecarBridgeSignInSnapshot;
using RouteRow = urnet::SidecarBridgeSignInRoute;
using Save = urnet::SidecarBridgeSignInSave;
using Part = urnet::SidecarBridgeSignInPart;
using kit::hstring;
using pages::Loc;

// what the visitor's app receives, told in full in the docs
constexpr const char* kVisitorClaims = "https://ur.io/docs/sign-in-with-urnetwork#visitor-tokens";

hstring PaysWords(const std::string& id) {
  if (id == urnet::SidecarBridgePayAsk) return Loc("bridge_visitor_ask");
  if (id == urnet::SidecarBridgePayRequired) return Loc("bridge_visitor_required");
  return Loc("off");
}

hstring ModeWords(const std::string& id) {
  if (id == urnet::SidecarBridgeRouteRequired) return Loc("bridge_visitor_required");
  if (id == urnet::SidecarBridgeRouteOptional) return Loc("bridge_visitor_optional");
  if (id == urnet::SidecarBridgeRoutePublic) return Loc("bridge_visitor_public");
  return {};
}

// Why who gets in can't be changed here, "" where it can.
hstring FixedWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarBridgeFixedNotPublisher) return Loc("bridge_visitor_publisher");
  if (id == urnet::SidecarBridgeFixedNotGranted) return Loc("bridge_visitor_grant");
  if (id == urnet::SidecarBridgeFixedExpired) return Loc("claim_expired");
  return Loc("bridge_publish_unavailable");
}

// What is wrong with what was typed, "" for nothing.
hstring FieldWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarBridgeFieldHeld) return Loc("bridge_field_held");
  if (id == urnet::SidecarBridgeFieldFull) return Loc("bridge_field_full");
  return Loc("bridge_field_invalid");
}

hstring PartWords(const std::string& id) {
  if (id == urnet::SidecarBridgePartInvites) return Loc("bridge_visitor_invited");
  if (id == urnet::SidecarBridgePartRoutes) return Loc("bridge_visitor_routes");
  return Loc("bridge_visitor_sign_in");
}

hstring SaveWords(const Save& save) {
  if (save.state_id == urnet::SidecarBridgeSaveApproval) return Loc("waiting_for_approval");
  if (save.state_id == urnet::SidecarBridgeSaveCharges) return Loc("bridge_visitor_pending");
  if (save.state_id == urnet::SidecarBridgeStepChanged) return RefusalText(urnet::SidecarTeamErrorChanged, {});
  if (save.state_id == urnet::SidecarBridgeStepFailed) return Loc("connected_apps_unconfirmed");
  return save.ends_charges ? Loc("bridge_visitor_cutover") : Loc("bridge_save_effect");
}

kit::End PartEnd(const std::string& state) {
  if (state == urnet::SidecarBridgeStepWorking) return kit::End::Busy(Loc("save"));
  if (state == urnet::SidecarBridgeStepDone) return kit::End::Status(kit::Dot::Good, Loc("bridge_visitor_saved"));
  if (state == urnet::SidecarBridgeSaveApproval || state == urnet::SidecarBridgeSaveCharges) {
    return kit::End::Status(kit::Dot::Waiting, Loc("network_menu_badge_waiting"));
  }
  return kit::End::Status(kit::Dot::Idle, Loc("bridge_part_unsaved"));
}

class BridgeSignInScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit BridgeSignInScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("bridge_visitor_sign_in")),
        route_{"route", Loc("bridge_visitor_path"),
               [this](const std::string& text) { Act([text](const Controller& c) { c.addRoute(text); }); }},
        invite_{"invite", Loc("site_app_email"),
                [this](const std::string& text) { Act([text](const Controller& c) { c.addInvites(text); }); }} {
    // "443 app.example"
    const std::string& argument = route().argument;
    const size_t space = argument.find(' ');
    const int64_t port = std::strtoll(argument.c_str(), nullptr, 10);
    const std::string host = space == std::string::npos ? std::string() : argument.substr(space + 1);
    Open([host, port](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openBridgeSignInViewController(api, host, port);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    drawn_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    if (snapshot && !snapshot->host.empty()) SetTitle(NameText(snapshot->host));
    route_.Keep(snapshot ? ValuesOf(snapshot->routes).size() : 0);
    invite_.Keep(snapshot ? ValuesOf(snapshot->invites).size() : 0);
    DrawColumn();
    std::vector<kit::Action> foot;
    // a save whose payments haven't ended yet is opened again by the same button
    if (snapshot && (snapshot->edited || snapshot->charges_pending)) {
      foot.push_back({.label = Loc("save"),
                      .run = [this] { Act([](const Controller& c) { c.openSave(); }); },
                      .enabled = snapshot->can_save});
    }
    if (snapshot && snapshot->edited) {
      foot.push_back(
          {.label = Loc("cancel"), .run = [this] { Act([](const Controller& c) { c.revertEdits(); }); }});
    }
    page().SetFoot(std::move(foot));
    ShowSave(snapshot && snapshot->save ? &*snapshot->save : nullptr);
  }

 private:
  // A field for one more of a list: what was typed stays until it was taken.
  struct More {
    std::string key;
    hstring label;
    std::function<void(const std::string&)> add;
    std::string typed;
    int64_t fill = 1;
    size_t held = 0;

    // It was taken once the list holds another number.
    void Keep(size_t count) {
      if (std::exchange(held, count) == count) return;
      typed.clear();
      ++fill;
    }
    bool empty() const { return typed.find_first_not_of(" \t\r\n") == std::string::npos; }
  };

  void DrawColumn() {
    const Snapshot* snapshot = drawn_ ? &*drawn_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("bridge_no_matching")),
                                        .failed = std::wstring(Loc("bridge_list_unavailable"))}));
    if (snapshot && HasContent(*snapshot)) AddAll(items, *snapshot);
    Show(std::move(items));
  }

  void AddAll(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.edit_dropped) items.push_back(MessageItem("dropped", RefusalText(urnet::SidecarTeamErrorChanged, {})));
    // the switch says off, and visitors with a connection open still pay
    if (now.charges_pending) items.push_back(NoteItem("charges", Loc("bridge_visitor_pending")));
    AddSignIn(items, now);
    if (now.sign_in_on) {
      AddRoutes(items, now);
      if (now.audience_id == urnet::SidecarBridgeAudienceInvited) AddInvites(items, now);
    }
    if (!now.can_edit_rules) items.push_back(NoteItem("writer", Loc("bridge_visitor_writer")));
    if (now.sign_in_on) {
      items.push_back({.key = "token",
                       .part = kit::Group{{{.key = "token",
                                            .title = Loc("learn_more"),
                                            .supporting = Loc("bridge_visitor_token"),
                                            .end = kit::End::Go(),
                                            .press = [] { OpenLink(kVisitorClaims); }}}}});
    }
  }

  void AddSignIn(std::vector<kit::Item>& items, const Snapshot& now) {
    const bool free = now.fixed_id.empty();
    items.push_back({.key = "sign-in",
                     .part = kit::Group{{{.key = "sign-in",
                                          .title = Loc("bridge_visitor_sign_in"),
                                          .supporting = FixedWords(now.fixed_id),
                                          .end = kit::End::Switch(now.sign_in_on, [this](bool on) {
                                            Act([on](const Controller& c) { c.setSignInOn(on); });
                                          }),
                                          .enabled = free}}}});
    const std::vector<std::string> audiences =
        now.sign_in_on
            ? std::vector<std::string>{urnet::SidecarBridgeAudienceMembers, urnet::SidecarBridgeAudienceDevices,
                                       urnet::SidecarBridgeAudienceAccounts, urnet::SidecarBridgeAudienceInvited}
            : std::vector<std::string>{urnet::SidecarBridgeAudienceLink, urnet::SidecarBridgeAudiencePublic};
    std::vector<kit::Row> rows;
    for (const std::string& id : audiences) {
      rows.push_back({.key = id,
                      .title = BridgeAudience(id),
                      .end = kit::End::Choice(id == now.audience_id),
                      .enabled = free,
                      .press = [this, id] { Act([id](const Controller& c) { c.setAudience(id); }); }});
    }
    items.push_back({.key = "audience", .part = kit::Group{std::move(rows)}});
    if (!now.sign_in_on) return;
    items.push_back({.key = "pays-title", .part = kit::SectionTitle{Loc("bridge_visitor_pays")}});
    if (!free) {
      // what is chosen, where it can't be changed
      items.push_back({.key = "pays-fixed",
                       .part = kit::Group{{{.key = "pays",
                                            .title = PaysWords(now.visitors_pay_id),
                                            .end = kit::End::Choice(true),
                                            .enabled = false}}}});
      return;
    }
    kit::Choice pays{.name = Loc("bridge_visitor_pays"),
                     .chosenKey = now.visitors_pay_id,
                     .chosen = [this](const std::string& id) {
                       Act([id](const Controller& c) { c.setVisitorsPay(id); });
                     }};
    for (const char* id :
         {urnet::SidecarBridgePayOff, urnet::SidecarBridgePayAsk, urnet::SidecarBridgePayRequired}) {
      pays.options.push_back({id, PaysWords(id), {}});
    }
    items.push_back({.key = "pays", .part = std::move(pays)});
  }

  void AddRoutes(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "routes-title", .part = kit::SectionTitle{Loc("bridge_visitor_routes")}});
    std::vector<kit::Row> rows;
    for (const RouteRow& each : ValuesOf(now.routes)) {
      kit::Row row{.key = "route " + each.prefix,
                   .title = NameText(each.prefix),
                   .whole = true,
                   .supporting = ModeWords(each.mode_id)};
      if (now.can_edit_rules) row.end = kit::End::Menu(RouteMenu(each));
      rows.push_back(std::move(row));
    }
    if (!rows.empty()) items.push_back({.key = "routes", .part = kit::Group{std::move(rows)}});
    if (now.can_edit_rules) AddMore(items, route_, now.route_error_id);
  }

  std::vector<kit::Action> RouteMenu(const RouteRow& each) {
    std::vector<kit::Action> menu;
    for (const char* mode : {urnet::SidecarBridgeRouteRequired, urnet::SidecarBridgeRouteOptional,
                             urnet::SidecarBridgeRoutePublic}) {
      if (each.mode_id == mode) continue;
      menu.push_back({.label = ModeWords(mode), .run = [this, prefix = each.prefix, mode = std::string(mode)] {
                        Act([prefix, mode](const Controller& c) { c.setRouteMode(prefix, mode); });
                      }});
    }
    if (!each.fixed) {
      menu.push_back({.label = Loc("remove"),
                      .run =
                          [this, prefix = each.prefix] {
                            Act([prefix](const Controller& c) { c.removeRoute(prefix); });
                          },
                      .danger = true});
    }
    return menu;
  }

  void AddInvites(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "invites-title", .part = kit::SectionTitle{Loc("bridge_visitor_invited")}});
    std::vector<kit::Row> rows;
    for (const auto& invite : ValuesOf(now.invites)) {
      kit::Row row{.key = "invite " + invite.email, .title = NameText(invite.email), .whole = true};
      if (now.can_edit_rules) {
        row.end = kit::End::Act({.label = Loc("remove"),
                                 .run =
                                     [this, email = invite.email] {
                                       Act([email](const Controller& c) { c.removeInvite(email); });
                                     },
                                 .danger = true});
      }
      rows.push_back(std::move(row));
    }
    if (!rows.empty()) items.push_back({.key = "invites", .part = kit::Group{std::move(rows)}});
    if (now.can_edit_rules) AddMore(items, invite_, now.invite_error_id);
  }

  void AddMore(std::vector<kit::Item>& items, More& more, const std::string& errorId) {
    const auto add = [&more] {
      if (!more.empty()) more.add(more.typed);
    };
    items.push_back({.key = more.key,
                     .part = kit::Field{.label = more.label,
                                        .text = winrt::to_hstring(more.typed),
                                        .fill = more.fill,
                                        .line = FieldWords(errorId),
                                        .tone = errorId.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .edited =
                                            [this, &more](std::string text) {
                                              const bool before = more.empty();
                                              more.typed = std::move(text);
                                              // the button follows whether there is anything to add
                                              if (more.empty() != before) DrawColumn();
                                            },
                                        .entered = add}});
    items.push_back({.key = more.key + "-add",
                     .part = kit::Actions{{{.label = Loc("add"), .run = add, .enabled = !more.empty()}}}});
  }

  // The save, asked first with each part of it, and then what became of each where it
  // isn't done at once.
  void ShowSave(const Save* save) {
    if (!save || save->state_id == urnet::SidecarBridgeStepDone) {
      save_.Close();
      if (save) Act([id = save->id](const Controller& c) { c.closeSave(id); });
      return;
    }
    const std::string& state = save->state_id;
    const int64_t id = save->id;
    const bool works = state == urnet::SidecarBridgeStepWorking;
    const bool again = works || state == urnet::SidecarBridgeStepConfirm ||
                       state == urnet::SidecarBridgeSaveApproval || state == urnet::SidecarBridgeSaveCharges;
    kit::Action act;
    if (again) {
      act = {.label = Loc("save"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmSave(id); }); },
             .danger = save->ends_charges,
             .busy = works};
    }
    SheetParts sheet = ActParts(Loc("bridge_visitor_sign_in"), std::move(act));
    sheet.items.push_back(WordsItem("words", SaveWords(*save)));
    std::vector<kit::Row> parts;
    for (const Part& part : ValuesOf(save->parts)) {
      kit::Row row{.key = part.id, .title = PartWords(part.id)};
      // before it is asked nothing has become of them
      if (state != urnet::SidecarBridgeStepConfirm) row.end = PartEnd(part.state_id);
      parts.push_back(std::move(row));
    }
    if (!parts.empty()) sheet.items.push_back({.key = "parts", .part = kit::Group{std::move(parts)}});
    if (!save->approval_id.empty()) {
      sheet.items.push_back(
          NoteItem("approval", Say("bridge_visitor_approval_command", InSentence(save->approval_id))));
    }
    save_.Show(root(), context(), std::move(sheet),
               [this, id] { Act([id](const Controller& c) { c.closeSave(id); }); });
  }

  std::optional<Snapshot> drawn_;
  More route_;
  More invite_;
  // last, so it closes while what it draws still stands
  SheetSlot save_;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.host = "demo.northwind.example";
  snapshot.can_edit_rules = snapshot.sign_in_on = snapshot.edited = snapshot.can_save = true;
  snapshot.audience_id = urnet::SidecarBridgeAudienceInvited;
  snapshot.visitors_pay_id = urnet::SidecarBridgePayAsk;
  RouteRow all;
  all.prefix = "/";
  all.mode_id = urnet::SidecarBridgeRouteRequired;
  all.fixed = true;
  RouteRow open;
  open.prefix = "/healthz";
  open.mode_id = urnet::SidecarBridgeRoutePublic;
  snapshot.routes = urnet::SidecarBridgeSignInRouteList{all, open};
  urnet::SidecarBridgeSignInInvite invite;
  invite.email = "dana@northwind.example";
  snapshot.invites = urnet::SidecarBridgeSignInInviteList{invite};
  return snapshot;
}

Snapshot SampleSave(const char* state) {
  Snapshot snapshot = Sample();
  snapshot.save = Save{};
  snapshot.save->id = 1;
  snapshot.save->state_id = state;
  const auto part = [](const char* id, const char* to) {
    Part made;
    made.id = id;
    made.state_id = to;
    return made;
  };
  snapshot.save->parts = urnet::SidecarBridgeSignInPartList{
      part(urnet::SidecarBridgePartInvites, urnet::SidecarBridgeStepDone), part(urnet::SidecarBridgePartRoutes, state),
      part(urnet::SidecarBridgePartSignIn, urnet::SidecarBridgePartLeft)};
  if (snapshot.save->state_id == urnet::SidecarBridgeSaveApproval) snapshot.save->approval_id = "ap_2f6c1b7e";
  return snapshot;
}

}  // namespace

void AddBridgeSignIn(Areas& areas) {
  areas.AddScreen(kBridgeSignIn, MakesScreen<BridgeSignInScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<BridgeSignInScreen>(std::move(sample)),
                            .at = {{kBridge, ""}, {kBridgeSignIn, "443 demo.northwind.example"}}});
  };
  add("bridge-sign-in", Sample());
  Snapshot fixed = Sample();
  fixed.edited = fixed.can_edit_rules = false;
  fixed.fixed_id = urnet::SidecarBridgeFixedNotPublisher;
  add("bridge-sign-in-fixed", std::move(fixed));
  Snapshot open = Sample();
  open.sign_in_on = false;
  open.audience_id = urnet::SidecarBridgeAudienceLink;
  add("bridge-sign-in-off", open);
  open.edited = false;
  open.charges_pending = true;
  add("bridge-sign-in-charges", std::move(open));
  add("bridge-save", SampleSave(urnet::SidecarBridgeStepConfirm));
  add("bridge-save-approval", SampleSave(urnet::SidecarBridgeSaveApproval));
}

}  // namespace urnw::sidecar::account
