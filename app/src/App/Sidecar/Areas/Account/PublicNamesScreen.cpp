// The public names of one of the person's computers (DESIGN-UI.md BR6): each with its port,
// the program behind it, who may open it and where it stands, and the sheet that asks for a
// new one. A TCP port's own page on Bridge opens it with that port.
//
// That computer does the work and the approval is answered in Pending approvals: this page
// asks, says where it stands, and never says that a name is up before it is. The services'
// and the computers' names are other people's words. Opening this page can reach another
// computer, so it is opened by the person alone and nothing else reads it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/RemoteScreen.h"
#include "Sidecar/Core/PublicNameWords.h"
#include "Sidecar/Core/TypedText.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/LimitWords.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarPublishNameViewController;
using Snapshot = urnet::SidecarPublishNameSnapshot;
using Name = urnet::SidecarPublishedName;
using Form = urnet::SidecarPublishNameForm;

hstring ServiceWords(const std::string& service) {
  return service.empty() ? Loc("publish_name_unknown_service") : NameText(service);
}

bool IsIn(const Name& name, const char* state) { return name.state_id == state; }

// Where it stands. It is up only as `open`.
hstring StateWords(const Name& name) {
  if (IsIn(name, urnet::SidecarPublishNameStateAsking)) return Loc("publish_name_asking");
  if (IsIn(name, urnet::SidecarPublishNameStateOpening)) return Loc("publish_name_opening");
  if (IsIn(name, urnet::SidecarPublishNameStateOpen)) {
    return 0 < name.until_millis ? Say("bot_thr_until", InSentence(DateTimeText(name.until_millis))) : hstring{};
  }
  if (IsIn(name, urnet::SidecarPublishNameStateEnded)) {
    return name.limit ? LimitText(name.limit) : Loc(PublicNameEndedKey(name.ended_id));
  }
  return {};
}

class PublicNamesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PublicNamesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("publish_name_title")) {
    const std::vector<std::string> ids = bot::IdsOf(route().argument);
    const std::string device = ids.empty() ? std::string() : ids[0];
    Open([device](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openPublishNameViewController(api, device);
    });
    // from a port's own page: with that one
    const int64_t port = ids.size() < 2 ? 0 : std::atoll(ids[1].c_str());
    if (0 < port) Act([port](const Controller& c) { c.openForm(port); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    Show(Items());
    DrawForm();
    DrawQuestion();
  }

 private:
  const Name* NameOf(const std::string& key) const {
    if (!now_ || !now_->names) return nullptr;
    for (const Name& name : *now_->names) {
      if (name.key == key) return &name;
    }
    return nullptr;
  }

  // ---- the names ----

  std::vector<kit::Item> Items() {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    if (now && !now->device_name.empty()) items.push_back(NoteItem("device", NameText(now->device_name)));
    if (const char* why = now ? PublicNamesUnavailableKey(now->unavailable_id) : nullptr) {
      items.push_back(MessageItem("unavailable", Loc(why)));
      return items;
    }
    const std::string error = now && now->read ? now->read->error_id : std::string();
    const std::wstring linked{bot::ThreadLinkWords(error, now ? now->device_name : std::string())};
    const std::wstring failed = linked.empty() ? std::wstring(Loc("load_failed")) : linked;
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("publish_name_empty")), .failed = failed, .unavailable = failed}));
    if (!now || !now->read || (!HasContent(*now) && now->read->state != urnet::SidecarReadEmpty)) return items;
    items.push_back({.key = "new",
                     .part = kit::Group{{{.key = "publish-name-new",
                                          .title = Loc("publish_name_new"),
                                          .end = kit::End::Go(),
                                          .press = [this] { Act([](const Controller& c) { c.openForm(0); }); }}}}});
    for (const Name& name : ValuesOf(now->names)) AddName(items, name);
    return items;
  }

  void AddName(std::vector<kit::Item>& items, const Name& name) {
    const bool open = IsIn(name, urnet::SidecarPublishNameStateOpen);
    std::vector<kit::Action> acts;
    if (open && !name.url.empty()) {
      acts.push_back({.label = Loc("widget_open"), .run = [url = name.url] { OpenLink(url); }});
      // For whoever has the link it is what lets them in: Windows keeps no copy of it, and it
      // stands in no text.
      acts.push_back({.label = Loc(name.url_secret ? "vless_copy_link" : "copy"),
                      .run = [this, url = name.url] { Copy(winrt::to_hstring(url), true); }});
    }
    if (name.can_new_link) {
      acts.push_back({.label = Loc("publish_name_new_link"),
                      .run = [this, key = name.key] { AskAbout(key, true); }});
    }
    if (name.can_again) {
      acts.push_back({.label = Loc("publish_name_again"),
                      .run = [this, key = name.key] { Act([key](const Controller& c) { c.openAgain(key); }); }});
    }
    if (name.can_forget) {
      acts.push_back({.label = Loc("publish_name_forget"),
                      .run = [this, key = name.key] { Act([key](const Controller& c) { c.forgetName(key); }); }});
    }
    if (name.can_stop) {
      acts.push_back({.label = Loc("publish_name_stop"),
                      .run = [this, key = name.key] { AskAbout(key, false); },
                      .danger = true});
    }
    kit::Group group;
    kit::Row row{.key = "name-" + name.key,
                 .title = bot::PathText(name.host),
                 .whole = true,
                 .supporting = FactsLine({StateWords(name), hstring{std::to_wstring(name.port)}, ServiceWords(name.service),
                                          BridgeAudience(name.audience_id)}),
                 .says = StateWords(name)};
    if (name.working) {
      row.end = kit::End::Busy(StateWords(name));
    } else if (!acts.empty()) {
      row.end = kit::End::Menu(std::move(acts));
    }
    group.rows.push_back(std::move(row));
    if (IsIn(name, urnet::SidecarPublishNameStateAsking) && !name.approval_id.empty()) {
      group.rows.push_back({.key = "review-" + name.key,
                            .title = Loc("bot_thr_review"),
                            .end = kit::End::Go(),
                            .press = [this] {
                              context().follow(Section::Account, {{"settings"}, {"pending_approvals"}});
                            }});
    }
    items.push_back({.key = "group-" + name.key, .part = std::move(group)});
    if (name.url_secret) {
      items.push_back(NoteItem("link-" + name.key, Loc("publish_name_link_secret")));
    } else if (name.can_new_link && name.url.empty()) {
      items.push_back(NoteItem("link-" + name.key, Loc("publish_name_no_link")));
    }
    if (const char* wrong = PublicNameErrorKey(name.error_id)) {
      AddSaid(items, "said-" + name.key, Loc(wrong), kit::Tone::Caution);
    }
  }

  // ---- the sheet for one ----

  void DrawForm() {
    if (!now_ || !now_->form) {
      if (std::exchange(formOpen_, false)) {
        port_.Clear();
        name_.Clear();
      }
      form_.Close();
      return;
    }
    const Form& form = *now_->form;
    formOpen_ = true;
    port_.Take(form.port_text);
    name_.Take(form.name);
    const bool working = form.step_id == urnet::SidecarPublishNameStepWorking;
    SheetParts parts{.title = Loc("publish_name_give")};
    auto& items = parts.items;
    const hstring service = form.reading ? Loc("loading") : ServiceWords(form.service);
    if (form.port_fixed) {
      items.push_back({.key = "port",
                       .part = kit::Facts{{{Loc("publish_name_port"),
                                            FactsLine({winrt::to_hstring(form.port_text), service})}}}});
    } else {
      const char* wrong = PublicNamePortErrorKey(form.port_error_id);
      items.push_back({.key = "port",
                       .part = kit::Field{.label = Loc("publish_name_port"),
                                          .text = winrt::to_hstring(port_.text()),
                                          .fill = port_.fill(),
                                          .enabled = !working,
                                          .line = wrong                    ? Loc(wrong)
                                                  : form.port_text.empty() ? hstring{}
                                                                           : service,
                                          .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                                          .edited = [this](std::string text) {
                                            port_.Typed(text);
                                            Act([text](const Controller& c) { c.setPort(text); });
                                          }}});
    }
    const char* wrongName = PublicNameErrorKey(form.name_error_id);
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("publish_name_field"),
                                        .text = winrt::to_hstring(name_.text()),
                                        .fill = name_.fill(),
                                        .enabled = !working,
                                        .line = wrongName ? Loc(wrongName) : hstring{},
                                        .tone = wrongName ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited = [this](std::string text) {
                                          name_.Typed(text);
                                          Act([text](const Controller& c) { c.setName(text); });
                                        }}});
    // the address as it will be, never cut
    if (!form.host.empty()) items.push_back({.key = "host", .part = kit::Words{bot::PathText(form.host), kit::WordsUse::Code}});
    AddChoices(items, form, working);
    if (form.strangers) AddSaid(items, "strangers", Loc("publish_name_strangers"), kit::Tone::Caution);
    if (form.shows_network) {
      items.push_back(WordsItem("network", Say("publish_name_network_shown", InSentence(bot::PathText(form.network_host)))));
    }
    items.push_back(WordsItem("next", Loc("publish_name_next")));
    if (form.step_id == urnet::SidecarPublishNameStepFailed || form.step_id == urnet::SidecarPublishNameStepChanged) {
      const char* wrong = PublicNameErrorKey(form.error_id);
      AddSaid(parts.foot, "said",
              form.step_id == urnet::SidecarPublishNameStepChanged ? Loc("team_error_changed")
                                                                   : Loc(wrong ? wrong : "publish_name_error_failed"),
              kit::Tone::Danger);
    }
    parts.action = {.label = Loc("go_app_publish"),
                    .run = [this, digest = form.digest] {
                      Act([digest](const Controller& c) { c.publish(digest); });
                    },
                    .enabled = form.can_publish,
                    .busy = working,
                    .agrees = true};
    // what is typed stands before the person; what follows from it is read to its end
    parts.asked = form.audience_id + " " + std::to_string(form.duration_millis) + (form.strangers ? " strangers" : "") +
                  (form.shows_network ? " " + form.network_host : std::string());
    form_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeForm(); }); });
  }

  void AddChoices(std::vector<kit::Item>& items, const Form& form, bool working) {
    kit::Choice who{.name = Loc("go_app_publish_who"), .chosenKey = form.audience_id};
    for (const std::string& id : ValuesOf(form.audience_ids)) {
      const hstring words = BridgeAudience(id);
      // one that this app can't explain isn't offered
      if (!words.empty()) who.options.push_back({id, words});
    }
    who.chosen = [this, working, millis = form.duration_millis](const std::string& id) {
      if (!working) Act([id, millis](const Controller& c) { c.setChoice(id, millis); });
    };
    kit::Choice howLong{.name = Loc("go_app_publish_long"), .chosenKey = std::to_string(form.duration_millis)};
    for (const int64_t millis : ValuesOf(form.durations_millis)) {
      howLong.options.push_back({std::to_string(millis), bot::DurationText(millis / 1000)});
    }
    howLong.chosen = [this, working, audience = form.audience_id](const std::string& chosen) {
      if (!working) Act([audience, millis = std::stoll(chosen)](const Controller& c) { c.setChoice(audience, millis); });
    };
    items.push_back({.key = "who-title", .part = kit::SectionTitle{who.name}});
    items.push_back({.key = "who", .part = std::move(who)});
    items.push_back({.key = "long-title", .part = kit::SectionTitle{howLong.name}});
    items.push_back({.key = "long", .part = std::move(howLong)});
  }

  // ---- the question before a name ends, and before its link does ----

  void AskAbout(const std::string& key, bool newLink) {
    asked_ = key;
    asksNewLink_ = newLink;
    DrawQuestion();
  }

  void DrawQuestion() {
    const Name* name = asked_.empty() ? nullptr : NameOf(asked_);
    if (!name || !(asksNewLink_ ? name->can_new_link : name->can_stop)) {
      asked_.clear();
      question_.Close();
      return;
    }
    const std::wstring host = InSentence(bot::PathText(name->host));
    SheetParts parts{.title = asksNewLink_ ? Say("publish_name_new_link_title", host)
                                           : Say("publish_name_stop_title", host)};
    parts.items.push_back(
        WordsItem("line", asksNewLink_ ? Loc("publish_name_new_link_line") : Loc("publish_name_stop_line")));
    parts.action = {.label = asksNewLink_ ? Loc("publish_name_new_link") : Loc("publish_name_stop"),
                    .run =
                        [this, key = name->key, newLink = asksNewLink_] {
                          asked_.clear();
                          Act([key, newLink](const Controller& c) {
                            if (newLink) {
                              c.newLink(key);
                            } else {
                              c.stopName(key);
                            }
                          });
                          DrawQuestion();
                        },
                    .danger = true};
    question_.Show(root(), context(), std::move(parts), [this] { asked_.clear(); });
  }

  std::optional<Snapshot> now_;
  bool formOpen_ = false;
  TypedText port_;
  TypedText name_;
  // the name that is asked about, "" for none
  std::string asked_;
  // for a new link, and else for its end
  bool asksNewLink_ = false;
  // last, so they close while what they draw still stands
  SheetSlot form_;
  SheetSlot question_;
};

// ---- to look at with no account ------------------------------------------------------

Name SampleName(const char* id, const char* host, const char* state, const char* ended = "") {
  Name name;
  name.key = id;
  name.host = host;
  name.url = std::string("https://") + host;
  name.port = 8080;
  name.service = "node";
  name.audience_id = urnet::SidecarBridgeAudienceMembers;
  name.state_id = state;
  name.ended_id = ended;
  name.can_stop = !*ended;
  name.can_again = name.can_forget = *ended;
  name.until_millis = std::chrono::duration_cast<std::chrono::milliseconds>(
                          (std::chrono::system_clock::now() + std::chrono::hours(20)).time_since_epoch())
                          .count();
  return name;
}

Snapshot SampleNames() {
  Snapshot snapshot;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.device_name = "sam-workstation";
  Name asking = SampleName("1", "preview.northwind.ur.network", urnet::SidecarPublishNameStateAsking);
  asking.approval_id = "a1";
  Name unknown = SampleName("4", "an-address-with-quite-a-long-name-of-its-own.northwind.ur.network",
                            urnet::SidecarPublishNameStateEnded, "changed");
  unknown.service.clear();
  snapshot.names = urnet::SidecarPublishedNameList{
      asking, SampleName("2", "docs.northwind.ur.network", urnet::SidecarPublishNameStateOpening),
      SampleName("3", "app.northwind.ur.network", urnet::SidecarPublishNameStateOpen), unknown};
  return snapshot;
}

Form SampleForm() {
  constexpr int64_t kHour = 60 * 60 * 1000;
  Form form;
  form.port_text = "8080";
  form.port_fixed = true;
  form.service = form.name = "node";
  form.host = "node.northwind.ur.network";
  form.audience_ids = urnet::StringList{urnet::SidecarBridgeAudienceMembers, urnet::SidecarBridgeAudienceDevices,
                                        urnet::SidecarBridgeAudiencePublic};
  form.audience_id = urnet::SidecarBridgeAudienceMembers;
  form.durations_millis = urnet::Int64List{kHour, 24 * kHour, 7 * 24 * kHour};
  form.duration_millis = 24 * kHour;
  form.network_host = "northwind.ur.network";
  form.shows_network = form.can_publish = true;
  form.digest = "1";
  return form;
}

}  // namespace

void AddPublicNames(Areas& areas) {
  areas.AddScreen(kPublicNames, MakesScreen<PublicNamesScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<PublicNamesScreen>(sample),
                            .at = {{kPublicNames, ""}}});
  };
  const Snapshot names = SampleNames();
  add("public-names", names);
  Snapshot none = names;
  none.names.reset();
  none.read = SampleRead(urnet::SidecarReadEmpty);
  add("public-names-none", none);
  Snapshot enclave = none;
  enclave.unavailable_id = "enclave";
  add("public-names-enclave", enclave);
  Snapshot form = names;
  form.form = SampleForm();
  add("public-names-new", form);
  form.form->port_fixed = false;
  form.form->audience_id = urnet::SidecarBridgeAudiencePublic;
  form.form->strangers = true;
  form.form->name_error_id = "taken";
  form.form->can_publish = false;
  add("public-names-strangers", form);
  Snapshot links = names;
  Name& link = links.names->at(2);
  link.audience_id = urnet::SidecarBridgeAudienceLink;
  link.url_secret = link.can_new_link = true;
  Name without = link;
  without.key = "5";
  without.host = "wiki.northwind.ur.network";
  without.url.clear();
  without.url_secret = false;
  links.names->push_back(without);
  add("public-names-link", links);
}

}  // namespace urnw::sidecar::account
