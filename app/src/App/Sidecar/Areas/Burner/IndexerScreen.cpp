// The mail indexer: how to have one where none stands (B10), and the one that does, its
// machine if it is an enclave, and who answers searches (B11).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Compute/PlanCards.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Indexer = urnet::SidecarMailIndexerViewController;
using IndexerSnapshot = urnet::SidecarMailIndexerSnapshot;
using Machine = urnet::SidecarMailIndexerMachine;
using Device = urnet::SidecarMailIndexerSearch;
using Review = urnet::SidecarMailIndexerReview;

bool IsDone(const std::optional<urnet::SidecarMailTask>& task) {
  return task && task->state == urnet::SidecarMailTaskDone;
}

hstring ActText(const std::optional<urnet::SidecarMailTask>& task) {
  // it was done, and another device is still to follow
  if (task && task->error_id == urnet::SidecarMailErrorIndexerPending) return Loc("burner_indexer_pending");
  return TaskText(task, IndexerErrorKey, "burner_group_write_unknown");
}

hstring MachineName(const Machine& machine) {
  const hstring name = NameText(machine.name);
  return name.empty() ? Loc("burner_indexer") : name;
}

class IndexerScreen final : public ControllerScreen<Indexer, IndexerSnapshot> {
 public:
  explicit IndexerScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_indexer")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openMailIndexerViewController(api);
    });
  }

  void Draw(const IndexerSnapshot* snapshot) override {
    if (!snapshot) {
      asked_ = Asked::Nothing;
      sheet_.Close();
      Show({ReadItem(nullptr, {})});
      return;
    }
    held_ = *snapshot;
    if (held_.mail_off) {
      asked_ = Asked::Nothing;
      sheet_.Close();
      Show(MailOffItems());
      return;
    }
    ReadWords words;
    words.empty = words.failed = Localized("burner_indexer_unknown");
    std::vector<kit::Item> items{ReadItem(snapshot, words)};
    const bool stands = held_.indexer == urnet::SidecarMailIndexerStanding;
    const bool none = held_.indexer == urnet::SidecarMailIndexerNone;
    if (HasContent(held_) && held_.notice) AddNotice(items, *held_.notice);
    if (!HasContent(held_)) {
      // the read says why
    } else if (none) {
      AddSetup(items);
    } else if (stands) {
      AddStanding(items);
    } else {
      // never offers another: a person could buy a second one
      items.push_back(MessageItem("unknown", Loc("burner_indexer_unknown"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    }
    Show(std::move(items));
    DrawSheet();
  }

 private:
  // The network's mail is off, which is why nothing of a mail computer can be read. Who can't
  // turn it on is told who can; while the role isn't known neither stands here.
  std::vector<kit::Item> MailOffItems() {
    const bool turnedOff = held_.mail_turned_off;
    kit::Attention off{.title = Loc(turnedOff ? "burner_mail_turned_off" : "burner_mail_off")};
    if (held_.mail_off_ask == urnet::SidecarBurnerAskSetUp) {
      off.actions.push_back({.label = Loc(turnedOff ? "burner_mail_turn_on_again" : "burner_records_enable"),
                             .run = [this] { context().open({place::kRecords}); }});
    } else if (held_.mail_off_ask == urnet::SidecarBurnerAskAdmin) {
      off.text = Loc(turnedOff ? "burner_mail_turned_off_ask" : "burner_mail_off_ask");
    }
    return {{.key = "mail-off", .part = std::move(off)}};
  }

  // Whoever set it up, and whether or not a machine of it stands under this member's own.
  void AddNotice(std::vector<kit::Item>& items, const urnet::SidecarMailIndexerNotice& notice) {
    AddIndexerNotice(items, notice, held_.saved_mail, {});
    const char* answered = NoticeKeysOf(notice, held_.saved_mail, 0).answered;
    items.push_back({.key = "notice-answered",
                     .part = kit::Note{notice.answered_at_millis <= 0
                                           ? Loc(answered)
                                           : Say(answered, InSentence(DateTimeText(notice.answered_at_millis)))}});
    AddSavedMail(items);
  }

  // Whether that computer may read what this member has already is theirs alone to say.
  void AddSavedMail(std::vector<kit::Item>& items) {
    const bool shared = held_.saved_mail == urnet::SidecarMailSavedShared;
    kit::Group group;
    if (shared || held_.saved_mail == urnet::SidecarMailSavedNotShared) {
      group.rows.push_back({.key = "saved-mail",
                            .title = Loc("burner_indexer_mail_allow"),
                            .whole = true,
                            .supporting = shared ? Loc("burner_indexer_mail_shared") : hstring{},
                            .end = kit::End::Switch(shared,
                                                    [this](bool on) {
                                                      Act([on](const Indexer& indexer) { indexer.reviewMailbox(on); });
                                                    }),
                            // let in only where it is known who can read it there, taken back without that
                            .enabled = (held_.can_share_mail || (shared && held_.can_change)) &&
                                       !IsRunning(held_.mailbox_task)});
    }
    const hstring said = ActText(held_.mailbox_task);
    if (!said.empty()) group.rows.push_back({.key = "saved-mail-said", .title = said, .whole = true});
    if (!group.rows.empty()) items.push_back({.key = "saved-mail", .part = std::move(group)});
  }

  // ---- B10: why an indexer, and the ways to one that this network has ----

  void AddSetup(std::vector<kit::Item>& items) {
    items.push_back({.key = "why", .part = kit::Note{Loc("burner_indexer_why")}});
    const SetupAsk asks = SetupAskKeys(held_.ask, held_.computer_ask);
    if (asks.need) items.push_back({.key = "need", .part = kit::Note{Loc(asks.need)}});
    if (!held_.receiver.empty()) {
      items.push_back({.key = "receiver",
                       .part = kit::Note{Say("burner_provider_elsewhere", InSentence(held_.receiver))}});
    }
    if (asks.who) items.push_back(MessageItem("ask", Loc(asks.who)));
    // with no way at all, what stands above says why
    if (!held_.options_read || held_.options_read->state != urnet::SidecarReadEmpty) {
      items.push_back(PartReadItem("ways-read", held_.options_read, {}));
    }
    std::vector<kit::Row> rows;
    for (const auto& option : ValuesOf(held_.options)) AddWay(rows, option.id);
    if (!rows.empty()) items.push_back({.key = "ways", .part = kit::Group{std::move(rows)}});
  }

  // A way this app does not know is not offered.
  void AddWay(std::vector<kit::Row>& rows, const std::string& way) {
    const auto add = [&rows](const char* key, const char* title, const hstring& line, std::function<void()> press) {
      rows.push_back({.key = key,
                      .title = Loc(title),
                      .supporting = line,
                      .end = kit::End::Go(),
                      .press = std::move(press)});
    };
    if (way == urnet::SidecarMailIndexerComputer) {
      add("store", "burner_provider_store", held_.store ? NameText(held_.store->name) : hstring{}, [this] {
        asked_ = Asked::Store;
        DrawSheet();
      });
    } else if (way == urnet::SidecarMailIndexerCloud) {
      const std::string what = held_.store ? "store" : "indexer";
      add("CL1", "cloud_setup_entry", Loc("cloud_setup_entry_line"),
          [this, what] { context().follow(Section::Account, {{"CL1", what}}); });
    } else if (way == urnet::SidecarMailIndexerSellers) {
      add("T67", "compute_service_enclaves", compute::IndexerOfferWords(context()),
          [this] { context().plans->OpenEnclave(true); });
    } else if (way == urnet::SidecarMailIndexerPair) {
      add("ST18", "burner_provider_pair", {}, [this] { OpenPairing(context()); });
    } else if (way == urnet::SidecarMailIndexerMove) {
      // Storage, whose own steps move the mail
      add("ST3", "burner_indexer_move", {}, [this] { context().follow(Section::Account, {{"ST3"}}); });
    }
  }

  // ---- B11: the indexer that stands ----

  void AddStanding(std::vector<kit::Item>& items) {
    std::vector<std::string> domains;
    for (const std::string& domain : ValuesOf(held_.domains)) domains.push_back(winrt::to_string(AddressText(domain)));
    items.push_back({.key = "status",
                     .part = kit::Group{{{.key = "status",
                                          .title = Loc("burner_indexer_standing"),
                                          .supporting = domains.empty()
                                                            ? hstring{}
                                                            : Say("burner_indexer_receives",
                                                                  std::wstring{winrt::to_hstring(
                                                                      NamesText(domains, 0))})}}}});
    if (held_.storage_full) items.push_back(MessageItem("full", Loc("burner_storage_full")));
    if (held_.receiver_problem) items.push_back(MessageItem("problem", Loc("burner_indexer_problem")));
    for (const Machine& machine : ValuesOf(held_.machines)) AddMachine(items, machine);
    items.push_back({.key = "search-title", .part = kit::SectionTitle{.text = Loc("burner_search_indexers")}});
    kit::Item read = PartReadItem("search-read", held_.search_read, {});
    auto& part = std::get<kit::Read>(read.part);
    part.skeletonRowCount = 2;
    part.inCard = true;
    const bool works = part.view.stale == Staleness::None;
    items.push_back(std::move(read));
    std::vector<kit::Row> rows;
    for (const Device& device : ValuesOf(held_.search)) rows.push_back(RowOf(device, works));
    if (!rows.empty()) items.push_back({.key = "search", .part = kit::Group{std::move(rows)}});
  }

  kit::Row RowOf(const Device& device, bool works) {
    kit::Row row{.key = "device:" + device.sidecar_id,
                 .title = NameText(device.name),
                 .supporting = FactsLine(
                     {WordsOf(SearchDeviceKey(device.state)), NameText(device.member), ActText(device.task)})};
    if (IsRunning(device.task)) {
      row.end = kit::End::Busy(Loc("hotspot_proxy_allow"));
    } else if (!device.own) {
      row.end = kit::End::Switch(device.allowed, [this, member = device.member_id](bool allow) {
        Act([member, allow](const Indexer& indexer) { indexer.allowSearch(member, allow); });
      });
      row.enabled = works;
    }
    return row;
  }

  void AddMachine(std::vector<kit::Item>& items, const Machine& machine) {
    const std::string key = "machine:" + machine.enclave_id;
    const bool busy = IsRunning(machine.task);
    const bool works = held_.can_change && !busy;
    std::vector<kit::Row> rows;
    rows.push_back({.key = key,
                    .title = MachineName(machine),
                    .pill = bot::TierPill(machine.tier_id),
                    .supporting = FactsLine(
                        {Loc(MachineKey(machine.state, machine.unreachable, machine.stop_cause)),
                         NameText(machine.shape), NameText(machine.provider),
                         bot::LabelWithout(machine.tier_id, machine.label),
                         machine.tier_off ? Loc("model_tiers_enclave_off") : hstring{}}),
                    .end = busy ? kit::End::Busy(MachineName(machine)) : kit::End::Menu(MachineMenu(machine))});
    const hstring said = ActText(machine.task);
    if (!said.empty()) {
      kit::Row row{.key = key + ":said", .title = said};
      if (machine.task->error_id == urnet::SidecarMailErrorIndexerUnfunded) {
        row.end = kit::End::Go(Loc("compute_add_credit"));
        row.press = [this] { context().follow(Section::Bot, {{"T7"}}); };
      }
      rows.push_back(std::move(row));
    }
    // where no notice stands above that says it
    if (const hstring mailbox = held_.notice ? hstring{} : ActText(held_.mailbox_task); !mailbox.empty()) {
      rows.push_back({.key = key + ":mailbox", .title = mailbox, .whole = true});
    }
    if (0 < machine.month_nano_usd) {
      rows.push_back({.key = key + ":price",
                      .title = Say("compute_per_month",
                                   std::wstring{kit::MoneyText(machine.month_nano_usd, kit::MoneyForm::Price)})});
    }
    if (machine.reserve_known) {
      rows.push_back({.key = key + ":reserve",
                      .title = Loc("burner_indexer_reserve"),
                      .supporting = machine.reserved_until_millis == 0
                                        ? Loc("burner_indexer_reserve_line")
                                        : Say("burner_indexer_reserved",
                                              InSentence(DayText(machine.reserved_until_millis))),
                      .end = kit::End::Switch(machine.reserve_renews,
                                              [this, id = machine.enclave_id](bool on) {
                                                Act([id, on](const Indexer& indexer) { indexer.setReserve(id, on); });
                                              }),
                      .enabled = works});
    }
    rows.push_back({.key = key + ":keeper",
                    .title = Loc("burner_indexer_keeper"),
                    .supporting = Loc("burner_indexer_keeper_line"),
                    .end = kit::End::Go(machine.keeper_id.empty() ? Loc("none") : NameText(machine.keeper_name)),
                    .enabled = works,
                    .press = [this, id = machine.enclave_id] {
                      asked_ = Asked::Keeper;
                      keeperOf_ = id;
                      DrawSheet();
                    }});
    items.push_back({.key = key, .part = kit::Group{std::move(rows)}});
  }

  std::vector<kit::Action> MachineMenu(const Machine& machine) {
    const bool stopped = machine.state == "stopped" || machine.state == "stopping" || machine.state == "failed";
    std::vector<kit::Action> menu;
    // The switch isn't there while nobody knows how it stands. Whoever let the computer read
    // their saved mail can end that all the same: only giving it waits for the notice.
    if (held_.saved_mail.empty()) {
      menu.push_back({.label = Loc("burner_indexer_mail_stop"),
                      .run = [this] { Act([](const Indexer& indexer) { indexer.reviewMailbox(false); }); },
                      .enabled = (held_.can_share_mail || held_.can_change) && !IsRunning(held_.mailbox_task)});
    }
    if (!stopped) {
      menu.push_back({.label = Loc("burner_indexer_stop"),
                      .run =
                          [this, id = machine.enclave_id] {
                            Act([id](const Indexer& indexer) { indexer.reviewStop(id); });
                          },
                      .danger = true,
                      .enabled = held_.can_change});
    }
    menu.push_back({.label = Loc("burner_indexer_delete"),
                    .run =
                        [this, id = machine.enclave_id] {
                          Act([id](const Indexer& indexer) { indexer.reviewDelete(id); });
                        },
                    .danger = true,
                    .enabled = held_.can_change});
    return menu;
  }

  // ---- the sheet that is open: a review of the controller's, or one the person asked
  // for ----

  enum class Asked { Nothing, Store, Keeper, Review };

  void DrawSheet() {
    if (held_.review && IsDone(held_.review->task)) {
      // its machine shows the change
      Act([](const Indexer& indexer) { indexer.closeReview(); });
      held_.review.reset();
    }
    const Machine* machine = nullptr;
    for (const Machine& one : ValuesOf(held_.machines)) {
      if (one.enclave_id == keeperOf_) machine = &one;
    }
    Asked open = held_.review ? Asked::Review : asked_;
    if (open == Asked::Store && !held_.store) open = Asked::Nothing;
    if (open == Asked::Keeper && !machine) open = Asked::Nothing;
    // what the person asked for is over once a review stands in its place
    asked_ = open == Asked::Review ? Asked::Nothing : open;
    if (std::exchange(open_, open) != open) sheet_.Close();
    if (open == Asked::Review) DrawReview(*held_.review);
    if (open == Asked::Store) DrawStore(*held_.store);
    if (open == Asked::Keeper) DrawKeeper(*machine);
  }

  void CloseAsked() {
    asked_ = Asked::Nothing;
    DrawSheet();
  }

  // The computer that would hold the network's storage and receive its mail, and what
  // that means.
  void DrawStore(const urnet::SidecarMailStoreOffer& store) {
    const auto close = [this] { CloseAsked(); };
    std::vector<kit::Item> items;
    items.push_back({.key = "explain", .part = kit::Note{Loc("burner_provider_store_explain")}});
    kit::Action action;
    if (IsDone(store.task)) {
      AddSaid(items, "said", Loc("burner_provider_store_done"), kit::Tone::Good);
      action = {.label = Loc("done"), .run = close};
    } else {
      AddSaid(items, "said",
              TaskText(
                  store.task, [](std::string_view) { return "burner_provider_store_refused"; },
                  "burner_group_write_unknown"),
              kit::Tone::Caution);
      ReadWords words;
      words.empty = words.failed = words.unavailable = Localized("burner_provider_store_unavailable");
      kit::Item read = PartReadItem("read", store.read, words);
      auto& part = std::get<kit::Read>(read.part);
      part.skeletonRowCount = 1;
      part.inCard = true;
      const bool shown = part.view.body == ReadBody::Content;
      items.push_back(std::move(read));
      if (shown) {
        const hstring name = NameText(store.name);
        items.push_back({.key = "computer",
                         .part = kit::Group{{{.key = "computer",
                                              .title = name.empty() ? AddressText(store.sidecar_id) : name,
                                              .supporting = Say("burner_provider_store_free",
                                                                SizeInSentence(store.free_bytes))}}}});
        items.push_back({.key = "warning", .part = kit::Note{Loc("burner_provider_store_warning")}});
      }
      if (!store.sidecar_id.empty()) {
        // the id it was drawn with, so another computer is never confirmed in its place
        action = {.label = Loc("burner_provider_store_confirm"),
                  .run =
                      [this, id = store.sidecar_id] {
                        Act([id](const Indexer& indexer) { indexer.setUpStore(id); });
                      },
                  .busy = IsRunning(store.task)};
      }
    }
    sheet_.Show(root(), context(), Loc("burner_provider_store_title"), std::move(items), std::move(action), close);
  }

  // Which of the person's devices keeps the indexer. The device answers for the one that
  // is chosen.
  void DrawKeeper(const Machine& machine) {
    std::vector<kit::Row> rows;
    const auto add = [&](const hstring& name, const std::string& id) {
      rows.push_back({.key = "keeper:" + id,
                      .title = name,
                      .end = kit::End::Choice(id == machine.keeper_id),
                      .press = [this, id, enclave = machine.enclave_id, now = machine.keeper_id] {
                        CloseAsked();
                        if (id != now) Act([enclave, id](const Indexer& indexer) { indexer.reviewKeeper(enclave, id); });
                      }});
    };
    add(Loc("none"), {});
    for (const Device& device : ValuesOf(held_.search)) {
      if (device.own) add(NameText(device.name), device.sidecar_id);
    }
    sheet_.Show(root(), context(), Loc("burner_indexer_keeper"),
                {{.key = "line", .part = kit::Note{Loc("burner_indexer_keeper_line")}},
                 {.key = "devices", .part = kit::Group{std::move(rows)}}},
                {}, [this] { CloseAsked(); });
  }

  // What is to be confirmed, as the device said it, and what became of it. Allow lets a machine
  // read the person's mail: it waits until the end of the text was in view, with who else can
  // read it there.
  void DrawReview(const Review& review) {
    const bool stop = review.kind == urnet::SidecarMailIndexerStop;
    const bool remove = review.kind == urnet::SidecarMailIndexerDelete;
    const bool keeper = review.kind == urnet::SidecarMailIndexerKeeper;
    const char* title = stop        ? "burner_indexer_stop"
                        : remove    ? "burner_indexer_delete"
                        : keeper    ? "burner_indexer_keeper"
                        : review.on ? "burner_indexer_mail_allow"
                                    : "burner_indexer_mail_stop";
    const char* act = keeper                          ? "change"
                      : !stop && !remove && review.on ? "hotspot_proxy_allow"
                                                      : title;
    const bool allows = review.kind == urnet::SidecarMailIndexerMailbox && review.on;
    std::vector<kit::Item> items;
    // all that is agreed to, by its words: with another one it is read again
    std::string asked;
    const auto says = [&asked](const hstring& words) { asked += winrt::to_string(words) + "\n"; };
    for (const hstring& line : ReviewLines(review)) {
      if (line.empty()) continue;
      items.push_back({.key = "line:" + std::to_string(items.size()), .part = kit::Note{line}});
      says(line);
    }
    if (allows) {
      // who could read the mail there, by the review: the notice may be missing
      if (const char* readers = ReadersKey(review.readers)) {
        items.push_back({.key = "readers", .part = kit::Attention{.title = Loc(readers)}});
        says(Loc(readers));
      }
      for (const Machine& machine : ValuesOf(held_.machines)) {
        const kit::Pill pill = bot::TierPill(machine.tier_id);
        if (machine.provider != review.provider || pill.text.empty()) continue;
        items.push_back(bot::PillLineItem("tier", {}, pill));
        says(pill.text);
        break;
      }
    }
    const hstring why = WordsOf(IndexerErrorKey(review.error_id));
    const hstring became = ActText(review.task);
    AddSaid(items, "said", FactsLine({why, became == why ? hstring{} : became}), kit::Tone::Caution);
    // the device is still asked what it would do, or does it
    const bool busy = IsRunning(review.task) || (review.number == 0 && review.error_id.empty());
    SheetParts parts{.title = Loc(title), .items = std::move(items)};
    parts.action = {.label = Loc(act),
                    .run =
                        [this, number = review.number] {
                          Act([number](const Indexer& indexer) { indexer.confirm(number); });
                        },
                    .danger = stop || remove,
                    .enabled = review.can_confirm || busy,
                    .busy = busy,
                    .agrees = allows};
    parts.asked = std::move(asked);
    sheet_.Show(root(), context(), std::move(parts),
                [this] { Act([](const Indexer& indexer) { indexer.closeReview(); }); });
  }

  std::vector<hstring> ReviewLines(const Review& review) const {
    const bool mailbox = review.kind == urnet::SidecarMailIndexerMailbox;
    std::vector<hstring> lines;
    if (review.kind == urnet::SidecarMailIndexerStop) lines.push_back(Loc("burner_indexer_stop_line"));
    if (review.kind == urnet::SidecarMailIndexerDelete) lines.push_back(Loc("burner_indexer_delete_line"));
    if (review.kind == urnet::SidecarMailIndexerKeeper) {
      hstring name = Loc("none");
      for (const Device& device : ValuesOf(held_.search)) {
        if (!review.keeper_id.empty() && device.sidecar_id == review.keeper_id) name = NameText(device.name);
      }
      // what a keeper does, in the app's own words; the core's are English alone
      if (review.on && !review.keeper_id.empty()) {
        lines.push_back(Say("burner_indexer_keeper_terms", InSentence(name)));
      } else {
        lines.push_back(FactsLine({name, NameText(review.terms)}));
      }
    }
    if (mailbox) lines.push_back(Loc(review.on ? "burner_indexer_mail_allow_line" : "burner_indexer_mail_stop_line"));
    lines.push_back(FactsLine(
        {NameText(review.name), NameText(review.shape), NameText(review.provider), NameText(review.label)}));
    if (0 < review.commitment_nano_usd) {
      lines.push_back(Say("burner_indexer_commitment",
                          std::wstring{kit::MoneyText(review.commitment_nano_usd, kit::MoneyForm::Price)}));
    }
    return lines;
  }

  IndexerSnapshot held_;
  // what the person asked for, and what stands open
  Asked asked_ = Asked::Nothing;
  Asked open_ = Asked::Nothing;
  // the machine whose keeper is chosen
  std::string keeperOf_;
  SheetSlot sheet_;
};

}  // namespace

ScreenPtr MakeIndexer(const ScreenContext& context) {
  auto screen = std::make_shared<IndexerScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewIndexer(const ScreenContext& context, const std::string& indexer) {
  auto screen = std::make_shared<IndexerScreen>(context);
  screen->ShowSample(SnapshotOf<IndexerSnapshot>(indexer).value_or(IndexerSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
