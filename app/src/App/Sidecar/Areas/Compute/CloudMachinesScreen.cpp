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
#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::compute {

namespace {

using Controller = urnet::SidecarCloudMachinesViewController;
using Snapshot = urnet::SidecarCloudMachinesSnapshot;
using Machine = urnet::SidecarCloudMachine;

constexpr char kSize[] = "size";
constexpr char kDisk[] = "disk";
constexpr char kDelete[] = "delete";

class CloudMachinesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit CloudMachinesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("cloud_machines_title")),
        sheet_([this](const std::string& what) { return SheetOf(what); },
               [this](const std::string&) { ShowSheet(""); }) {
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

  void ShowSheet(const std::string& what) {
    // the yes to the network's store is said anew each time
    withStore_ = false;
    asked_ = what;
    DrawSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_) openKey_->Set(shown_->machine_key);
    DrawList();
    if (!shown_ || shown_->machine_key.empty()) {
      asked_.clear();
      CloseInner();
    } else {
      DrawMachine();
    }
    DrawSheet();
  }

 private:
  using Items = std::vector<kit::Item>;

  void AddNotice(Items& items, const std::string& cloud) {
    const std::string& id = shown_->notice_id;
    if (id.empty()) return;
    hstring words;
    kit::Tone tone = kit::Tone::Neutral;
    if (id == urnet::SidecarCloudMachineNoticeSignedIn) {
      words = Loc("cloud_notice_signed_in");
    } else if (id == urnet::SidecarCloudMachineNoticeResized) {
      words = Loc("cloud_notice_resized");
    } else if (id == urnet::SidecarCloudMachineNoticeDeleted) {
      words = Loc("cloud_notice_deleted");
    } else {
      tone = kit::Tone::Danger;
      words = id == urnet::SidecarCloudMachineNoticeCheck
                  ? Loc("storage_act_check")
                  : CloudErrorWords(shown_->notice_error_id, shown_->notice_text, cloud);
    }
    items.push_back(bot::NoticeItem("notice", words, tone,
                                    [this] { Act([](const Controller& c) { c.dismissNotice(); }); }));
  }

  // ---- the list ----

  void DrawList() {
    Items items;
    const Snapshot* now = shown_ ? &*shown_ : nullptr;
    if (now && now->machine_key.empty()) AddNotice(items, "");
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("cloud_machines_none")),
                                   .failed = std::wstring(Loc("cloud_machines_unread"))}));
    if (now && HasContent(*now)) {
      kit::Group group;
      for (const Machine& machine : ValuesOf(now->machines)) group.rows.push_back(RowOf(machine));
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
    kit::Row row{.key = machine.key, .title = CloudKindWords(machine.kind_id), .whole = true};
    row.supporting =
        FactsLine({CloudName(machine.cloud_id), NameText(machine.region_id), NameText(machine.account_name)});
    row.end = CloudStateEnd(machine.state_id, true);
    // what is still being made, or failed at it, is where it is made
    const bool isMaking = machine.state_id == urnet::SidecarCloudMachineCreating ||
                          machine.state_id == urnet::SidecarCloudMachineFailed;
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
    ShowInner(MachineItems(machine));
    inner().SetFoot(FootOf(machine));
    std::vector<kit::Action> menu;
    if (machine && !now.needs_sign_in) {
      menu.push_back({.label = Loc("delete"),
                      .run = [this] { ShowSheet(kDelete); },
                      .danger = true,
                      .enabled = now.act_id.empty()});
    }
    inner().SetMenu(std::move(menu));
  }

  Items MachineItems(const Machine* machine) {
    const Snapshot& now = *shown_;
    Items items;
    AddNotice(items, machine ? machine->cloud_id : std::string());
    if (now.needs_sign_in) items.push_back({.key = "sign-in", .part = kit::Words{Loc("cloud_error_sign_in")}});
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
    kit::Row state{.key = "state", .title = cloud, .end = CloudStateEnd(machine->state_id, false)};
    items.push_back({.key = "state", .part = kit::Group{{std::move(state)}}});
    items.push_back({.key = "facts", .part = CloudFacts(*machine, false)});
    const hstring label = CloudLabel(machine->kind_id, machine->cloud_id, machine->confidential_id);
    if (!label.empty()) items.push_back({.key = "label", .part = kit::Note{label}});
    items.push_back({.key = "bills", .part = kit::Note{CloudBills(machine->cloud_id)}});
    if (!now.needs_sign_in && !ValuesOf(now.size_ids).empty()) AddSize(items, *machine);
    return items;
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

  void DrawSheet() {
    const bool has = shown_ && shown_->machine && !shown_->needs_sign_in && shown_->act_id.empty();
    if (!has) asked_.clear();
    sheet_.Show(root(), context(), asked_);
  }

  SheetParts SheetOf(const std::string& what) {
    const Snapshot& now = *shown_;
    if (what == kDelete) return DeleteSheet(*now.machine);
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
    if (machine.holds_store) {
      kit::Row move{.key = "move", .title = Loc("storage_move_title"), .whole = true, .end = kit::End::Go()};
      move.press = [this] {
        ShowSheet("");
        context().follow(Section::Account, {{"ST3", ""}, {"ST7", ""}});
      };
      kit::Row too{.key = "store",
                   .title = Loc("cloud_delete_store_too"),
                   .whole = true,
                   .supporting = Loc("cloud_delete_means")};
      too.end = kit::End::Switch(withStore_, [this](bool on) {
        withStore_ = on;
        DrawSheet();
      });
      sheet.items.push_back({.key = "store", .part = kit::Group{{std::move(move), std::move(too)}}});
    }
    sheet.action = {.label = Loc("delete"),
                    .run =
                        [this, key = machine.key, with = withStore_] {
                          Act([key, with](const Controller& c) { c.delete_(key, with); });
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
  bool withStore_ = false;
  bot::OneSheet sheet_;
};

// ---- previews ------------------------------------------------------------------

Machine SampleMachine(const char* key, const char* cloud, const char* kind, const char* state) {
  Machine machine;
  machine.key = key;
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
  now.machine->holds_store = true;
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
  add("account.cloud-machine-delete", SampleStore(), kDelete);
}

}  // namespace urnw::sidecar::compute
