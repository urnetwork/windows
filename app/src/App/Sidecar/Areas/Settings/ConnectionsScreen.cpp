// Connected services: what the person's agents may use, connecting one, and ending it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>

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

// How the last act went, "" for nothing to say.
hstring Notice(const Snapshot& snapshot) {
  const std::string& id = snapshot.notice_id;
  if (id.empty()) return {};
  const std::wstring name = InSentence(snapshot.notice_name);
  if (id == urnet::SidecarConnectionNoticeConnected) return Say("connections_connected", name);
  if (id == urnet::SidecarConnectionNoticeFeaturesOff) return Say("connections_features_off", name);
  if (id == urnet::SidecarConnectionNoticeDisconnected) return Say("connections_disconnected", name);
  if (id == urnet::SidecarConnectionNoticeCheck) return Loc("connections_check");
  const std::string& error = snapshot.notice_error_id;
  if (error == urnet::SidecarConnectionErrorReplaced) return Loc("sign_in_replaced");
  if (error == urnet::SidecarConnectionErrorExpired) return Loc("connections_expired");
  if (error == urnet::SidecarConnectionErrorMaxCount) return Loc("connections_max");
  if (error == urnet::SidecarConnectionErrorChanged) return Loc("connections_changed");
  if (error == urnet::SidecarConnectionErrorNoBrowser) return Loc("connections_no_browser");
  return snapshot.notice_text.empty() ? Loc("connections_refused") : winrt::to_hstring(snapshot.notice_text);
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
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openConnectionsViewController(api);
    });
  }

  // For a preview.
  void OpenSample(const std::string& key) {
    open_ = key;
    ShowPage();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const std::string acting = snapshot ? snapshot->act_key : std::string();
    const bool marks = std::exchange(acting_, acting) != acting;
    if (snapshot) list().Show(snapshot->list, snapshot->rows);
    if (marks) list().Redraw();
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    // the rows are the list's
    if (shown_) shown_->rows.reset();
    // what waits on its disclosure says so on its own page
    if (shown_ && !shown_->disclosure_id.empty() && !shown_->service && open_.empty()) open_ = acting_;
    ShowPage();
    AskDisconnect();
  }

 private:
  bool Idle() const { return shown_->act_id.empty(); }

  kit::Row RowOf(const Connection& connection) {
    const hstring service = ServiceName(connection);
    const hstring label = NameText(connection.label);
    kit::Row row{.key = connection.key,
                 .title = label,
                 .supporting = FactsLine({service == label ? hstring{} : service, NameText(connection.account_name)}),
                 .end = kit::End::Go(),
                 .press = [this, key = connection.key] {
                   Act([](const Controller& c) { c.closeService(); });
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
    AddServices(head);
    head.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.empty = std::wstring(Loc("connections_none")),
                                                          .failed = std::wstring(Loc("connections_failed"))}));
    list().ShowHead(std::move(head));
  }

  // The service being connected, or the connection that is open, or neither.
  void ShowPage() {
    ShowHead(shown_ && (shown_->service || list().Find(open_)));
    if (shown_ && shown_->service) {
      ShowConnect(*shown_->service);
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
}

}  // namespace urnw::sidecar::settings
