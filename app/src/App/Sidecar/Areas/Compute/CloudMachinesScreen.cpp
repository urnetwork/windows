// The machines in the person's own cloud that this device manages (DESIGN-UI.md CL10). One
// opens beside the list: how it stands, what it costs, and starting, stopping, resizing and
// deleting it.
//
// The route "CL10", with the key of the one to open, "" for the list.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Compute/CloudParts.h"
#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Core/CloudRules.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::compute {

namespace {

using Controller = urnet::SidecarCloudMachinesViewController;
using Snapshot = urnet::SidecarCloudMachinesSnapshot;
using Machine = urnet::SidecarCloudMachine;

constexpr char kSize[] = "size";
constexpr char kDisk[] = "disk";
constexpr char kDelete[] = "delete";
// the person deleted it in the cloud's own console
constexpr char kRemoved[] = "removed";

class CloudMachinesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit CloudMachinesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("cloud_machines_title")),
        sheet_([this](const std::string& what) { return SheetOf(what); },
               [this](const std::string&) { ShowSheet(""); }),
        console_([this](const std::string& link) { Act([link](const Controller& c) { c.setConsoleLink(link); }); },
                 [this] { DrawPages(); }, [this](const std::string& key) { FocusItem(key); }) {
    openKey_->Set(route().argument);
  }

  void OpenController() {
    Open(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openCloudMachinesViewController(api);
        },
        [key = openKey_](const Controller& controller) {
          if (const std::string open = key->Get(); !open.empty()) controller.open(open);
        });
  }

  // `key`: an enclave of the list that was never finished, "" for the machine that is open.
  void ShowSheet(const std::string& what, const std::string& key = "") {
    // the yes to the network's store is said anew each time
    withStore_ = false;
    asked_ = what;
    askedKey_ = key;
    DrawSheet();
  }
  // The field for the link of AWS's console.
  void HandIn() { console_.Open(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_) openKey_->Set(shown_->machine_key);
    if (!shown_ || !shown_->can_paste_link) console_.End();
    DrawPages();
    DrawSheet();
  }

 private:
  using Items = std::vector<kit::Item>;

  void DrawPages() {
    DrawList();
    if (!shown_ || shown_->machine_key.empty() || Unfinished(shown_->machine_key)) {
      if (askedKey_.empty()) asked_.clear();
      CloseInner();
    } else {
      DrawMachine();
    }
  }

  // What came of an act, and under it what a delete left in the person's cloud. That stays
  // until they do something else: a part of it may go on costing money.
  void AddNotice(Items& items, const std::string& cloud) {
    const Snapshot& now = *shown_;
    if (!now.notice_id.empty()) items.push_back(NoticeOf(now.left_cloud_id.empty() ? cloud : now.left_cloud_id));
    AddLeft(items, ValuesOf(now.left), now.left_indexer, now.left_cloud_id);
  }
  kit::Item NoticeOf(const std::string& cloud) {
    const std::string& id = shown_->notice_id;
    hstring words;
    kit::Tone tone = kit::Tone::Neutral;
    if (id == urnet::SidecarCloudMachineNoticeSignedIn) {
      words = Loc("cloud_notice_signed_in");
    } else if (id == urnet::SidecarCloudMachineNoticeResized) {
      words = Loc("cloud_notice_resized");
    } else if (id == urnet::SidecarCloudMachineNoticeDeleted) {
      words = Loc("cloud_notice_deleted");
    } else if (id == urnet::SidecarCloudMachineNoticeForgotten) {
      words = Loc("cloud_forget_done");
    } else {
      tone = kit::Tone::Danger;
      words = id == urnet::SidecarCloudMachineNoticeCheck
                  ? Loc("storage_act_check")
                  : CloudErrorWords(shown_->notice_error_id, shown_->notice_text, cloud);
    }
    return bot::NoticeItem("notice", words, tone,
                           [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
  }

  bool IsPaged() const { return shown_->sign_in_page_id != urnet::SidecarSignInPageNone; }
  // The sign-in is in the person's browser: AWS's comes back by a link, any other by itself.
  void AddSignInPage(Items& items) {
    const std::function<void()> again = [this] { Act([](const Controller& c) { c.openSignInPageAgain(); }); };
    if (shown_->can_paste_link) {
      console_.AddTo(items, true, shown_->link_error_id,
                     IsPaged() ? std::optional(OpenSignInPageAgain(again)) : std::nullopt);
    } else if (IsPaged()) {
      items.push_back(SignInPageItem(again));
    }
  }
  kit::Action CancelSignIn() {
    return {.label = Loc("cancel"),
            .run = [this] { Act([](const Controller& c) { c.cancelSignIn(); }); },
            .plain = true};
  }

  // ---- an enclave that was never finished ----

  // One of the list, by its key, or null.
  const Machine* Unfinished(const std::string& key) const {
    if (key.empty()) return nullptr;
    for (const Machine& machine : ValuesOf(shown_->machines)) {
      if (machine.key == key) return machine.is_unfinished ? &machine : nullptr;
    }
    return nullptr;
  }

  // The app was closed while it was made. What it may cost, and its Delete, until it is gone.
  void AddUnfinished(Items& items, const Machine& machine) {
    const Snapshot& now = *shown_;
    const bool isOpen = now.machine_key == machine.key;
    const bool isIdle = now.act_id.empty();
    // the read after a refused delete may succeed, and then only the notice still has it
    const bool refusedForSignIn = CloudAsksSignIn(now.notice_error_id);
    const bool asksSignIn =
        isOpen && now.act_id != urnet::SidecarCloudMachineActDelete && (now.needs_sign_in || refusedForSignIn);
    // the card says the rest of them itself
    if (isOpen && (!refusedForSignIn || CloudSaysWhySignIn(now.notice_error_id))) AddNotice(items, machine.cloud_id);
    const std::wstring cloud = InSentence(CloudName(machine.cloud_id));
    std::wstring text{asksSignIn ? Say("cloud_unfinished_signin", cloud) : Say("cloud_unfinished_line", cloud)};
    text += L"\n" + FactsLine({CloudKindWords(machine.kind_id), NameText(machine.region_id),
                               NameText(machine.account_name)});
    kit::Attention card{.title = Loc("cloud_unfinished_title"), .text = hstring{text}};
    const bool isPaged = isOpen && IsPaged() && !now.can_paste_link;
    if (isPaged) card.text = card.text + L"\n" + Loc("sign_in_finish_in_browser");
    if (asksSignIn) {
      card.actions.push_back(
          {.label = Loc("cloud_sign_in_here"),
           .run = [this, key = machine.key] { Act([key](const Controller& c) { c.signInHere(key); }); },
           .enabled = isIdle,
           .busy = now.act_id == urnet::SidecarCloudMachineActSignIn});
    } else {
      card.actions.push_back({.label = Loc("delete"),
                              .run = [this, key = machine.key] { ShowSheet(kDelete, key); },
                              .danger = true,
                              .enabled = isIdle,
                              .busy = isOpen && now.act_id == urnet::SidecarCloudMachineActDelete});
    }
    if (isPaged) {
      card.actions.push_back(
          OpenSignInPageAgain([this] { Act([](const Controller& c) { c.openSignInPageAgain(); }); }));
    }
    if (isOpen && now.can_delete_removed) {
      card.actions.push_back({.label = Loc("cloud_deleted_in_console"),
                              .run = [this, key = machine.key] { ShowSheet(kRemoved, key); },
                              .enabled = isIdle,
                              .plain = true});
    }
    if (isOpen && (IsPaged() || now.can_paste_link)) card.actions.push_back(CancelSignIn());
    items.push_back({.key = "unfinished-" + machine.key, .part = std::move(card)});
    if (isOpen && now.can_paste_link) AddSignInPage(items);
  }

  // ---- the list ----

  void DrawList() {
    Items items;
    const Snapshot* now = shown_ ? &*shown_ : nullptr;
    if (now) {
      for (const Machine& machine : ValuesOf(now->machines)) {
        if (machine.is_unfinished) AddUnfinished(items, machine);
      }
    }
    if (now && now->machine_key.empty()) AddNotice(items, "");
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("cloud_machines_none")),
                                   .failed = std::wstring(Loc("cloud_machines_unread"))}));
    if (now && HasContent(*now)) {
      kit::Group group;
      for (const Machine& machine : ValuesOf(now->machines)) {
        if (!machine.is_unfinished) group.rows.push_back(RowOf(machine));
      }
      if (!group.rows.empty()) items.push_back({.key = "machines", .part = std::move(group)});
    }
    // where nobody knows what there is, none is offered
    if (now && (HasContent(*now) || (now->read && now->read->state == urnet::SidecarReadEmpty))) {
      kit::Row row{.key = "new", .title = Loc("cloud_setup_entry"), .end = kit::End::Go()};
      row.press = [this] { context().open({"CL1", ""}); };
      items.push_back({.key = "new", .part = kit::Group{{std::move(row)}}});
    }
    Show(std::move(items));
  }

  kit::Row RowOf(const Machine& machine) {
    kit::Row row{.key = machine.key,
                 .title = CloudKindWords(machine.kind_id),
                 .whole = true,
                 .pill = bot::TierPill(machine.tier_id)};
    row.supporting =
        FactsLine({CloudName(machine.cloud_id), NameText(machine.region_id), NameText(machine.account_name)});
    if (machine.is_unchecked) {
      row.supporting = FactsLine({Loc("cloud_unchecked_title"), row.supporting});
      row.end = kit::End::Go();
    } else {
      row.end = CloudStateEnd(machine.state_id, true);
    }
    // the controller has one machine at a time
    row.enabled = shown_->act_id.empty() || !Unfinished(shown_->machine_key);
    // what is still being made, or failed at it, is where it is made
    const bool isMaking = !machine.is_unchecked && (machine.state_id == urnet::SidecarCloudMachineCreating ||
                                                    machine.state_id == urnet::SidecarCloudMachineFailed);
    row.press = [this, isMaking, key = machine.key, kind = machine.kind_id] {
      if (isMaking) {
        const bool isAgents = kind == urnet::SidecarCloudKindAgentsEnclave;
        context().open({"CL1", bot::ArgumentOf({isAgents ? urnet::SidecarCloudForAgents
                                                         : urnet::SidecarCloudForIndexer,
                                                key})});
      } else {
        Act([key](const Controller& c) { c.open(key); });
      }
    };
    return row;
  }

  // ---- one machine ----

  void DrawMachine() {
    const Snapshot& now = *shown_;
    const Machine* machine = now.machine ? &*now.machine : nullptr;
    OpenInner(now.machine_key, machine ? CloudKindWords(machine->kind_id) : Loc("cloud_machines_title"),
              [this] { Act([](const Controller& c) { c.closeMachine(); }); });
    if (machine && machine->is_unchecked) {
      ShowInner(UncheckedItems(*machine));
      inner().SetFoot({{.label = Loc("cloud_forget"),
                        .run = [this] { AskForget(); },
                        .enabled = now.act_id.empty(),
                        .busy = now.act_id == urnet::SidecarCloudMachineActForget}});
      inner().SetMenu({});
      return;
    }
    ShowInner(MachineItems(machine));
    inner().SetFoot(FootOf(machine));
    std::vector<kit::Action> menu;
    // of an emptied one the rest goes by the one button of the page
    if (machine && !now.needs_sign_in && !IsEmptied(*machine)) {
      menu.push_back({.label = Loc("delete"),
                      .run = [this] { ShowSheet(kDelete); },
                      .danger = true,
                      .enabled = now.act_id.empty()});
    }
    inner().SetMenu(std::move(menu));
  }

  // Only a removed device wrote it down: where it runs, whose account pays and what it is are
  // that device's words, and this app does nothing to it but take it off the list.
  Items UncheckedItems(const Machine& machine) {
    Items items;
    AddNotice(items, machine.cloud_id);
    const std::wstring device = InSentence(settings::RemovedDevice(machine.by_device_name));
    items.push_back({.key = "unchecked",
                     .part = kit::Attention{.title = Loc("cloud_unchecked_title"),
                                            .text = machine.by_device_removed
                                                        ? Say("cloud_unchecked_removed_line", device)
                                                        : Say("cloud_unchecked_line", device)}});
    items.push_back({.key = "facts",
                     .part = kit::Words{FactsLine({CloudName(machine.cloud_id), NameText(machine.region_id),
                                                   NameText(machine.account_name)})}});
    if (!machine.console_url.empty()) {
      items.push_back({.key = "console",
                       .part = kit::Actions{{{.label = Loc("cloud_unchecked_console"),
                                              .run = [url = machine.console_url] { OpenLink(url); },
                                              .plain = true}}}});
    }
    return items;
  }

  void AskForget() {
    if (!shown_ || !shown_->machine || !shown_->machine->is_unchecked) return;
    Ask({.title = Loc("cloud_forget_ask"),
         .text = Loc("cloud_forget_means"),
         .action = {.label = Loc("cloud_forget"),
                    .run = [this, key = shown_->machine->key] { Act([key](const Controller& c) { c.forget(key); }); },
                    .danger = true}});
  }

  // The machine and its disk are deleted and cost nothing any more, and the free rest waits.
  static bool IsEmptied(const Machine& machine) { return machine.state_id == urnet::SidecarCloudMachineEmptied; }

  Items EmptiedItems(const Machine& machine) {
    Items items;
    AddNotice(items, machine.cloud_id);
    AddSignInPage(items);
    items.push_back({.key = "emptied",
                     .part = kit::Words{Say("cloud_emptied_line", InSentence(CloudName(machine.cloud_id)))}});
    items.push_back({.key = "facts", .part = CloudFacts(machine, false)});
    AddParts(items, ValuesOf(machine.parts), machine.cloud_id);
    AddRemoved(items);
    if (shown_->finish_signs_in) {
      items.push_back({.key = "finish-signs-in", .part = kit::Note{Loc("cloud_emptied_google_line")}});
    }
    return items;
  }

  Items MachineItems(const Machine* machine) {
    if (machine && IsEmptied(*machine)) return EmptiedItems(*machine);
    const Snapshot& now = *shown_;
    Items items;
    AddNotice(items, machine ? machine->cloud_id : std::string());
    if (IsPaged() || now.can_paste_link) {
      AddSignInPage(items);
    } else if (now.needs_sign_in) {
      items.push_back({.key = "sign-in", .part = kit::Words{Loc("cloud_error_sign_in")}});
    }
    if (!machine) {
      const std::wstring unread{Loc("cloud_machines_unread")};
      if (!now.needs_sign_in) {
        items.push_back(PartReadItem("machine-read", now.machine_read, {.empty = unread, .failed = unread}));
      }
      return items;
    }
    const hstring cloud = CloudName(machine->cloud_id);
    if (!machine->reason_text.empty()) {
      const hstring words = Say("cloud_stopped_by", InSentence(cloud), InSentence(machine->reason_text));
      items.push_back({.key = "reason", .part = kit::Note{words}});
    }
    // what the list knows of it stands while it is read, and where it can't be
    if (now.machine_read && now.machine_read->can_retry && !now.needs_sign_in) {
      items.push_back(MessageItem("unread", Loc("cloud_machines_unread"),
                                  kit::Action{.label = Loc("retry"),
                                              .run = [this] { Act([](const Controller& c) { c.refresh(); }); }}));
    }
    kit::Row state{.key = "state",
                   .title = cloud,
                   .pill = bot::TierPill(machine->tier_id),
                   .supporting = machine->tier_off ? Loc("model_tiers_enclave_off") : hstring{},
                   .end = CloudStateEnd(machine->state_id, false)};
    items.push_back({.key = "state", .part = kit::Group{{std::move(state)}}});
    items.push_back({.key = "facts", .part = CloudFacts(*machine, false)});
    const hstring label = CloudLabel(machine->kind_id, machine->cloud_id, machine->confidential_id);
    if (!label.empty()) items.push_back({.key = "label", .part = kit::Note{label}});
    items.push_back({.key = "bills", .part = kit::Note{CloudBills(machine->cloud_id)}});
    if (!now.needs_sign_in && !ValuesOf(now.size_ids).empty()) AddSize(items, *machine);
    AddParts(items, ValuesOf(machine->parts), machine->cloud_id);
    AddRemoved(items);
    return items;
  }

  // The cloud lets this device in no more, so no Delete here can go through.
  void AddRemoved(Items& items) {
    if (!shown_->can_delete_removed) return;
    items.push_back({.key = "removed",
                     .part = kit::Actions{{{.label = Loc("cloud_deleted_in_console"),
                                            .run = [this] { ShowSheet(kRemoved); },
                                            .enabled = shown_->act_id.empty(),
                                            .plain = true}}}});
  }

  // The size and the disk to change to, with the price of that, and the change itself once
  // it differs.
  void AddSize(Items& items, const Machine& machine) {
    const Snapshot& now = *shown_;
    const bool isIdle = now.act_id.empty();
    const auto row = [this, isIdle](const char* what, const hstring& title, const hstring& value) {
      kit::Row row{.key = what, .title = title, .end = kit::End::Go(value), .enabled = isIdle};
      row.press = [this, what] { ShowSheet(what); };
      return row;
    };
    kit::Group group{{row(kSize, Loc("storage_move_size"), CloudSize(now.size_id)),
                      row(kDisk, Loc("cloud_disk"), CloudDisk(now.disk_gib))}};
    if (now.size_id != machine.size_id || now.disk_gib != DiskGibOf(machine)) {
      kit::Row resize{.key = "resize", .title = Loc("cloud_resize"), .whole = true};
      if (now.price) {
        resize.supporting = Say("cloud_cost_month", InSentence(CloudMoney(now.price->monthly_micros)));
      } else {
        resize.supporting = now.price_read && now.price_read->can_retry ? Loc("cloud_price_unread")
                                                                        : Loc("cloud_price_reading");
      }
      if (now.act_id == urnet::SidecarCloudMachineActResize) {
        resize.end = kit::End::Busy(Loc("cloud_resize"));
      } else {
        resize.end = kit::End::Act({.label = Loc("change"),
                                    .run = [this] { AskResize(); },
                                    .enabled = now.can_resize && now.price.has_value()});
      }
      group.rows.push_back(std::move(resize));
    }
    items.push_back({.key = "size", .part = std::move(group)});
  }

  std::vector<kit::Action> FootOf(const Machine* machine) {
    const Snapshot& now = *shown_;
    const auto may = [&now](const char* act) { return now.act_id.empty() || now.act_id == act; };
    // it waits for the person, who may have closed its page
    if (IsPaged() || now.can_paste_link) return {CancelSignIn()};
    // nothing that costs money or holds data is left, so nothing is asked first
    if (machine && IsEmptied(*machine)) {
      return {{.label = Loc("cloud_finish_delete"),
               .run = [this, key = machine->key] { Act([key](const Controller& c) { c.finishDelete(key); }); },
               .enabled = now.can_finish_delete,
               .busy = now.act_id == urnet::SidecarCloudMachineActDelete}};
    }
    if (now.needs_sign_in) {
      return {{.label = Loc("cloud_sign_in_here"),
               .run = [this, key = now.machine_key] { Act([key](const Controller& c) { c.signInHere(key); }); },
               .enabled = now.can_sign_in,
               .busy = now.act_id == urnet::SidecarCloudMachineActSignIn}};
    }
    if (!machine) return {};
    if (machine->state_id == urnet::SidecarCloudMachineStopped) {
      return {{.label = Loc("svc_start_action"),
               .run = [this, key = machine->key] { Act([key](const Controller& c) { c.startMachine(key); }); },
               .enabled = may(urnet::SidecarCloudMachineActStart),
               .busy = now.act_id == urnet::SidecarCloudMachineActStart}};
    }
    if (machine->state_id == urnet::SidecarCloudMachineRunning) {
      return {{.label = Loc("bot_run_stop"),
               .run = [this] { AskStop(); },
               .enabled = may(urnet::SidecarCloudMachineActStop),
               .busy = now.act_id == urnet::SidecarCloudMachineActStop,
               .plain = true}};
    }
    return {};
  }

  // ---- what is asked first ----

  void AskStop() {
    if (!shown_ || !shown_->machine) return;
    const Machine& machine = *shown_->machine;
    Ask({.title = Loc("cloud_stop_ask"),
         .text = Say("cloud_stop_means", InSentence(CloudName(machine.cloud_id))),
         .action = {.label = Loc("bot_run_stop"),
                    .run = [this, key = machine.key] { Act([key](const Controller& c) { c.stopMachine(key); }); },
                    .danger = true}});
  }

  void AskResize() {
    if (!shown_ || !shown_->machine || !shown_->price) return;
    const urnet::SidecarCloudPrice& price = *shown_->price;
    Ask({.title = Loc("cloud_resize_ask"),
         .text = Say("cloud_resize_means", InSentence(CloudMoney(price.monthly_micros)),
                     InSentence(CloudName(shown_->machine->cloud_id))),
         .action = {.label = Loc("cloud_resize"), .run = [this, version = price.version] {
                      Act([version](const Controller& c) { c.resize(version); });
                    }}});
  }

  // What the sheet is about, or null.
  const Machine* Asked() const {
    if (!shown_) return nullptr;
    if (!askedKey_.empty()) return Unfinished(askedKey_);
    return shown_->machine ? &*shown_->machine : nullptr;
  }

  void DrawSheet() {
    const bool may = asked_ == kRemoved ? shown_ && shown_->can_delete_removed
                                        : shown_ && (!askedKey_.empty() || !shown_->needs_sign_in);
    const bool needsTiers = shown_ && shown_->needs_tiers;
    if (!may || !Asked() || !shown_->act_id.empty() || needsTiers) asked_.clear();
    if (needsTiers) sheet_.Show(root(), context(), "");
    // the start of an enclave waits for the page of the privacy tiers, and goes on by itself
    // once it is accepted
    const bool explains = tiers_.Show(
        root(), context(), needsTiers, [this] { Act([](const Controller& c) { c.cancelStart(); }); },
        [this] { DrawSheet(); });
    if (!explains) sheet_.Show(root(), context(), asked_);
  }

  SheetParts SheetOf(const std::string& what) {
    const Snapshot& now = *shown_;
    if (what == kDelete) return DeleteSheet(*Asked());
    if (what == kRemoved) return RemovedSheet(*Asked());
    const auto take = [this](const std::string& size, int64_t disk) {
      Act([size, disk](const Controller& c) { c.setSize(size, disk); });
      ShowSheet("");
    };
    if (what == kSize) {
      return PickSheet(Loc("storage_move_size"), SizePicks(ValuesOf(now.size_ids), now.size_id),
                       [take, disk = now.disk_gib](const std::string& key) { take(key, disk); });
    }
    // a disk only grows
    return PickSheet(Loc("cloud_disk"), DiskPicks(CloudDisks(now.disk_gib, DiskGibOf(*now.machine)), now.disk_gib),
                     [take, size = now.size_id](const std::string& key) { take(size, std::stoll(key)); });
  }

  // Never deletes the network's store silently: one that holds it says so, offers the move,
  // and takes a second yes.
  SheetParts DeleteSheet(const Machine& machine) {
    SheetParts sheet{.title = Loc("cloud_delete_ask")};
    sheet.items.push_back(
        {.key = "means",
         .part = kit::Words{machine.holds_store ? Loc("cloud_error_holds_store") : Loc("cloud_delete_means")}});
    AddEndsIndexer(sheet.items, machine);
    if (machine.holds_store) {
      kit::Row move{.key = "move", .title = Loc("storage_move_title"), .whole = true, .end = kit::End::Go()};
      move.press = [this] {
        ShowSheet("");
        context().follow(Section::Account, {{"ST3", ""}, {"ST7", ""}});
      };
      kit::Row too = StoreToo();
      too.supporting = Loc("cloud_delete_means");
      sheet.items.push_back({.key = "store", .part = kit::Group{{std::move(move), std::move(too)}}});
    }
    sheet.action = {.label = Loc("delete"),
                    .run =
                        [this, key = machine.key, with = withStore_, unfinished = machine.is_unfinished] {
                          Act([key, with, unfinished](const Controller& c) {
                            if (unfinished) {
                              // it has no page: opened anew, as one opened before the list was read
                              // isn't known to the controller, which would do nothing
                              c.closeMachine();
                              c.open(key);
                            }
                            c.delete_(key, with);
                          });
                          ShowSheet("");
                        },
                    .danger = true,
                    .enabled = !machine.holds_store || withStore_};
    return sheet;
  }

  static void AddEndsIndexer(Items& items, const Machine& machine) {
    if (machine.ends_indexer) {
      items.push_back({.key = "indexer", .part = kit::Words{Loc("cloud_delete_ends_indexer")}});
    }
  }

  kit::Row StoreToo() {
    kit::Row too{.key = "store", .title = Loc("cloud_delete_store_too"), .whole = true};
    too.end = kit::End::Switch(withStore_, [this](bool on) {
      withStore_ = on;
      DrawSheet();
    });
    return too;
  }

  // It takes the machine off the list and deletes nothing, so it names the one that the
  // person should have deleted: nothing here shows one that still runs and costs money.
  SheetParts RemovedSheet(const Machine& machine) {
    SheetParts sheet{.title = Loc("cloud_deleted_in_console")};
    sheet.items.push_back({.key = "facts", .part = CloudFacts(machine, false)});
    AddEndsIndexer(sheet.items, machine);
    if (machine.holds_store) sheet.items.push_back({.key = "store", .part = kit::Group{{StoreToo()}}});
    sheet.action = {.label = Loc("remove"),
                    .run =
                        [this, key = machine.key, with = withStore_] {
                          Act([key, with](const Controller& c) { c.deleteRemoved(key, with); });
                          ShowSheet("");
                        },
                    .danger = true,
                    .enabled = !machine.holds_store || withStore_};
    return sheet;
  }

  // read by the next controller, off this thread
  const std::shared_ptr<bot::KeptText> openKey_ = std::make_shared<bot::KeptText>();
  std::optional<Snapshot> shown_;
  std::string asked_;
  std::string askedKey_;
  bool withStore_ = false;
  bot::OneSheet sheet_;
  bot::TiersOverAct tiers_;
  ConsoleWait console_;
};

// ---- previews ------------------------------------------------------------------

Machine SampleMachine(const char* id, const char* cloud, const char* kind, const char* state) {
  Machine machine;
  machine.key = id;
  machine.cloud_id = cloud;
  machine.kind_id = kind;
  machine.state_id = state;
  const bool isGoogle = cloud == std::string_view(urnet::SidecarCloudGoogle);
  machine.account_name = isGoogle ? "Harbor mail" : "123456789012";
  machine.region_id = isGoogle ? "europe-west4" : "us-east-2";
  machine.size_id = "cpu-2";
  machine.disk_byte_count = int64_t{50} << 30;
  machine.confidential_id = "tdx";
  machine.monthly_micros = 61'200'000;
  return machine;
}

Snapshot SampleList() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.machines = {SampleMachine("m1", urnet::SidecarCloudGoogle, urnet::SidecarCloudKindIndexerEnclave,
                                urnet::SidecarCloudMachineRunning),
                  SampleMachine("m2", urnet::SidecarCloudAmazon, urnet::SidecarCloudKindAgentsEnclave,
                                urnet::SidecarCloudMachineStopped),
                  SampleMachine("m3", urnet::SidecarCloudGoogle, urnet::SidecarCloudKindIndexer,
                                urnet::SidecarCloudMachineCreating)};
  return now;
}

Snapshot SampleOpen(size_t at) {
  Snapshot now = SampleList();
  now.machine = now.machines->at(at);
  now.machine_key = now.machine->key;
  now.machine_read = SampleRead(urnet::SidecarReadContent);
  now.size_ids = {"cpu-2", "cpu-4", "cpu-8"};
  now.size_id = now.machine->size_id;
  now.disk_gib = 50;
  now.machine->parts = SampleParts(now.machine->cloud_id);
  return now;
}

// The machine and its disk are gone, and the free rest waits. `act`: it is on its way.
Snapshot SampleEmptied(size_t at, const char* act = "") {
  Snapshot now = SampleOpen(at);
  Machine& machine = *now.machine;
  machine.state_id = now.machines->at(at).state_id = urnet::SidecarCloudMachineEmptied;
  for (auto& part : *machine.parts) {
    if (part.costs) part.state_id = urnet::SidecarCloudPartGone;
  }
  now.size_ids.reset();
  now.act_id = act;
  now.can_finish_delete = now.act_id.empty();
  now.finish_signs_in = now.can_finish_delete && machine.cloud_id == urnet::SidecarCloudGoogle;
  if (!now.can_finish_delete) now.sign_in_page_id = urnet::SidecarSignInPageOpened;
  return now;
}

// It is deleted, and the cloud kept some of it, which may cost money.
Snapshot SampleAfterDelete() {
  Snapshot now = SampleList();
  now.machines->erase(now.machines->begin());
  now.notice_id = urnet::SidecarCloudMachineNoticeDeleted;
  now.left = SampleLeft();
  now.left_indexer = true;
  now.left_cloud_id = urnet::SidecarCloudGoogle;
  return now;
}

Snapshot SampleConsole(const char* linkError) {
  Snapshot now = SampleOpen(1);
  now.size_ids.reset();
  now.needs_sign_in = now.can_paste_link = true;
  now.act_id = urnet::SidecarCloudMachineActSignIn;
  now.sign_in_page_id = urnet::SidecarSignInPageOpened;
  now.link_error_id = linkError;
  return now;
}

Snapshot SampleResize() {
  Snapshot now = SampleOpen(0);
  now.size_id = "cpu-4";
  now.price.emplace();
  now.price->version = 1;
  now.price->monthly_micros = 118'900'000;
  now.can_resize = true;
  return now;
}

Snapshot SampleStore() {
  Snapshot now = SampleOpen(0);
  now.machine->holds_store = now.machine->ends_indexer = true;
  return now;
}

Snapshot SampleUnfinished() {
  Snapshot now = SampleList();
  Machine left = SampleMachine("m4", urnet::SidecarCloudGoogle, urnet::SidecarCloudKindAgentsEnclave,
                               urnet::SidecarCloudMachineFailed);
  left.is_unfinished = true;
  now.machines->insert(now.machines->begin(), left);
  now.unfinished_count = 1;
  return now;
}

// Its delete went through in part, and the cloud wants a sign-in for the rest.
Snapshot SampleShutOut() {
  Snapshot now = SampleUnfinished();
  now.machine = now.machines->at(0);
  now.machine_key = now.machine->key;
  now.needs_sign_in = now.can_sign_in = now.can_delete_removed = true;
  return now;
}

// Only a removed device wrote the second one down.
Snapshot SampleUnchecked() {
  Snapshot now = SampleList();
  Machine& left = now.machines->at(1);
  left.is_unchecked = true;
  left.state_id = urnet::SidecarCloudMachineFailed;
  left.by_device_name = "old-laptop";
  left.console_url = "https://console.example.com/";
  now.unchecked_count = 1;
  return now;
}

// Google ended the sign-in in the middle of its delete.
Snapshot SampleSignInEnded() {
  Snapshot now = SampleShutOut();
  now.notice_id = urnet::SidecarCloudMachineNoticeRefused;
  now.notice_error_id = urnet::SidecarCloudErrorSignInEnded;
  return now;
}

Snapshot SampleSignIn() {
  Snapshot now = SampleOpen(1);
  now.needs_sign_in = now.can_sign_in = true;
  now.size_ids.reset();
  return now;
}

}  // namespace

void AddCloudMachines(Areas& areas) {
  areas.AddScreen("CL10", [](const ScreenContext& context) {
    auto screen = std::make_shared<CloudMachinesScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const char* sheet = "") {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [sample = std::move(sample), sheet](const ScreenContext& context) {
                              auto screen = std::make_shared<CloudMachinesScreen>(context);
                              screen->ShowSample(sample);
                              if (*sheet) screen->ShowSheet(sheet);
                              return screen;
                            }});
  };
  add("account.cloud-machines", SampleList());
  add("account.cloud-machine", SampleOpen(0));
  add("account.cloud-machine-stopped", SampleOpen(1));
  add("account.cloud-machine-resize", SampleResize());
  add("account.cloud-machine-sign-in", SampleSignIn());
  add("account.cloud-unfinished", SampleUnfinished());
  add("account.cloud-unfinished-sign-in", SampleShutOut());
  add("account.cloud-unfinished-signed-out", SampleSignInEnded());
  add("account.cloud-machine-delete", SampleStore(), kDelete);
  Snapshot unchecked = SampleUnchecked();
  add("account.cloud-unchecked", unchecked);
  unchecked.machine = unchecked.machines->at(1);
  unchecked.machine_key = unchecked.machine->key;
  add("account.cloud-unchecked-one", unchecked);
  add("account.cloud-emptied", SampleEmptied(0));
  add("account.cloud-emptied-amazon", SampleEmptied(1));
  add("account.cloud-emptied-finishing", SampleEmptied(0, urnet::SidecarCloudMachineActDelete));
  Snapshot kept = SampleEmptied(1);
  kept.notice_id = urnet::SidecarCloudMachineNoticeRefused;
  kept.notice_error_id = urnet::SidecarCloudErrorLeft;
  kept.left_cloud_id = urnet::SidecarCloudAmazon;
  add("account.cloud-emptied-kept", kept);
  add("account.cloud-machine-left", SampleAfterDelete());
  add("account.cloud-machine-console", SampleConsole(""));
  areas.AddPreview("account.cloud-machine-console-link",
                   {.section = Section::Account, .detail = [](const ScreenContext& context) {
                      auto screen = std::make_shared<CloudMachinesScreen>(context);
                      screen->ShowSample(SampleConsole(urnet::SidecarCloudErrorConsoleLink));
                      screen->HandIn();
                      return screen;
                    }});
}

}  // namespace urnw::sidecar::compute
