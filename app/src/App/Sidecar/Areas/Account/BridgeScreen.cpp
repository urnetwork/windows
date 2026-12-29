// Bridge (BR1 to BR4): every device with what it offers, one device's endpoints or
// everyone's, and one endpoint with what would open it where it is blocked. One
// controller holds them all, so a device's endpoints stand beside the devices.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/BridgeEnclave.h"
#include "Sidecar/Areas/Account/DirectLinks.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Core/EnclaveInternetWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarBridgeViewController;
using Snapshot = urnet::SidecarBridgeSnapshot;
using Device = urnet::SidecarBridgeDeviceRow;
using Entry = urnet::SidecarBridgeEntryRow;
using Live = urnet::SidecarBridgeLive;
using Local = urnet::SidecarBridgeLocal;
using Port = urnet::SidecarBridgeLocalPort;
using Rule = urnet::SidecarBridgeRule;
using Access = urnet::SidecarBridgeAccess;
using Use = urnet::SidecarBridgeUse;
using Change = urnet::SidecarBridgeLocalChange;
using DirectLinks = urnet::SidecarDirectLinksViewController;
using DirectLinksSnapshot = urnet::SidecarDirectLinksSnapshot;
using kit::hstring;
using pages::Loc;

constexpr const char* kThisDevice = "this_device";
// the row of everyone's endpoints
constexpr const char* kEveryone = "everyone";

// ---- words ---------------------------------------------------------------------

// A protocol's name: "TCP".
std::string Upper(std::string text) {
  for (char& each : text) {
    if ('a' <= each && each <= 'z') each = static_cast<char>(each - 'a' + 'A');
  }
  return text;
}

hstring OwnerWords(const std::string& id) {
  if (id == kThisDevice) return Loc("manage_devices_this_device");
  if (id == "own") return Loc("bridge_own_device");
  if (id == "member") return Loc("bridge_member_device");
  if (id == "tagged") return Loc("bridge_tagged_device");
  return {};
}

// "" for a device that answers.
hstring StatusWords(const std::string& id) {
  if (id == urnet::SidecarBridgeStatusSuspended) return Loc("bridge_device_suspended");
  if (id == urnet::SidecarBridgeStatusOffline) return Loc("network_menu_offline");
  if (id == urnet::SidecarBridgeStatusWaiting) return Loc("network_menu_badge_waiting");
  if (id == urnet::SidecarBridgeStatusUnavailable) return Loc("bridge_list_unavailable");
  if (id == urnet::SidecarBridgeStatusNoAddress) return Loc("network_menu_badge_no_address");
  if (id == urnet::SidecarBridgeStatusNotFromHere) return Loc("network_menu_badge_not_from_here");
  return {};
}

hstring BadgeWords(const std::string& id) {
  if (id == "listed") return Loc("bridge_listed");
  if (id == "reachable") return Loc("bridge_reachable");
  if (id == "blocked") return Loc("blocked");
  if (id == "shared_port") return Loc("network_menu_badge_shared_port");
  if (id == "not_from_here") return Loc("network_menu_badge_not_from_here");
  if (id == "no_address") return Loc("network_menu_badge_no_address");
  if (id == "offline") return Loc("network_menu_offline");
  return {};
}

hstring SectionWords(const std::string& id) {
  if (id == urnet::SidecarBridgeSectionPublic) return Loc("bridge_section_public");
  if (id == urnet::SidecarBridgeSectionServices) return Loc("bridge_section_services");
  if (id == urnet::SidecarBridgeSectionForwards) return Loc("bridge_section_forwards");
  if (id == urnet::SidecarBridgeSectionRoutes) return Loc("bridge_section_routes");
  return {};
}

hstring DeviceName(const Device& device) {
  if (!device.name.empty()) return NameText(device.name);
  if (device.whose_id == kThisDevice) return OwnerWords(kThisDevice);
  if (!device.private_name.empty()) return NameText(device.private_name);
  return Loc("sessions_device_unknown");
}

// The address, else the name it is published under, else its port.
hstring EntryName(const Entry& entry) {
  for (const std::string& name : {entry.address, entry.name, entry.private_name}) {
    if (!name.empty()) return NameText(name);
  }
  return NameText(std::to_string(entry.port));
}

hstring KindWords(const Entry& entry) {
  hstring kind;
  if (entry.kind_id == "forward") kind = Loc("bridge_forward");
  if (entry.kind_id == "map") kind = Loc("bridge_port_map");
  if (entry.kind_id == "sock") kind = Loc("bridge_named_socket");
  if (entry.kind_id == "tls" || entry.kind_id == "ssh") kind = NameText(Upper(entry.kind_id));
  return FactsLine({kind, NameText(Upper(entry.proto_id))});
}

// "TCP 3000", in the digits the port is typed in.
hstring PortName(const Port& port) {
  const std::string number = std::to_string(port.port);
  return NameText(port.proto_id.empty() ? number : Upper(port.proto_id) + " " + number);
}

ReadWords WordsOfRead() {
  return {.empty = std::wstring(Loc("bridge_no_devices")), .failed = std::wstring(Loc("bridge_list_unavailable"))};
}

// "14", which is said with what it counts.
kit::End CountEnd(int64_t count) {
  kit::End end = kit::End::Go(CountText(count));
  end.spoken = FactsLine({CountText(count), Loc("bridge_endpoints")});
  return end;
}

void AddFact(kit::Facts& facts, const hstring& label, const hstring& value) {
  if (!value.empty()) facts.facts.push_back({label, value});
}

// ---- the page -------------------------------------------------------------------

class BridgeScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit BridgeScreen(const ScreenContext& context, std::shared_ptr<const OpenAgent> openAgent = nullptr)
      : ControllerScreen(context, Loc("account_bridge")),
        openAgent_(std::move(openAgent)),
        devices_(Loc("account_bridge"), Loc("bridge_list_unavailable"),
                 {.row = [this](const Device& device) { return DeviceRow(device); }},
                 {.loadOlder = [this] { Act([](const Controller& c) { c.loadMoreDevices(); }); },
                  .loadNewer = [this] { Act([](const Controller& c) { c.loadEarlierDevices(); }); },
                  .atNewest =
                      [this](bool at) {
                        devicesAtStart_ = at;
                        TellStart();
                      }}),
        endpoints_(Loc("bridge_endpoints"), Loc("bridge_list_unavailable"),
                   {.row = [this](const Entry& entry) { return EntryRow(entry); },
                    .group = [](const Entry& entry) { return entry.section_id; },
                    .title = [](const Entry& entry) { return SectionWords(entry.section_id); }},
                   {.loadOlder = [this] { Act([](const Controller& c) { c.loadMoreEndpoints(); }); },
                    .loadNewer = [this] { Act([](const Controller& c) { c.loadEarlierEndpoints(); }); },
                    .atNewest = [this](bool at) {
                      endpointsAtStart_ = at;
                      TellStart();
                    }}) {
    SetBody(body_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openBridgeViewController(api); });
    linksHolder_ = &Hold<DirectLinks, DirectLinksSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openDirectLinksViewController(api); },
        [this](const DirectLinksSnapshot* links) { ShowDirectLinks(links ? std::optional(*links) : std::nullopt); });
  }

  // The switch under the devices, by its own controller or a sample.
  void ShowDirectLinks(std::optional<DirectLinksSnapshot> links) {
    links_ = std::move(links);
    ShowNew(shown_ && shown_->new_enclave ? &*shown_->new_enclave : nullptr);
  }

 protected:
  // The device whose endpoints are open, also while one of them is: ShowPage marks it.
  void Mark(const std::string&) override {}

  void Draw(const Snapshot* snapshot) override {
    if (!snapshot || !snapshot->live || snapshot->live->state_id != urnet::SidecarBridgeLiveReview) disclosing_ = false;
    ShowDevices(snapshot);
    ShowPage(snapshot);
    ShowNew(snapshot && snapshot->new_enclave ? &*snapshot->new_enclave : nullptr);
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    if (shown_) {
      // the lists have theirs
      shown_->device_rows.reset();
      shown_->endpoint_rows.reset();
    }
    DrawSheets();
  }

 private:
  // ---- the devices (BR1) ----

  kit::Row DeviceRow(const Device& device) {
    // whose it is, unless its name says so
    const bool said = device.whose_id == kThisDevice && device.name.empty();
    const hstring facts =
        FactsLine({said ? hstring{} : OwnerWords(device.whose_id), NameText(device.address), HoldsWords(device)});
    // they belong to their device, and are no rows of their own
    const hstring apps = GoAppsWords(device);
    kit::Row row{.key = device.key,
                 .title = DeviceName(device),
                 .pill = bot::TierPill(device.tier_id),
                 .supporting = facts.empty() || apps.empty() ? facts + apps : facts + L"\n" + apps};
    if (std::optional<kit::End> enclave = EnclaveEnd(device.enclave_state_id)) {
      row.end = std::move(*enclave);
    } else {
      const hstring status = StatusWords(device.status_id);
      row.end = status.empty() ? CountEnd(device.public_count + device.port_count + device.subnet_count +
                                          device.lan_device_count)
                               : kit::End::Go(status);
    }
    row.press = [this, key = device.key] { Act([key](const Controller& c) { c.openDevice(key); }); };
    return row;
  }

  // ---- under them: a new enclave, files shared by link, shares with other networks, and direct connections ----

  void ShowNew(const urnet::SidecarBridgeNewEnclave* made) {
    std::vector<kit::Item> items;
    if (made) {
      items = NewEnclaveItems(
          *made, {.make = [this](int64_t version) { Act([version](const Controller& c) { c.makeEnclave(version); }); },
                  .cancel = [this] { Act([](const Controller& c) { c.cancelEnclave(); }); }});
    }
    items.push_back({.key = "shared",
                     .part = kit::Group{{{.key = kFileLinks,
                                          .title = Loc("filelink_title"),
                                          .supporting = Loc("filelink_row"),
                                          .end = kit::End::Go(),
                                          .press = [this] { context().open({kFileLinks, ""}); }},
                                         {.key = kNetworkShares,
                                          .title = Loc("netshare_title"),
                                          .end = kit::End::Go(),
                                          .press = [this] { context().open({kNetworkShares, ""}); }}}}});
    AddDirectLinks(items, links_ ? &*links_ : nullptr, [this](bool on) {
      linksHolder_->Act([on](const DirectLinks& c) { c.setOn(on); });
    });
    new_->Show(std::move(items));
    body_.SetFoot(new_->root());
    if (!made) return;
    // one tap wasn't enough: the form, once for each time the controller asks for it
    if (const int64_t opened = std::exchange(formOpened_, made->open_form); opened < made->open_form) {
      context().plans->OpenEnclave(false, made->why_form_id);
    }
    // the row that the tap made comes into view once
    if (!made->made_key.empty() && made->made_key != madeShown_ && devices_.Find(made->made_key)) {
      madeShown_ = made->made_key;
      devices_.view().GoTo(madeShown_);
    }
  }

  void ShowDevices(const Snapshot* snapshot) {
    const bool shown = snapshot && HasContent(*snapshot);
    std::vector<kit::Item> head;
    if (snapshot && snapshot->live) AddLive(head, *snapshot->live);
    if (snapshot && snapshot->devices_size_id != urnet::SidecarSizeSmall) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("bridge_search_devices"),
                                          .query = winrt::to_hstring(snapshot->devices_query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setDevicesQuery(query); });
                                          }}});
    }
    head.push_back(ReadItem(snapshot, WordsOfRead()));
    if (shown) {
      head.push_back(
          {.key = kEveryone,
           .part = kit::Group{{{.key = kEveryone,
                                .title = Loc("bridge_endpoints"),
                                .supporting = FactsLine({NameText(snapshot->network_name), NameText(snapshot->block)}),
                                .end = CountEnd(snapshot->endpoint_count),
                                .press = [this] {
                                  Act([](const Controller& c) { c.openEndpoints(std::string()); });
                                }}}}});
      if (snapshot->own_lists_only) head.push_back(NoteItem("own-only", Loc("bridge_own_only")));
      if (snapshot->subnets_incomplete) head.push_back(NoteItem("incomplete", Loc("bridge_list_truncated")));
    }
    devices_.ShowHead(std::move(head));
    if (snapshot) devices_.Show(snapshot->devices, snapshot->device_rows);
  }

  // Nothing while the page follows the network, which is how it should be.
  void AddLive(std::vector<kit::Item>& items, const Live& live) {
    if (live.state_id == urnet::SidecarBridgeLiveReview) {
      items.push_back(
          {.key = "review",
           .part = kit::Attention{
               .title = Loc("bridge_not_live"),
               .text = Loc("bridge_not_live_you"),
               .actions = {{.label = Loc("other_device_review"), .run = [this] { ReviewDisclosure(); }}}}});
    } else if (live.state_id == urnet::SidecarBridgeLiveNetwork) {
      items.push_back({.key = "live",
                       .part = kit::Group{{{.key = "live",
                                            .title = Loc("bridge_not_live"),
                                            .whole = true,
                                            .supporting = Loc("bridge_not_live_admin")}}}});
    } else if (live.state_id == urnet::SidecarBridgeLiveUnknown) {
      items.push_back(
          {.key = "live",
           .part = kit::Group{{{.key = "live",
                                .title = Loc("bridge_not_live"),
                                .whole = true,
                                .supporting = Loc("bridge_publish_unavailable"),
                                .end = kit::End::Act({.label = Loc("retry"), .run = [this] { Refresh(); }})}}}});
    }
  }

  // The whole text that is asked before this device tells the others what it offers.
  void ReviewDisclosure() {
    if (!snapshotLive_ || !snapshotLive_->disclosure) return;
    disclosing_ = true;
    Act([version = snapshotLive_->disclosure->version](const Controller& c) {
      c.openDisclosure(version);
      c.closeEntry();
      c.closeEndpoints();
    });
    ShowDisclosure(*snapshotLive_);
  }

  // ---- the endpoints of a device (BR2), or of everyone (BR3) ----

  kit::Row EntryRow(const Entry& entry) {
    // what a person comes for; the page has the rest
    kit::End end = kit::End::Go();
    if (entry.can_copy) {
      end = kit::End::Act(
          {.label = Loc("copy"), .run = [this, entry] { UseEntry(entry, urnet::SidecarBridgeUseCopy); }});
    }
    return {.key = entry.key,
            .title = EntryName(entry),
            .supporting = FactsLine({shownDevice_.empty() ? NameText(entry.device_name) : hstring{},
                                     BadgeWords(entry.badge_id), KindWords(entry), NameText(entry.description)}),
            .end = std::move(end),
            .press = [this, key = entry.key] { Act([key](const Controller& c) { c.openEntry(key); }); }};
  }

  // The public names of a computer of the person's own, an enclave for agents among them. What it
  // has none for says so.
  void AddPublicNamesOf(std::vector<kit::Item>& items, const Device& device) {
    if (device.publish_name_id.empty()) return;
    kit::Row row{.key = "public-names", .title = Loc("publish_name_title")};
    if (device.publish_name_id == urnet::SidecarBridgePublishNameCan) {
      row.end = kit::End::Go();
      row.press = [this, key = device.key] { context().open({kPublicNames, key}); };
    } else {
      row.supporting = Loc("publish_name_enclave_stopped");
      row.enabled = false;
    }
    items.push_back({.key = "public-names", .part = kit::Group{{std::move(row)}}});
  }

  // The page of the shares, with this device or service picked. It says who may.
  void AddShareThis(std::vector<kit::Item>& items, const std::string& key) {
    items.push_back({.key = "share-this",
                     .part = kit::Group{{{.key = "share-this",
                                          .title = Loc("netshare_share_this"),
                                          .end = kit::End::Go(),
                                          .press = [this, key] { context().open({kNetworkShares, key}); }}}}});
  }

  void ShowEndpoints(const Snapshot& snapshot) {
    const bool shown = HasContent(snapshot);
    const Device* device = snapshot.device ? &*snapshot.device : nullptr;
    std::vector<kit::Item> head;
    if (snapshot.endpoints_size_id != urnet::SidecarSizeSmall) {
      // another device's endpoints start with an empty search
      head.push_back({.key = "search " + shownDevice_,
                      .part = kit::Search{.name = Loc("bridge_search_endpoints"),
                                          .query = winrt::to_hstring(snapshot.query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                          }}});
    }
    if (!device) AddFilters(head, snapshot);
    head.push_back(ReadItem(&snapshot, WordsOfRead()));
    if (device) {
      kit::Facts facts;
      AddFact(facts, Loc("device"), OwnerWords(device->whose_id));
      AddFact(facts, Loc("burner_address_label"), NameText(device->address));
      AddFact(facts, Loc("name_label"), NameText(device->private_name));
      AddFact(facts, Loc("bot_agent_status"), StatusWords(device->status_id));
      if (!facts.facts.empty()) head.push_back({.key = "device", .part = std::move(facts)});
      if (0 < device->updated_millis) {
        head.push_back(NoteItem("updated", Say("widget_updated_ago", InSentence(AgoText(device->updated_millis)))));
      }
    }
    if (device && snapshot.enclave) {
      const urnet::SidecarBridgeEnclave& enclave = *snapshot.enclave;
      AddEnclaveFacts(
          head, enclave,
          [this, id = enclave.id, version = enclave.version] {
            Act([id, version](const Controller& c) { c.stopEnclave(id, version); });
          },
          [this, id = enclave.id, version = enclave.version] {
            Act([id, version](const Controller& c) { c.deleteEnclave(id, version); });
          },
          [this] { context().follow(Section::Support, {}); },
          [this, id = enclave.id] {
            internetOf_ = id;
            DrawSheets();
          },
          [this, id = enclave.id, version = enclave.version](bool on) {
            Act([id, version, on](const Controller& c) { c.setEnclaveProviderKeys(id, version, on); });
          });
    }
    if (device) {
      AddHarnesses(head, ValuesOf(snapshot.harnesses), [this](const urnet::SidecarBridgeHarness& harness) {
        Follow(harness);
      });
    }
    if (snapshot.local) AddLocal(head, *snapshot.local);
    if (device) {
      AddPublicNamesOf(head, *device);
      AddShareThis(head, device->key);
    }
    if (device && device->truncated) head.push_back(NoteItem("truncated", Loc("bridge_list_truncated")));
    if (shown && snapshot.endpoints_empty) {
      const bool narrowed = !snapshot.query.empty() || !snapshot.filter_id.empty();
      head.push_back(NoteItem("none", narrowed ? Loc("bridge_no_matching") : Loc("bridge_no_endpoints")));
    }
    endpoints_.ShowHead(std::move(head));
    endpoints_.Show(snapshot.endpoints, snapshot.endpoint_rows);
  }

  void AddFilters(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const auto& filters = ValuesOf(snapshot.filters);
    if (filters.size() < 2) return;
    kit::Choice choice{.name = Loc("bridge_endpoints"),
                       .options = {{{}, Loc("burner_all"), {}}},
                       .chosenKey = snapshot.filter_id,
                       .chosen = [this](const std::string& id) {
                         Act([id](const Controller& c) { c.openEndpoints(id); });
                       }};
    for (const auto& filter : filters) {
      const hstring name =
          filter.id == urnet::SidecarBridgeFilterBlocked ? Loc("blocked") : SectionWords(filter.id);
      choice.options.push_back({filter.id, FactsLine({name, CountText(filter.count)}), {}});
    }
    items.push_back({.key = "filters", .part = std::move(choice)});
  }

  // What this device tells the others of itself, and the ports it keeps to itself.
  void AddLocal(std::vector<kit::Item>& items, const Local& local) {
    std::vector<hstring> open;
    std::vector<kit::Row> rows;
    rows.push_back({.key = "visible",
                    .title = Loc("bridge_visible"),
                    .supporting = Loc("bridge_all_endpoints"),
                    .end = kit::End::Switch(!local.hidden, [this](bool on) {
                      Act([on](const Controller& c) { c.setDeviceHidden(!on); });
                    })});
    for (const Port& port : ValuesOf(local.ports)) {
      if (!port.hidden) {
        open.push_back(PortName(port));
      } else if (!local.hidden) {
        rows.push_back({.key = "port " + port.key,
                        .title = PortName(port),
                        .supporting = NameText(port.label.empty() ? port.description : port.label),
                        .end = kit::End::Act({.label = Loc("burner_category_show"), .run = [this, key = port.key] {
                                                Act([key](const Controller& c) { c.setPortHidden(key, false); });
                                              }})});
      }
    }
    if (local.unconfirmed) {
      items.push_back(
          {.key = "unconfirmed",
           .part = kit::Attention{.title = Loc("bridge_confirm_ports"),
                                  .text = FactsLine(open),
                                  .actions = {{.label = Loc("bridge_confirm"), .run = [this] {
                                                 Act([](const Controller& c) { c.confirmDevice(); });
                                               }}}}});
    }
    items.push_back({.key = "local", .part = kit::Group{std::move(rows)}});
  }

  // ---- one endpoint, and what would open a blocked one (BR4) ----

  void ShowEntry(const Snapshot& snapshot) {
    const Entry& entry = *snapshot.entry;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(&snapshot, WordsOfRead()));
    kit::Facts facts;
    AddFact(facts, Loc("device"), NameText(entry.device_name));
    AddFact(facts, Loc("bot_agent_status"), BadgeWords(entry.badge_id));
    AddFact(facts, Loc("bridge_service"), FactsLine({KindWords(entry), NameText(entry.description)}));
    AddFact(facts, Loc("name_label"), NameText(entry.private_name));
    AddFact(facts, Loc("bridge_destination"), NameText(entry.destination));
    if (0 < entry.until_millis) facts.facts.push_back({Loc("expires"), DateTimeText(entry.until_millis)});
    AddFact(facts, Loc("rules"), NameText(entry.rule));
    if (!facts.facts.empty()) items.push_back({.key = "facts", .part = std::move(facts)});
    if (entry.address_uncertain) items.push_back(NoteItem("uncertain", Loc("bridge_address_uncertain")));
    if (entry.can_sign_in) {
      items.push_back(
          {.key = "sign-in",
           .part = kit::Group{{{.key = "sign-in",
                                .title = Loc("bridge_visitor_sign_in"),
                                .end = kit::End::Go(BridgeAudience(entry.audience_id)),
                                .press = [this, name = std::to_string(entry.port) + " " + entry.name] {
                                  context().open({kBridgeSignIn, name});
                                }}}}});
    }
    if (const Port* port = PortOf(snapshot)) {
      AddPort(items, *port);
    } else {
      label_.Close();
    }
    if (entry.can_publish_name) {
      items.push_back(
          {.key = "publish-name",
           .part = kit::Group{{{.key = "publish-name",
                                .title = Loc("publish_name_give"),
                                .end = kit::End::Go(),
                                .press = [this, device = entry.device_id, port = std::to_string(entry.port)] {
                                  context().open({kPublicNames, bot::ArgumentOf({device, port})});
                                }}}}});
    }
    if (snapshot.rule) AddRule(items, *snapshot.rule, entry, snapshot.access.has_value());
    if (snapshot.access) {
      const bool ruleRead = !snapshot.rule || !snapshot.rule->read || snapshot.rule->read->state == urnet::SidecarReadContent;
      AddAccess(items, *snapshot.access, entry, ruleRead);
    }
    if (entry.section_id == urnet::SidecarBridgeSectionServices || entry.section_id == urnet::SidecarBridgeSectionRoutes) {
      AddShareThis(items, entry.key);
    }
    ShowInner(std::move(items));
  }

  // The entry's port, where it is this device's and shows to others.
  static const Port* PortOf(const Snapshot& snapshot) {
    if (!snapshot.local || snapshot.local->device_id != snapshot.entry->device_id) return nullptr;
    for (const Port& port : ValuesOf(snapshot.local->ports)) {
      if (!port.hidden && port.port == snapshot.entry->port && port.proto_id == snapshot.entry->proto_id) return &port;
    }
    return nullptr;
  }

  void AddPort(std::vector<kit::Item>& items, const Port& port) {
    items.push_back({.key = "port",
                     .part = kit::Group{{{.key = "label",
                                          .title = Loc("bridge_port_label"),
                                          .end = kit::End::Go(NameText(port.label)),
                                          .press = [this, port] { AskLabel(port); }},
                                         {.key = "visible",
                                          .title = Loc("bridge_visible"),
                                          .end = kit::End::Switch(true, [this, key = port.key](bool on) {
                                            if (!on) Act([key](const Controller& c) { c.setPortHidden(key, true); });
                                          })}}}});
  }

  // What is typed of a port's label. The page keeps it until it is saved.
  struct LabelEdit {
    std::string key;
    std::string text;
    std::string type;
    int64_t fill = 0;
  };

  void AskLabel(const Port& port) {
    edit_ = {port.key, port.label, {}, edit_.fill + 1};
    ShowLabel();
  }

  // A type names what the label describes, so it goes with one, and is one word.
  void ShowLabel() {
    const std::string text = Trimmed(edit_.text);
    const std::string type = Trimmed(edit_.type);
    const bool fits = type.empty() || (!text.empty() && type.find_first_of(" \t") == std::string::npos);
    SheetParts parts{.title = Loc("bridge_port_label")};
    parts.items.push_back({.key = "label",
                           .part = kit::Field{.label = Loc("bridge_port_label"),
                                              .text = winrt::to_hstring(edit_.text),
                                              .fill = edit_.fill,
                                              .edited = [this](std::string typed) {
                                                edit_.text = std::move(typed);
                                                ShowLabel();
                                              }}});
    parts.items.push_back({.key = "type",
                           .part = kit::Field{.label = Loc("bridge_service_type"),
                                              .text = winrt::to_hstring(edit_.type),
                                              .fill = edit_.fill,
                                              .edited = [this](std::string typed) {
                                                edit_.type = std::move(typed);
                                                ShowLabel();
                                              }}});
    parts.items.push_back(NoteItem("scope", Loc("bridge_label_scope")));
    parts.action = {.label = Loc("save"),
                    .run =
                        [this, key = edit_.key, text, type] {
                          Act([key, text, type](const Controller& c) { c.setPortLabel(key, text, type); });
                          label_.Close();
                        },
                    .enabled = fits};
    label_.Show(root(), context(), std::move(parts), {});
  }

  static std::string Trimmed(const std::string& text) {
    const size_t from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
  }

  // The one rule that would open a blocked endpoint, and whom else it lets in. Adding it
  // is at the foot.
  void AddRule(std::vector<kit::Item>& items, const Rule& rule, const Entry& entry, bool asks) {
    items.push_back({.key = "rule-title", .part = kit::SectionTitle{Loc("bridge_rule_title")}});
    const bool shown = !rule.read || rule.read->state == urnet::SidecarReadContent;
    if (rule.read) {
      items.push_back(
          {.key = "rule-read",
           .part = kit::Read{.view = ViewOf(rule.read, {.failed = std::wstring(Loc("bridge_rule_unread"))}),
                             .retry = [this] { Act([](const Controller& c) { c.retryRule(); }); }}});
    }
    if (shown && (!rule.unplanned_id.empty() || rule.id.empty())) {
      items.push_back({.key = "rule-none",
                       .part = kit::Group{{{.key = "rule-none",
                                            .title = Loc("bridge_rule_none"),
                                            .whole = true,
                                            .supporting = NameText(rule.fix.empty() ? entry.rule : rule.fix)}}}});
    } else if (shown) {
      items.push_back({.key = "rule", .part = kit::Words{winrt::to_hstring(rule.rule), kit::WordsUse::Code}});
      items.push_back({.key = "rule-lets",
                       .part = kit::Facts{{{Loc("bridge_own_device"), CountText(rule.own_count)},
                                           {Loc("bridge_member_device"), CountText(rule.member_count)},
                                           {Loc("bridge_tagged_device"), CountText(rule.tagged_count)}}}});
    }
    AddSaid(items, "rule-said", RuleSaid(rule, entry, shown, asks), kit::Tone::Neutral);
  }

  static hstring RuleSaid(const Rule& rule, const Entry& entry, bool shown, bool asks) {
    if (rule.step_id == urnet::SidecarBridgeRuleAdded) return Loc("bridge_rule_added");
    if (rule.step_id == urnet::SidecarBridgeRuleChanged) return RefusalText(urnet::SidecarTeamErrorChanged, {});
    if (rule.step_id == urnet::SidecarBridgeStepFailed) return RefusalText(urnet::SidecarTeamErrorUnknown, {});
    const bool stands = shown && !rule.id.empty() && !rule.can_add && rule.step_id.empty();
    // the way on for who may ask stands under it
    if (stands && entry.can_ask_access) return asks ? hstring{} : Loc("bridge_request_unavailable");
    if (stands || rule.step_id == urnet::SidecarBridgeRuleMayNotEdit) return TeamReason(urnet::SidecarTeamNotRole);
    return {};
  }

  // Asking for access to a blocked endpoint, for who may not add the rule: who decides
  // stands before the button. `ruleRead` is false while the rule's own read says why
  // nothing is here, with its Retry, which reads both again.
  void AddAccess(std::vector<kit::Item>& items, const Access& access, const Entry& entry, bool ruleRead) {
    // what was typed is for one endpoint, and is gone once it was asked
    if (reasonFor_ != entry.key || access.state_id == urnet::SidecarBridgeAccessWaiting) {
      reasonFor_ = entry.key;
      if (!reason_.empty()) {
        reason_.clear();
        ++reasonFill_;
      }
    }
    const bool unread = access.read && access.read->state != urnet::SidecarReadContent;
    // no title over nothing
    if (unread && !ruleRead) return;
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("bridge_access_title")}});
    if (unread) {
      items.push_back(
          {.key = "access-read",
           .part = kit::Read{.view = ViewOf(access.read, {.failed = std::wstring(Loc("bridge_rule_unread"))}),
                             .retry = [this] { Act([](const Controller& c) { c.retryRule(); }); }}});
      return;
    }
    const std::string& state = access.state_id;
    const bool working = access.step_id == urnet::SidecarBridgeStepWorking;
    hstring said;
    if (state == urnet::SidecarBridgeAccessWaiting) {
      said = Say("bridge_access_waiting", InSentence(DateTimeText(access.asked_millis)));
    } else if (state == urnet::SidecarBridgeAccessApproved) {
      said = Loc("bridge_access_approved");
    } else if (state == urnet::SidecarBridgeAccessGranted) {
      said = Say("bridge_access_granted", InSentence(DateTimeText(access.until_millis)));
    } else if (state == urnet::SidecarBridgeAccessRefused) {
      said = access.again_millis == 0 ? Loc("bridge_access_refused_plain")
                                      : Say("bridge_access_refused", InSentence(DateTimeText(access.again_millis)));
    } else if (state == urnet::SidecarBridgeAccessNoRule) {
      said = Loc("bridge_access_no_rule");
    }
    if (!said.empty()) items.push_back(NoteItem("access-state", said));
    AddDeciders(items, access);
    const bool open = state == urnet::SidecarBridgeAccessNone || state == urnet::SidecarBridgeAccessRefused;
    // the form stays while what it asked is on its way
    if (access.can_ask || (working && open)) AddAsk(items, access, working);
    if (access.can_cancel || (working && state == urnet::SidecarBridgeAccessWaiting)) {
      items.push_back({.key = "access-cancel",
                       .part = kit::Actions{{{.label = Loc("bridge_access_cancel"),
                                              .run = [this] { Act([](const Controller& c) { c.cancelAccess(); }); },
                                              .busy = working}}}});
    }
    hstring failed;
    if (access.step_id == urnet::SidecarBridgeAccessChanged) failed = Loc("bridge_access_changed");
    if (access.step_id == urnet::SidecarBridgeAccessTooMany) failed = Loc("bridge_access_too_many");
    if (access.step_id == urnet::SidecarBridgeStepFailed) failed = Loc("bridge_access_failed");
    AddSaid(items, "access-failed", failed, kit::Tone::Caution);
  }

  static void AddDeciders(std::vector<kit::Item>& items, const Access& access) {
    kit::Group group;
    for (const auto& decider : ValuesOf(access.deciders)) {
      hstring why;
      if (decider.for_id == urnet::SidecarBridgeAccessForOwner) why = Loc("bridge_access_owner");
      if (decider.for_id == urnet::SidecarBridgeAccessForSponsor) why = Loc("bridge_access_sponsor");
      group.rows.push_back({.key = "decider-" + decider.member_id,
                            .title = PersonName(decider.name),
                            .whole = true,
                            .supporting = FactsLine({decider.you ? Loc("team_people_you") : hstring{}, why})});
    }
    const int64_t more = access.decider_count - static_cast<int64_t>(group.rows.size());
    for (const std::string& role : ValuesOf(access.role_ids)) {
      group.rows.push_back(
          {.key = "role-" + role, .title = Say("bridge_access_role", InSentence(TeamRole(role))), .whole = true});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "deciders-title", .part = kit::SectionTitle{Loc("bridge_access_deciders")}});
    items.push_back({.key = "deciders", .part = std::move(group)});
    if (0 < more) items.push_back(NoteItem("deciders-more", Say("bridge_access_more", more)));
    if (1 < access.count) items.push_back(NoteItem("deciders-count", SayCount("bridge_access_count", access.count, access.count)));
    if (access.admin_too) items.push_back(NoteItem("deciders-admin", Loc("bridge_access_admin_too")));
  }

  // For how long, why, and the button.
  void AddAsk(std::vector<kit::Item>& items, const Access& access, bool working) {
    items.push_back({.key = "access-for-title", .part = kit::SectionTitle{Loc("bridge_access_for")}});
    const auto& choices = ValuesOf(access.hour_choices);
    if (choices.empty()) {
      items.push_back(NoteItem("access-for", bot::DurationText(access.for_millis / 1000)));
    } else {
      kit::Choice choice{.name = Loc("bridge_access_for"),
                         .chosenKey = std::to_string(access.hours),
                         .chosen = [this](const std::string& key) {
                           Act([hours = WholeNumber(key)](const Controller& c) { c.setAccessHours(hours); });
                         }};
      for (const int64_t hours : choices) {
        choice.options.push_back({std::to_string(hours), AccessHoursText(hours), {}});
      }
      items.push_back({.key = "access-for", .part = std::move(choice)});
    }
    items.push_back({.key = "access-reason",
                     .part = kit::Field{.label = Loc("bridge_access_reason"),
                                        .text = winrt::to_hstring(reason_),
                                        .fill = reasonFill_,
                                        .lines = 3,
                                        .enabled = !working,
                                        .edited = [this](std::string typed) { reason_ = std::move(typed); }}});
    items.push_back({.key = "access-ask",
                     .part = kit::Actions{{{.label = Loc("bridge_access_ask"),
                                            .run = [this] {
                                              Act([reason = reason_](const Controller& c) { c.askAccess(reason); });
                                            },
                                            .busy = working}}}});
  }

  // Copy and Open, or for a blocked one that this person may open up, Copy and the rule
  // that does it.
  std::vector<kit::Action> EntryFoot(const Snapshot& snapshot) {
    const Entry& entry = *snapshot.entry;
    const bool isUsing = snapshot.use && snapshot.use->state_id == urnet::SidecarBridgeStepWorking;
    const bool adding = snapshot.rule && snapshot.rule->step_id == urnet::SidecarBridgeStepWorking;
    std::vector<kit::Action> foot;
    if (snapshot.rule && (snapshot.rule->can_add || adding)) {
      foot.push_back({.label = Loc("bridge_rule_add"),
                      .run = [this, id = snapshot.rule->id] { Act([id](const Controller& c) { c.addRule(id); }); },
                      .busy = adding});
    } else if (entry.can_open) {
      foot.push_back({.label = Loc("widget_open"),
                      .run = [this, entry] { UseEntry(entry, urnet::SidecarBridgeUseOpen); },
                      .enabled = !isUsing});
    }
    if (entry.can_copy) {
      foot.push_back({.label = Loc("copy"),
                      .run = [this, entry] { UseEntry(entry, urnet::SidecarBridgeUseCopy); },
                      .enabled = !isUsing});
    }
    return foot;
  }

  void UseEntry(const Entry& entry, const char* act) {
    Act([key = entry.key, version = entry.version, act = std::string(act)](const Controller& c) {
      c.useEntry(key, version, act);
    });
  }

  // ---- which page is open ----

  void ShowPage(const Snapshot* snapshot) {
    snapshotLive_ = snapshot ? snapshot->live : std::nullopt;
    const bool asks = disclosing_ && snapshotLive_ && snapshotLive_->disclosure;
    const bool open = !asks && snapshot && snapshot->endpoints_open;
    const std::string shownDevice = open && snapshot->device ? snapshot->device->key : std::string();
    if (shownDevice != shownDevice_) {
      shownDevice_ = shownDevice;
      // whose each is stands on everyone's alone
      endpoints_.Redraw();
    }
    if (asks) {
      ShowDisclosure(*snapshotLive_);
    } else if (snapshot && snapshot->entry) {
      OpenInner("entry " + snapshot->entry->key, EntryName(*snapshot->entry),
                [this] { Act([](const Controller& c) { c.closeEntry(); }); });
      ShowEntry(*snapshot);
      inner().SetFoot(EntryFoot(*snapshot));
    } else if (open) {
      ShowEndpoints(*snapshot);
      OpenInner("endpoints " + shownDevice_,
                snapshot->device ? DeviceName(*snapshot->device) : Loc("bridge_endpoints"),
                [this] { Act([](const Controller& c) { c.closeEndpoints(); }); }, endpoints_.root());
    } else {
      CloseInner();
    }
    if (!asks) disclosure_ = nullptr;
    if (!snapshot || !snapshot->entry) label_.Close();
    devices_.Mark(!open ? std::string() : shownDevice_.empty() ? std::string(kEveryone) : shownDevice_);
  }

  void ShowDisclosure(const Live& live) {
    if (!disclosure_) {
      disclosure_ =
          settings::AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    OpenInner("disclosure", Loc("bridge_share_list"),
              [this] {
                disclosing_ = false;
                CloseInner();
                disclosure_ = nullptr;
              },
              disclosure_->root());
    std::vector<kit::Item> items;
    if (live.failed) AddSaid(items, "failed", Loc("bridge_publish_unavailable"), kit::Tone::Caution);
    AddDisclosure(items, *live.disclosure);
    // the version goes with it, so it is of the words the person read
    disclosure_->Show(std::move(items), {.request = DisclosureKey(*live.disclosure)},
                      {{.label = Loc("bot_run_understand"),
                        .run = [this, version = live.disclosure->version] {
                          Act([version](const Controller& c) { c.acknowledgeDisclosure(version); });
                        },
                        .enabled = live.can_acknowledge,
                        .busy = live.working,
                        .agrees = true}});
  }

  // ---- what came of an act ----

  void DrawSheets() {
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    const bool needsTiers = snapshot && snapshot->new_enclave && snapshot->new_enclave->needs_tiers;
    if (needsTiers) {
      use_.Close();
      stop_.Close();
      delete_.Close();
      internet_.Close();
      internetOf_.clear();
      keys_.Close();
      change_.Close();
      sessionsOf_ = {};
    }
    ShowSessions();
    // who can read what runs there comes once before the first machine
    const bool explains = tiers_.Show(
        root(), context(), needsTiers, [this] { Act([](const Controller& c) { c.cancelEnclave(); }); },
        [this] { DrawSheets(); });
    if (explains) return;
    ShowUse(snapshot && snapshot->use ? &*snapshot->use : nullptr);
    const urnet::SidecarBridgeEnclave* enclave = snapshot && snapshot->enclave ? &*snapshot->enclave : nullptr;
    ShowStop(enclave);
    ShowDelete(enclave);
    ShowInternet(enclave);
    ShowKeys(enclave);
    ShowChange(snapshot);
  }

  // Goes to what a harness's row opens; the sessions of one that has more stand in a sheet.
  // A copy: the sheet that has the row goes first.
  void Follow(urnet::SidecarBridgeHarness harness) {
    if (!shown_ || !shown_->device) return;
    if (harness.open_id == urnet::SidecarBridgeOpenSessions) {
      sessionsOf_ = {shown_->device->key, harness.key};
      ShowSessions();
      return;
    }
    sessionsOf_ = {};
    sessions_.Close();
    OpenHarness(context(), openAgent_, harness, &*shown_->device);
  }

  // The sessions as they are now; the sheet goes with the last but one of them, and with
  // the page of their device.
  void ShowSessions() {
    const urnet::SidecarBridgeHarness* open = nullptr;
    if (shown_ && shown_->device && shown_->harnesses && shown_->device->key == sessionsOf_.first) {
      for (const urnet::SidecarBridgeHarness& harness : *shown_->harnesses) {
        if (harness.key == sessionsOf_.second && 1 < ValuesOf(harness.sessions).size()) open = &harness;
      }
    }
    if (!open) {
      sessionsOf_ = {};
      sessions_.Close();
      return;
    }
    sessions_.Show(root(), context(),
                   {.title = NameText(open->name),
                    .items = HarnessSessionItems(*open, [this](const urnet::SidecarBridgeHarness& s) { Follow(s); })},
                   [this] { sessionsOf_ = {}; });
  }

  // What isn't pushed is lost with it, so it is asked first.
  void ShowStop(const urnet::SidecarBridgeEnclave* enclave) {
    if (!enclave || enclave->stop_step_id != urnet::SidecarBridgeStepConfirm) {
      stop_.Close();
      return;
    }
    const std::string id = enclave->id;
    SheetParts parts = ActParts(Loc("bridge_enclave_stop_title"),
                                {.label = Loc("bridge_enclave_stop"),
                                 .run = [this, id] { Act([id](const Controller& c) { c.confirmStopEnclave(id); }); },
                                 .danger = true});
    parts.items.push_back(WordsItem("stop", Loc("bridge_enclave_stop_body")));
    stop_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.cancelStopEnclave(id); }); });
  }

  // The yes files the request that the person approves; until they did, nothing is deleted.
  void ShowDelete(const urnet::SidecarBridgeEnclave* enclave) {
    if (!enclave || enclave->delete_step_id != urnet::SidecarBridgeStepConfirm) {
      delete_.Close();
      return;
    }
    const std::string id = enclave->id;
    SheetParts parts = ActParts(Loc("bridge_enclave_delete_title"),
                                {.label = Loc("bridge_enclave_delete"),
                                 .run = [this, id] { Act([id](const Controller& c) { c.confirmDeleteEnclave(id); }); },
                                 .danger = true});
    parts.items.push_back(WordsItem("delete", EnclaveDeletionText(*enclave)));
    delete_.Show(root(), context(), std::move(parts),
                 [this, id] { Act([id](const Controller& c) { c.cancelDeleteEnclave(id); }); });
  }

  // The ways that it can reach the internet, and then the question about the one that was
  // pressed. The yes files the request that the person approves.
  void ShowInternet(const urnet::SidecarBridgeEnclave* enclave) {
    const urnet::SidecarBridgeInternet* internet = enclave && enclave->internet ? &*enclave->internet : nullptr;
    if (internet && internet->step_id == urnet::SidecarBridgeStepConfirm) {
      internetOf_.clear();
      const std::string id = enclave->id;
      SheetParts parts =
          ActParts(Loc("approval_act_egress_change"),
                   {.label = Loc("change"),
                    .run = [this, id] { Act([id](const Controller& c) { c.confirmEnclaveInternet(id); }); }});
      for (kit::Item& item : InternetQuestionItems(*internet)) parts.items.push_back(std::move(item));
      internet_.Show(root(), context(), std::move(parts),
                     [this, id] { Act([id](const Controller& c) { c.cancelEnclaveInternet(id); }); });
      return;
    }
    if (!internet || !internet->can_change || internetOf_ != enclave->id) {
      internetOf_.clear();
      internet_.Close();
      return;
    }
    internet_.Show(root(), context(),
                   {.title = Loc("approval_field_internet"),
                    .items = InternetWayItems(*internet,
                                              [this, id = enclave->id, version = enclave->version](const std::string& key) {
                                                // a copy: the sheet that has the row goes first
                                                const auto choose = [id, version, key](const Controller& c) {
                                                  c.chooseEnclaveInternet(id, version, key);
                                                };
                                                internetOf_.clear();
                                                internet_.Close();
                                                Act(choose);
                                              })},
                   [this] { internetOf_.clear(); });
  }

  // The question before its agents may use the person's provider keys.
  void ShowKeys(const urnet::SidecarBridgeEnclave* enclave) {
    const urnet::SidecarBridgeProviderKeys* keys = enclave && enclave->provider_keys ? &*enclave->provider_keys : nullptr;
    if (!keys || keys->step_id != urnet::SidecarBridgeStepConfirm) {
      keys_.Close();
      return;
    }
    const std::string id = enclave->id;
    SheetParts parts{.title = Loc("bridge_enclave_keys_title"), .items = KeysQuestionItems(*keys)};
    if (EnclaveKeysWarningOf(keys->warning_id).canAgree) {
      parts.action = {.label = Loc("compute_auto_renew_turn_on"),
                      .run = [this, id] { Act([id](const Controller& c) { c.confirmEnclaveProviderKeys(id); }); },
                      .agrees = true};
      parts.asked = id + "\n" + keys->warning_id;
    }
    keys_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.cancelEnclaveProviderKeys(id); }); });
  }

  // Copied or opened once the controller has checked that it is still the one shown.
  void ShowUse(const Use* use) {
    // each controller counts its own, so the next one can have the last one's number
    if (!use) used_ = 0;
    if (!use || use->state_id == urnet::SidecarBridgeStepWorking) {
      use_.Close();
      return;
    }
    const int64_t id = use->id;
    const auto close = [this, id] { Act([id](const Controller& c) { c.closeUse(id); }); };
    if (use->state_id == urnet::SidecarBridgeStepDone) {
      use_.Close();
      if (std::exchange(used_, id) == id) return;
      if (use->act_id == urnet::SidecarBridgeUseCopy) {
        // a signed link lets in whoever has it
        Copy(winrt::to_hstring(use->text), true);
      } else {
        OpenOnNetwork(use->text);
      }
      close();
      return;
    }
    SheetParts parts = ActParts(Loc("bridge_endpoints"), {});
    AddSaid(parts.items, "failed",
            use->state_id == urnet::SidecarBridgeStepChanged ? RefusalText(urnet::SidecarTeamErrorChanged, {})
                                                             : Loc("something_went_wrong"),
            kit::Tone::Danger);
    use_.Show(root(), context(), std::move(parts), close);
  }

  // Asks before a change that tells other devices more, and says one that did not take.
  // Hiding and labelling are made at once, and show in the list.
  void ShowChange(const Snapshot* snapshot) {
    const Change* change = snapshot && snapshot->change ? &*snapshot->change : nullptr;
    const bool works = change && change->state_id == urnet::SidecarBridgeStepWorking;
    if (!change || (works && (change->hide || change->act_id == urnet::SidecarBridgeActLabel))) {
      change_.Close();
      return;
    }
    const int64_t id = change->id;
    const auto close = [this, id] { Act([id](const Controller& c) { c.closeChange(id); }); };
    if (change->state_id == urnet::SidecarBridgeStepDone) {
      change_.Close();
      close();
      return;
    }
    const bool changed = change->state_id == urnet::SidecarBridgeStepChanged;
    const bool told = changed || change->state_id == urnet::SidecarBridgeStepFailed;
    const hstring verb = change->act_id == urnet::SidecarBridgeActConfirmDevice ? Loc("bridge_confirm")
                                                                                : Loc("burner_category_show");
    hstring what = Loc("bridge_all_endpoints");
    if (snapshot->local) {
      for (const Port& port : ValuesOf(snapshot->local->ports)) {
        if (port.key == change->port_key) what = PortName(port);
      }
    }
    kit::Action act;
    if (!told) {
      act = {.label = verb,
             .run = [this, id] { Act([id](const Controller& c) { c.confirmChange(id); }); },
             .busy = works};
    }
    SheetParts parts = ActParts(FactsLine({verb, what}), std::move(act));
    if (told) {
      AddSaid(parts.items, "failed",
              RefusalText(changed ? urnet::SidecarTeamErrorChanged : urnet::SidecarTeamErrorUnknown, {}),
              kit::Tone::Danger);
    } else {
      parts.items.push_back(WordsItem("scope", Loc("bridge_visibility_scope")));
    }
    change_.Show(root(), context(), std::move(parts), close);
  }

  void TellStart() {
    Act([devices = devicesAtStart_, endpoints = endpointsAtStart_](const Controller& c) {
      c.setAtStart(devices, endpoints);
    });
  }

  const std::shared_ptr<const OpenAgent> openAgent_;
  // the last, without its rows
  std::optional<Snapshot> shown_;
  // before the lists, which ask as they are made
  bool devicesAtStart_ = true;
  bool endpointsAtStart_ = true;
  // whose endpoints are open, "" for everyone's
  std::string shownDevice_;
  RowList<Device> devices_;
  FootedBody body_{devices_.root()};
  const std::shared_ptr<kit::Column> new_ = kit::Column::MakeHead();
  ControllerHolder<DirectLinks, DirectLinksSnapshot>* linksHolder_ = nullptr;
  std::optional<DirectLinksSnapshot> links_;
  // how often the form of a new enclave was asked for, and the row made last
  int64_t formOpened_ = 0;
  std::string madeShown_;
  RowList<Entry> endpoints_;
  // whether the page follows the network, as it was last told
  std::optional<Live> snapshotLive_;
  // the person asked for its text
  bool disclosing_ = false;
  std::shared_ptr<settings::AskedPage> disclosure_;
  LabelEdit edit_;
  // what the person types to those who decide, and the endpoint it is for
  std::string reason_;
  std::string reasonFor_;
  int64_t reasonFill_ = 0;
  // the last that was copied or opened
  int64_t used_ = 0;
  // the device and its harness whose sessions are open in the sheet
  std::pair<std::string, std::string> sessionsOf_;
  // last, so they close while what they draw still stands
  SheetSlot label_;
  SheetSlot use_;
  SheetSlot change_;
  SheetSlot stop_;
  SheetSlot delete_;
  SheetSlot internet_;
  SheetSlot keys_;
  std::string internetOf_;  // the enclave whose ways to the internet are open
  SheetSlot sessions_;
  bot::TiersOverAct tiers_;
};

// ---- to look at with no account ------------------------------------------------

Device SampleDevice(const char* id, const char* name, const char* address, const char* whose, int64_t ports,
                    const char* status = urnet::SidecarBridgeStatusOk) {
  Device device;
  device.key = id;
  device.name = name;
  device.whose_id = whose;
  device.address = address;
  device.port_count = ports;
  device.status_id = status;
  device.updated_millis =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() -
      4 * 60 * 1000;
  return device;
}

Snapshot Sample(const char* live = urnet::SidecarBridgeLiveOn) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.network_name = "northwind";
  snapshot.block = "100.64.12.0/24";
  snapshot.endpoint_count = 14;
  snapshot.devices_size_id = snapshot.endpoints_size_id = urnet::SidecarSizeSmall;
  snapshot.live = Live{};
  snapshot.live->state_id = live;
  snapshot.live->disclosure = SampleDisclosure();
  snapshot.live->can_acknowledge = true;
  SampleRows(snapshot.devices, snapshot.device_rows,
             urnet::SidecarBridgeDeviceRowList{
                 SampleDevice("1", "", "100.64.12.4", kThisDevice, 3),
                 SampleDevice("2", "build-01", "100.64.12.9", "own", 9),
                 SampleDevice("3", "a-colleague-with-a-long-machine-name", "100.64.12.31", "member", 2),
                 SampleDevice("4", "nas", "100.64.12.12", "own", 0, urnet::SidecarBridgeStatusOffline)});
  return snapshot;
}

Entry SampleEntry(const char* id, const char* section, const char* kind, const char* address,
                  const char* description, const char* badge) {
  Entry entry;
  entry.key = id;
  entry.device_id = "1";
  entry.device_name = "sam-laptop";
  entry.section_id = section;
  entry.kind_id = kind;
  entry.proto_id = "tcp";
  entry.port = 3000;
  entry.address = address;
  entry.description = description;
  entry.badge_id = badge;
  entry.can_copy = true;
  return entry;
}

Snapshot SampleEndpoints(bool everyone) {
  Snapshot snapshot = Sample();
  snapshot.endpoints_open = true;
  urnet::SidecarBridgeEntryRowList entries = {
      SampleEntry("1", urnet::SidecarBridgeSectionPublic, "tls", "https://demo.northwind.example", "Preview",
                  "reachable"),
      SampleEntry("2", urnet::SidecarBridgeSectionServices, "", "sam-laptop:3000", "Vite", "reachable"),
      SampleEntry("3", urnet::SidecarBridgeSectionServices, "", "sam-laptop:5432", "PostgreSQL", "blocked"),
      SampleEntry("4", urnet::SidecarBridgeSectionForwards, "forward", "sam-laptop:8080",
                  "Forward to the staging proxy", "listed")};
  entries[0].audience_id = urnet::SidecarBridgeAudienceMembers;
  entries[0].can_open = entries[0].can_sign_in = true;
  entries[0].name = "demo.northwind.example";
  entries[2].rule = "deny member -> tag:db:5432";
  if (everyone) {
    snapshot.filters.emplace();
    for (const char* id : {urnet::SidecarBridgeFilterBlocked, urnet::SidecarBridgeSectionPublic,
                           urnet::SidecarBridgeSectionServices, urnet::SidecarBridgeSectionForwards}) {
      urnet::SidecarBridgeFilter filter;
      filter.id = id;
      filter.count = 3;
      snapshot.filters->push_back(filter);
    }
  } else {
    snapshot.device = snapshot.device_rows->at(0);
    snapshot.local = Local{};
    snapshot.local->device_id = "1";
    snapshot.local->unconfirmed = true;
    Port open;
    open.key = "tcp 3000";
    open.proto_id = "tcp";
    open.port = 3000;
    open.label = "Vite";
    Port hidden = open;
    hidden.key = "tcp 9229";
    hidden.port = 9229;
    hidden.hidden = true;
    hidden.label.clear();
    hidden.description = "Node inspector";
    snapshot.local->ports = urnet::SidecarBridgeLocalPortList{open, hidden};
  }
  SampleRows(snapshot.endpoints, snapshot.endpoint_rows, std::move(entries));
  return snapshot;
}

Snapshot SampleOpen(size_t index) {
  Snapshot snapshot = SampleEndpoints(false);
  snapshot.entry = snapshot.endpoint_rows->at(index);
  return snapshot;
}

}  // namespace

hstring BridgeAudience(const std::string& id) {
  if (id == urnet::SidecarBridgeAudienceMembers) return Loc("bridge_visitor_members");
  if (id == urnet::SidecarBridgeAudienceDevices) return Loc("bridge_visitor_device");
  if (id == urnet::SidecarBridgeAudienceAccounts) return Loc("bridge_visitor_accounts");
  if (id == urnet::SidecarBridgeAudienceInvited) return Loc("bridge_visitor_invited");
  if (id == urnet::SidecarBridgeAudienceLink) return Loc("bridge_visitor_link");
  if (id == urnet::SidecarBridgeAudiencePublic) return Loc("bridge_visitor_public");
  return {};
}

void AddBridge(Areas& areas) {
  areas.AddScreen(kBridge, [openAgent = std::shared_ptr<const OpenAgent>(areas.openAgent())](
                               const ScreenContext& context) { return std::make_shared<BridgeScreen>(context, openAgent); });
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<BridgeScreen>(std::move(sample)),
                            .at = {{kBridge, ""}}});
  };
  add("bridge", Sample(urnet::SidecarBridgeLiveReview));
  add("bridge-admin", Sample(urnet::SidecarBridgeLiveNetwork));
  const auto addLinks = [&areas](const char* name, bool on, bool fixed, const char* error) {
    DirectLinksSnapshot links;
    links.read = SampleRead("content");
    links.on = on;
    links.can_change = !fixed;
    links.is_fixed = fixed;
    links.error_id = error;
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [links](const ScreenContext& context) {
                              auto screen = std::make_shared<BridgeScreen>(context);
                              screen->ShowSample(Sample());
                              screen->ShowDirectLinks(links);
                              return screen;
                            },
                            .at = {{kBridge, ""}}});
  };
  addLinks("bridge-direct", true, false, "");
  addLinks("bridge-direct-fixed", false, true, "");
  addLinks("bridge-direct-failed", false, false, urnet::SidecarDirectLinksErrorOffline);
  add("bridge-device", SampleEndpoints(false));
  add("bridge-everyone", SampleEndpoints(true));
  add("bridge-entry", SampleOpen(1));
  add("bridge-entry-public", SampleOpen(0));
  Snapshot blocked = SampleOpen(2);
  blocked.rule = Rule{};
  blocked.rule->read = SampleRead("content");
  blocked.rule->id = "1";
  blocked.rule->rule = "allow group:dev -> tag:db:5432";
  blocked.rule->own_count = 2;
  blocked.rule->member_count = 11;
  blocked.rule->can_add = true;
  Snapshot asks = blocked;
  asks.rule->can_add = false;
  asks.entry->can_ask_access = true;
  asks.access = Access{};
  asks.access->read = SampleRead("content");
  asks.access->state_id = urnet::SidecarBridgeAccessNone;
  urnet::SidecarBridgeAccessDecider decider;
  decider.member_id = "m1";
  decider.name = "dana@northwind.example";
  decider.for_id = urnet::SidecarBridgeAccessForOwner;
  asks.access->deciders = urnet::SidecarBridgeAccessDeciderList{decider};
  asks.access->decider_count = 3;
  asks.access->role_ids = urnet::StringList{urnet::SidecarTeamRoleAdmin};
  asks.access->count = 2;
  asks.access->admin_too = true;
  asks.access->hour_choices = urnet::Int64List{1, 24, 168, 720};
  asks.access->hours = 24;
  asks.access->can_ask = true;
  add("bridge-ask", asks);
  asks.access->can_ask = false;
  asks.access->can_cancel = true;
  asks.access->state_id = urnet::SidecarBridgeAccessWaiting;
  asks.access->asked_millis = 1'797'000'000'000;
  add("bridge-ask-waiting", asks);
  asks.access->can_cancel = false;
  asks.access->state_id = urnet::SidecarBridgeAccessRefused;
  add("bridge-ask-refused", asks);
  asks.access->read = SampleRead("failed", "none", true);
  add("bridge-ask-failed", std::move(asks));
  add("bridge-blocked", std::move(blocked));
  Snapshot shows = SampleEndpoints(false);
  shows.change = Change{};
  shows.change->id = 1;
  shows.change->act_id = urnet::SidecarBridgeActHidePort;
  shows.change->port_key = "tcp 9229";
  shows.change->state_id = urnet::SidecarBridgeStepConfirm;
  add("bridge-show", std::move(shows));
  Snapshot machines = Sample();
  SampleEnclaves(machines);
  add("bridge-new-enclave", std::move(machines));
  Snapshot enclave = SampleEndpoints(false);
  SampleEnclaves(enclave);
  add("bridge-enclave", enclave);
  Snapshot keys = enclave;
  keys.enclave->provider_keys->step_id = urnet::SidecarBridgeStepConfirm;
  keys.enclave->provider_keys->warning_id = urnet::SidecarBridgeProviderKeysCathedral;
  add("bridge-enclave-keys-ask", keys);
  keys.enclave->provider_keys->step_id = urnet::SidecarBridgeStepFailed;
  keys.enclave->provider_keys->error_id = urnet::SidecarComputeErrorOffline;
  add("bridge-enclave-keys-failed", std::move(keys));
  Snapshot online = enclave;
  online.enclave->internet->step_id = urnet::SidecarBridgeStepConfirm;
  online.enclave->internet->asked_id = urnet::SidecarBridgeInternetDirect;
  online.enclave->internet->warning_id = urnet::SidecarBridgeInternetProviderSees;
  add("bridge-enclave-internet-ask", online);
  online.enclave->internet->step_id.clear();
  online.enclave->internet->chosen_id = urnet::SidecarBridgeInternetDirect;
  online.enclave->internet->reason_id = urnet::SidecarBridgeInternetChanging;
  add("bridge-enclave-internet-changing", online);
  online.enclave->internet->state_id = urnet::SidecarBridgeInternetUnasked;
  online.enclave->internet->mode_id.clear();
  online.enclave->internet->reason_id.clear();
  add("bridge-enclave-internet-unasked", std::move(online));
  enclave.enclave->stop_step_id = urnet::SidecarBridgeStepConfirm;
  add("bridge-enclave-stop", enclave);
  enclave.enclave->stop_step_id.clear();
  enclave.enclave->delete_step_id = urnet::SidecarBridgeStepConfirm;
  add("bridge-enclave-delete", enclave);
  Snapshot held = enclave;
  held.enclave->state_id = urnet::SidecarBridgeEnclaveStopped;
  held.enclave->stop_cause = urnet::SidecarBridgeStopHold;
  held.enclave->can_stop = false;
  held.enclave->delete_step_id.clear();
  add("bridge-enclave-hold", std::move(held));
  // one that failed: a name and its settings are left of it
  enclave.enclave->state_id = urnet::SidecarBridgeEnclaveFailed;
  enclave.enclave->can_stop = enclave.enclave->delete_loses_work = false;
  enclave.enclave->delete_step_id = urnet::SidecarBridgeStepFailed;
  add("bridge-enclave-failed", std::move(enclave));
}

}  // namespace urnw::sidecar::account
