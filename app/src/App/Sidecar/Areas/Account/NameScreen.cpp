// The network's name (Names.h, N1 to N4): what it is and its addresses, the claim of a name
// with the person's account at X, and the answer to somebody's claim on this one. A claim is
// asked in a sheet, step by step: what X learns, the person's browser, and then the name
// itself with what follows from taking it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Core/NameWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarNamePageViewController;
using Snapshot = urnet::SidecarNamePageSnapshot;
using kit::hstring;
using pages::Loc;

std::wstring DateIn(int64_t atMillis) { return InSentence(DayText(atMillis)); }

hstring AddressWords(const urnet::SidecarNameAddress& address) {
  const char* key = NameAddressKey(address.state_id);
  return key ? Say(key, DateIn(address.until_millis)) : hstring{};
}

class NameScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit NameScreen(const ScreenContext& context) : ControllerScreen(context, Loc("name_title")) {
    // said on a thread of the sdk's
    const auto told = [main = host().MakeLoops().main, link = context.name](const Controller& c) {
      c.setNameChangedListener([main, link](std::string name) {
        main([link, name = std::move(name)] {
          if (link && link->changed) link->changed(name);
        });
      });
    };
    OpenWithoutSidecar([told](const urnet::Api& api) {
      Controller controller = api.openSidecarNamePageViewController(urnet::OAuthPlatformWindows);
      if (controller) told(controller);
      return controller;
    });
    if (context.name) {
      context.name->page = this;
      context.name->onReturned = [this] { TakeReturn(); };
      TakeReturn();
    }
  }
  ~NameScreen() override {
    const auto& link = context().name;
    if (link && link->page == this) link->onReturned = nullptr;
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    const int64_t browser = now_ ? now_->browser_url_version : 0;
    if (browserVersion_ < browser && !now_->browser_url.empty()) OpenLink(now_->browser_url);
    browserVersion_ = browser;
    Redraw();
  }

 private:
  void Redraw() {
    Show(Items());
    DrawClaim();
    DrawHandOver();
    DrawObjection();
  }

  // The answer of X's page came to the app. The controller says itself when nobody asked
  // for it here.
  void TakeReturn() {
    const std::string url = std::exchange(context().name->returned, {});
    if (!url.empty()) Act([url](const Controller& c) { c.handleReturn(url); });
  }

  void OpenCase(const std::string& id) { context().open({kNameCase, id}); }
  kit::Action CaseAction(const std::string& id) {
    return {.label = Loc("name_open_case"), .run = [this, id] { OpenCase(id); }};
  }

  // ---- the page ----

  std::vector<kit::Item> Items() {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(now, {.failed = std::wstring(Loc("load_failed"))}));
    if (!now || !HasContent(*now)) return items;
    // in the sheet that it is about while one is open
    if (now->step_id.empty() && !now->hand_over && !now->objection) {
      if (const hstring wrong = NameErrorWords(now->error_id, now->retry_at_millis); !wrong.empty()) {
        items.push_back(MessageItem("error", wrong, kit::Action{.label = Loc("got_it"), .run = [this] {
                                                                  Act([](const Controller& c) { c.dismissError(); });
                                                                }}));
      }
    }
    if (now->notice) {
      AddNotice(items, *now, *now->notice);
    } else if (now->moved) {
      AddMoved(items, *now, *now->moved);
    }
    AddName(items, *now);
    if (now->claim) AddClaim(items, *now, *now->claim);
    AddWays(items, *now);
    AddAddresses(items, *now);
    AddCases(items, *now);
    return items;
  }

  void AddMoved(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarNameMoved& moved) {
    std::string caseId;
    for (const auto& row : ValuesOf(now.cases)) {
      if (caseId.empty() && row.name == moved.name) caseId = row.id;
    }
    items.push_back({.key = "moved",
                     .part = kit::Words{Say("name_moved_title", InSentence(moved.name), DateIn(moved.moved_at_millis)),
                                        kit::WordsUse::Heading}});
    if (moved.free_rename) items.push_back(NoteItem("moved-free", Loc("name_moved_free")));
    if (!caseId.empty()) items.push_back(MessageItem("moved-appeal", Loc("name_moved_appeal"), CaseAction(caseId)));
  }

  void AddName(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Row name{.key = "name", .title = NameText(now.name), .whole = true};
    if (now.binding_id == urnet::SidecarNameBindingX) {
      name.supporting = now.handle.empty() ? Loc("name_claimed_with_x")
                                           : Say("name_claimed_with_x_handle", InSentence(now.handle));
    } else if (now.binding_id == urnet::SidecarNameBindingDecision) {
      name.supporting = Loc("name_decided");
    }
    if (now.can_act && context().name && context().name->edit) {
      name.end = kit::End::Act({.label = Loc("programs_edit"), .run = [this] {
                                  // the form is on the window's own page Account
                                  const auto follow = context().follow;
                                  const auto edit = context().name->edit;
                                  follow(Section::Account, {{"account", ""}});
                                  edit();
                                }});
    }
    items.push_back({.key = "name", .part = kit::Group{{std::move(name)}}});
    if (now.label_host.empty()) return;
    items.push_back({.key = "label",
                     .part = kit::Group{{CopyRow("label", Loc("name_label_title"), NameText(now.label_host),
                                                 [this, host = now.label_host] { Copy(NameText(host)); })}}});
    items.push_back(NoteItem("label-line", Loc("name_label_line")));
  }

  void AddClaim(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarNameClaim& claim) {
    const char* key = NameClaimKey(claim.state_id);
    if (!key) return;
    items.push_back({.key = "claim",
                     .part = kit::Words{Say(key, InSentence(claim.name), DateIn(claim.move_at_millis))}});
    if (const hstring why = NameReasonWords(claim.reason_id, claim.move_at_millis); !why.empty()) {
      items.push_back(NoteItem("claim-why", why));
    }
    std::vector<kit::Action> acts;
    if (!claim.case_id.empty()) acts.push_back(CaseAction(claim.case_id));
    if (claim.can_cancel) {
      acts.push_back({.label = Loc("name_claim_cancel"),
                      .run =
                          [this, id = claim.id, name = claim.name] {
                            Ask({.title = Say("name_claim_cancel_title", InSentence(name)),
                                 .text = Loc("name_claim_cancel_line"),
                                 .action = {.label = Loc("name_claim_cancel"), .run = [this, id] {
                                              Act([id](const Controller& c) { c.cancelClaim(id); });
                                            }, .danger = true}});
                          },
                      .enabled = !now.working});
    }
    if (!acts.empty()) items.push_back({.key = "claim-acts", .part = kit::Actions{std::move(acts)}});
  }

  void AddWays(std::vector<kit::Item>& items, const Snapshot& now) {
    if (!now.can_act) items.push_back(NoteItem("owner-only", Loc("name_owner_only")));
    kit::Group group;
    if (now.can_claim) {
      group.rows.push_back({.key = "claim-x",
                            .title = Loc("name_claim_x"),
                            .supporting = Loc("name_claim_x_line"),
                            .end = kit::End::Go(),
                            .enabled = !now.working,
                            .press = [this] { Act([](const Controller& c) { c.openClaim(); }); }});
    }
    if (now.can_act) {
      group.rows.push_back({.key = kNameRights,
                            .title = Loc("name_claim_rights"),
                            .supporting = Loc("name_claim_rights_line"),
                            .end = kit::End::Go(),
                            .press = [open = context().open] { open({kNameRights, ""}); }});
    }
    if (now.can_show_handle) {
      group.rows.push_back({.key = "show-handle",
                            .title = Say("name_show_handle", InSentence(now.handle)),
                            .whole = true,
                            .supporting = Loc("name_show_handle_line"),
                            .end = kit::End::Switch(now.shows_handle, [this](bool on) {
                              Act([on](const Controller& c) { c.setShowsHandle(on); });
                            }),
                            .enabled = !now.working});
    }
    if (!group.rows.empty()) items.push_back({.key = "ways", .part = std::move(group)});
  }

  void AddAddresses(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.address) {
      const urnet::SidecarNameAddress& address = *now.address;
      items.push_back({.key = "address-title", .part = kit::SectionTitle{Loc("name_address_title")}});
      items.push_back({.key = "address",
                       .part = kit::Group{{{.key = "address",
                                            .title = NameText(address.host),
                                            .whole = true,
                                            .supporting = AddressWords(address)}}}});
      if (address.no_mail) items.push_back(NoteItem("address-no-mail", Loc("name_address_no_mail")));
      std::vector<kit::Action> acts;
      if (address.can_publish) {
        acts.push_back({.label = Loc("name_address_publish"),
                        .run =
                            [this, host = address.host] {
                              Ask({.title = Say("name_address_publish_title", InSentence(host)),
                                   .text = Loc("name_address_publish_line"),
                                   .action = {.label = Loc("name_address_publish"), .run = [this, host] {
                                                Act([host](const Controller& c) { c.publishAddress(host); });
                                              }}});
                            },
                        .enabled = !now.working});
      }
      if (address.can_end) {
        acts.push_back({.label = Loc("name_address_end"),
                        .run =
                            [this, host = address.host] {
                              Ask({.title = Say("name_address_end_title", InSentence(host)),
                                   .text = Loc("name_address_end_line"),
                                   .action = {.label = Loc("name_address_end"), .run = [this, host] {
                                                Act([host](const Controller& c) { c.endAddress(host); });
                                              }, .danger = true}});
                            },
                        .danger = true,
                        .enabled = !now.working});
      }
      if (!acts.empty()) items.push_back({.key = "address-acts", .part = kit::Actions{std::move(acts)}});
    }
    kit::Group retiring;
    for (const urnet::SidecarNameAddress& address : ValuesOf(now.retiring)) {
      retiring.rows.push_back({.key = "retiring-" + address.host,
                               .title = NameText(address.host),
                               .whole = true,
                               .supporting = AddressWords(address)});
      if (host().attached()) retiring.rows.push_back(LoginsRow(address.host));
    }
    if (!retiring.rows.empty()) items.push_back({.key = "retiring", .part = std::move(retiring)});
  }

  // The logins that use an address, which only a sidecar knows.
  kit::Row LoginsRow(const std::string& host) {
    return {.key = host,
            .title = Loc("name_addresses"),
            .end = kit::End::Go(),
            .press = [open = context().open, host] { open({kNameAddresses, host}); }};
  }

  void AddCases(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group group;
    for (const urnet::SidecarNameCaseRow& row : ValuesOf(now.cases)) {
      const char* kind = NameCaseKindKey(row.kind_id);
      const char* state = NameCaseStateKey(row.state_id, row.role_id);
      group.rows.push_back({.key = row.id,
                            .title = NameText(row.name),
                            .supporting = FactsLine({kind ? Loc(kind) : hstring{},
                                                     state ? Say(state, DateIn(row.answer_by_millis)) : hstring{}}),
                            .end = row.waits_for_answer
                                       ? kit::End::Go(kit::Dot::Waiting, Say("name_case_waits", DateIn(row.answer_by_millis)))
                                       : kit::End::Go(),
                            .press = [this, id = row.id] { OpenCase(id); }});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "cases-title", .part = kit::SectionTitle{Loc("name_cases")}});
    items.push_back({.key = "cases", .part = std::move(group)});
  }

  // ---- somebody claims this name ----

  void AddNotice(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarNameNotice& notice) {
    items.push_back({.key = "notice",
                     .part = kit::Words{Say("name_notice_title", InSentence(notice.name)), kit::WordsUse::Heading}});
    items.push_back(WordsItem("notice-x", Loc("name_notice_x")));
    if (notice.state_id == urnet::SidecarNameClaimWaiting) {
      items.push_back(WordsItem("notice-when", Say("name_notice_waiting", DateIn(notice.move_at_millis))));
      if (0 < notice.days_left) {
        items.push_back(NoteItem("notice-days", notice.days_left == 1 ? Loc("name_notice_day")
                                                                      : Say("name_notice_days", notice.days_left)));
      }
    } else {
      items.push_back(WordsItem("notice-when", Loc(notice.objected ? "name_notice_objected" : "name_notice_person")));
    }
    if (!notice.next_name.empty()) {
      items.push_back(WordsItem("notice-next", Say("name_notice_next", InSentence(notice.next_name))));
    }
    items.push_back({.key = "stays-title", .part = kit::SectionTitle{Loc("name_notice_stays_title")}});
    items.push_back(WordsItem("stays", notice.label_host.empty()
                                           ? Loc("name_notice_stays_no_host")
                                           : Say("name_notice_stays", InSentence(notice.label_host))));
    if (!notice.address_host.empty()) {
      items.push_back(WordsItem("notice-address", Say("name_notice_address", InSentence(notice.address_host))));
      if (host().attached()) items.push_back({.key = "notice-logins", .part = kit::Group{{LoginsRow(notice.address_host)}}});
    }
    kit::Group answers;
    if (notice.can_hand_over) {
      answers.rows.push_back({.key = "hand-over",
                              .title = Loc("name_notice_pick"),
                              .supporting = Say("name_notice_pick_line", InSentence(notice.name)),
                              .end = kit::End::Go(),
                              .enabled = !now.working,
                              .press = [this] { Act([](const Controller& c) { c.openHandOver(); }); }});
    }
    if (notice.can_object) {
      answers.rows.push_back({.key = "object",
                              .title = Loc("name_notice_object"),
                              .supporting = Loc("name_notice_object_line"),
                              .end = kit::End::Go(),
                              .enabled = !now.working,
                              .press = [this] { Act([](const Controller& c) { c.openObjection(); }); }});
    }
    if (!notice.case_id.empty()) {
      answers.rows.push_back({.key = notice.case_id,
                              .title = Loc("name_open_case"),
                              .end = kit::End::Go(),
                              .press = [this, id = notice.case_id] { OpenCase(id); }});
    }
    if (!answers.rows.empty()) items.push_back({.key = "answers", .part = std::move(answers)});
  }

  void DrawHandOver() {
    if (!now_ || !now_->hand_over) {
      handOver_.Close();
      hands_ = false;
      return;
    }
    const urnet::SidecarNameHandOver& over = *now_->hand_over;
    if (!std::exchange(hands_, true)) ++fill_;
    SheetParts parts{.title = Loc("name_hand_over_title")};
    const hstring wrong = NameErrorWords(over.name_error_id);
    parts.items.push_back({.key = "new-name",
                           .part = kit::Field{.label = Loc("name_hand_over_field"),
                                              .text = winrt::to_hstring(over.new_name),
                                              .fill = fill_,
                                              .enabled = !now_->working,
                                              .line = wrong,
                                              .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                              .exact = true,
                                              .edited = [this](std::string text) {
                                                Act([text = std::move(text)](const Controller& c) { c.setNewName(text); });
                                              }}});
    parts.items.push_back(WordsItem("now", Say("name_hand_over_now", InSentence(over.name))));
    if (over.mail_until_millis != 0) {
      parts.items.push_back(NoteItem("mail", Say("name_hand_over_mail", DateIn(over.mail_until_millis))));
    }
    AddSaid(parts.foot, "error", NameErrorWords(now_->error_id, now_->retry_at_millis), kit::Tone::Danger);
    parts.action = {.label = Say("name_hand_over_send", InSentence(over.name)),
                    .run = [this, digest = over.digest] {
                      Act([digest](const Controller& c) { c.handOverName(digest); });
                    },
                    .danger = true,
                    .enabled = over.can_send && !now_->working,
                    .busy = now_->working,
                    .agrees = true};
    parts.asked = over.name + "\n" + over.normal;
    parts.canLeave = !now_->working;
    handOver_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeHandOver(); }); });
  }

  void DrawObjection() {
    if (!now_ || !now_->objection) {
      objection_.Close();
      objects_ = false;
      return;
    }
    const urnet::SidecarNameObjection& objection = *now_->objection;
    if (!std::exchange(objects_, true)) {
      ++fill_;
      text_.clear();
      links_.clear();
      box_ = {};
    }
    const bool enabled = !now_->working;
    const auto edited = [this] {
      Act([text = text_, links = links_, accepted = box_.accepted](const Controller& c) {
        c.setObjection(text, links, accepted);
      });
    };
    SheetParts parts{.title = Say("name_object_title", InSentence(objection.name))};
    parts.items.push_back(WordsItem("line", Loc("name_object_line")));
    parts.items.push_back({.key = "text",
                           .part = kit::Field{.label = Loc("name_object_text"),
                                              .text = winrt::to_hstring(text_),
                                              .fill = fill_,
                                              .lines = 3,
                                              .enabled = enabled,
                                              .line = objection.left_over < 200 ? CountText(objection.left_over) : hstring{},
                                              .edited = [this, edited](std::string text) {
                                                text_ = std::move(text);
                                                edited();
                                              }}});
    parts.items.push_back(NameLinksField(links_, fill_, enabled, {}, [this, edited](std::string links) {
      links_ = std::move(links);
      edited();
    }));
    AddNameBox(parts.items, box_, enabled, edited, [this] { DrawObjection(); });
    AddSaid(parts.foot, "error",
            NameErrorWords(objection.error_id.empty() ? now_->error_id : objection.error_id, now_->retry_at_millis),
            kit::Tone::Danger);
    parts.action = {.label = Loc("name_object_send"),
                    .run = [this] { Act([](const Controller& c) { c.sendObjection(); }); },
                    .enabled = objection.can_send && enabled,
                    .busy = now_->working};
    parts.canLeave = enabled;
    objection_.Show(root(), context(), std::move(parts),
                    [this] { Act([](const Controller& c) { c.closeObjection(); }); });
  }

  // ---- the claim with X ----

  void DrawClaim() {
    const std::string step = now_ ? now_->step_id : std::string{};
    if (step.empty()) {
      claim_.Close();
      return;
    }
    SheetParts parts{.title = Loc("name_claim_x")};
    if (step == urnet::SidecarNameStepBrowser) {
      parts.title = Loc("name_x_browser");
      parts.items.push_back(WordsItem("browser", Loc("name_x_browser_line")));
      parts.action = {.label = Loc("name_x_open_again"), .run = [url = now_->browser_url] { OpenLink(url); }, .plain = true};
    } else if (step == urnet::SidecarNameStepChecking) {
      parts.items.push_back({.key = "checking", .part = kit::ProgressLines{.activity = Loc("name_x_checking")}});
    } else if (step == urnet::SidecarNameStepOffer || step == urnet::SidecarNameStepClaiming) {
      if (now_->offer) AddOffer(parts, *now_->offer, step == urnet::SidecarNameStepClaiming);
    } else {
      AddConsent(parts, step == urnet::SidecarNameStepOpening);
    }
    AddSaid(parts.foot, "error", NameErrorWords(now_->error_id, now_->retry_at_millis), kit::Tone::Danger);
    claim_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeClaim(); }); });
  }

  void AddConsent(SheetParts& parts, bool opening) {
    parts.title = Loc("name_x_title");
    const auto part = [&](const char* title, std::initializer_list<const char*> lines) {
      parts.items.push_back({.key = title, .part = kit::SectionTitle{Loc(title)}});
      for (const char* line : lines) parts.items.push_back(WordsItem(line, Loc(line)));
    };
    part("name_x_learns_title", {"name_x_learns"});
    part("name_x_kept_title", {"name_x_kept", "name_x_posts"});
    part("name_x_moves_title", {"name_x_moves"});
    parts.items.push_back(NoteItem("not-yet", Loc("name_x_not_yet")));
    parts.action = {.label = Loc("name_x_continue"),
                    .run = [this] { Act([](const Controller& c) { c.continueToX(); }); },
                    .enabled = !opening,
                    .busy = opening,
                    .agrees = true};
    parts.asked = "x";
  }

  void AddOffer(SheetParts& parts, const urnet::SidecarNameOffer& offer, bool claiming) {
    parts.items.push_back(
        {.key = "handle", .part = kit::Words{NameText(offer.handle), kit::WordsUse::Heading}});
    if (offer.name.empty() && offer.outcome_id == "no") {
      parts.items.push_back(WordsItem("outcome", Say("name_offer_no_name", InSentence(offer.handle))));
    } else if (const char* key = NameOfferKey(offer.outcome_id)) {
      parts.items.push_back(WordsItem("outcome", Say(key, InSentence(offer.name), DateIn(offer.move_at_millis))));
    }
    if (const hstring why = NameReasonWords(offer.reason_id, offer.retry_at_millis); !why.empty()) {
      parts.items.push_back(WordsItem("why", why));
    }
    if (!offer.current_name.empty()) {
      parts.items.push_back(WordsItem("gives-up", Say("name_offer_gives_up", InSentence(offer.current_name))));
    }
    if (offer.can_claim_by_rights) {
      parts.items.push_back({.key = "rights",
                             .part = kit::Group{{{.key = "rights",
                                                  .title = Loc("name_claim_rights"),
                                                  .supporting = Loc("name_claim_rights_line"),
                                                  .end = kit::End::Go(),
                                                  .enabled = !claiming,
                                                  .press = [this] {
                                                    Act([](const Controller& c) { c.closeClaim(); });
                                                    claim_.Close([open = context().open] { open({kNameRights, ""}); });
                                                  }}}}});
    }
    if (offer.can_claim) {
      parts.action = {.label = Say(offer.outcome_id == "person" ? "name_offer_claim_person" : "name_offer_claim",
                                   InSentence(offer.name)),
                      .run = [this, digest = offer.digest] { Act([digest](const Controller& c) { c.claim(digest); }); },
                      .enabled = !claiming,
                      .busy = claiming,
                      .agrees = true};
      parts.asked = AskedBy(offer);
    }
    parts.canLeave = !claiming;
  }

  std::optional<Snapshot> now_;
  int64_t browserVersion_ = 0;
  // what the person writes in an objection; the snapshot has none of it
  std::string text_;
  std::string links_;
  NameBox box_;
  bool hands_ = false;
  bool objects_ = false;
  int64_t fill_ = 0;
  SheetSlot claim_;
  SheetSlot handOver_;
  SheetSlot objection_;
};

Snapshot Sample() {
  Snapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.name = "sam-reed";
  sample.label_host = "k7f3q.example.net";
  sample.can_act = sample.can_claim = true;
  return sample;
}

}  // namespace

void AddName(Areas& areas) {
  areas.AddScreen(kName, MakesScreen<NameScreen>());

  const auto add = [&areas](const std::string& name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<NameScreen>(std::move(sample))});
  };
  constexpr int64_t kDay = 1'767'000'000'000;
  Snapshot sample = Sample();
  sample.address = urnet::SidecarNameAddress{.host = "sam-reed.example.net", .state_id = "off", .can_publish = true};
  add("name", sample);
  sample.can_act = sample.can_claim = false;
  add("name-member", sample);

  Snapshot claimed = Sample();
  claimed.binding_id = "x";
  claimed.handle = "@samreed";
  claimed.can_show_handle = true;
  claimed.address = urnet::SidecarNameAddress{.host = "sam-reed.example.net", .state_id = "on", .can_end = true};
  claimed.retiring = urnet::SidecarNameAddressList{{.host = "sam-old.example.net", .state_id = "retiring", .until_millis = kDay}};
  claimed.cases = urnet::SidecarNameCaseRowList{{.id = "c1",
                                                 .kind_id = "rights",
                                                 .name = "sam-reed",
                                                 .state_id = "answering",
                                                 .role_id = "holder",
                                                 .answer_by_millis = kDay,
                                                 .waits_for_answer = true}};
  add("name-claimed", claimed);

  Snapshot waiting = Sample();
  waiting.can_claim = false;
  waiting.claim = urnet::SidecarNameClaim{
      .id = "1", .name = "northwind", .state_id = "waiting", .move_at_millis = kDay, .can_cancel = true};
  add("name-waiting", waiting);

  Snapshot consent = Sample();
  consent.step_id = urnet::SidecarNameStepConsent;
  add("name-x-consent", consent);
  consent.step_id = urnet::SidecarNameStepBrowser;
  add("name-x-browser", consent);
  consent.step_id = urnet::SidecarNameStepOffer;
  consent.offer = urnet::SidecarNameOffer{.handle = "@northwind",
                                          .name = "northwind",
                                          .outcome_id = "held",
                                          .move_at_millis = kDay,
                                          .current_name = "sam-reed",
                                          .can_claim = true,
                                          .digest = "d"};
  add("name-x-offer", consent);

  Snapshot notice = Sample();
  notice.notice = urnet::SidecarNameNotice{.id = "1",
                                           .name = "sam-reed",
                                           .state_id = "waiting",
                                           .move_at_millis = kDay,
                                           .days_left = 5,
                                           .next_name = "sam-reed-2",
                                           .label_host = "k7f3q.example.net",
                                           .address_host = "sam-reed.example.net",
                                           .can_hand_over = true,
                                           .can_object = true};
  add("name-notice", notice);
  Snapshot hands = notice;
  hands.hand_over = urnet::SidecarNameHandOver{
      .name = "sam-reed", .new_name = "sam-r", .normal = "sam-r", .mail_until_millis = kDay, .can_send = true};
  add("name-hand-over", hands);
  notice.objection = urnet::SidecarNameObjection{.name = "sam-reed", .left_over = 2'000};
  add("name-objection", notice);
}

}  // namespace urnw::sidecar::account
