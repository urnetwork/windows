// Setting up a machine in the person's own cloud (DESIGN-UI.md CL1 to CL9): the cloud, the
// sign-in, what to make, where and how big with its price, the making, and what was made.
// The first step is the page; each later one opens over it.
//
// The route "CL1", with ArgumentOf({purpose, key}): one of urnet::SidecarCloudFor*, and the
// machine whose making goes on.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Compute/CloudParts.h"
#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/CloudRules.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::compute {

namespace {

using Controller = urnet::SidecarCloudSetupViewController;
using Snapshot = urnet::SidecarCloudSetupSnapshot;
using Machine = urnet::SidecarCloudMachine;

// More projects than this are searched.
constexpr int32_t kSearchFrom = 12;
constexpr char kRegion[] = "region";
constexpr char kSize[] = "size";
constexpr char kDisk[] = "disk";

// The machines that are being made, by what the page was opened for: the making goes on
// without the page, and the page finds it again. One for each shell.
struct Making {
  std::optional<uint64_t> signIn;
  std::map<std::string, std::string> keys;
};

hstring StepTitle(const std::string& step) {
  if (step == urnet::SidecarCloudSetupAccount) return Loc("cloud_step_account");
  if (step == urnet::SidecarCloudSetupKind) return Loc("cloud_step_kind");
  if (step == urnet::SidecarCloudSetupPlace) return Loc("cloud_step_place");
  if (step == urnet::SidecarCloudSetupMaking) return Loc("cloud_state_creating");
  if (step == urnet::SidecarCloudSetupDone) return Loc("done");
  return Loc("cloud_setup_title");
}

hstring MakeWords(const std::string& make) {
  if (make == urnet::SidecarCloudMakeInvite) return Loc("cloud_make_invite");
  if (make == urnet::SidecarCloudMakeCreate) return Loc("cloud_make_create");
  if (make == urnet::SidecarCloudMakeBoot) return Loc("cloud_make_boot");
  if (make == urnet::SidecarCloudMakeEnroll) return Loc("cloud_make_enroll");
  if (make == urnet::SidecarCloudMakeEvidence) return Loc("cloud_make_evidence");
  if (make == urnet::SidecarCloudMakeAdmit) return Loc("cloud_make_admit");
  return Loc("cloud_make_designate");
}

kit::End MakeEnd(const std::string& state) {
  if (state == urnet::SidecarCloudMakeDone) return kit::End::Status(kit::Dot::Good, Loc("done"));
  if (state == urnet::SidecarCloudMakeCurrent) return kit::End::Busy(Loc("cloud_state_creating"));
  if (state == urnet::SidecarCloudMakeFailed) return kit::End::Status(kit::Dot::Failed, Loc("bot_work_step_failed"));
  return {};
}

bool IsMade(const std::string& step) {
  return step == urnet::SidecarCloudSetupMaking || step == urnet::SidecarCloudSetupDone;
}
bool CanRetry(const std::optional<urnet::SidecarReadState>& read) { return read && read->can_retry; }

class CloudSetupScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  CloudSetupScreen(const ScreenContext& context, std::shared_ptr<Making> making)
      : ControllerScreen(context, Loc("cloud_setup_title")),
        making_(std::move(making)),
        pick_([this](const std::string& sheet) { return PickOf(sheet); },
              [this](const std::string&) { picks_.clear(); }),
        console_([this](const std::string& link) { Act([link](const Controller& c) { c.setConsoleLink(link); }); },
                 [this] { DrawStep(); }, [this](const std::string& key) { FocusItem(key); }) {
    const std::vector<std::string> ids = bot::IdsOf(route().argument);
    if (!ids.empty()) purpose_ = ids[0];
    page().SetMenu({{.label = Loc("cloud_machines_title"), .run = [this] { this->context().open({"CL10", ""}); }}});
    if (making_->signIn != host().signIn()) *making_ = {.signIn = host().signIn()};
    key_->Set(1 < ids.size() ? ids[1] : making_->keys[purpose_]);
  }

  void OpenController() {
    Open([purpose = purpose_, key = key_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openCloudSetupViewController(api, purpose, key->Get());
    });
  }

  void Pick(const std::string& what) {
    picks_ = what;
    DrawSheets();
  }
  // The field for the link of AWS's console.
  void HandIn() { console_.Open(); }

 protected:
  bool InnerBeside() const override { return false; }

  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (!shown_ || !shown_->can_paste_link) console_.End();
    const std::string step = shown_ ? shown_->step_id : std::string();
    if (shown_) {
      const bool isMaking = step == urnet::SidecarCloudSetupMaking && shown_->machine;
      // one that this page was opened with may not have been read yet
      if (isMaking || wasMaking_) KeepKey(isMaking ? shown_->machine->key : std::string());
      wasMaking_ = isMaking;
    }
    const bool isFirst = step.empty() || step == urnet::SidecarCloudSetupCloud;
    std::vector<kit::Item> first;
    if (isFirst && shown_) AddNotice(first);
    if (shown_ && shown_->missing_id == urnet::SidecarCloudMissingTestVersion) {
      first.push_back(MessageItem("test-version", Loc("cloud_setup_test_version")));
    } else {
      first.push_back(ReadItem(snapshot, Words()));
      if (shown_ && HasContent(*shown_)) AddClouds(first);
    }
    Show(std::move(first));
    if (isFirst) {
      CloseInner();
    } else {
      OpenInner(step, StepTitle(step), [this] { StepBack(); });
      DrawStep();
      inner().SetFoot(FootOf(step));
    }
    if (step != urnet::SidecarCloudSetupPlace || !shown_->act_id.empty()) picks_.clear();
    DrawSheets();
  }

 private:
  using Items = std::vector<kit::Item>;

  static ReadWords Words() {
    const std::wstring failed{Loc("cloud_setup_unavailable")};
    return {.empty = failed,
            .failed = failed,
            .unavailable = failed,
            .notAllowed = std::wstring(Loc("cloud_setup_not_here"))};
  }

  const urnet::SidecarCloudChoice& Choice() const {
    static const urnet::SidecarCloudChoice kNone;
    return shown_->choice ? *shown_->choice : kNone;
  }
  // What the chosen cloud offers, null for none.
  const urnet::SidecarCloudOffer* Offer() const {
    for (const auto& offer : ValuesOf(shown_->offers)) {
      if (offer.cloud_id == Choice().cloud_id) return &offer;
    }
    return nullptr;
  }

  void DrawSheets() {
    const bool needsTiers = shown_ && shown_->needs_tiers;
    if (needsTiers) pick_.Show(root(), context(), "");
    // who can read what runs there comes once before the first machine
    const bool explains = tiers_.Show(
        root(), context(), needsTiers, [this] { Act([](const Controller& c) { c.cancelCreate(); }); },
        [this] { DrawSheets(); });
    if (!explains) pick_.Show(root(), context(), picks_);
  }

  void KeepKey(const std::string& key) {
    making_->keys[purpose_] = key;
    key_->Set(key);
  }

  void StepBack() {
    if (shown_ && shown_->can_go_back) {
      Act([](const Controller& c) { c.back(); });
    } else {
      context().back();
    }
  }

  // Drawn again by what the person does in it, too.
  void DrawStep() {
    if (shown_) ShowInner(StepItems(shown_->step_id));
  }

  // What came of an act, and under it what a delete left in the person's cloud.
  void AddNotice(Items& items) {
    const Snapshot& now = *shown_;
    if (!now.notice_id.empty()) items.push_back(NoticeOf(now));
    AddLeft(items, ValuesOf(now.left), false, now.left_cloud_id);
  }
  kit::Item NoticeOf(const Snapshot& now) {
    const bool isDeleted = now.notice_id == urnet::SidecarCloudSetupNoticeDeleted;
    const std::string& cloud = now.left_cloud_id.empty() ? Choice().cloud_id : now.left_cloud_id;
    const hstring words = isDeleted                                                ? Loc("cloud_notice_deleted")
                          : now.notice_id == urnet::SidecarCloudSetupNoticeCheck ? Loc("storage_act_check")
                                                                                 : CloudErrorWords(now.notice_error_id,
                                                                                                   now.notice_text,
                                                                                                   cloud);
    return bot::NoticeItem("notice", words, isDeleted ? kit::Tone::Neutral : kit::Tone::Danger,
                           [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
  }

  Items StepItems(const std::string& step) {
    Items items;
    AddNotice(items);
    // a machine that is made shows, whatever became of the list of clouds
    if (IsMade(step)) {
      AddMade(items, step);
      return items;
    }
    items.push_back(ReadItem(&*shown_, Words()));
    if (!HasContent(*shown_)) return items;
    if (step == urnet::SidecarCloudSetupAccount) {
      AddAccount(items);
    } else if (step == urnet::SidecarCloudSetupKind) {
      AddKinds(items);
    } else if (step == urnet::SidecarCloudSetupPlace) {
      AddPlace(items);
    }
    return items;
  }

  // The one act of the step. The place's stands in the page, under the price it agrees to.
  std::vector<kit::Action> FootOf(const std::string& step) {
    const Snapshot& now = *shown_;
    const auto run = [this](void (Controller::*act)() const) {
      return [this, act] { Act([act](const Controller& c) { (c.*act)(); }); };
    };
    if (step == urnet::SidecarCloudSetupAccount) {
      if (now.act_id == urnet::SidecarCloudSetupActSignIn) {
        return {{.label = Loc("cancel"), .run = run(&Controller::cancelSignIn), .plain = true}};
      }
      if (now.projects_in) return {};
      if (!now.account_name.empty()) return {{.label = Loc("continue_txt"), .run = run(&Controller::next)}};
      return {{.label = Loc("cloud_step_account"), .run = run(&Controller::signIn), .enabled = now.can_sign_in}};
    }
    if (step == urnet::SidecarCloudSetupKind) {
      return {{.label = Loc("continue_txt"),
               .run = run(&Controller::next),
               .enabled = !Choice().kind_id.empty()}};
    }
    if (step == urnet::SidecarCloudSetupMaking) {
      const CloudMakingFoot foot = CloudMakingFootOf(
          now.act_id == urnet::SidecarCloudSetupActSignIn,
          now.machine && now.machine->state_id == urnet::SidecarCloudMachineFailed, now.can_try_again, now.signs_in_first);
      if (foot.cancels) return {{.label = Loc("cancel"), .run = run(&Controller::cancelSignIn), .plain = true}};
      if (!foot.deletes) return {};
      std::vector<kit::Action> acts;
      // it goes on by itself once the person signed in
      if (foot.again) acts.push_back({.label = Loc(foot.again), .run = run(&Controller::tryAgain)});
      acts.push_back({.label = Loc("cloud_delete_made"),
                      .run = run(&Controller::deleteMade),
                      .danger = true,
                      .busy = now.act_id == urnet::SidecarCloudSetupActDelete});
      return acts;
    }
    if (step != urnet::SidecarCloudSetupDone) return {};
    std::vector<kit::Action> acts;
    if ((now.machine && now.machine->holds_store) || Choice().store_on) {
      // it can hold the storage now, and what this network keeps moves there
      acts.push_back({.label = Loc("storage_move_title"), .run = [this] {
                        context().follow(Section::Account, {{"ST3", ""}, {"ST7", storage::kMoveToDevice}});
                      }});
    }
    acts.push_back({.label = Loc("done"), .run = [this] { context().back(); }});
    return acts;
  }

  // ---- the cloud ----

  void AddClouds(Items& items) {
    for (const auto& offer : ValuesOf(shown_->offers)) {
      std::vector<hstring> kinds;
      bool hasEnclaves = false;
      for (const auto& kind : ValuesOf(offer.kinds)) {
        kinds.push_back(CloudKindWords(kind.id));
        hasEnclaves |= kind.id != urnet::SidecarCloudKindIndexer;
      }
      kit::Row row{.key = offer.cloud_id, .title = CloudName(offer.cloud_id), .supporting = FactsLine(kinds)};
      row.end = kit::End::Go();
      row.press = [this, id = offer.cloud_id] { Act([id](const Controller& c) { c.chooseCloud(id); }); };
      items.push_back({.key = "cloud-" + offer.cloud_id, .part = kit::Group{{std::move(row)}}});
      std::wstring about;
      if (hasEnclaves && offer.cloud_id == urnet::SidecarCloudAmazon) {
        about += std::wstring(Loc("cloud_aws_enclave_regions")) + L" ";
      }
      about += std::wstring(CloudBills(offer.cloud_id)) + L" " + std::wstring(CloudSignIn(offer.cloud_id));
      items.push_back({.key = "about-" + offer.cloud_id, .part = kit::Note{hstring(about)}});
    }
  }

  // ---- the account ----

  // What Google will ask for, then the projects of the account.
  void AddAccount(Items& items) {
    const Snapshot& now = *shown_;
    if (now.projects_in) {
      AddProjects(items);
    } else if (!now.account_name.empty()) {
      kit::Row account{.key = "account", .title = NameText(now.account_name), .supporting = Loc("cloud_project")};
      account.end = kit::End::Act({.label = Loc("change"), .run = [this] {
                                     Act([](const Controller& c) { c.signIn(); });
                                   }});
      items.push_back({.key = "account", .part = kit::Group{{std::move(account)}}});
    } else {
      items.push_back({.key = "asks", .part = kit::Words{Loc("cloud_google_asks")}});
      items.push_back({.key = "keeps", .part = kit::Note{Loc("cloud_key_keeps")}});
    }
    if (now.sign_in_page_id != urnet::SidecarSignInPageNone) {
      items.push_back(SignInPageItem([this] { Act([](const Controller& c) { c.openSignInPageAgain(); }); }));
    } else if (!now.projects_in && !now.can_sign_in) {
      items.push_back(MessageItem("browser", Loc("cloud_error_no_browser")));
    }
    AddNotes(items, {CloudSignIn(Choice().cloud_id), CloudBills(Choice().cloud_id)});
  }

  void AddProjects(Items& items) {
    const Snapshot& now = *shown_;
    if (kSearchFrom < now.project_count || !now.project_search.empty()) {
      kit::Search search{.name = Loc("cloud_project_search"), .query = winrt::to_hstring(now.project_search)};
      search.changed = [this](std::string text) { Act([text](const Controller& c) { c.searchProjects(text); }); };
      items.push_back({.key = "search", .part = std::move(search)});
    }
    const auto& projects = ValuesOf(now.projects);
    if (projects.empty()) {
      items.push_back(MessageItem(
          "none", now.project_search.empty() ? Loc("cloud_projects_none") : Loc("cloud_projects_no_match")));
      return;
    }
    const bool isIdle = now.act_id.empty();
    kit::Group group;
    for (const auto& project : projects) {
      kit::Row row{.key = "project-" + project.id, .title = NameText(project.name.empty() ? project.id : project.name)};
      if (project.billing_off) {
        row.supporting = Loc("cloud_project_no_billing");
      } else if (!project.name.empty() && project.name != project.id) {
        row.supporting = NameText(project.id);
      }
      if (isIdle) row.end = kit::End::Go();
      row.enabled = isIdle && !project.billing_off;
      row.press = [this, id = project.id] { Act([id](const Controller& c) { c.chooseProject(id); }); };
      group.rows.push_back(std::move(row));
    }
    const bool hasMore = group.rows.size() < static_cast<size_t>(now.project_count);
    items.push_back({.key = "projects", .part = std::move(group)});
    if (hasMore) items.push_back({.key = "more", .part = kit::Note{Loc("cloud_projects_more")}});
  }

  // ---- what to make ----

  void AddKinds(Items& items) {
    const urnet::SidecarCloudOffer* offer = Offer();
    if (!offer) return;
    kit::Group group;
    for (const auto& kind : ValuesOf(offer->kinds)) {
      kit::Row row{.key = kind.id,
                   .title = CloudKindWords(kind.id),
                   .whole = true,
                   .supporting = CloudSees(kind.id, offer->cloud_id)};
      row.end = kit::End::Choice(kind.id == Choice().kind_id);
      row.press = [this, id = kind.id] { Act([id](const Controller& c) { c.chooseKind(id); }); };
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "kinds", .part = std::move(group)});
    const std::string& kind = Choice().kind_id;
    if (!shown_->can_hold_store || kind.empty() || kind == urnet::SidecarCloudKindAgentsEnclave) return;
    kit::Row store{.key = "store",
                   .title = Loc("cloud_store_switch"),
                   .whole = true,
                   .supporting = Loc("cloud_store_line")};
    store.end = kit::End::Switch(Choice().store_on,
                                 [this](bool on) { Act([on](const Controller& c) { c.setStoreOn(on); }); });
    items.push_back({.key = "store", .part = kit::Group{{std::move(store)}}});
  }

  // ---- where and how big ----

  void AddPlace(Items& items) {
    const Snapshot& now = *shown_;
    const urnet::SidecarCloudChoice& choice = Choice();
    const bool isIdle = now.act_id.empty();
    const auto row = [this, isIdle](const char* what, const hstring& title, const hstring& value) {
      kit::Row row{.key = what, .title = title, .end = kit::End::Go(value), .enabled = isIdle};
      row.press = [this, what] { Pick(what); };
      return row;
    };
    kit::Group group{{row(kRegion, Loc("cloud_region"),
                          choice.region_id.empty() ? Loc("cloud_choose") : NameText(choice.region_id)),
                      row(kSize, Loc("storage_move_size"), CloudSize(choice.size_id)),
                      row(kDisk, Loc("cloud_disk"), CloudDisk(choice.disk_gib))}};
    for (const auto& region : ValuesOf(now.regions)) {
      if (region.id == choice.region_id) group.rows.front().supporting = RegionFacts(region);
    }
    items.push_back({.key = "place", .part = std::move(group)});
    const bool isAmazon = choice.cloud_id == urnet::SidecarCloudAmazon;
    AddNotes(items, {CloudLabel(choice.kind_id, choice.cloud_id, now.price ? now.price->confidential_id : ""),
                     CloudBills(choice.cloud_id), isAmazon ? CloudSignIn(choice.cloud_id) : hstring{}});
    if (now.price) AddPriceParts(items, *now.price);
    items.push_back({.key = "price", .part = kit::Words{PriceWords()}});
    if (const hstring day = now.price ? PriceDay(*now.price, choice.cloud_id) : hstring{}; !day.empty()) {
      items.push_back({.key = "price-day", .part = kit::Note{day}});
    }
    kit::Action act{.label = Loc("create"), .enabled = now.price.has_value(), .busy = !isIdle};
    if (now.price) {
      act.run = [this, version = now.price->version] { Act([version](const Controller& c) { c.create(version); }); };
    } else if (CanRetry(now.price_read)) {
      act = {.label = Loc("retry"), .run = [this] { Act([](const Controller& c) { c.refreshPrice(); }); }};
    }
    items.push_back({.key = "create", .part = kit::Actions{{std::move(act)}, true}});
  }

  hstring PriceWords() const {
    const Snapshot& now = *shown_;
    const std::wstring cloud = InSentence(CloudName(Choice().cloud_id));
    if (now.price) {
      const std::wstring money = InSentence(CloudMoney(now.price->monthly_micros));
      return now.account_name.empty() ? Say("cloud_price_about", money, cloud)
                                      : Say("cloud_price_billed_to", money, cloud, InSentence(now.account_name));
    }
    if (now.price_read && !now.price_read->error_id.empty()) {
      return CloudErrorWords(now.price_read->error_id, "", Choice().cloud_id);
    }
    if (CanRetry(now.price_read)) return Loc("cloud_price_unread");
    return Choice().region_id.empty() ? Loc("cloud_price_needs_region") : Loc("cloud_price_reading");
  }

  SheetParts PickOf(const std::string& what) {
    const Snapshot& now = *shown_;
    const urnet::SidecarCloudChoice& choice = Choice();
    const auto taking = [this](auto take) {
      return [this, take](const std::string& key) {
        Act([take, key](const Controller& c) { take(c, key); });
        Pick("");
      };
    };
    if (what == kSize) {
      const urnet::SidecarCloudOffer* offer = Offer();
      return PickSheet(Loc("storage_move_size"),
                       SizePicks(offer ? ValuesOf(offer->size_ids) : std::vector<std::string>{}, choice.size_id),
                       taking([](const Controller& c, const std::string& key) { c.chooseSize(key); }));
    }
    if (what == kDisk) {
      return PickSheet(Loc("cloud_disk"),
                       DiskPicks(CloudDisks(choice.disk_gib, urnet::SidecarCloudDiskMinGib), choice.disk_gib),
                       taking([](const Controller& c, const std::string& key) { c.setDiskGib(std::stoll(key)); }));
    }
    std::vector<CloudPick> picks;
    bool isCompared = false;
    for (const auto& region : ValuesOf(now.regions)) {
      picks.push_back({region.id, NameText(region.id), RegionFacts(region), region.id == choice.region_id});
      isCompared |= region.hour_nano_usd != 0;
    }
    SheetParts sheet = PickSheet(Loc("cloud_region"), picks,
                                 taking([](const Controller& c, const std::string& key) { c.chooseRegion(key); }));
    if (!now.can_compare || isCompared) return sheet;
    // it asks each region for its time, which the cloud sees: it says so and waits
    const bool isFailed = now.regions_read && (!now.regions_read->error_id.empty() || now.regions_read->can_retry);
    sheet.foot.push_back({.key = "compare",
                          .part = kit::Note{isFailed ? Loc("cloud_region_unavailable")
                                                     : Loc("cloud_region_connection")}});
    sheet.action = {.label = Loc("cloud_region_compare"),
                    .run = [this] { Act([](const Controller& c) { c.compareRegions(); }); },
                    .busy = now.comparing};
    return sheet;
  }

  // ---- the making, and what was made ----

  void AddMade(Items& items, const std::string& step) {
    const Snapshot& now = *shown_;
    if (!now.machine) {
      items.push_back(MessageItem("waits", Loc("cloud_state_creating")));
      return;
    }
    const Machine& machine = *now.machine;
    if (now.waits_for_console) {
      console_.AddTo(items, now.can_paste_link, now.link_error_id,
                     kit::Action{.label = Loc("cloud_console_open_again"),
                                 .run = [this] { Act([](const Controller& c) { c.openConsoleAgain(); }); }});
    } else if (now.sign_in_page_id != urnet::SidecarSignInPageNone) {
      items.push_back(SignInPageItem([this] { Act([](const Controller& c) { c.openSignInPageAgain(); }); }));
    }
    if (now.waits_for_approval) {
      kit::Attention approval{.title = Loc("cloud_waits_approval")};
      approval.actions.push_back(
          {.label = Loc("other_device_review"), .run = [this] { context().open({"needs_you", ""}); }});
      items.push_back({.key = "approval", .part = std::move(approval)});
    }
    if (machine.state_id == urnet::SidecarCloudMachineFailed) {
      AddSaid(items, "failed", CloudErrorWords(machine.error_id, machine.error_text, machine.cloud_id),
              kit::Tone::Danger);
    }
    const bool isDone = step == urnet::SidecarCloudSetupDone;
    if (!isDone) {
      kit::Group steps;
      for (const auto& make : ValuesOf(now.makes)) {
        steps.rows.push_back({.key = "step-" + make.id, .title = MakeWords(make.id), .end = MakeEnd(make.state_id)});
      }
      if (!steps.rows.empty()) items.push_back({.key = "steps", .part = std::move(steps)});
    }
    items.push_back({.key = "machine", .part = CloudFacts(machine, true)});
    if (isDone) {
      kit::Row manage{.key = "manage", .title = Loc("site_manage"), .end = kit::End::Go()};
      manage.press = [this, key = machine.key] { context().open({"CL10", key}); };
      items.push_back({.key = "manage", .part = kit::Group{{std::move(manage)}}});
      AddNotes(items, {Loc("cloud_key_keeps"), CloudBills(machine.cloud_id)});
    } else if (!now.act_id.empty() && now.act_id != urnet::SidecarCloudSetupActSignIn) {
      AddNotes(items, {Loc("cloud_making_goes_on")});
    }
  }

  static void AddNotes(Items& items, const std::vector<hstring>& notes) {
    for (size_t i = 0; i < notes.size(); ++i) {
      if (!notes[i].empty()) items.push_back({.key = "note-" + std::to_string(i), .part = kit::Note{notes[i]}});
    }
  }

  const std::shared_ptr<Making> making_;
  // read by the next controller, off this thread
  const std::shared_ptr<bot::KeptText> key_ = std::make_shared<bot::KeptText>();
  std::string purpose_;
  bool wasMaking_ = false;
  std::optional<Snapshot> shown_;
  std::string picks_;
  bot::OneSheet pick_;
  bot::TiersOverAct tiers_;
  ConsoleWait console_;
};

// ---- previews ------------------------------------------------------------------

urnet::SidecarCloudOffer SampleOffer(const char* cloud, std::vector<std::string> regions,
                                     std::vector<std::string> sizes) {
  urnet::SidecarCloudOffer offer;
  offer.cloud_id = cloud;
  offer.kinds.emplace();
  for (const char* const id : {urnet::SidecarCloudKindIndexer, urnet::SidecarCloudKindIndexerEnclave,
                               urnet::SidecarCloudKindAgentsEnclave}) {
    urnet::SidecarCloudKind kind;
    kind.id = id;
    kind.region_ids = regions;
    offer.kinds->push_back(std::move(kind));
  }
  offer.size_ids = std::move(sizes);
  return offer;
}

Snapshot SampleStep(const char* step) {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.step_id = step;
  now.can_go_back = step != std::string_view(urnet::SidecarCloudSetupCloud);
  now.offers = {SampleOffer(urnet::SidecarCloudGoogle, {"us-central1", "europe-west4"}, {"cpu-2", "cpu-4", "cpu-8"}),
                SampleOffer(urnet::SidecarCloudAmazon, {"us-east-2", "eu-west-1"}, {"cpu-2", "cpu-4"})};
  now.choice.emplace();
  now.choice->cloud_id = urnet::SidecarCloudGoogle;
  now.choice->kind_id = urnet::SidecarCloudKindIndexerEnclave;
  now.choice->size_id = "cpu-2";
  now.choice->disk_gib = 50;
  now.can_sign_in = now.can_hold_store = true;
  return now;
}

Snapshot SampleProjects() {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupAccount);
  now.projects_in = true;
  now.projects = {{"harbor-mail-4821", "Harbor mail", false}, {"old-tests", "Old tests", true}, {"scratch", "", false}};
  now.project_count = 3;
  return now;
}

Snapshot SamplePlace() {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupPlace);
  now.account_name = "Harbor mail";
  now.regions = {{"us-central1", 71'000'000, 118'400, false}, {"europe-west4", 78'000'000, 23'400, true}};
  now.choice->region_id = "europe-west4";
  now.price.emplace();
  now.price->version = 1;
  now.price->monthly_micros = 61'200'000;
  now.price->machine_micros = 49'800'000;
  now.price->disk_micros = 5'100'000;
  now.price->boot_disk_micros = 1'000'000;
  now.price->address_micros = 5'300'000;
  now.price->prices_date = "2026-12-24";
  now.price->confidential_id = "tdx";
  return now;
}

// A build that isn't a release.
Snapshot SampleTestVersion() {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupCloud);
  now.read = SampleRead(urnet::SidecarReadEmpty);
  now.offers.reset();
  now.missing_id = urnet::SidecarCloudMissingTestVersion;
  return now;
}

// What was made is deleted, and the cloud kept some of it.
Snapshot SampleAfterDelete() {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupCloud);
  now.notice_id = urnet::SidecarCloudSetupNoticeDeleted;
  now.left = SampleLeft();
  now.left_cloud_id = urnet::SidecarCloudGoogle;
  return now;
}

Snapshot SampleRegions() {
  Snapshot now = SamplePlace();
  for (auto& region : *now.regions) region.hour_nano_usd = region.round_trip_micros = 0;
  now.can_compare = true;
  now.choice->region_id.clear();
  now.price.reset();
  return now;
}

Machine SampleMachine(const char* state) {
  Machine machine;
  machine.key = "m1";
  machine.cloud_id = urnet::SidecarCloudGoogle;
  machine.account_name = "Harbor mail";
  machine.region_id = "europe-west4";
  machine.kind_id = urnet::SidecarCloudKindIndexerEnclave;
  machine.size_id = "cpu-2";
  machine.disk_byte_count = int64_t{50} << 30;
  machine.state_id = state;
  machine.monthly_micros = 61'200'000;
  return machine;
}

Snapshot SampleMaking(bool isFailed) {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupMaking);
  now.can_go_back = false;
  now.machine = SampleMachine(isFailed ? urnet::SidecarCloudMachineFailed : urnet::SidecarCloudMachineCreating);
  const char* const wait = urnet::SidecarCloudMakeWaiting;
  now.makes = {{urnet::SidecarCloudMakeInvite, urnet::SidecarCloudMakeDone},
               {urnet::SidecarCloudMakeCreate, urnet::SidecarCloudMakeDone},
               {urnet::SidecarCloudMakeBoot, isFailed ? urnet::SidecarCloudMakeFailed : urnet::SidecarCloudMakeDone},
               {urnet::SidecarCloudMakeEnroll, isFailed ? wait : urnet::SidecarCloudMakeCurrent},
               {urnet::SidecarCloudMakeEvidence, wait},
               {urnet::SidecarCloudMakeAdmit, wait},
               {urnet::SidecarCloudMakeDesignate, wait}};
  if (isFailed) {
    now.machine->error_text = "The image could not be started.";
    now.can_try_again = true;
  } else {
    now.act_id = urnet::SidecarCloudSetupActCreate;
    now.waits_for_approval = true;
  }
  return now;
}

// AWS's console waits for the person, who may have handed in another link.
Snapshot SampleConsole(const char* linkError) {
  Snapshot now = SampleMaking(false);
  now.choice->cloud_id = now.machine->cloud_id = urnet::SidecarCloudAmazon;
  now.machine->account_name = "123456789012";
  now.machine->region_id = "us-east-2";
  now.waits_for_approval = false;
  now.waits_for_console = now.can_paste_link = true;
  now.link_error_id = linkError;
  return now;
}

Snapshot SampleDone() {
  Snapshot now = SampleStep(urnet::SidecarCloudSetupDone);
  now.can_go_back = false;
  now.machine = SampleMachine(urnet::SidecarCloudMachineRunning);
  now.machine->holds_store = true;
  return now;
}

}  // namespace

void AddCloudSetup(Areas& areas) {
  const auto making = std::make_shared<Making>();
  areas.AddScreen("CL1", [making](const ScreenContext& context) {
    auto screen = std::make_shared<CloudSetupScreen>(context, making);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const char* pick = "") {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [sample = std::move(sample), pick](const ScreenContext& context) {
                              auto screen = std::make_shared<CloudSetupScreen>(context, std::make_shared<Making>());
                              screen->ShowSample(sample);
                              if (*pick) screen->Pick(pick);
                              return screen;
                            }});
  };
  add("account.cloud", SampleStep(urnet::SidecarCloudSetupCloud));
  add("account.cloud-sign-in", SampleStep(urnet::SidecarCloudSetupAccount));
  Snapshot browser = SampleStep(urnet::SidecarCloudSetupAccount);
  browser.act_id = urnet::SidecarCloudSetupActSignIn;
  browser.sign_in_page_id = urnet::SidecarSignInPageOpened;
  add("account.cloud-browser", browser);
  add("account.cloud-projects", SampleProjects());
  add("account.cloud-kind", SampleStep(urnet::SidecarCloudSetupKind));
  add("account.cloud-place", SamplePlace());
  add("account.cloud-regions", SampleRegions(), kRegion);
  add("account.cloud-making", SampleMaking(false));
  add("account.cloud-failed", SampleMaking(true));
  // Google ended the sign-in in the middle of it, and then its page is open
  Snapshot ended = SampleMaking(true);
  ended.machine->error_id = urnet::SidecarCloudErrorSignInEnded;
  ended.signs_in_first = true;
  add("account.cloud-failed-signed-out", ended);
  ended.act_id = urnet::SidecarCloudSetupActSignIn;
  ended.sign_in_page_id = urnet::SidecarSignInPageOpened;
  add("account.cloud-failed-browser", ended);
  add("account.cloud-done", SampleDone());
  add("account.cloud-test-version", SampleTestVersion());
  add("account.cloud-deleted-left", SampleAfterDelete());
  add("account.cloud-console", SampleConsole(""));
  areas.AddPreview("account.cloud-console-link",
                   {.section = Section::Account, .detail = [](const ScreenContext& context) {
                      auto screen = std::make_shared<CloudSetupScreen>(context, std::make_shared<Making>());
                      screen->ShowSample(SampleConsole(urnet::SidecarCloudErrorConsoleLink));
                      screen->HandIn();
                      return screen;
                    }});
}

}  // namespace urnw::sidecar::compute
