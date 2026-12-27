// Connected services: what the person's agents may use, connecting one, and ending it; and
// what a removed device may still open (ConnectionReplaces.h).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Settings/ConnectionReplaces.h"
#include "Sidecar/Areas/Settings/ConnectionsScreen.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarConnectionsViewController;
using Snapshot = urnet::SidecarConnectionsSnapshot;
using Connection = urnet::SidecarConnectionRow;
using Service = urnet::SidecarConnectService;
using Feature = urnet::SidecarConnectionFeature;
using kit::hstring;

hstring ServiceName(const Connection& connection) {
  return NameText(connection.service_name.empty() ? connection.service_id : connection.service_name);
}

hstring FeatureWords(const Feature& feature) {
  return winrt::to_hstring(feature.words.empty() ? feature.id : feature.words);
}

hstring StateWords(const std::string& state) {
  if (state == urnet::SidecarConnectionActive) return Loc("connected");
  if (state == urnet::SidecarConnectionElsewhere) return Loc("connections_elsewhere");
  if (state == urnet::SidecarConnectionSuspended) return Loc("connections_suspended");
  return Loc("connections_rejected");
}

// What the state means and what helps, "" while it works.
hstring StateDetail(const std::string& state) {
  if (state == urnet::SidecarConnectionRejected) return Loc("connections_rejected_detail");
  if (state == urnet::SidecarConnectionSuspended) return Loc("connections_suspended_detail");
  if (state == urnet::SidecarConnectionElsewhere) return Loc("connections_elsewhere_detail");
  return {};
}

// Why it didn't go through.
hstring ErrorWords(const Snapshot& snapshot) {
  const std::string& error = snapshot.notice_error_id;
  if (error == urnet::SidecarConnectionErrorReplaced) return Loc("sign_in_replaced");
  if (error == urnet::SidecarConnectionErrorExpired) return Loc("connections_expired");
  if (error == urnet::SidecarConnectionErrorMaxCount) return Loc("connections_max");
  if (error == urnet::SidecarConnectionErrorChanged) return Loc("connections_changed");
  if (error == urnet::SidecarConnectionErrorNoBrowser) return Loc("connections_no_browser");
  if (error == urnet::SidecarConnectionErrorNotRevoked) return Loc("removed_access_not_ended");
  return snapshot.notice_text.empty() ? Loc("connections_refused") : winrt::to_hstring(snapshot.notice_text);
}

// How the last act went, "" for nothing to say.
hstring Notice(const Snapshot& snapshot) {
  const std::string& id = snapshot.notice_id;
  if (id.empty()) return {};
  const std::wstring name = InSentence(snapshot.notice_name);
  if (id == urnet::SidecarConnectionNoticeReplaced) return Say("removed_access_replaced", name);
  if (id == urnet::SidecarConnectionNoticeReplacedOldStands) return Say("removed_access_replaced_old_stands", name);
  if (id == urnet::SidecarConnectionNoticeReplaceUnfinished) {
    const hstring unfinished = Say("removed_access_replace_unfinished", name);
    return snapshot.notice_error_id.empty() ? unfinished : unfinished + L"\n" + ErrorWords(snapshot);
  }
  if (id == urnet::SidecarConnectionNoticeConnected) return Say("connections_connected", name);
  if (id == urnet::SidecarConnectionNoticeFeaturesOff) return Say("connections_features_off", name);
  if (id == urnet::SidecarConnectionNoticeDisconnected) return Say("connections_disconnected", name);
  if (id == urnet::SidecarConnectionNoticeCheck) return Loc("connections_check");
  return ErrorWords(snapshot);
}

// An act on what a removed device may still open. Its key is a connection's too.
bool OnReplace(const Snapshot& snapshot) {
  return snapshot.act_id == urnet::SidecarConnectionActReplace ||
         snapshot.act_id == urnet::SidecarConnectionActDismissReplace;
}

// What ending it does, and what the service couldn't be told.
hstring EndingWords(const urnet::SidecarConnectionEnding& ending) {
  if (ending.failed) return Loc("connections_ending_failed");
  if (ending.not_revoked) return Loc("connections_not_revoked");
  std::wstring calendars;
  for (const std::string& name : ValuesOf(ending.calendar_names)) {
    if (!calendars.empty()) calendars += L", ";
    calendars += InSentence(name);
  }
  if (calendars.empty()) return Loc("connections_disconnect_body");
  return Loc("connections_disconnect_body") + L" " + Say("connections_calendars_go", calendars);
}

class ConnectionsScreen final : public ListScreen<Controller, Snapshot, Connection> {
 public:
  explicit ConnectionsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("settings_connected_services"), Loc("connections_failed"),
                   {.row = [this](const Connection& connection) { return RowOf(connection); }}) {
    const std::vector<std::string> asked =
        context.route.screen == "connected_services" ? bot::IdsOf(context.route.argument) : std::vector<std::string>();
    if (asked.size() == 2 && asked[0] == "connection") askedLabel_ = asked[1];
    Open(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openConnectionsViewController(api);
        },
        // once: another opening is none that somebody asked for
        [asked, done = std::make_shared<bool>(false)](const Controller& c) {
          if (asked.size() == 3 && asked[0] == "service" && !std::exchange(*done, true)) c.chooseAsked(asked[1], asked[2]);
        });
  }

  // For a preview.
  void OpenSample(const std::string& key) {
    open_ = key;
    ShowPage();
  }
  void OpenReplaceSample(const std::string& key) {
    openReplace_ = key;
    ShowPage();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const std::string acting = snapshot && !OnReplace(*snapshot) ? snapshot->act_key : std::string();
    const bool marks = std::exchange(acting_, acting) != acting;
    if (snapshot) list().Show(snapshot->list, snapshot->rows);
    if (marks) list().Redraw();
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    if (shown_) OpenAsked(ValuesOf(shown_->rows));
    // the rows are the list's
    if (shown_) shown_->rows.reset();
    // what waits on its disclosure says so on its own page
    if (shown_ && !shown_->disclosure_id.empty() && !shown_->service && open_.empty()) {
      if (OnReplace(*shown_)) {
        openReplace_ = shown_->act_key;
      } else {
        open_ = acting_;
      }
    }
    ShowPage();
    AskDisconnect();
  }

 private:
  bool Idle() const { return shown_->act_id.empty(); }

  // The connection that an agent wants more of, once it is read.
  void OpenAsked(const std::vector<Connection>& rows) {
    if (askedLabel_.empty() || rows.empty()) return;
    const std::string label = std::exchange(askedLabel_, {});
    const auto found = std::find_if(rows.begin(), rows.end(), [&label](const Connection& row) { return row.label == label; });
    if (found != rows.end() && open_.empty()) open_ = found->key;
  }

  kit::Row RowOf(const Connection& connection) {
    const hstring service = ServiceName(connection);
    const hstring label = NameText(connection.label);
    kit::Row row{.key = connection.key,
                 .title = label,
                 .supporting = FactsLine({service == label ? hstring{} : service, NameText(connection.account_name)}),
                 .end = kit::End::Go(),
                 .press = [this, key = connection.key] {
                   Act([](const Controller& c) { c.closeService(); });
                   openReplace_.clear();
                   open_ = key;
                   ShowPage();
                 }};
    if (!acting_.empty() && connection.key == acting_) {
      row.end = kit::End::Busy(StateWords(connection.state_id));
    } else if (connection.state_id != urnet::SidecarConnectionActive) {
      row.end = kit::End::Chip(StateWords(connection.state_id), connection.state_id == urnet::SidecarConnectionElsewhere
                                                                    ? kit::Tone::Neutral
                                                                    : kit::Tone::Caution);
    }
    return row;
  }

  void AddNotice(std::vector<kit::Item>& items) {
    const hstring notice = shown_ ? Notice(*shown_) : hstring{};
    if (notice.empty()) return;
    items.push_back(
        MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                    Act([](const Controller& c) { c.dismissNotice(); });
                                                  }}));
  }

  // The service's own page, where what couldn't be ended here is ended.
  void AddProviderPage(std::vector<kit::Item>& head) {
    if (!shown_ || shown_->ending || shown_->page_url.empty()) return;
    head.push_back({.key = "page",
                    .part = kit::Group{{{.key = "page",
                                         .title = Loc("connections_provider_page"),
                                         .end = kit::End::Go(),
                                         .press = [url = shown_->page_url] { OpenLink(url); }}}}});
  }

  // Connecting comes first where there is nothing connected.
  void AddServices(std::vector<kit::Item>& head) {
    if (!shown_ || !shown_->read) return;
    const std::string& state = shown_->read->state;
    if (state != urnet::SidecarReadContent && state != urnet::SidecarReadEmpty) return;
    head.push_back({.key = "connect-title", .part = kit::SectionTitle{Loc("connections_connect_title")}});
    if (!shown_->can_connect) {
      head.push_back({.key = "elsewhere", .part = kit::Note{Loc("connections_no_browser")}});
      return;
    }
    head.push_back(PartReadItem("services-read", shown_->services_read,
                                {.empty = std::wstring(Loc("connections_no_services")),
                                 .failed = std::wstring(Loc("connections_services_failed"))}));
    if (!shown_->services_read || shown_->services_read->state != urnet::SidecarReadContent) return;
    std::vector<kit::Row> rows;
    for (const Service& service : ValuesOf(shown_->services)) {
      rows.push_back({.key = "service-" + service.id,
                      .title = NameText(service.name),
                      .supporting = winrt::to_hstring(service.summary),
                      .end = kit::End::Go(),
                      .press = [this, id = service.id] {
                        open_.clear();
                        openReplace_.clear();
                        Act([id](const Controller& c) { c.chooseService(id); });
                      }});
    }
    if (!rows.empty()) head.push_back({.key = "services", .part = kit::Group{std::move(rows)}});
  }

  // Over the connections: how the last act went, unless the open page says it, and
  // what can be connected.
  void ShowHead(bool open) {
    std::vector<kit::Item> head;
    if (!open) AddNotice(head);
    AddProviderPage(head);
    if (shown_) {
      AddReplaces(head, shown_->replaces_read, ValuesOf(shown_->replaces),
                  PartReadItem("replaces-read", shown_->replaces_read, ReplacesWords()),
                  OnReplace(*shown_) ? shown_->act_key : std::string(), [this](const std::string& key) {
                    Act([](const Controller& c) { c.closeService(); });
                    open_.clear();
                    openReplace_ = key;
                    ShowPage();
                  });
    }
    AddServices(head);
    head.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.empty = std::wstring(Loc("connections_none")),
                                                          .failed = std::wstring(Loc("connections_failed"))}));
    list().ShowHead(std::move(head));
  }

  // The entry whose page is open, null for none.
  const Replace* OpenReplace() const {
    if (!shown_ || openReplace_.empty()) return nullptr;
    const std::vector<Replace>& replaces = ValuesOf(shown_->replaces);
    const auto found = std::find_if(replaces.begin(), replaces.end(),
                                    [this](const Replace& replace) { return replace.key == openReplace_; });
    return found == replaces.end() ? nullptr : &*found;
  }

  // The service being connected, or what a removed device may still open, or the connection
  // that is open, or none of them.
  void ShowPage() {
    const Replace* replace = OpenReplace();
    if (!replace) openReplace_.clear();
    ShowHead(shown_ && (shown_->service || replace || list().Find(open_)));
    if (shown_ && shown_->service) {
      ShowConnect(*shown_->service);
    } else if (replace) {
      ShowReplace(*replace);
    } else if (const Connection* connection = shown_ ? list().Find(open_) : nullptr) {
      ShowConnection(*connection);
    } else {
      open_.clear();
      CloseInner();
    }
  }

  // What the service sees is read before the browser opens. True while that waits.
  bool AddReadFirst(std::vector<kit::Item>& items) {
    const std::string id = shown_->disclosure_id;
    if (id.empty()) return false;
    items.push_back({.key = "read-first",
                     .part = kit::Attention{.title = Loc("connections_read_first"),
                                            .text = Loc("connections_read_first_body"),
                                            .actions = {{.label = Loc("settings_auto_approval_review"),
                                                         .run = [this, id] {
                                                           this->context().open({"disclosures", id});
                                                         }}}}});
    inner().SetFoot(
        {{.label = Loc("continue_txt"), .run = [this] { Act([](const Controller& c) { c.continueSignIn(); }); }},
         {.label = Loc("cancel"), .run = [this] { Act([](const Controller& c) { c.cancelSignIn(); }); }}});
    return true;
  }

  void ShowConnection(const Connection& connection) {
    const std::string key = connection.key;
    const bool idle = Idle();
    OpenInner(key, NameText(connection.label), [this] {
      if (!shown_->disclosure_id.empty()) Act([](const Controller& c) { c.cancelSignIn(); });
      open_.clear();
      ShowPage();
    });
    std::vector<kit::Item> items;
    AddNotice(items);
    const bool reads = AddReadFirst(items);
    if (const hstring state = StateDetail(connection.state_id); !AddSignInPage(items) && !state.empty()) {
      items.push_back(MessageItem("state", state));
    }
    kit::Facts facts{{{Loc("connections_service"), ServiceName(connection)}}};
    if (!connection.account_name.empty()) {
      facts.facts.push_back({Loc("account"), NameText(connection.account_name)});
    }
    if (connection.connected_at_millis != 0) {
      facts.facts.push_back({Loc("connected"), AgoText(connection.connected_at_millis)});
    }
    // the service sees where the person is
    if (connection.direct) facts.facts.push_back({Loc("network"), Loc("connections_direct")});
    items.push_back({.key = "facts", .part = std::move(facts)});

    std::vector<kit::Row> features;
    for (const Feature& feature : ValuesOf(connection.features)) {
      kit::Row row{.key = "feature-" + feature.id,
                   .title = FeatureWords(feature),
                   .end = kit::End::Value(feature.on ? Loc("on") : Loc("off"))};
      if (feature.can_add && shown_->can_connect) {
        row.end = kit::End::Act({.label = Loc("add"),
                                 .run =
                                     [this, key, id = feature.id] {
                                       Act([key, id](const Controller& c) { c.addFeature(key, id); });
                                     },
                                 .enabled = idle});
      }
      features.push_back(std::move(row));
    }
    AddFeatures(items, std::move(features));
    items.push_back({.key = "end",
                     .part = kit::Actions{
                         {{.label = Loc("disconnect"),
                           .run = [this, key] { Act([key](const Controller& c) { c.askDisconnect(key); }); },
                           .danger = true,
                           .enabled = idle}}}});
    ShowInner(std::move(items));
    if (!reads) ShowConnectionActs(connection);
  }

  // Nothing is done to it without a question, and it stays listed until the person replaced
  // it or takes it off themselves.
  void ShowReplace(const Replace& replace) {
    const std::string key = replace.key;
    const bool idle = Idle();
    OpenInner("replace-" + key, NameText(replace.label), [this] {
      if (!shown_->disclosure_id.empty()) Act([](const Controller& c) { c.cancelSignIn(); });
      openReplace_.clear();
      ShowPage();
    });
    std::vector<kit::Item> items;
    AddNotice(items);
    const bool reads = AddReadFirst(items);
    AddSignInPage(items);
    AddReplaceWords(items, replace);
    ShowInner(std::move(items));
    if (reads) return;
    std::vector<kit::Action> foot;
    if (ReplacesHere(replace)) {
      foot.push_back({.label = Loc("plans_replace"),
                      .run = [this, replace] { AskReplace(replace); },
                      .enabled = idle,
                      .busy = shown_->act_id == urnet::SidecarConnectionActReplace && shown_->act_key == key});
    } else if (SetsAgain(replace)) {
      // on the calendars' own page, which has the password's field
      foot.push_back({.label = Loc("calendar_row_set_again"),
                      .run = [this, key] { context().open({"calendars", key}); },
                      .enabled = idle});
    }
    foot.push_back({.label = Loc("removed_access_dismiss"),
                    .run = [this, replace] { AskDismiss(replace); },
                    .enabled = idle,
                    .busy = shown_->act_id == urnet::SidecarConnectionActDismissReplace && shown_->act_key == key,
                    .plain = true});
    inner().SetFoot(std::move(foot));
  }

  void AskReplace(const Replace& replace) {
    const std::wstring service = InSentence(replace.service_name.empty() ? replace.service_id : replace.service_name);
    Ask({.title = Say("plans_replace_title", service),
         .text = ReplaceQuestion(replace),
         .action = {.label = Loc("plans_replace"), .run = [this, key = replace.key] {
                      Act([key](const Controller& c) { c.replace(key); });
                    }}});
  }

  void AskDismiss(const Replace& replace) {
    Ask({.title = Say("removed_access_dismiss_title", InSentence(replace.label)),
         .text = Loc("removed_access_dismiss_body"),
         .action = {.label = Loc("removed_access_dismiss"), .run = [this, key = replace.key] {
                      Act([key](const Controller& c) { c.dismissReplace(key); });
                    }}});
  }

  void ShowConnectionActs(const Connection& connection) {
    const std::string key = connection.key;
    const bool idle = Idle();
    std::vector<kit::Action> foot;
    if (shown_->can_connect && connection.state_id == urnet::SidecarConnectionRejected) {
      foot.push_back({.label = Loc("reconnect"),
                      .run = [this, key] { Act([key](const Controller& c) { c.reconnect(key); }); },
                      .enabled = idle,
                      .busy = shown_->act_id == urnet::SidecarConnectionActReconnect});
    } else if (shown_->can_connect && connection.state_id == urnet::SidecarConnectionElsewhere) {
      foot.push_back({.label = Loc("connections_use_here"),
                      .run = [this, key] { Act([key](const Controller& c) { c.useHere(key); }); },
                      .enabled = idle,
                      .busy = shown_->act_id == urnet::SidecarConnectionActUseHere});
    }
    inner().SetFoot(std::move(foot));
  }

  // What an agent may do with it is the person's choice, none at first.
  void ShowConnect(const Service& service) {
    const bool connecting = shown_->act_id == urnet::SidecarConnectionActConnect;
    OpenInner("service-" + service.id, NameText(service.name), [this, connecting] {
      Act([connecting](const Controller& c) {
        if (connecting) {
          c.cancelSignIn();
        } else {
          c.closeService();
        }
      });
    });
    std::vector<kit::Item> items;
    AddNotice(items);
    const bool reads = AddReadFirst(items);
    AddSignInPage(items);
    if (!service.summary.empty()) {
      items.push_back({.key = "summary", .part = kit::Note{winrt::to_hstring(service.summary)}});
    }
    const auto& features = ValuesOf(service.features);
    std::vector<kit::Row> rows;
    for (const Feature& feature : features) {
      rows.push_back({.key = "offered-" + feature.id,
                      .title = FeatureWords(feature),
                      .end = kit::End::Switch(feature.on,
                                              [this, id = feature.id](bool on) {
                                                Act([id, on](const Controller& c) { c.setFeatureOn(id, on); });
                                              }),
                      .enabled = !connecting});
    }
    AddFeatures(items, std::move(rows));
    ShowInner(std::move(items));
    if (reads) return;
    inner().SetFoot({{.label = Loc("connect"),
                     .run = [this, id = service.id] { Act([id](const Controller& c) { c.connect(id); }); },
                     .enabled = std::any_of(features.begin(), features.end(),
                                            [](const Feature& feature) { return feature.on; }),
                     .busy = connecting}});
  }

  // Whether a sign-in waits in the browser, which is said then.
  bool AddSignInPage(std::vector<kit::Item>& items) {
    if (shown_->sign_in_page_id == urnet::SidecarSignInPageNone) return false;
    items.push_back(SignInPageItem([this] { Act([](const Controller& c) { c.openSignInPageAgain(); }); }));
    return true;
  }

  static void AddFeatures(std::vector<kit::Item>& items, std::vector<kit::Row> rows) {
    if (rows.empty()) return;
    items.push_back({.key = "features-title", .part = kit::SectionTitle{Loc("connections_features")}});
    items.push_back({.key = "features", .part = kit::Group{std::move(rows)}});
  }

  // Ending one is read first: which calendars go with it, and what the service
  // couldn't be told.
  void AskDisconnect() {
    if (!shown_ || !shown_->ending) {
      ending_.Close();
      return;
    }
    const urnet::SidecarConnectionEnding& ending = *shown_->ending;
    kit::Action act{.label = ending.not_revoked ? Loc("connections_remove_anyway") : Loc("disconnect"),
                    .run =
                        [this, version = ending.version, anyway = ending.not_revoked] {
                          Act([version, anyway](const Controller& c) { c.disconnect(version, anyway); });
                        },
                    .danger = true,
                    .enabled = !ending.failed,
                    .busy = (ending.version == 0 && !ending.failed) ||
                            shown_->act_id == urnet::SidecarConnectionActDisconnect};
    ending_.Show(root(), context(), Say("connections_disconnect_title", InSentence(ending.label)),
                 {{.key = "words", .part = kit::Words{EndingWords(ending)}}}, std::move(act),
                 [this] { Act([](const Controller& c) { c.keepConnection(); }); });
  }

  std::optional<Snapshot> shown_;
  // the connection that is acted on, and the one that is open
  std::string acting_;
  std::string open_;
  // the name of the connection that somebody came for, until it is read
  std::string askedLabel_;
  // what a removed device may still open, where its page is open
  std::string openReplace_;
  SheetSlot ending_;
};

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.services_read = SampleRead("content");
  snapshot.can_connect = true;
  const urnet::SidecarConnectionFeatureList features = {Feature{"read", "Read your calendars", true, false},
                                                        Feature{"write", "Add and change events", false, true}};
  snapshot.services =
      urnet::SidecarConnectServiceList{Service{"google", "Google", features, "Calendar and mail", "google"},
                                       Service{"microsoft", "Microsoft", features, "Calendar and mail", "microsoft"}};
  urnet::SidecarConnectionRowList rows;
  const char* states[] = {urnet::SidecarConnectionActive, urnet::SidecarConnectionRejected,
                          urnet::SidecarConnectionElsewhere};
  for (int i = 0; i < 3; ++i) {
    Connection connection;
    connection.key = std::to_string(i + 1);
    connection.label = "Work " + connection.key;
    connection.service_id = "google";
    connection.service_name = "Google";
    connection.account_name = "sam@example.com";
    connection.state_id = states[i];
    connection.features = features;
    connection.direct = true;
    connection.connected_at_millis = 1'766'000'000'000;
    rows.push_back(connection);
  }
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

Replace SampleReplace(const char* key, const char* label) {
  Replace replace;
  replace.key = key;
  replace.kind_id = urnet::SidecarReplaceConnection;
  replace.label = label;
  replace.service_id = "google";
  replace.service_name = "Google";
  replace.account_name = "sam@example.com";
  replace.device_names = urnet::StringList{"Old laptop"};
  replace.held = replace.can_replace = true;
  return replace;
}

// Three accounts, two at services that end no single sign-in, and two calendars.
Snapshot SampleReplaces() {
  Snapshot snapshot = Sample();
  snapshot.replaces_read = SampleRead("content");
  Replace page = SampleReplace("r2", "Office");
  page.service_id = "microsoft";
  page.service_name = "Microsoft";
  page.keeps_old = true;
  page.page_url = "https://account.example.com/consent";
  page.held = false;
  page.renewed = page.lost_or_stolen = true;
  Replace server = SampleReplace("r3", "Family");
  server.kind_id = urnet::SidecarReplaceCalendar;
  server.form_id = urnet::SidecarCalendarFormCaldav;
  server.host = "caldav.example.com";
  server.reach_id = urnet::SidecarCalendarReachIcloud;
  server.device_names.reset();
  Replace address = server;
  address.key = "r4";
  address.label = "Holidays";
  address.form_id = urnet::SidecarCalendarFormIcs;
  address.gone = true;
  // the person's own service, which names no page
  Replace own = SampleReplace("r5", "Wiki");
  own.service_id = own.service_name = "wiki.example.com";
  own.keeps_old = true;
  snapshot.replaces = urnet::SidecarConnectionReplaceList{SampleReplace("r1", "Work 1"), page, server, address, own};
  return snapshot;
}

}  // namespace

void AddConnections(Areas& areas) {
  areas.AddScreen("connected_services", MakesScreen<ConnectionsScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample, const std::string& open) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample, open](const ScreenContext& context) {
                              auto screen = std::make_shared<ConnectionsScreen>(context);
                              screen->ShowSample(sample);
                              if (!open.empty()) screen->OpenSample(open);
                              return screen;
                            }});
  };
  add("connections", Sample(), "");
  add("connection", Sample(), "2");
  Snapshot none = Sample();
  none.list.reset();
  none.rows.reset();
  none.read = SampleRead("empty");
  add("connections-none", none, "");
  Snapshot connect = Sample();
  connect.service = connect.services->front();
  add("connect-service", connect, "");
  Snapshot browser = connect;
  browser.act_id = urnet::SidecarConnectionActConnect;
  browser.sign_in_page_id = urnet::SidecarSignInPageOpened;
  add("connect-service-browser", browser, "");
  connect.disclosure_id = "google";
  connect.act_id = urnet::SidecarConnectionActConnect;
  add("connect-read-first", connect, "");
  Snapshot unavailable;
  unavailable.read = SampleRead("unavailable");
  add("connections-unavailable", unavailable, "");
  add("removed-access", SampleReplaces(), "");
  for (const char* key : {"r1", "r2", "r3", "r4", "r5"}) {
    areas.AddPreview(std::string("removed-access-") + key,
                     {.section = Section::Account, .detail = [key = std::string(key)](const ScreenContext& context) {
                        auto screen = std::make_shared<ConnectionsScreen>(context);
                        screen->ShowSample(SampleReplaces());
                        screen->OpenReplaceSample(key);
                        return screen;
                      }});
  }
  Snapshot unread = Sample();
  unread.replaces_read = SampleRead("failed");
  add("removed-access-failed", unread, "");
  Snapshot stands = SampleReplaces();
  stands.notice_id = urnet::SidecarConnectionNoticeReplacedOldStands;
  stands.notice_name = "Office";
  stands.page_url = "https://account.example.com/consent";
  add("removed-access-replaced", stands, "");
}

}  // namespace urnw::sidecar::settings
