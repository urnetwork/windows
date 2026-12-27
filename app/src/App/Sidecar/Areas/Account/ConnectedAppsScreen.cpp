// Connected apps (A5): the sites the person signed in to with URnetwork, those that
// may charge their data balance first. A site's page has what it may charge and what it
// used, and takes the payment or the sign-in back.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <format>

#include <winrt/Windows.Globalization.DateTimeFormatting.h>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarConnectedAppsViewController;
using Snapshot = urnet::SidecarConnectedAppsSnapshot;
using Site = urnet::SidecarConnectedAppRow;
using kit::hstring;
using pages::Loc;

// "December 2026". The sdk's month is no instant, so its middle stands for it: that is
// in the same month in every time zone.
std::wstring MonthWords(int64_t year, int64_t month) {
  const std::chrono::year_month_day middle{std::chrono::year(static_cast<int>(year)),
                                           std::chrono::month(static_cast<unsigned>(month)), std::chrono::day(15)};
  try {
    const winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(L"month year");
    return std::wstring{kit::OwnDigits(winrt::to_string(
        formatter.Format(winrt::clock::from_sys(std::chrono::sys_days{middle} + std::chrono::hours(12)))))};
  } catch (...) {
    // no formatter for the reader's languages: ISO 8601
    return std::format(L"{:04}-{:02}", static_cast<int>(middle.year()), static_cast<unsigned>(middle.month()));
  }
}

hstring SignedIn(const Site& site) {
  return site.signed_in_millis == 0 ? hstring{} : Say("sessions_signed_in", InSentence(AgoText(site.signed_in_millis)));
}

hstring Usage(const Site& site) {
  if (!site.has_usage) return {};
  return Say("connected_apps_month_usage", SizeInSentence(site.byte_count),
             InSentence(hstring{MonthWords(site.usage_year, site.usage_month)}));
}

// What it may charge and what it used, "" for a site that does neither.
hstring Payment(const Site& site) {
  if (site.refreshing) return Loc("connected_apps_charge_refreshing");
  const hstring used = Usage(site);
  if (!site.paying) return used;
  const hstring charges = Loc("connected_apps_charge_choice");
  return used.empty() ? charges : charges + L"\n" + used;
}

class ConnectedAppsScreen final : public ListScreen<Controller, Snapshot, Site> {
 public:
  explicit ConnectedAppsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("account_connected_apps"), Loc("connected_apps_failed"),
                   {.row = [this](const Site& site) { return RowOf(site); },
                    .group = [](const Site& site) { return site.section_id; },
                    .title =
                        [](const Site& site) {
                          return site.section_id == urnet::SidecarConnectedAppsPaying ? Loc("connected_apps_paying")
                                                                                      : Loc("connected_apps_sign_in_only");
                        }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtStart(at); }); }}) {
    // the sites are the sign-in's own, so `ur` has no part in the page
    OpenWithoutSidecar([](const urnet::Api& api) { return urnet::newSidecarConnectedAppsViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    ShowSites(snapshot);
    if (snapshot && snapshot->site) {
      ShowSite(*snapshot->site, snapshot->change.has_value());
    } else {
      CloseInner();
      // a site that was forgotten, here or on another device, takes its page with it
      if (snapshot && !snapshot->site_key.empty() && snapshot->read &&
          snapshot->read->state != urnet::SidecarReadLoading) {
        Act([](const Controller& c) { c.closeSite(); });
      }
    }
    ShowChange(snapshot && snapshot->change ? &*snapshot->change : nullptr);
  }

 private:
  void ShowSites(const Snapshot* snapshot) {
    std::vector<kit::Item> head;
    // what uses the account without a sign-in at a site
    head.push_back({.key = "applications",
                    .part = kit::Group{{{.key = "applications",
                                         .title = Loc("applications_title"),
                                         .whole = true,
                                         .supporting = Loc("applications_line"),
                                         .end = kit::End::Go(),
                                         .press = [this] { context().open({kApplications}); }}}}});
    if (snapshot && snapshot->size_id != urnet::SidecarSizeSmall) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("connected_apps_search"),
                                          .query = winrt::to_hstring(snapshot->query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                          }}});
    }
    ReadWords words{.empty = std::wstring(Loc("connected_apps_empty")),
                    .failed = std::wstring(Loc("connected_apps_failed"))};
    if (snapshot && snapshot->read) {
      const std::string& why = snapshot->read->error_id;
      if (why == urnet::SidecarConnectedAppsWrongNetwork) words.unavailable = Loc("connected_apps_wrong_network");
      if (why == urnet::SidecarConnectedAppsSignedOut) words.unavailable = Loc("team_standing");
    }
    head.push_back(ReadItem(snapshot, words));
    if (snapshot && HasContent(*snapshot) && !snapshot->query.empty() &&
        (!snapshot->list || snapshot->list->count == 0)) {
      head.push_back({.key = "none", .part = kit::Note{Say("search_none_found", InSentence(snapshot->query))}});
    }
    ShowList(snapshot, std::move(head));
  }

  kit::Row RowOf(const Site& site) {
    // whole: the end of a long address says whose it is
    kit::Row row{.key = site.key,
                 .title = NameText(site.address),
                 .whole = true,
                 .supporting = FactsLine({SignedIn(site), NameText(site.device_name)}),
                 .end = kit::End::Go(),
                 .press = [this, key = site.key] { Act([key](const Controller& c) { c.openSite(key); }); }};
    if (site.paying && site.has_usage) {
      // the charge, in short; its page and a screen reader say of what and of which month
      row.end.text = SizeText(site.byte_count);
      row.end.spoken = Usage(site);
    }
    return row;
  }

  void ShowSite(const Site& site, bool asked) {
    OpenInner(site.key, NameText(site.address), [this] { Act([](const Controller& c) { c.closeSite(); }); });
    const hstring signedIn = SignedIn(site);
    std::vector<kit::Row> facts;
    facts.push_back({.key = "signed-in",
                     .title = signedIn.empty() ? Loc("connected_apps_sign_in_only") : signedIn,
                     .supporting = NameText(site.device_name)});
    if (const hstring payment = Payment(site); !payment.empty()) {
      facts.push_back({.key = "payment", .title = Loc("connected_apps_paying"), .supporting = payment});
    }
    std::vector<kit::Item> items;
    items.push_back({.key = "site", .part = kit::Group{std::move(facts)}});

    std::vector<kit::Row> acts;
    if (site.can_revoke) {
      acts.push_back(ActRow(urnet::SidecarConnectedAppsRevoke, Loc("connected_apps_revoke"),
                            Loc("connected_apps_revoke_effect"), !asked));
    }
    if (site.can_forget) {
      acts.push_back(ActRow(urnet::SidecarConnectedAppsForget, Loc("connected_apps_forget"),
                            Loc("connected_apps_forget_effect"), !asked));
    }
    if (!acts.empty()) items.push_back({.key = "change", .part = kit::Group{std::move(acts)}});
    ShowInner(std::move(items));
  }

  kit::Row ActRow(const char* act, const hstring& label, const hstring& effect, bool enabled) {
    return {.key = act,
            .title = label,
            .supporting = effect,
            .enabled = enabled,
            .press = [this, act = std::string(act)] { Act([act](const Controller& c) { c.openChange(act); }); }};
  }

  // Taking something back is asked first, sent once, and stays open until it is known
  // whether it was done.
  void ShowChange(const urnet::SidecarConnectedAppsChange* change) {
    if (!change || change->state_id == urnet::SidecarConnectedAppsDone) {
      if (change) Close(change->id);
      question_.Close();
      return;
    }
    const bool revoke = change->act_id == urnet::SidecarConnectedAppsRevoke;
    hstring words = revoke ? Loc("connected_apps_revoke_effect") : Loc("connected_apps_forget_effect");
    kit::Action act{.label = revoke ? Loc("connected_apps_revoke") : Loc("connected_apps_forget"),
                    .run = [this, id = change->id] { Act([id](const Controller& c) { c.confirmChange(id); }); },
                    .danger = true,
                    .busy = change->state_id == urnet::SidecarConnectedAppsWorking};
    if (change->state_id == urnet::SidecarConnectedAppsUnconfirmed) {
      // the list is read again, and nothing is sent again
      words = Loc("connected_apps_unconfirmed");
      act = {};
    }
    question_.Show(root(), context(), NameText(change->address), {{.key = "words", .part = kit::Words{words}}},
                   std::move(act), [this, id = change->id] { Close(id); });
  }
  void Close(int64_t id) {
    Act([id](const Controller& c) { c.closeChange(id); });
  }

  SheetSlot question_;
};

// ---- to look at with no account ------------------------------------------------

Site SampleSite(int64_t number, const std::string& address, const std::string& device, int64_t byteCount) {
  Site site;
  site.key = "https://" + address;
  site.version = number;
  site.address = address;
  site.device_name = device;
  site.signed_in_millis = 1'766'000'000'000 - number * 86'400'000;
  site.can_forget = true;
  site.paying = site.has_usage = site.can_revoke = 0 < byteCount;
  site.section_id = site.paying ? urnet::SidecarConnectedAppsPaying : urnet::SidecarConnectedAppsSignIns;
  site.byte_count = byteCount;
  site.usage_year = 2025;
  site.usage_month = 12;
  return site;
}

Snapshot SampleOf(urnet::SidecarConnectedAppRowList sites) {
  Snapshot snapshot;
  snapshot.read = SampleRead(sites.empty() ? "empty" : "content");
  snapshot.size_id = sites.size() < 13 ? urnet::SidecarSizeSmall : urnet::SidecarSizeMedium;
  snapshot.site_count = static_cast<int64_t>(sites.size());
  for (const Site& site : sites) snapshot.paying_count += site.paying ? 1 : 0;
  SampleRows(snapshot.list, snapshot.rows, std::move(sites));
  return snapshot;
}

Snapshot Sample() {
  return SampleOf({SampleSite(1, "video.example.com", "Pixel 9", 12'400'000'000),
                   SampleSite(2, "files.example.org:8443", "Work laptop", 310'000'000),
                   SampleSite(3, "notes.example.net", "Pixel 9", 0),
                   SampleSite(4, "a-longer-name-that-does-not-fit-on-one-line-of-a-phone.example.com", "", 0)});
}

Snapshot SampleMany() {
  urnet::SidecarConnectedAppRowList sites;
  for (int64_t i = 0; i < 40; ++i) {
    sites.push_back(SampleSite(i + 1, "site" + std::to_string(i + 1) + ".example.com", i % 3 == 0 ? "Work laptop" : "Pixel 9",
                               i < 6 ? (i + 1) * 740'000'000 : 0));
  }
  return SampleOf(std::move(sites));
}

Snapshot SampleOpen(size_t index) {
  Snapshot snapshot = Sample();
  snapshot.site = snapshot.rows->at(index);
  snapshot.site_key = snapshot.site->key;
  return snapshot;
}

Snapshot SampleChange(const char* act, const char* state) {
  Snapshot snapshot = SampleOpen(0);
  urnet::SidecarConnectedAppsChange change;
  change.id = 1;
  change.key = snapshot.site_key;
  change.address = snapshot.site->address;
  change.act_id = act;
  change.state_id = state;
  snapshot.change = std::move(change);
  return snapshot;
}

}  // namespace

void AddConnectedApps(Areas& areas) {
  areas.AddScreen("A5", MakesScreen<ConnectedAppsScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<ConnectedAppsScreen>(std::move(sample)),
                            .at = {{"A5", ""}}});
  };
  add("connected-apps", Sample());
  add("connected-apps-many", SampleMany());
  add("connected-apps-none", SampleOf({}));
  Snapshot none = SampleMany();
  none.query = "bank";
  SampleRows(none.list, none.rows, urnet::SidecarConnectedAppRowList{});
  add("connected-apps-no-match", std::move(none));
  add("connected-app", SampleOpen(0));
  add("connected-app-sign-in", SampleOpen(2));
  Snapshot refreshing = SampleOpen(0);
  refreshing.site->refreshing = true;
  refreshing.site->can_revoke = false;
  add("connected-app-refreshing", std::move(refreshing));
  add("connected-app-revoke", SampleChange(urnet::SidecarConnectedAppsRevoke, urnet::SidecarConnectedAppsConfirm));
  add("connected-app-forget", SampleChange(urnet::SidecarConnectedAppsForget, urnet::SidecarConnectedAppsConfirm));
  add("connected-app-unconfirmed",
      SampleChange(urnet::SidecarConnectedAppsForget, urnet::SidecarConnectedAppsUnconfirmed));
  Snapshot other;
  other.read = SampleRead("unavailable");
  other.read->error_id = urnet::SidecarConnectedAppsWrongNetwork;
  add("connected-apps-wrong-network", std::move(other));
  Snapshot failed;
  failed.read = SampleRead("failed", "none", true);
  add("connected-apps-failed", std::move(failed));
}

}  // namespace urnw::sidecar::account
