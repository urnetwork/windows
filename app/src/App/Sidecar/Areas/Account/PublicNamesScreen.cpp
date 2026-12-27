// The public names of one of the person's computers (DESIGN-UI.md BR6): each with its port,
// the program behind it, who may open it and where it stands, and the sheet that asks for a
// new one. A TCP port's own page on Bridge opens it with that port.
//
// A name can stand on a domain that the network has proved. Then the person sets its DNS
// records and adds the address to the network, each by a press of their own: this page shows
// what the controller says is next, and calls neither by itself.
//
// That computer does the work and the approval is answered in Pending approvals: this page
// asks, says where it stands, and never says that a name is up before it is. The services'
// and the computers' names are other people's words. Opening this page can reach another
// computer, so it is opened by the person alone and nothing else reads it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>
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
using Record = urnet::SidecarPublishNameRecord;

// at a record that was seen where the domain's DNS is
constexpr wchar_t kFoundGlyph[] = L"\xE73E";

hstring ServiceWords(const std::string& service) {
  return service.empty() ? Loc("publish_name_unknown_service") : NameText(service);
}

bool IsIn(const Name& name, const char* state) { return name.state_id == state; }

// With A and AAAA records the CAA record comes first: without it the address can't be added.
bool WantsCaaFirst(const Name& name) {
  const std::vector<Record>& records = ValuesOf(name.records);
  return name.record_way_id == urnet::SidecarPublishNameWayAddress &&
         std::none_of(records.begin(), records.end(), [](const Record& record) {
           return record.found && (record.use_id == urnet::SidecarPublishNameRecordCaa ||
                                   record.use_id == urnet::SidecarPublishNameRecordCaaDomain);
         });
}

// Where it stands. It is up only as `open`.
hstring StateWords(const Name& name) {
  if (IsIn(name, urnet::SidecarPublishNameStateAsking)) return Loc("publish_name_asking");
  if (IsIn(name, urnet::SidecarPublishNameStateOpening)) {
    return Loc(PublicNameOwnStateKey(name.own_state_id, WantsCaaFirst(name)));
  }
  if (IsIn(name, urnet::SidecarPublishNameStateOpen)) {
    if (name.until_ended) return Loc("publish_name_open_until_ended");
    return 0 < name.until_millis ? Say("bot_thr_until", InSentence(DateTimeText(name.until_millis))) : hstring{};
  }
  if (IsIn(name, urnet::SidecarPublishNameStateWaiting)) {
    return name.limit ? LimitText(name.limit) : Loc(PublicNameWaitingKey(name.waits_id));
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
    if (now->cloud_computer) items.push_back(NoteItem("cloud", Loc("publish_name_cloud_note")));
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
    if (name.own) AddOwn(items, name);
    AddError(items, name);
    if (name.own) AddRecords(items, name);
  }

  void AddError(std::vector<kit::Item>& items, const Name& name) {
    const char* wrong = PublicNameErrorKey(name.error_id);
    if (!wrong) return;
    AddSaid(items, "said-" + name.key,
            name.error_id == urnet::SidecarPublishNameErrorFirstDays
                ? Say(wrong, InSentence(DateTimeText(name.until_error_millis)))
                : Loc(wrong),
            kit::Tone::Caution);
    if (name.error_id == urnet::SidecarPublishNameErrorSignIn) {
      // nothing was done, and nothing is by the sign-in: the person presses again
      kit::Action signIn{.label = Loc("sign_in"), .run = [this] { host().SignInToAccount({}); }};
      items.push_back({.key = "sign-in-" + name.key, .part = kit::Actions{{std::move(signIn)}}});
    }
  }

  // ---- a name on a domain of the network's own ----

  // Beside its state: what else opens it, why it waits longer, and the press that adds the
  // address to the network.
  void AddOwn(std::vector<kit::Item>& items, const Name& name) {
    if (IsIn(name, urnet::SidecarPublishNameStateOpen) && !name.also_host.empty()) {
      items.push_back(NoteItem("also-" + name.key, Say("publish_name_also", InSentence(bot::PathText(name.also_host)))));
    }
    if (const char* problem = PublicNameOwnProblemKey(name.own_problem_id)) {
      AddSaid(items, "problem-" + name.key, Loc(problem), kit::Tone::Caution);
    }
    if (name.can_allow) {
      kit::Action allow{.label = Loc("publish_name_own_allow"), .run = [this, key = name.key] {
                          Act([key](const Controller& c) { c.allowHost(key); });
                        }};
      if (name.record_way_id == urnet::SidecarPublishNameWayAlias) {
        // The press accepts it, and whoever presses may not be the one who chose it: the
        // caution and its button are one card, which nothing parts.
        items.push_back({.key = "accept-" + name.key,
                         .part = kit::Attention{.title = Say("publish_name_way_alias_note", InSentence(bot::PathText(name.host))),
                                                .actions = {std::move(allow)}}});
      } else {
        items.push_back({.key = "allow-" + name.key, .part = kit::Actions{{std::move(allow)}}});
      }
    } else if (name.own_state_id == urnet::SidecarPublishNameOwnUnallowed && !name.working &&
               name.error_id != urnet::SidecarPublishNameErrorRole) {
      AddSaid(items, "role-" + name.key, Loc("publish_name_error_role"), kit::Tone::Caution);
    }
  }

  // What to set where the domain's DNS is, and when it was last looked for.
  void AddRecords(std::vector<kit::Item>& items, const Name& name) {
    const std::vector<Record>& records = ValuesOf(name.records);
    const PublicNameRecords at = PublicNameRecordsAt(IsIn(name, urnet::SidecarPublishNameStateOpen), name.own_state_id,
                                                     name.own_problem_id);
    bool shown = at == PublicNameRecords::Shown;
    if (at == PublicNameRecords::Folded && !records.empty()) {
      shown = unfolded_.contains(name.key);
      items.push_back({.key = "records-" + name.key,
                       .part = kit::Group{{FoldRow("records-" + name.key, Loc("publish_name_way"), shown,
                                                   [this, key = name.key] {
                                                     if (!unfolded_.erase(key)) unfolded_.insert(key);
                                                     Show(Items());
                                                   })}}});
    }
    if (shown) {
      for (size_t i = 0; i < records.size(); ++i) {
        AddRecord(items, "record-" + name.key + "-" + std::to_string(i), records[i]);
      }
    }
    if (name.own_state_id != urnet::SidecarPublishNameOwnRecords && name.own_state_id != urnet::SidecarPublishNameOwnRefused) {
      return;
    }
    if (0 < name.checked_millis) {
      items.push_back(
          NoteItem("checked-" + name.key, Say("burner_records_checked", InSentence(AgoText(name.checked_millis)))));
    }
    if (name.can_check) {
      kit::Action check{.label = Loc("burner_records_check"), .run = [this, key = name.key] {
                          Act([key](const Controller& c) { c.checkRecords(key); });
                        }};
      items.push_back({.key = "check-" + name.key, .part = kit::Actions{{std::move(check)}}});
    }
  }

  // Its name and its value whole, exactly as they are set, each with Copy.
  void AddRecord(std::vector<kit::Item>& items, const std::string& key, const Record& record) {
    const hstring type = winrt::to_hstring(record.type);
    std::vector<kit::Row> rows;
    rows.push_back({.key = key + "-type",
                    .title = type,
                    .spoken = record.found ? FactsLine({type, Loc("burner_cleanup_verified")}) : hstring{},
                    .glyph = record.found ? kFoundGlyph : L""});
    for (const std::string& value : {record.name, record.value}) {
      const hstring text = winrt::to_hstring(value);
      rows.push_back({.key = key + "-" + std::to_string(rows.size()),
                      .title = text,
                      .code = true,
                      .end = kit::End::Act({.label = Loc("copy"), .run = [this, text] { Copy(text); }})});
    }
    items.push_back({.key = key, .part = kit::Group{std::move(rows)}});
    if (const char* use = PublicNameRecordKey(record.use_id)) items.push_back(NoteItem(key + "-use", Loc(use)));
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
    AddDomains(items, form, working);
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
    const bool own = !form.domain.empty();
    if (!form.also_host.empty()) {
      items.push_back(NoteItem("also", Say("publish_name_also", InSentence(bot::PathText(form.also_host)))));
    }
    if (own) AddRecordWays(items, form, working);
    if (now_->cloud_computer) items.push_back(NoteItem("cloud", Loc("publish_name_cloud_note")));
    AddChoices(items, form, working);
    if (form.strangers) AddSaid(items, "strangers", Loc("publish_name_strangers"), kit::Tone::Caution);
    if (form.shows_network) {
      items.push_back(WordsItem("network", Say("publish_name_network_shown", InSentence(bot::PathText(form.network_host)))));
    }
    if (own) AddTerms(items, form);
    items.push_back(WordsItem("next", Loc(own ? "publish_name_own_next" : "publish_name_next")));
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
                  (form.shows_network ? " " + form.network_host : std::string()) +
                  (own ? " " + form.domain + " " + form.record_way_id + " " + form.terms_url : std::string());
    form_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeForm(); }); });
  }

  // Under a name of ours, or on a domain that the network has proved.
  void AddDomains(std::vector<kit::Item>& items, const Form& form, bool working) {
    if (!form.network_host.empty()) networkHost_ = form.network_host;
    const std::vector<std::string>& domains = ValuesOf(form.domains);
    if (domains.empty()) {
      const std::string& reason = form.domains_reason_id;
      if (reason == urnet::SidecarPublishNameDomainsNone) {
        items.push_back({.key = "domain-add",
                         .part = kit::Group{{{.key = "domain-add",
                                              .title = Loc("publish_name_domain_add"),
                                              .end = kit::End::Go(),
                                              .enabled = !working,
                                              .press = [this] {
                                                Act([](const Controller& c) { c.closeForm(); });
                                                // its page has a sheet of its own
                                                form_.Close([this] { context().open({kTeamDomains, ""}); });
                                              }}}}});
      } else if (reason == urnet::SidecarPublishNameDomainsRole) {
        items.push_back(NoteItem("domain-role", Loc("publish_name_domain_role")));
      } else if (reason == urnet::SidecarPublishNameDomainsSignIn) {
        // read again once the person is signed in, which can take minutes
        items.push_back(MessageItem("domain-sign-in", Loc("publish_name_domain_sign_in"),
                                    kit::Action{.label = Loc("sign_in"), .run = [this] {
                                                  host().SignInToAccount([this, weak = weak_from_this()] {
                                                    if (weak.lock()) Refresh();
                                                  });
                                                }}));
      } else if (reason == urnet::SidecarPublishNameDomainsUnread) {
        items.push_back(MessageItem("domain-unread", Loc("publish_name_domain_unread"),
                                    kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
      }
      return;
    }
    // before the computer's first answer nobody knows what ours is called
    if (networkHost_.empty()) return;
    kit::Choice where{.name = Loc("publish_name_domain"), .chosenKey = form.domain};
    where.options.push_back({"", bot::PathText(networkHost_)});
    for (const std::string& domain : domains) where.options.push_back({domain, bot::PathText(domain)});
    where.chosen = [this, working](const std::string& domain) {
      if (!working) Act([domain](const Controller& c) { c.setDomain(domain); });
    };
    items.push_back({.key = "domain-title", .part = kit::SectionTitle{where.name}});
    items.push_back({.key = "domain", .part = std::move(where)});
  }

  // How the domain's DNS leads here. Each way says who can get certificates with it, and the
  // one that lets URnetwork get them says so as a caution while it is chosen. Before there is
  // an address there is nothing to say that of, and nothing to publish.
  void AddRecordWays(std::vector<kit::Item>& items, const Form& form, bool working) {
    kit::Choice way{.name = Loc("publish_name_way"), .chosenKey = form.record_way_id};
    hstring caution;
    for (const std::string& id : ValuesOf(form.record_way_ids)) {
      const char* words = PublicNameWayKey(id);
      // one that this app can't explain isn't offered
      if (!words) continue;
      hstring note = form.host.empty() ? hstring{} : Say(PublicNameWayNoteKey(id), InSentence(bot::PathText(form.host)));
      if (id == urnet::SidecarPublishNameWayAlias && id == form.record_way_id) caution = std::exchange(note, hstring{});
      way.options.push_back({id, Loc(words), note});
    }
    if (way.options.empty()) return;
    way.chosen = [this, working](const std::string& id) {
      if (!working) Act([id](const Controller& c) { c.setRecordWay(id); });
    };
    items.push_back({.key = "way-title", .part = kit::SectionTitle{way.name}});
    items.push_back({.key = "way", .part = std::move(way)});
    AddSaid(items, "way-caution", caution, kit::Tone::Caution);
  }

  // What Publish puts into the public lists, and whose terms it agrees to, in which version.
  void AddTerms(std::vector<kit::Item>& items, const Form& form) {
    if (!form.host.empty()) {
      items.push_back(WordsItem("own-shown", Say("publish_name_own_shown", InSentence(bot::PathText(form.host)))));
    }
    if (form.terms_url.empty()) return;
    items.push_back(WordsItem("terms", Loc("publish_name_own_terms")));
    const std::string page = PageHostOf(form.terms_url);
    if (page.empty()) return;
    items.push_back({.key = "terms-page",
                     .part = kit::Group{{{.key = "terms-page",
                                          .title = bot::PathText(page),
                                          .supporting = bot::PathText(form.terms_version),
                                          .end = kit::End::Go(),
                                          .press = [url = form.terms_url] { OpenLink(url); }}}}});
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
      // the last of them may be no length: it stays until the person ends it
      howLong.options.push_back({std::to_string(millis), millis == urnet::SidecarPublishNameUntilEndedMillis
                                                             ? Loc("publish_name_until_ended")
                                                             : bot::DurationText(millis / 1000)});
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
  // what the names of ours end in, as the computer said last
  std::string networkHost_;
  // the open names whose DNS records are unfolded
  std::set<std::string> unfolded_;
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

// The same on a domain that the network has proved.
Form SampleOwnForm(const char* way) {
  Form form = SampleForm();
  form.domains = urnet::StringList{"example.com", "a-second-and-longer-domain.example.com"};
  form.domain = "example.com";
  form.name = "www";
  form.host = "www.example.com";
  form.also_host = "node.northwind.ur.network";
  form.record_way_ids = urnet::StringList{urnet::SidecarPublishNameWayAddress, urnet::SidecarPublishNameWayAlias};
  form.record_way_id = way;
  form.terms_url = "https://ca.example.com/documents/SA-v1.6-August-18-2025.pdf";
  form.terms_version = "SA-v1.6-August-18-2025";
  return form;
}

Record SampleRecord(const char* use, const char* type, const char* value, bool found) {
  Record record;
  record.use_id = use;
  record.type = type;
  record.name = "www.example.com";
  record.value = value;
  record.found = found;
  return record;
}

// One name alone, whose own address stands at `state`.
Snapshot SampleOwn(const char* way, const char* state) {
  const bool open = std::string_view(state) == urnet::SidecarPublishNameOwnOpen;
  Name name = SampleName("6", "www.example.com", open ? urnet::SidecarPublishNameStateOpen : urnet::SidecarPublishNameStateOpening);
  name.own = true;
  name.also_host = "node.northwind.ur.network";
  name.own_state_id = state;
  name.record_way_id = way;
  if (!open) name.url.clear();
  if (std::string_view(way) == urnet::SidecarPublishNameWayAlias) {
    name.records = urnet::SidecarPublishNameRecordList{
        SampleRecord(urnet::SidecarPublishNameRecordAddress, "CNAME", "node.northwind.ur.network", open)};
  } else {
    name.records = urnet::SidecarPublishNameRecordList{
        SampleRecord(urnet::SidecarPublishNameRecordCaa, "CAA",
                     "0 issue \"ca.example.com; accounturi=https://ca.example.com/acct/1\"", open),
        SampleRecord(urnet::SidecarPublishNameRecordAddress, "A", "192.0.2.10", true),
        SampleRecord(urnet::SidecarPublishNameRecordAddress, "AAAA", "2001:db8::10", open)};
  }
  name.checked_millis = 1'766'000'000'000;
  name.can_check = !open;
  Snapshot snapshot = SampleNames();
  snapshot.names = urnet::SidecarPublishedNameList{name};
  return snapshot;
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

  Snapshot stays = names;
  stays.names->at(2).until_ended = true;
  stays.names->at(2).until_millis = 0;
  add("public-names-until-ended", stays);
  stays.form = SampleForm();
  stays.form->durations_millis->push_back(urnet::SidecarPublishNameUntilEndedMillis);
  stays.form->duration_millis = urnet::SidecarPublishNameUntilEndedMillis;
  add("public-names-until-ended-new", stays);

  Snapshot waits = names;
  waits.names->clear();
  for (const char* id : {urnet::SidecarPublishNameWaitsNetwork, urnet::SidecarPublishNameWaitsPortClosed,
                         urnet::SidecarPublishNameWaitsChanged, urnet::SidecarPublishNameWaitsPlan,
                         urnet::SidecarPublishNameWaitsRules, urnet::SidecarPublishNameWaitsTaken,
                         urnet::SidecarPublishNameWaitsFailed}) {
    Name name = SampleName(id, "docs.northwind.ur.network", urnet::SidecarPublishNameStateWaiting);
    name.url.clear();
    name.until_millis = 0;
    name.waits_id = id;
    name.until_ended = true;
    waits.names->push_back(name);
  }
  add("public-names-waiting", waits);

  Snapshot own = names;
  own.form = SampleOwnForm(urnet::SidecarPublishNameWayAddress);
  add("public-names-own-address", own);
  own.form = SampleOwnForm(urnet::SidecarPublishNameWayAlias);
  add("public-names-own-alias", own);
  for (const auto& [name, reason] : {std::pair{"public-names-domain-none", urnet::SidecarPublishNameDomainsNone},
                                     std::pair{"public-names-domain-role", urnet::SidecarPublishNameDomainsRole},
                                     std::pair{"public-names-domain-sign-in", urnet::SidecarPublishNameDomainsSignIn},
                                     std::pair{"public-names-domain-unread", urnet::SidecarPublishNameDomainsUnread}}) {
    own.form = SampleForm();
    own.form->domains_reason_id = reason;
    add(name, own);
  }
  add("public-names-own-records", SampleOwn(urnet::SidecarPublishNameWayAddress, urnet::SidecarPublishNameOwnRecords));
  add("public-names-own-checking", SampleOwn(urnet::SidecarPublishNameWayAddress, urnet::SidecarPublishNameOwnChecking));
  add("public-names-own-open", SampleOwn(urnet::SidecarPublishNameWayAddress, urnet::SidecarPublishNameOwnOpen));
  Snapshot allow = SampleOwn(urnet::SidecarPublishNameWayAlias, urnet::SidecarPublishNameOwnUnallowed);
  allow.names->front().can_allow = true;
  add("public-names-own-allow", allow);
  allow.names->front().error_id = urnet::SidecarPublishNameErrorSignIn;
  add("public-names-own-sign-in", allow);
  Snapshot refused = SampleOwn(urnet::SidecarPublishNameWayAddress, urnet::SidecarPublishNameOwnRefused);
  refused.names->front().own_problem_id = urnet::SidecarPublishNameOwnProblemCaa;
  add("public-names-own-refused", refused);
}

}  // namespace urnw::sidecar::account
