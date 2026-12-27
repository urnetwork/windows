// Applications you allowed, under Connected apps: what may use the account or the network's
// sidecar without asking each time, such as an assistant. A page of one has whose it is and
// what it may do, and ends its access. The application gave itself its name, so where it
// leads stands with it; what the end doesn't reach is said once it is done.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarApplicationsViewController;
using Snapshot = urnet::SidecarApplicationsSnapshot;
using Application = urnet::SidecarApplicationRow;
using End = urnet::SidecarApplicationEnd;
using kit::hstring;
using pages::Loc;

hstring NameOf(const std::string& name) {
  const hstring shown = NameText(name);
  return shown.empty() ? Loc("applications_unnamed") : shown;
}

// Where approving it sent the person.
hstring GoesTo(const Application& application) {
  if (application.address_type_id == urnet::SidecarApplicationAddressLoopback) return Loc("applications_from_computer");
  if (NameText(application.address).empty()) return {};
  return Say(application.address_type_id == urnet::SidecarApplicationAddressApp ? "applications_from_app"
                                                                                 : "applications_from",
             InSentence(application.address));
}

// Who allowed it, "" for the person's own.
hstring AllowedBy(const Application& application) { return application.own ? hstring{} : NameText(application.email); }

// What it may do, in the words of the page where it was allowed. One that this version has
// no words for stands by its name.
hstring MayWords(const std::string& id) {
  if (id == "openid") return Loc("site_consent_scope_openid");
  if (id == "offline_access") return Loc("site_consent_scope_offline_access");
  if (id == "mcp:read") return Loc("site_consent_scope_mcp_read");
  if (id == "mcp:fetch") return Loc("site_consent_scope_mcp_fetch");
  if (id == "mcp:enclave") return Loc("site_consent_scope_mcp_enclave");
  return NameText(id);
}

class ApplicationsScreen final : public ListScreen<Controller, Snapshot, Application> {
 public:
  explicit ApplicationsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("applications_title"), Loc("applications_failed"),
                   {.row = [this](const Application& application) { return RowOf(application); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtStart(at); }); }}) {
    // they are the account's, so `ur` has no part in the page
    OpenWithoutSidecar([](const urnet::Api& api) { return api.openSidecarApplicationsViewController(); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    ShowApplications(snapshot);
    if (snapshot && snapshot->application) {
      ShowApplication(*snapshot->application, snapshot->end.has_value());
    } else {
      CloseInner();
      // one that was ended, here or elsewhere, takes its page with it
      if (snapshot && !snapshot->application_key.empty() && !snapshot->end && snapshot->read &&
          snapshot->read->state != urnet::SidecarReadLoading) {
        Act([](const Controller& c) { c.closeApplication(); });
      }
    }
    ShowEnd(snapshot && snapshot->end ? &*snapshot->end : nullptr);
  }

 private:
  void ShowApplications(const Snapshot* snapshot) {
    std::vector<kit::Item> head;
    if (snapshot && snapshot->size_id != urnet::SidecarSizeSmall) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("applications_search"),
                                          .query = winrt::to_hstring(snapshot->query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                          }}});
    }
    head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("applications_empty")),
                                       .failed = std::wstring(Loc("applications_failed"))}));
    if (snapshot && HasContent(*snapshot) && !snapshot->query.empty() &&
        (!snapshot->list || snapshot->list->count == 0)) {
      head.push_back({.key = "none", .part = kit::Note{Loc("applications_no_matches")}});
    }
    ShowList(snapshot, std::move(head));
  }

  kit::Row RowOf(const Application& application) {
    return {.key = application.key,
            .title = NameOf(application.name),
            .whole = true,
            .supporting = FactsLine({GoesTo(application), AllowedBy(application)}),
            .end = kit::End::Go(),
            .press = [this, key = application.key] { Act([key](const Controller& c) { c.openApplication(key); }); }};
  }

  void ShowApplication(const Application& application, bool asked) {
    OpenInner(application.key, NameOf(application.name),
              [this] { Act([](const Controller& c) { c.closeApplication(); }); });
    kit::Facts facts;
    const auto add = [&facts](const char* label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({Loc(label), value});
    };
    add("name_label", NameOf(application.name));
    add("burner_address_label", GoesTo(application));
    add("applications_allowed_by", AllowedBy(application));
    if (0 < application.allowed_at_millis) add("applications_allowed_when", DayText(application.allowed_at_millis));
    if (0 < application.renewed_at_millis) add("applications_renewed_when", DayText(application.renewed_at_millis));
    std::vector<kit::Item> items;
    items.push_back({.key = "application", .part = std::move(facts)});
    if (!application.verified) items.push_back({.key = "own-name", .part = kit::Note{Loc("applications_own_name")}});

    kit::Group may;
    for (const std::string& id : ValuesOf(application.scope_ids)) {
      may.rows.push_back({.key = id, .title = MayWords(id), .whole = true});
    }
    if (!may.rows.empty()) {
      items.push_back({.key = "may-title", .part = kit::SectionTitle{Loc("applications_may")}});
      items.push_back({.key = "may", .part = std::move(may)});
    }
    items.push_back({.key = "end",
                     .part = kit::Actions{{{.label = Loc("disconnect"),
                                            .run = [this] { Act([](const Controller& c) { c.openEnd(); }); },
                                            .danger = true,
                                            .enabled = !asked}}}});
    ShowInner(std::move(items));
  }

  // Asked first, and whose it is. What the end doesn't reach is said once it is done.
  void ShowEnd(const End* end) {
    const bool done = end && end->state_id == urnet::SidecarApplicationEndDone;
    if (!end || (done && ValuesOf(end->remaining).empty() && !end->mcp_enclave_remains)) {
      // nothing is left to say of it
      if (end) CloseEnd(end->id);
      question_.Close();
      return;
    }
    SheetParts sheet{.title = done ? NameOf(end->name)
                                   : Say("connections_disconnect_title", InSentence(NameOf(end->name)))};
    const auto say = [&sheet](std::string key, const hstring& words) {
      sheet.items.push_back({.key = std::move(key), .part = kit::Words{words}});
    };
    if (done) {
      int64_t number = 0;
      for (const auto& place : ValuesOf(end->remaining)) {
        say("until-" + std::to_string(++number), Say("applications_end_until", InSentence(place.address),
                                                     InSentence(DateTimeText(place.until_millis))));
      }
      if (end->mcp_enclave_remains) say("enclave", Loc("applications_end_enclave"));
    } else if (end->state_id == urnet::SidecarApplicationEndNotAllowed) {
      say("not-allowed", Loc("applications_end_not_allowed"));
    } else {
      const bool again = end->state_id == urnet::SidecarApplicationEndUnconfirmed;
      if (again) AddSaid(sheet.items, "again", Loc("applications_end_unconfirmed"), kit::Tone::Danger);
      if (!end->address.empty()) {
        sheet.items.push_back({.key = "address", .part = kit::Words{NameText(end->address), kit::WordsUse::Code}});
      }
      say("effect", end->own || end->email.empty() ? Loc("applications_end_body")
                                                   : Say("applications_end_body_other", InSentence(end->email)));
      sheet.action = {.label = Loc(again ? "try_again" : "disconnect"),
                      .run = [this, id = end->id] { Act([id](const Controller& c) { c.confirmEnd(id); }); },
                      .danger = true,
                      .busy = end->state_id == urnet::SidecarApplicationEndWorking};
    }
    question_.Show(root(), context(), std::move(sheet), [this, id = end->id] { CloseEnd(id); });
  }
  void CloseEnd(int64_t id) {
    Act([id](const Controller& c) { c.closeEnd(id); });
  }

  SheetSlot question_;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample() {
  Application assistant;
  assistant.key = "1";
  assistant.version = 1;
  assistant.name = "Example Assistant";
  assistant.address = "assistant.example.com";
  assistant.address_type_id = urnet::SidecarApplicationAddressWeb;
  assistant.scope_ids = urnet::StringList{"openid", "offline_access", "mcp:read", "mcp:fetch", "mcp:enclave"};
  assistant.allowed_at_millis = 1'766'000'000'000;
  assistant.renewed_at_millis = 1'766'400'000'000;
  assistant.own = true;
  Application tool = assistant;
  tool.key = "2";
  tool.version = 2;
  tool.name.clear();
  tool.address.clear();
  tool.address_type_id = urnet::SidecarApplicationAddressLoopback;
  tool.own = false;
  tool.email = "alex@northwind.example";
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.size_id = urnet::SidecarSizeSmall;
  snapshot.count = 2;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarApplicationRowList{assistant, tool});
  return snapshot;
}

Snapshot SampleOpen(size_t index) {
  Snapshot snapshot = Sample();
  snapshot.application = snapshot.rows->at(index);
  snapshot.application_key = snapshot.application->key;
  return snapshot;
}

Snapshot SampleEnd(size_t index, const char* state) {
  Snapshot snapshot = SampleOpen(index);
  End end;
  end.id = 1;
  end.key = snapshot.application_key;
  end.name = snapshot.application->name;
  end.address = snapshot.application->address;
  end.own = snapshot.application->own;
  end.email = snapshot.application->email;
  end.state_id = state;
  if (end.state_id == urnet::SidecarApplicationEndDone) {
    urnet::SidecarApplicationRemaining place;
    place.address = "mcp.example.com";
    place.until_millis = 1'766'500'000'000;
    end.remaining = urnet::SidecarApplicationRemainingList{place};
    end.mcp_enclave_remains = true;
  }
  snapshot.end = std::move(end);
  return snapshot;
}

}  // namespace

void AddApplications(Areas& areas) {
  areas.AddScreen(kApplications, MakesScreen<ApplicationsScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<ApplicationsScreen>(std::move(sample)),
                            .at = {{"A5", ""}, {kApplications, ""}}});
  };
  add("applications", Sample());
  Snapshot none;
  none.read = SampleRead("empty");
  add("applications-none", std::move(none));
  add("application", SampleOpen(0));
  add("application-other", SampleOpen(1));
  add("application-end", SampleEnd(0, urnet::SidecarApplicationEndConfirm));
  add("application-end-other", SampleEnd(1, urnet::SidecarApplicationEndConfirm));
  add("application-end-unconfirmed", SampleEnd(0, urnet::SidecarApplicationEndUnconfirmed));
  add("application-end-not-allowed", SampleEnd(1, urnet::SidecarApplicationEndNotAllowed));
  add("application-end-done", SampleEnd(0, urnet::SidecarApplicationEndDone));
}

}  // namespace urnw::sidecar::account
