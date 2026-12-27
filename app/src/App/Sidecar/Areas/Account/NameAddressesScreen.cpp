// The saved logins that use an address which stops (Names.h, N4): each opens its site, where
// the person changes it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarNameAddressesViewController;
using Snapshot = urnet::SidecarNameAddressesSnapshot;
using Use = urnet::SidecarNameAddressUse;
using kit::hstring;
using pages::Loc;

class NameAddressesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit NameAddressesScreen(const ScreenContext& context) : ControllerScreen(context, Loc("name_addresses")) {
    Open([host = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openNameAddressesViewController(api, host);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    if (snapshot && !snapshot->host.empty()) {
      items.push_back({.key = "host", .part = kit::Words{NameText(snapshot->host), kit::WordsUse::Heading}});
    }
    if (snapshot && 0 < snapshot->total) items.push_back(WordsItem("line", Loc("name_addresses_line")));
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("name_addresses_none")),
                                        .failed = std::wstring(Loc("load_failed"))}));
    if (snapshot && HasContent(*snapshot)) AddRows(items, *snapshot);
    Show(std::move(items));
  }

 private:
  void AddRows(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.size_id == "large") {
      items.push_back(NoteItem("count", Say("name_addresses_count", bot::CountIn(now.total))));
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("name_addresses_search"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
      if (!now.query.empty() && now.match_count == 0) {
        items.push_back(NoteItem("none-found", Say("search_none_found", InSentence(now.query))));
      }
    }
    kit::Group group;
    std::string first;
    const auto end = [&] {
      if (!group.rows.empty()) items.push_back({.key = "rows-" + first, .part = std::exchange(group, {})});
    };
    for (const Use& use : ValuesOf(now.rows)) {
      if (use.starts_group && now.size_id != "small") {
        end();
        items.push_back({.key = "site-" + use.key, .part = kit::SectionTitle{NameText(use.site)}});
      }
      if (group.rows.empty()) first = use.key;
      kit::Row row{.key = use.key, .title = NameText(use.address), .whole = true, .supporting = NameText(use.site)};
      if (!use.open_url.empty()) {
        row.end = kit::End::Go();
        row.press = [url = use.open_url] { OpenLink(url); };
      }
      group.rows.push_back(std::move(row));
    }
    end();
    if (now.has_more) {
      items.push_back({.key = "more",
                       .part = kit::Actions{{{.label = Loc("bot_run_show_more"),
                                              .run = [this] { Act([](const Controller& c) { c.loadMore(); }); }}}}});
    }
  }
};

}  // namespace

void AddNameAddresses(Areas& areas) {
  areas.AddScreen(kNameAddresses, MakesScreen<NameAddressesScreen>());

  Snapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.host = "sam-old.example.net";
  sample.total = sample.match_count = 3;
  sample.size_id = "medium";
  sample.rows = urnet::SidecarNameAddressUseList{
      {.key = "1", .address = "shop@sam-old.example.net", .site = "shop.example", .open_url = "https://shop.example", .starts_group = true},
      {.key = "2", .address = "sam@sam-old.example.net", .site = "trains.example", .open_url = "https://trains.example", .starts_group = true},
      {.key = "3", .address = "sam.reed@sam-old.example.net", .site = "trains.example"}};
  areas.AddPreview("name-addresses", {.section = Section::Account, .detail = MakesSample<NameAddressesScreen>(sample)});
}

}  // namespace urnw::sidecar::account
