// Disclosures: what each service could expose, the person's own and, for who may give
// them, the network's. Which there are and in what order is the sdk's.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Settings/Settings.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarDisclosuresViewController;
using Snapshot = urnet::SidecarDisclosuresSnapshot;
using Service = urnet::SidecarDisclosureRow;
using Detail = urnet::SidecarDisclosureDetail;
using kit::hstring;

hstring Notice(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarDisclosuresNoticeChanged) return Loc("disclosures_changed");
  if (id == urnet::SidecarDisclosuresNoticeRefused) return Loc("disclosures_refused");
  return Loc("disclosures_check");
}

// "" for a service that asks for no acknowledgment.
hstring Standing(const std::string& id) {
  if (id == urnet::SidecarDisclosureAsksNothing) return {};
  if (id == urnet::SidecarDisclosureAcknowledged) return Loc("disclosures_acknowledged");
  if (id == urnet::SidecarDisclosureEarlier) return Loc("settings_disclosure_previous");
  if (id == urnet::SidecarDisclosureNeeded) return Loc("settings_disclosure_unacknowledged");
  return Loc("disclosures_standing_unknown");
}

hstring GroupTitle(const Service& service) {
  return service.group_id == urnet::SidecarDisclosureGroupNetwork ? Loc("your_network") : Loc("disclosures_yours");
}

class DisclosuresScreen final : public ListScreen<Controller, Snapshot, Service> {
 public:
  explicit DisclosuresScreen(const ScreenContext& context)
      : ListScreen(context, Loc("disclosures_title"), Loc("disclosures_failed"),
                   {.row = [this](const Service& service) { return RowOf(service); },
                    .group = [](const Service& service) { return service.group_id; },
                    .title = GroupTitle}),
        opening_(context.route.screen == "disclosures" ? context.route.argument : std::string()) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openDisclosuresViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!opening_.empty() && snapshot && HasContent(*snapshot)) {
      Act([id = std::exchange(opening_, {})](const Controller& c) { c.openDisclosure(id); });
    }
    const bool open = snapshot && snapshot->detail && snapshot->detail->text;
    std::vector<kit::Item> head;
    if (!open) AddNotice(head, snapshot);
    // the network's group shows only for a person who may give it
    if (snapshot && snapshot->network_read && snapshot->network_read->state == "failed") {
      head.push_back({.key = "partial", .part = kit::Note{Loc("disclosures_network_failed")}});
    }
    head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("disclosures_empty")),
                                       .failed = std::wstring(Loc("disclosures_failed"))}));
    ShowList(snapshot, std::move(head));
    if (open) {
      ShowDetail(snapshot, *snapshot->detail);
    } else {
      CloseInner();
      text_ = nullptr;
      textKey_.clear();
    }
  }

 private:
  // A service, what it could expose in its one line, and a chip only where the person
  // has something to read. One without a name goes by that line: an id names nothing to a
  // person.
  kit::Row RowOf(const Service& service) {
    const bool needed = service.standing_id == urnet::SidecarDisclosureNeeded;
    const bool named = !service.label_text.empty();
    const hstring updated = service.changed ? Loc("settings_disclosure_changed") : hstring{};
    kit::Row row{.key = service.key,
                 .title = winrt::to_hstring(named ? service.label_text : service.summary),
                 .whole = !named,
                 .supporting = FactsLine({named ? winrt::to_hstring(service.summary) : hstring{},
                                          needed ? updated : hstring{}}),
                 .end = kit::End::Go(),
                 .press = [this, key = service.key] { Act([key](const Controller& c) { c.open(key); }); }};
    if (needed) {
      row.end = kit::End::Chip(Loc("disclosures_to_read"), kit::Tone::Caution);
    } else if (!updated.empty()) {
      row.end = kit::End::Chip(updated);
    }
    return row;
  }

  void AddNotice(std::vector<kit::Item>& items, const Snapshot* snapshot) {
    const hstring notice = snapshot ? Notice(snapshot->notice_id) : hstring{};
    if (notice.empty()) return;
    items.push_back(
        MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                    Act([](const Controller& c) { c.dismissNotice(); });
                                                  }}));
  }

  void ShowDetail(const Snapshot* snapshot, const Detail& detail) {
    const urnet::SidecarDisclosureText& text = *detail.text;
    if (!text_ || textKey_ != detail.key) {
      textKey_ = detail.key;
      text_ = AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    // what the title says isn't said again under it
    urnet::SidecarDisclosureText rest = text;
    const bool named = !text.label_text.empty();
    const std::string title = std::exchange(named ? rest.label_text : rest.summary, {});
    OpenInner(detail.key, winrt::to_hstring(title), [this] { Act([](const Controller& c) { c.closeDetail(); }); },
              text_->root());
    inner().SetTitleWhole(!named);
    std::vector<kit::Item> items;
    AddNotice(items, snapshot);
    kit::Facts standing;
    const auto add = [&standing](const hstring& label, const hstring& value) {
      if (!value.empty()) standing.facts.push_back({label, value});
    };
    add(Loc("disclosures_standing"), Standing(detail.standing_id));
    add(Loc("disclosures_acknowledged_at"), AgoText(detail.acknowledged_at_millis));
    add(Loc("device"), NameText(detail.acknowledged_device_name));
    if (!standing.facts.empty()) items.push_back({.key = "standing", .part = std::move(standing)});
    AddDisclosure(items, rest);
    std::vector<kit::Action> foot = ActsOf(detail);
    Asked asked;
    // one that was agreed to is there to read, and asks nothing
    if (!foot.empty()) asked.request = DisclosureKey(text);
    text_->Show(std::move(items), std::move(asked), std::move(foot));
  }

  std::vector<kit::Action> ActsOf(const Detail& detail) {
    if (!detail.can_acknowledge && !detail.acknowledging) return {};
    const bool network = detail.group_id == urnet::SidecarDisclosureGroupNetwork;
    const hstring label = network ? Loc("network_disclosures_ack") : Loc("bot_run_understand");
    return {{.label = label,
             .run =
                 [this, network, label, version = detail.version] {
                   if (network) {
                     AskNetwork(label, version);
                   } else {
                     Acknowledge(version);
                   }
                 },
             .enabled = detail.can_acknowledge,
             .busy = detail.acknowledging,
             .agrees = true}};
  }

  // The version goes with it, so it is of the words the person read.
  void Acknowledge(int64_t version) {
    Act([version](const Controller& c) { c.acknowledge(version); });
  }
  void AskNetwork(const hstring& label, int64_t version) {
    Ask({.title = Loc("disclosures_network_confirm"),
         .text = Loc("disclosures_network_effect"),
         .action = {.label = label, .run = [this, version] { Acknowledge(version); }}});
  }

  // opened at one of them, from what asks for it to be read
  std::string opening_;
  // the open one's
  std::string textKey_;
  std::shared_ptr<AskedPage> text_;
};

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  urnet::SidecarDisclosureRowList rows;
  const auto add = [&rows](const char* id, const char* group, const char* label, const char* summary,
                           const char* standing, bool changed) {
    Service service;
    service.key = id;
    service.group_id = group;
    service.disclosure_id = id;
    service.label_text = label;
    service.summary = summary;
    service.standing_id = standing;
    service.changed = changed;
    rows.push_back(service);
  };
  const char* person = urnet::SidecarDisclosureGroupPerson;
  add("support", person, "Support", "What you send is read by URnetwork's support.",
      urnet::SidecarDisclosureAcknowledged, false);
  add("search", person, "Web search", "The search provider sees what an agent searches for.",
      urnet::SidecarDisclosureNeeded, true);
  add("models", person, "Models", "A model provider sees the conversation.", urnet::SidecarDisclosureAcknowledged,
      true);
  add("search:page", person, "", "The sites an agent opens see your computer's address.",
      urnet::SidecarDisclosureNeeded, false);
  add("mail", urnet::SidecarDisclosureGroupNetwork, "Mail", "Mail servers on the way see who writes to whom.",
      urnet::SidecarDisclosureNeeded, false);
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

}  // namespace

void AddDisclosures(Areas& areas) {
  areas.AddScreen("disclosures", MakesScreen<DisclosuresScreen>());
  areas.AddPreview("disclosures", {.section = Section::Account, .detail = MakesSample<DisclosuresScreen>(Sample())});
  Snapshot open = Sample();
  open.detail = Detail{};
  open.detail->version = 2;
  open.detail->key = "search";
  open.detail->group_id = urnet::SidecarDisclosureGroupPerson;
  open.detail->standing_id = urnet::SidecarDisclosureNeeded;
  open.detail->can_acknowledge = true;
  open.detail->text = SampleDisclosure();
  areas.AddPreview("disclosure", {.section = Section::Account, .detail = MakesSample<DisclosuresScreen>(open)});
  // without a name: its own sentence stands for it
  open.detail->key = open.detail->text->id = "search:page";
  open.detail->text->label_text.clear();
  areas.AddPreview("disclosure-plain", {.section = Section::Account, .detail = MakesSample<DisclosuresScreen>(open)});
}

}  // namespace urnw::sidecar::settings
